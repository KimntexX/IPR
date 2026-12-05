"""Lensfun's database and correction models, written after its documentation: the reference of
src/profiles/LensfunCalibration.cpp, itself checked against the library by check_lensfun_library.py.

Radii are in pixels of the photo, from the optical centre."""

from dataclasses import dataclass, replace
import math
import re
import unicodedata
import xml.etree.ElementTree as ET

import numpy as np


TERMS = {
    'distortion': {'poly3': ('k1',), 'poly5': ('k1', 'k2'), 'ptlens': ('a', 'b', 'c')},
    'vignetting': {'pa': ('k1', 'k2', 'k3')},
    'tca': {'linear': ('kr', 'kb'), 'poly3': ('vr', 'vb', 'cr', 'cb', 'br', 'bb')},
}


def number(value):
    result = float(value)
    if not math.isfinite(result):
        raise ValueError('Non-finite Lensfun parameter')
    return result


def aspect(value):
    first, separator, last = value.partition(':')
    return number(first) / number(last) if separator else number(first)


def names(node, key):
    return tuple(value.text.strip() for value in node.findall(key) if value.text and value.text.strip())


def name_key(value):
    folded = unicodedata.normalize('NFKC', value).casefold()
    return re.sub(r'[^a-z0-9]+', '', re.sub(r'f[/ ]+', 'f', folded))


def name_score(request, maker, aliases):
    wanted, brand = name_key(request), name_key(maker)
    if any(wanted in (name_key(alias), brand + name_key(alias)) for alias in aliases):
        return 2
    if brand and any(wanted.removeprefix(brand) == name_key(alias).removeprefix(brand) for alias in aliases):
        return 1
    return 0


@dataclass(frozen=True)
class Camera:
    maker: str
    names: tuple
    mount: str
    crop: float


@dataclass(frozen=True)
class Lens:
    maker: str
    names: tuple
    mounts: tuple
    crop: float
    aspect: float
    centre: tuple
    focal_range: tuple | None
    calibrations: tuple
    kind: str


@dataclass(frozen=True)
class Capture:
    focal: float
    aperture: float
    distance: float = 1000.
    crop: float | None = None


@dataclass(frozen=True)
class Calibration:
    model: str
    terms: tuple
    crop: float
    aspect: float


@dataclass(frozen=True)
class Database:
    mounts: dict
    cameras: tuple
    lenses: tuple

    def match(self, camera_make, camera_model, lens_model, lens_make='', lens_mount=''):
        cameras = [(name_score(camera_model, camera.maker, camera.names), camera)
                   for camera in self.cameras if name_key(camera.maker) == name_key(camera_make)]
        camera = select_unique(cameras, 'camera')
        allowed = {camera.mount, *self.mounts.get(camera.mount, ())}
        candidates = []
        for lens in self.lenses:
            mounts = set(lens.mounts) & allowed
            if not mounts or (lens_mount and lens_mount not in mounts):
                continue
            if not same_maker(lens_make, lens.maker):
                continue
            if camera.crop / lens.crop < .96:
                continue
            score = max(name_score(lens_model, lens.maker, lens.names),
                        name_score(f'{lens_make} {lens_model}', lens.maker, lens.names) if name_key(lens_model) else 0)
            if score:
                candidates.append(((score, camera.mount in mounts), lens))
        return camera, combine(candidates)


def same_maker(asked, maker):
    """"Zeiss" and "Carl Zeiss" are one; a photo that gives no maker has any."""
    asked, maker = name_key(asked), name_key(maker)
    return asked in maker or maker in asked


def combine(candidates):
    """The entries of the best named lens as one, the nearest sensor first; each correction then comes
    from the nearest sensor it was measured on."""
    if not candidates:
        raise ValueError('No matching Lensfun lens')
    best = max(score for score, _ in candidates)
    entries = sorted((lens for score, lens in candidates if score == best), key=lambda lens: -lens.crop)
    if len({lens.crop for lens in entries}) != len(entries):
        raise ValueError('Ambiguous Lensfun lens')
    calibrations = []
    for lens in entries:
        for xml in lens.calibrations:
            group = ET.fromstring(xml)
            group.set('cropfactor', group.get('cropfactor', str(lens.crop)))
            group.set('aspect-ratio', group.get('aspect-ratio', str(lens.aspect)))
            calibrations.append(ET.tostring(group))
    return replace(entries[0], calibrations=tuple(calibrations))


