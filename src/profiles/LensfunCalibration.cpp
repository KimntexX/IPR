#include "LensfunCalibration.h"

#include <QRegularExpression>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <limits>

namespace LensfunCalibration {
namespace {

// A calibration serves a sensor at most 4 % larger than its own, as in Lensfun.
constexpr double SmallestCropRatio = 0.96;
constexpr double FarDistance = 1000.0;
constexpr double Absent = std::numeric_limits<double>::quiet_NaN();

bool positive(double value) { return std::isfinite(value) && value > 0.0; }

// `missing` for an empty text, not a number for an unreadable one.
double number(QStringView text, double missing)
{
    if (text.isEmpty())
        return missing;
    bool ok = false;
    const double value = text.toDouble(&ok);
    return ok && std::isfinite(value) ? value : Absent;
}

// "3:2" or "1.5".
double aspectOf(QStringView text, double missing)
{
    const qsizetype colon = text.indexOf(QLatin1Char(':'));
    return colon < 0 ? number(text, missing) : number(text.left(colon), missing) / number(text.mid(colon + 1), missing);
}

std::optional<Model> modelOf(QStringView name, Kind kind)
{
    switch (kind) {
    case Kind::Distortion:
        if (name == u"poly3") return Model::Poly3;
        if (name == u"poly5") return Model::Poly5;
        if (name == u"ptlens") return Model::PtLens;
        break;
    case Kind::Vignetting:
        if (name == u"pa") return Model::Pa;
        break;
    case Kind::Fringes:
        if (name == u"linear") return Model::Linear;
        if (name == u"poly3") return Model::Poly3;
        break;
    }
    return {};
}

std::optional<Row> readRow(const QXmlStreamAttributes &attributes, Kind kind)
{
    const std::optional<Model> model = modelOf(attributes.value(QLatin1String("model")), kind);
    if (!model)
        return {};
    const auto value = [&](const char *name, double missing) { return number(attributes.value(QLatin1String(name)), missing); };
    Row row;
    row.kind = kind;
    row.model = *model;
    row.focal = value("focal", Absent);
    if (kind == Kind::Vignetting) {
        row.aperture = value("aperture", Absent);
        row.distance = value("distance", Absent);
        row.terms = {value("k1", 0), value("k2", 0), value("k3", 0)};
    } else if (kind == Kind::Fringes && *model == Model::Linear) {
        row.terms = {value("kr", 1), value("kb", 1)};
    } else if (kind == Kind::Fringes) {
        row.terms = {value("vr", 1), value("vb", 1), value("cr", 0), value("cb", 0), value("br", 0), value("bb", 0)};
    } else if (*model == Model::PtLens) {
        row.terms = {value("a", 0), value("b", 0), value("c", 0)};
    } else {
        row.terms = {value("k1", 0), value("k2", 0)};
    }
    const bool measured = positive(row.focal) && (kind != Kind::Vignetting || (positive(row.aperture) && positive(row.distance)));
    if (!measured || !std::all_of(row.terms.begin(), row.terms.end(), [](double term) { return std::isfinite(term); }))
        return {};
    return row;
}

// Its sensor is the lens's unless it gives its own.
Group readGroup(QXmlStreamReader &xml)
{
    Group group;
    group.crop = number(xml.attributes().value(QLatin1String("cropfactor")), Absent);
    group.aspect = aspectOf(xml.attributes().value(QLatin1String("aspect-ratio")), Absent);
    while (xml.readNextStartElement()) {
        std::optional<Row> row;
        if (xml.name() == u"distortion") row = readRow(xml.attributes(), Kind::Distortion);
        else if (xml.name() == u"vignetting") row = readRow(xml.attributes(), Kind::Vignetting);
        else if (xml.name() == u"tca") row = readRow(xml.attributes(), Kind::Fringes);
        if (row) group.rows.push_back(*row);
        xml.skipCurrentElement();
    }
    return group;
}

// The range of a zoom whose file does not give it: that of its name, widened to every measure.
double focalSpanOf(const Lens &lens)
{
    static const QRegularExpression range(QStringLiteral("(\\d+(?:\\.\\d+)?)(?:\\s*[-–]\\s*(\\d+(?:\\.\\d+)?))?\\s*mm"),
                                          QRegularExpression::CaseInsensitiveOption);
    double low = std::numeric_limits<double>::max(), high = 0.0;
    const auto widen = [&](double focal) {
        low = std::min(low, focal);
        high = std::max(high, focal);
    };
    if (const auto named = range.match(lens.names.value(0)); named.hasMatch()) {
        widen(named.captured(1).toDouble());
        if (!named.captured(2).isEmpty()) widen(named.captured(2).toDouble());
    }
    for (const Group &group : lens.groups)
        for (const Row &row : group.rows)
            widen(row.focal);
    return std::max(0.0, high - low);
}

// The maker in its own writing; the other languages only translate it.
void readMaker(QXmlStreamReader &xml, QString &maker)
{
    const bool translated = xml.attributes().hasAttribute(QLatin1String("lang"));
    const QString text = xml.readElementText().trimmed();
    if (!translated || maker.isEmpty())
        maker = text;
}

Lens readLens(QXmlStreamReader &xml)
{
    Lens lens;
    double aspect = 1.5;
    std::optional<double> span;
    while (xml.readNextStartElement()) {
        const QString name = xml.name().toString();
        const QXmlStreamAttributes attributes = xml.attributes();
        if (name == QLatin1String("calibration")) {
            lens.groups.push_back(readGroup(xml));
        } else if (name == QLatin1String("focal")) {
            const double only = number(attributes.value(QLatin1String("value")), 0.0);
            span = number(attributes.value(QLatin1String("max")), only) - number(attributes.value(QLatin1String("min")), only);
            xml.skipCurrentElement();
        } else if (name == QLatin1String("center")) {
            lens.centreX = number(attributes.value(QLatin1String("x")), 0.0);
            lens.centreY = number(attributes.value(QLatin1String("y")), 0.0);
            xml.skipCurrentElement();
        } else if (name == QLatin1String("maker")) {
            readMaker(xml, lens.maker);
        } else if (name == QLatin1String("model")) {
            lens.names.append(xml.readElementText().trimmed());
        } else if (name == QLatin1String("mount")) {
            lens.mounts.append(xml.readElementText().trimmed());
        } else if (name == QLatin1String("cropfactor")) {
            lens.crop = number(xml.readElementText().trimmed(), 1.0);
        } else if (name == QLatin1String("aspect-ratio")) {
            aspect = aspectOf(xml.readElementText().trimmed(), 1.5);
        } else if (name == QLatin1String("type")) {
            lens.rectilinear = xml.readElementText().trimmed() == QLatin1String("rectilinear");
        } else {
            xml.skipCurrentElement();
        }
    }
    lens.focalSpan = span.value_or(focalSpanOf(lens));
    for (Group &group : lens.groups) {
        if (std::isnan(group.crop)) group.crop = lens.crop;
        if (std::isnan(group.aspect)) group.aspect = aspect;
    }
    return lens;
}

Camera readCamera(QXmlStreamReader &xml)
{
    Camera camera;
    while (xml.readNextStartElement()) {
        const QString name = xml.name().toString();
        if (name == QLatin1String("maker")) readMaker(xml, camera.maker);
        else if (name == QLatin1String("model")) camera.names.append(xml.readElementText().trimmed());
        else if (name == QLatin1String("mount")) camera.mount = xml.readElementText().trimmed();
        else if (name == QLatin1String("cropfactor")) camera.crop = number(xml.readElementText().trimmed(), 1.0);
        else xml.skipCurrentElement();
    }
    return camera;
}

void readMount(QXmlStreamReader &xml, Database &database)
{
    QString name;
    QSet<QString> compatible;
    while (xml.readNextStartElement()) {
        if (xml.name() == u"name" && name.isEmpty()) name = xml.readElementText().trimmed();
        else if (xml.name() == u"compat") compatible.insert(xml.readElementText().trimmed());
        else xml.skipCurrentElement();
    }
    if (!name.isEmpty())
        database.compatibleMounts[name].unite(compatible);
}

// Letters and digits only; "f/2.8", "F 2.8" and "F2.8" are one.
QString nameKey(const QString &name)
{
    static const QRegularExpression aperture(QStringLiteral("f[/ ]+")), others(QStringLiteral("[^a-z0-9]+"));
    return name.normalized(QString::NormalizationForm_KC).toCaseFolded().replace(aperture, QStringLiteral("f")).remove(others);
}

QString withoutPrefix(const QString &text, const QString &prefix)
{
    return text.startsWith(prefix) ? text.mid(prefix.size()) : text;
}

// 2 for a name as the file gives it, with or without its brand in front; 1 when only the brands differ.
int nameScore(const QString &asked, const QString &maker, const QStringList &names)
{
    const QString wanted = nameKey(asked), brand = nameKey(maker);
    if (wanted.isEmpty())
        return 0;
    int score = 0;
    for (const QString &name : names) {
        const QString key = nameKey(name);
        if (wanted == key || wanted == brand + key)
            return 2;
        if (!brand.isEmpty() && withoutPrefix(wanted, brand) == withoutPrefix(key, brand))
            score = 1;
    }
    return score;
}

// "Zeiss" and "Carl Zeiss" are one; a photo that gives no maker has any.
bool sameMaker(const QString &asked, const QString &maker)
{
    const QString a = nameKey(asked), b = nameKey(maker);
    return a.contains(b) || b.contains(a);
}

// The set of one kind measured on the sensor nearest to the camera's, among those that cover it.
const Group *groupFor(const Lens &lens, Kind kind, double crop)
{
    const Group *best = nullptr;
    for (const Group &group : lens.groups) {
        const bool measured = std::any_of(group.rows.begin(), group.rows.end(), [kind](const Row &row) { return row.kind == kind; });
        if (measured && positive(group.aspect) && positive(group.crop) && crop / group.crop >= SmallestCropRatio &&
            (!best || group.crop > best->crop))
            best = &group;
    }
    return best;
}

// Its rows, of the model of the first of them.
std::vector<const Row *> rowsOf(const Group &group, Kind kind)
{
    std::vector<const Row *> rows;
    for (const Row &row : group.rows)
        if (row.kind == kind && (rows.empty() || row.model == rows.front()->model))
            rows.push_back(&row);
    return rows;
}

// Between two measured focal lengths, the cubic whose slopes come from their neighbours; beyond
// them, the last one.
std::array<double, 6> atFocal(std::vector<const Row *> rows, double focal)
{
    std::stable_sort(rows.begin(), rows.end(), [](const Row *a, const Row *b) { return a->focal < b->focal; });
    const auto next = std::lower_bound(rows.begin(), rows.end(), focal, [](const Row *row, double f) { return row->focal < f; });
    if (next == rows.end())
        return rows.back()->terms;
    if (next == rows.begin() || (*next)->focal == focal)
        return (*next)->terms;
    const size_t i = size_t(next - rows.begin());
    const double t = (focal - rows[i - 1]->focal) / (rows[i]->focal - rows[i - 1]->focal);
    const bool distortion = rows[i]->kind == Kind::Distortion, curvedFringes = !distortion && rows[i]->model == Model::Poly3;
    std::array<double, 6> result{};
    for (size_t k = 0; k < result.size(); ++k) {
        // As Lensfun: multiplied by the focal length, but for the constant part of the fringes.
        const bool scaled = distortion || (curvedFringes && k >= 2);
        const auto value = [&](size_t row) { return rows[row]->terms[k] * (scaled ? rows[row]->focal : 1.0); };
        const double left = value(i - 1), right = value(i), secant = right - left;
        const double leftSlope = i >= 2 ? (right - value(i - 2)) / 2.0 : secant;
        const double rightSlope = i + 1 < rows.size() ? (value(i + 1) - left) / 2.0 : secant;
        const double at = left + t * (leftSlope + t * (3.0 * secant - 2.0 * leftSlope - rightSlope
                                                       + t * (leftSlope + rightSlope - 2.0 * secant)));
        result[k] = scaled ? at / focal : at;
    }
    return result;
}

// The mean of the measures around a focal length, an aperture and a distance, the nearest weighing
// most; nothing when none is near.
std::optional<std::array<double, 6>> vignettingAt(const std::vector<const Row *> &rows, double focalSpan, const Capture &capture)
{
    const double span = focalSpan != 0.0 ? focalSpan : 1.0;
    const double taken = capture.distance > 0.0 ? capture.distance : FarDistance;
    std::vector<double> away(rows.size());
    for (size_t i = 0; i < rows.size(); ++i) {
        const double focal = (rows[i]->focal - capture.focal) / span;
        const double aperture = 4.0 / rows[i]->aperture - 4.0 / capture.aperture;
        const double distance = 0.1 / rows[i]->distance - 0.1 / taken;
        away[i] = std::sqrt(focal * focal + aperture * aperture + distance * distance);
    }
    const size_t nearest = size_t(std::min_element(away.begin(), away.end()) - away.begin());
    if (away[nearest] > 1.0)
        return {};
    if (away[nearest] < 0.0001)
        return rows[nearest]->terms;
    std::array<double, 6> sum{};
    double weights = 0.0;
    for (size_t i = 0; i < rows.size(); ++i) {
        const double weight = std::pow(away[nearest] / away[i], 3.5);
        weights += weight;
        for (size_t k = 0; k < sum.size(); ++k)
            sum[k] += weight * rows[i]->terms[k];
    }
    for (double &term : sum)
        term /= weights;
    return sum;
}

} // namespace

bool read(const QByteArray &bytes, int file, Database &database)
{
    QXmlStreamReader xml(bytes);
    if (!xml.readNextStartElement() || xml.name() != u"lensdatabase")
        return false;
    const QString version = xml.attributes().value(QLatin1String("version")).toString();
    if (version != QLatin1String("1") && version != QLatin1String("2"))
        return false;
    int index = 0;
    while (xml.readNextStartElement()) {
        if (xml.name() == u"mount") {
            readMount(xml, database);
        } else if (xml.name() == u"camera") {
            Camera camera = readCamera(xml);
            if (!camera.names.isEmpty() && positive(camera.crop))
                database.cameras.push_back(std::move(camera));
        } else if (xml.name() == u"lens") {
            Lens lens = readLens(xml);
            lens.file = file;
            lens.index = index++;
            if (!lens.names.isEmpty() && positive(lens.crop) && std::isfinite(lens.focalSpan) &&
                std::isfinite(lens.centreX) && std::isfinite(lens.centreY))
                database.lenses.push_back(std::move(lens));
        } else {
            xml.skipCurrentElement();
        }
    }
    return !xml.hasError();
}

Match match(const Database &database, const QString &cameraMake, const QString &cameraModel,
            const QString &lensMake, const QString &lensModel)
{
    // Two entries as good as each other: neither.
    const Camera *camera = nullptr;
    int cameraScore = 0;
    bool cameraTied = false;
    for (const Camera &entry : database.cameras) {
        if (nameKey(entry.maker) != nameKey(cameraMake))
            continue;
        const int score = nameScore(cameraModel, entry.maker, entry.names);
        if (score > cameraScore) {
            camera = &entry;
            cameraScore = score;
            cameraTied = false;
        } else if (score > 0 && score == cameraScore && (entry.mount != camera->mount || entry.crop != camera->crop)) {
            cameraTied = true;
        }
    }
    if (!camera || cameraTied)
        return {};

    const QSet<QString> compatible = database.compatibleMounts.value(camera->mount);
    struct Candidate { const Lens *lens; int named; bool ownMount; };
    std::vector<Candidate> candidates;
    for (const Lens &entry : database.lenses) {
        const bool own = entry.mounts.contains(camera->mount);
        const bool mounts = own || std::any_of(entry.mounts.begin(), entry.mounts.end(),
                                               [&](const QString &mount) { return compatible.contains(mount); });
        if (!mounts || !sameMaker(lensMake, entry.maker) ||
            camera->crop / entry.crop < SmallestCropRatio)
            continue;
        if (const int named = std::max(nameScore(lensModel, entry.maker, entry.names),
                                       nameKey(lensModel).isEmpty() ? 0 : nameScore(lensMake + QLatin1Char(' ') + lensModel, entry.maker, entry.names));
            named > 0)
            candidates.push_back({&entry, named, own});
    }
    if (candidates.empty())
        return {};
    // The name first, then a lens of the camera's own mount, then the nearest sensor.
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
        if (a.named != b.named) return a.named > b.named;
        if (a.ownMount != b.ownMount) return a.ownMount;
        return a.lens->crop > b.lens->crop;
    });
    Match found{camera, {}};
    for (const Candidate &candidate : candidates) {
        if (candidate.named != candidates.front().named || candidate.ownMount != candidates.front().ownMount)
            break;
        if (!found.lenses.empty() && found.lenses.back()->crop == candidate.lens->crop)
            return {};
        found.lenses.push_back(candidate.lens);
    }
    return found;
}

