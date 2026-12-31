// The previews decoded ahead in the direction of travel (#91): one decoding at a time, the nearest
// first; a new plan keeps what it still needs; a preview arriving for a photo left behind is dropped.
#include "PreviewAhead.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QImage>
#include <QPromise>

#include <iostream>
#include <memory>
#include <vector>

namespace {
int failed(int code, const char *what)
{
    std::cerr << "FAILED: " << what << '\n';
    return code;
}

void flush()
{
    for (int i = 0; i < 5; ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QStringList files;
    for (int i = 0; i < 20; ++i) files.append(QStringLiteral("photo-%1.cr3").arg(i, 2, 10, QLatin1Char('0')));

    // Each submission waits until the test ends it, as a decoding in a task.
    struct Pending
    {
        QString file;
        std::shared_ptr<QPromise<QImage>> promise;
    };
    std::vector<Pending> pending;
    const auto submit = [&pending](const QString &file) {
        auto promise = std::make_shared<QPromise<QImage>>();
        promise->start();
        pending.push_back({file, promise});
        return promise->future();
    };
    const auto finish = [&pending](qsizetype index, bool withImage = true) {
        QImage image;
        if (withImage) {
            image = QImage(8, 8, QImage::Format_RGB32);
            image.fill(Qt::gray);
        }
        pending[size_t(index)].promise->addResult(image);
        pending[size_t(index)].promise->finish();
        flush();
    };

    PreviewAhead ahead(submit, 3);
    ahead.plan(files, files[5], +1);
    if (pending.size() != 1 || pending[0].file != files[6]) return failed(1, "the nearest photo ahead is decoded first");
    finish(0);
    if (pending.size() != 2 || pending[1].file != files[7]) return failed(2, "one decoding at a time, in order");
    finish(1);
    finish(2);
    if (pending.size() != 3 || ahead.decodedCount() != 3 || ahead.decoding()) return failed(3, "three photos ahead");
    if (ahead.preview(files[6]).isNull() || ahead.preview(files[8]).isNull() || !ahead.preview(files[9]).isNull())
        return failed(3, "the previews of photos 6 to 8, not 9");

    // Turning back from 8: 7 and 6 are kept, 5 is decoded; nothing is decoded twice.
    ahead.plan(files, files[8], -1);
    if (pending.size() != 4 || pending[3].file != files[5]) return failed(4, "turning back decodes only what is missing");
    finish(3);
    if (ahead.decodedCount() != 4 || ahead.preview(files[5]).isNull() || ahead.preview(files[8]).isNull())
        return failed(4, "the current photo and the three behind it are kept");

    // A jump: what is no longer planned is dropped, a decoding that ends for it too.
    ahead.plan(files, files[0], +1);
    if (pending.size() != 5 || pending[4].file != files[1]) return failed(5, "the jump plans photo 1");
    ahead.plan(files, files[15], +1);
    if (ahead.decodedCount() != 0) return failed(5, "the previews left behind are dropped");
    finish(4);
    if (!ahead.preview(files[1]).isNull()) return failed(5, "a preview for a photo left behind is dropped");
    if (pending.size() != 6 || pending[5].file != files[16]) return failed(5, "the new plan goes on after it");

    // A file without preview leaves no entry; the next one is still decoded.
    finish(5, false);
    if (!ahead.preview(files[16]).isNull() || pending.size() != 7 || pending[6].file != files[17])
        return failed(6, "a photo without preview is skipped");
    finish(6);

    // At the end of the folder the plan stops at its last photo; the one being decoded is kept.
    if (pending.size() != 8 || pending[7].file != files[18]) return failed(7, "photo 18 is decoded next");
    ahead.plan(files, files[18], +1);
    finish(7);
    if (pending.size() != 9 || pending[8].file != files[19]) return failed(7, "photo 19 follows");
    finish(8);
    if (ahead.decoding() || ahead.decodedCount() != 2 || ahead.preview(files[18]).isNull())
        return failed(7, "the plan stops at the last photo");

    ahead.clear();
    if (ahead.decodedCount() != 0) return failed(8, "clear drops every preview");

    std::cout << "Preview ahead: nearest first, one at a time, kept on turning back, dropped when left behind\n";
    return 0;
}