def select_unique(candidates, kind):
    usable = [(score, value) for score, value in candidates if score]
    if not usable:
        raise ValueError(f'No matching Lensfun {kind}')
    best = max(score for score, _ in usable)
    found = {value for score, value in usable if score == best}
    if len(found) != 1:
        raise ValueError(f'Ambiguous Lensfun {kind}')
    return found.pop()


def load_database(paths):
    mounts, cameras, lenses = {}, [], []
    for path in paths:
        root = ET.parse(path).getroot()
        if root.tag != 'lensdatabase' or root.get('version') not in ('1', '2'):
            raise ValueError(f'Unsupported Lensfun XML format: {path}')
        for node in root.findall('mount'):
            mounts.setdefault(node.findtext('name'), set()).update(names(node, 'compat'))
        for node in root.findall('camera'):
            cameras.append(Camera(node.findtext('maker'), names(node, 'model'),
                                  node.findtext('mount'), number(node.findtext('cropfactor'))))
        for node in root.findall('lens'):
            centre = node.find('center')
            xy = tuple(number(centre.get(axis, '0')) if centre is not None else 0. for axis in 'xy')
            focal = node.find('focal')
            limits = None
            if focal is not None:
                limits = tuple(number(focal.get(bound, focal.get('value'))) for bound in ('min', 'max'))
            lenses.append(Lens(node.findtext('maker'), names(node, 'model'), names(node, 'mount'),
                               number(node.findtext('cropfactor', '1')), aspect(node.findtext('aspect-ratio', '1.5')),
                               xy, limits, tuple(ET.tostring(item) for item in node.findall('calibration')),
                               node.findtext('type', 'rectilinear')))
    return Database(mounts, tuple(cameras), tuple(lenses))


def group_for(lens, kind, crop):
    groups = []
    for xml in lens.calibrations:
        group = ET.fromstring(xml)
        ratio = number(group.get('cropfactor', str(lens.crop)))
        rows = group.findall(kind)
        if rows and crop / ratio >= .96:
            groups.append((ratio, aspect(group.get('aspect-ratio', str(lens.aspect))), rows))
    return max(groups, key=lambda group: group[0], default=None)


def coefficients(row, kind):
    model = row.get('model')
    if model not in TERMS[kind]:
        raise ValueError(f'Unsupported Lensfun {kind} model {model}')
    if kind == 'tca':
        return tuple(number(row.get(key, '1' if key in ('kr', 'kb', 'vr', 'vb') else '0'))
                     for key in TERMS[kind][model])
    return tuple(number(row.get(key, '0')) for key in TERMS[kind][model])


def interpolate_focal(rows, kind, focal):
    model = rows[0].get('model')
    nodes = []
    for row in rows:
        if row.get('model') != model:
            continue
        x = number(row.get('focal'))
        terms = coefficients(row, kind)
        # Interpolated multiplied by the focal length, but for the constant part of the fringes.
        if kind == 'distortion':
            terms = tuple(x * term for term in terms)
        elif model == 'poly3':
            terms = (*terms[:2], *(x * term for term in terms[2:]))
        nodes.append((x, np.asarray(terms)))
    nodes.sort(key=lambda point: point[0])
    xs = [x for x, _ in nodes]
    index = int(np.searchsorted(xs, focal))
    if index == 0 or index == len(nodes) or xs[index] == focal:
        x, values = nodes[min(index, len(nodes) - 1)]
    else:
        x = focal
        fraction = (x - xs[index - 1]) / (xs[index] - xs[index - 1])
        left, right = nodes[index - 1][1], nodes[index][1]
        secant = right - left
        left_slope = (right - nodes[index - 2][1]) / 2 if index >= 2 else secant
        right_slope = (nodes[index + 1][1] - left) / 2 if index + 1 < len(nodes) else secant
        t = fraction
        values = (left + t * (left_slope + t * (3 * secant - 2 * left_slope - right_slope
                                                + t * (left_slope + right_slope - 2 * secant))))
    if kind == 'distortion':
        values = values / x
    elif model == 'poly3':
        values = np.asarray((*values[:2], *values[2:] / x))
    return model, tuple(float(value) for value in values)