Lens combined(const std::vector<const Lens *> &lenses)
{
    if (lenses.empty())
        return {};
    Lens lens = *lenses.front();
    for (size_t i = 1; i < lenses.size(); ++i)
        lens.groups.insert(lens.groups.end(), lenses[i]->groups.begin(), lenses[i]->groups.end());
    return lens;
}

Optics::Optics(const Lens &lens, const Camera &camera, const Capture &capture, QSize image)
{
    const double width = image.width(), height = image.height(), shortSide = std::min(width, height);
    m_centreX = (width - 1.0) / 2.0 + (shortSide - 1.0) / 2.0 * lens.centreX;
    m_centreY = (height - 1.0) / 2.0 + (shortSide - 1.0) / 2.0 * lens.centreY;
    if (!lens.rectilinear || !positive(capture.focal) || width < 2 || height < 2)
        return;
    // Half the diagonal of the sensor the measures were made on, in pixels of this photo, is the
    // unit of the vignetting; half its short side, that of the distortion and of the fringes.
    const double halfDiagonal = std::hypot(width, height) * camera.crop / 2.0;
    const auto radial = [&](const Group &group, Kind kind) {
        const std::vector<const Row *> rows = rowsOf(group, kind);
        return Applied{rows.front()->model, atFocal(rows, capture.focal), halfDiagonal / group.crop / std::hypot(group.aspect, 1.0)};
    };
    if (const Group *group = groupFor(lens, Kind::Distortion, camera.crop)) {
        m_distortion = radial(*group, Kind::Distortion);
        // A point further out is read further out, over the whole photo: otherwise it would fold.
        const double farthest = std::hypot(std::max(m_centreX, width - 1.0 - m_centreX), std::max(m_centreY, height - 1.0 - m_centreY));
        double before = 0.0;
        for (int step = 1; step <= 256; ++step) {
            const double at = source(farthest * step / 256.0);
            if (!(at > before)) {
                m_distortion.reset();
                break;
            }
            before = at;
        }
    }
    if (const Group *group = groupFor(lens, Kind::Fringes, camera.crop))
        m_fringes = radial(*group, Kind::Fringes);
    if (const Group *group = positive(capture.aperture) ? groupFor(lens, Kind::Vignetting, camera.crop) : nullptr)
        if (const auto terms = vignettingAt(rowsOf(*group, Kind::Vignetting), lens.focalSpan, capture))
            m_vignetting = Applied{Model::Pa, *terms, halfDiagonal / group->crop};
}

