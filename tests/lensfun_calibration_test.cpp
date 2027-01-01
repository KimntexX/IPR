#include "LensfunCalibration.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <iostream>

// The search and the arithmetic against tests/lensfun_reference.py (tests/make_lensfun_vectors.py),
// and the files that are not what they should be.
namespace {

using namespace LensfunCalibration;

bool check(bool condition, const QString &message)
{
    if (!condition)
        std::cerr << "FAILED: " << message.toStdString() << '\n';
    return condition;
}

bool same(double found, double expected) { return std::abs(found - expected) <= 1e-9 * std::max(1.0, std::abs(expected)); }

bool vectorHolds(const QString &where, const Lens &lens, const Camera &camera, const QJsonObject &expected)
{
    const QJsonArray image = expected.value("image").toArray(), centre = expected.value("centre").toArray();
    const Optics optics(lens, camera, {expected.value("focal").toDouble(), expected.value("aperture").toDouble(), expected.value("distance").toDouble()},
                        {image[0].toInt(), image[1].toInt()});
    if (!check(same(optics.centreX(), centre[0].toDouble()) && same(optics.centreY(), centre[1].toDouble()), where + ": centre"))
        return false;
    if (!expected.value("corrected").toBool())
        return check(!optics.distortion() && !optics.fringes() && !optics.vignetting() && optics.source(100) == 100 &&
                     optics.fringe(100, 0) == 100 && optics.transmission(100) == 1, where + ": no correction for this projection");
    const QJsonArray kinds = expected.value("kinds").toArray();
    if (!check(optics.distortion() == kinds.contains("distortion") && optics.fringes() == kinds.contains("tca") &&
               optics.vignetting() == kinds.contains("vignetting"), where + ": kinds of correction"))
        return false;
    const QJsonArray asked = expected.value("asked").toArray();
    for (int i = 0; i < asked.size(); ++i) {
        const double green = optics.source(asked[i].toDouble());
        if (!check(same(green, expected.value("green")[i].toDouble()) && same(optics.fringe(green, 0), expected.value("red")[i].toDouble()) &&
                   same(optics.fringe(green, 1), expected.value("blue")[i].toDouble()) &&
                   same(optics.transmission(green), expected.value("light")[i].toDouble()), where + ": radius " + QString::number(i)))
            return false;
    }
    return true;
}

bool vectorsHold(const QJsonObject &fixture)
{
    Database database;
    if (!check(read(fixture.value("xml").toString().toUtf8(), 0, database) && database.cameras.size() == 3 && database.lenses.size() == 9,
               "the extract is read"))
        return false;
    bool good = true;
    int captures = 0;
    for (const QJsonValue &value : fixture.value("searches").toArray()) {
        const QJsonObject search = value.toObject();
        const QString where = search.value("camera_model").toString() + " + " + search.value("lens_model").toString();
        const Match found = match(database, search.value("camera_make").toString(), search.value("camera_model").toString(),
                                  search.value("lens_make").toString(), search.value("lens_model").toString());
        if (!check(bool(found) == search.value("found").toBool(), where + ": found or not")) {
            good = false;
            continue;
        }
        if (!found)
            continue;
        const Lens lens = combined(found.lenses);
        good = check(found.camera->names.first() == search.value("camera").toString() && lens.names.first() == search.value("lens").toString() &&
                     int(lens.groups.size()) == search.value("sets").toInt(), where + ": the right entries") && good;
        for (const QJsonValue &capture : search.value("captures").toArray()) {
            good = vectorHolds(where, lens, *found.camera, capture.toObject()) && good;
            ++captures;
        }
    }
    return check(captures == 11, "every capture was compared") && good;
}

bool damagedFilesAreRefused()
{
    Database database;
    bool good = check(!read("", 0, database) && !read("not xml", 0, database) && !read("<lensdatabase version=\"3\"/>", 0, database) &&
                      !read("<other version=\"2\"/>", 0, database) && !read("<lensdatabase version=\"2\"><camera>", 0, database),
                      "files that are not a Lensfun database");
    // Numbers that cannot be: the row or the entry is left out, the rest stays.
    const QByteArray lens = "<lensdatabase version=\"2\"><camera><maker>M</maker><model>C</model><mount>X</mount><cropfactor>1</cropfactor></camera>"
        "<camera><maker>M</maker><model>Zero</model><mount>X</mount><cropfactor>0</cropfactor></camera>"
        "<lens><maker>M</maker><model>L 50mm</model><mount>X</mount><cropfactor>1</cropfactor><calibration>%1</calibration></lens></lensdatabase>";
    const auto optics = [&](const QByteArray &rows) {
        Database own;
        read(QByteArray(lens).replace("%1", rows), 0, own);
        const Match found = match(own, "M", "C", {}, "L 50mm");
        return found && own.cameras.size() == 1 ? std::optional<Optics>(Optics(combined(found.lenses), *found.camera, {50, 4, 0}, {3000, 2000}))
                                                : std::nullopt;
    };
    const auto none = optics("<distortion model=\"poly3\" focal=\"50\" k1=\"nan\"/><distortion model=\"acm\" focal=\"50\" k1=\"0.1\"/>"
                             "<distortion model=\"poly3\" focal=\"-50\" k1=\"0.1\"/><vignetting model=\"pa\" focal=\"50\" aperture=\"0\" distance=\"1\" k1=\"-1\"/>");
    good = check(none && !none->distortion() && !none->fringes() && !none->vignetting(), "rows that cannot be used") && good;
    // A correction that would fold the photo over itself is not one.
    const auto folded = optics("<distortion model=\"poly3\" focal=\"50\" k1=\"-0.9\"/>");
    good = check(folded && !folded->distortion(), "a distortion that folds the photo") && good;
    const auto sound = optics("<distortion model=\"poly3\" focal=\"50\" k1=\"-0.02\"/>");
    return check(sound && sound->distortion() && sound->source(1000) < 1000.1 && sound->source(1500) < 1500, "a sound one is kept") && good;
}

} // namespace

int main(int argc, char **argv)
{
    QFile file(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString());
    if (!check(file.open(QIODevice::ReadOnly), "fixture path")) return 1;
    const QJsonObject fixture = QJsonDocument::fromJson(file.readAll()).object();
    const bool good = damagedFilesAreRefused();
    if (!vectorsHold(fixture) || !good) return 1;
    std::cout << "Lensfun calibration: OK\n";
    return 0;
}
