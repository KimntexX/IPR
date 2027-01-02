#ifndef IPR_EDITOR_EXPORTSERVICE_H
#define IPR_EDITOR_EXPORTSERVICE_H

#include "ColorPipeline.h"
#include "EditRecipe.h"
#include "ImageCacheController.h"
#include "ImageExporter.h"
#include "Preset.h"
#include "TaskRunner.h"

#include <QHash>
#include <QImage>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

// Export and batch work of the editor (palier E3 of plan-imageeditor-orchestrateur):
// stateless functions run in the editor's tasks, and by the offline tools.
// The editor keeps the commands, their checks and the watchers.
namespace ExportService {

using Settings = EditRecipe::Settings;
using UserImageMetadata = EditRecipe::UserImageMetadata;
using Result = ImageExporter::Result;
// The signature chosen for every export, when the user asked for one; a photo's own mark wins.
using AutomaticSignature = std::optional<PhotoSignature::Style>;

// What a batch did: images written, failures with their reason, cancellation.
struct BatchResult
{
    int written = 0;
    QStringList failed;   // file names, with the reason
    bool cancelled = false;
    QStringList writtenPaths;
};

// A photo decoded with its saved recipe, for a batch export or a full-resolution rebuild.
struct Decoded
{
    ColorPipeline::WorkingImage image;
    QString error;           // why `image` is null
    bool neuralApplied = false;
    QString neuralReason;    // why the neural stage was not applied
};
// Decodes a file; the token stops a long development.
using Decoder = std::function<Decoded(const QString &fileName, const ImageCacheController::CancelToken &cancel)>;

// Renders the recipe on the source, crops it and writes the file, signed as its recipe says.
Result writeImage(const ColorPipeline::WorkingImage &source, const Settings &settings, const QString &target,
                  const QString &format, int quality, const AutomaticSignature &automatic = {});

// The 16-bit sRGB pixels of a TIFF export, in memory; null with *error set on failure.
QImage renderSrgb16(const ColorPipeline::WorkingImage &source, const Settings &settings, QString *error);

// Exports the open image under a memory reservation of `peak` bytes. With `rebuild`, the
// full-resolution master is decoded again (the open one is a proxy) and keeps the tone
// statistics of `source`, which the user validated.
Result exportImage(const ColorPipeline::WorkingImage &source, const Settings &settings, const QString &target,
                   const QString &format, int quality, ImageCacheController *controller, quint64 peak,
                   const Decoder &rebuild = {}, const QString &rebuildFile = {},
                   const AutomaticSignature &automatic = {});

// Exports each file with its saved recipe into `folder`, as <name>-IPR.<suffix>, never
// replacing a file. Progress goes to the context; `cancel` stops between and during images.
BatchResult exportFiles(Tasks::Context &context, const QStringList &files, const QString &folder,
                        const QString &format, int quality, ImageCacheController *controller,
                        const ImageCacheController::CancelToken &cancel, const Decoder &decode,
                        const AutomaticSignature &automatic = {});

// Saves `settings` into each file's sidecar. Framing, masks, retouches and an automatic white
// balance stay each photo's own; with `asShot`, the temperature is each photo's as-shot one.
BatchResult applyToFiles(const QStringList &files, const Settings &settings, bool asShot,
                         const QHash<QString, UserImageMetadata> &annotations);

// Writes the stars, colour label and flag into the file's sidecar, its settings untouched. A photo
// without sidecar gets one at its as-shot temperature, as it would open. False when writing fails.
bool annotateFile(const QString &fileName, const UserImageMetadata &metadata);

// Writes the signature mark into each file's sidecar, its other settings untouched. A photo
// without sidecar gets one at its as-shot temperature, as it would open.
BatchResult markFiles(const QStringList &files, const PhotoSignature::Mark &mark,
                      const QHash<QString, UserImageMetadata> &annotations);

// Applies the preset's groups to each file's recipe, its other settings untouched; a photo without
// sidecar gets one at its as-shot temperature, as it would open. A damaged preset fails every file.
BatchResult applyPresetToFiles(const QStringList &files, const Preset::Document &preset,
                               const QHash<QString, UserImageMetadata> &annotations);

// The message closing a batch: `done`, or `done` and the first failures; error when one failed.
struct Summary
{
    QString message;
    bool error = false;
};
Summary summary(const BatchResult &result, const QString &done);

} // namespace ExportService

#endif // IPR_EDITOR_EXPORTSERVICE_H