double Optics::source(double radius) const
{
    if (!m_distortion)
        return radius;
    const auto &[model, terms, unit] = *m_distortion;
    if (model == Model::Poly5) {
        const double u2 = radius * radius / (unit * unit);
        return radius * (1.0 + u2 * (terms[0] + u2 * terms[1]));
    }
    // Written about a point that stays where it is; Lensfun keeps the centre's scale instead.
    const double central = model == Model::Poly3 ? 1.0 - terms[0] : 1.0 - terms[0] - terms[1] - terms[2];
    const double u = radius / (unit * central);
    return model == Model::Poly3 ? radius * (1.0 + terms[0] / central * u * u)
                                 : radius * (1.0 + u * (terms[2] + u * (terms[1] + u * terms[0])) / central);
}

double Optics::fringe(double sourceRadius, int channel) const
{
    if (!m_fringes)
        return sourceRadius;
    const auto &[model, terms, unit] = *m_fringes;
    const double u = sourceRadius / unit;
    const size_t c = size_t(channel);
    return sourceRadius * (model == Model::Linear ? terms[c] : terms[c] + u * (terms[2 + c] + u * terms[4 + c]));
}

double Optics::transmission(double sourceRadius) const
{
    if (!m_vignetting)
        return 1.0;
    const auto &terms = m_vignetting->terms;
    const double u2 = sourceRadius * sourceRadius / (m_vignetting->unit * m_vignetting->unit);
    return 1.0 + u2 * (terms[0] + u2 * (terms[1] + u2 * terms[2]));
}

} // namespace LensfunCalibration