def focal_range(lens):
    """As the file gives it; else the name's range widened to every measure."""
    if lens.focal_range:
        return lens.focal_range
    focals = [number(row.get('focal')) for xml in lens.calibrations for row in ET.fromstring(xml) if row.get('focal')]
    named = re.search(r'(\d+(?:\.\d+)?)(?:\s*[-–]\s*(\d+(?:\.\d+)?))?\s*mm', lens.names[0], re.I)
    focals += [float(value) for value in named.groups() if value] if named else []
    return min(focals), max(focals)


def interpolate_pa(rows, lens, capture):
    low, high = focal_range(lens)
    focal_span = high - low
    data = [(number(row.get('focal')), number(row.get('aperture')),
             number(row.get('distance')), coefficients(row, 'vignetting'))
            for row in rows if row.get('model') == rows[0].get('model')]
    distances = np.asarray([math.sqrt(((f - capture.focal) / (focal_span or 1.))**2
                                     + (4/a - 4/capture.aperture)**2
                                     + (.1/d - .1/capture.distance)**2) for f, a, d, _ in data])
    nearest = int(distances.argmin())
    if distances[nearest] > 1:
        return None
    if distances[nearest] < .0001:
        return data[nearest][3]
    weights = (distances[nearest] / distances)**3.5
    return tuple(float(x) for x in np.average([terms for _, _, _, terms in data], weights=weights, axis=0))


def prepare(lens, camera, capture):
    crop = capture.crop if capture.crop is not None else camera.crop
    if not all(math.isfinite(x) and x > 0 for x in (capture.focal, capture.aperture, capture.distance, crop)):
        raise ValueError('Capture focal length, aperture, distance and crop must be positive')
    if lens.kind != 'rectilinear':
        raise ValueError(f'Unsupported Lensfun projection: {lens.kind}')
    selected = {}
    for kind in TERMS:
        group = group_for(lens, kind, crop)
        if group is None:
            continue
        calibrated_crop, calibrated_aspect, rows = group
        if kind == 'vignetting':
            values = interpolate_pa(rows, lens, capture)
            if values is not None:
                selected[kind] = Calibration('pa', values, calibrated_crop, calibrated_aspect)
        else:
            model, values = interpolate_focal(rows, kind, capture.focal)
            selected[kind] = Calibration(model, values, calibrated_crop, calibrated_aspect)
    return crop, selected


def centre_for(lens, dimensions):
    size = np.asarray(dimensions)
    return (size - 1) / 2 + (min(size) - 1) / 2 * np.asarray(lens.centre)


def sensor_radius(calibration, crop, dimensions, *, corner=False):
    diagonal = np.hypot(*dimensions) * crop / (2 * calibration.crop)
    return diagonal if corner else diagonal / np.hypot(calibration.aspect, 1)


def distortion_radius(radius, calibration, crop, dimensions):
    if calibration is None:
        return np.asarray(radius)
    terms = calibration.terms
    unit = sensor_radius(calibration, crop, dimensions)
    if calibration.model == 'poly3':
        d = 1 - terms[0]
        u = radius / (unit * d)
        return radius * (1 + terms[0] / d * u**2)
    if calibration.model == 'poly5':
        u = radius / unit
        return radius * (1 + terms[0] * u**2 + terms[1] * u**4)
    a, b, c = terms
    d = 1 - a - b - c
    u = radius / (unit * d)
    return radius * (1 + (a*u**3 + b*u**2 + c*u) / d)


def tca_radius(radius, calibration, crop, dimensions, channel):
    if calibration is None:
        return radius
    terms = calibration.terms
    u = radius / sensor_radius(calibration, crop, dimensions)
    factor = terms[channel]
    if calibration.model == 'poly3':
        factor = factor + terms[2 + channel] * u + terms[4 + channel] * u**2
    return radius * factor


def attenuation(radius, calibration, crop, dimensions):
    u = radius / sensor_radius(calibration, crop, dimensions, corner=True)
    return 1 + np.polynomial.polynomial.polyval(u**2, (0., *calibration.terms))
