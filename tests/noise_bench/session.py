"""Metadata and pairing reference before paired-CFA pixel measurements."""

from fractions import Fraction
import hashlib
from itertools import groupby
from math import isfinite
from pathlib import Path
import re


FORMATS = ('CR2', 'CR3', 'ARW', 'NEF', 'DNG', 'RAF', 'ORF', 'RW2')
MODES = ('raw', 'c-raw')
BAYER = ('RGGB', 'BGGR', 'GRBG', 'GBRG')
DARK_SHUTTER = Fraction(1, 200)
DARK_SIGNAL_DN = 20  # Role suggestion only, in signed sensor units after black.
FINGERPRINT = re.compile(r'[a-f0-9]{64}')


def valid_iso(value):
    return type(value) is int and 25 <= value <= 409600


def positive_fraction(value):
    if (not isinstance(value, (list, tuple)) or len(value) != 2
            or any(type(number) is not int or not 1 <= number <= 2**32 - 1 for number in value)):
        raise ValueError('Expected positive EXIF rational')
    return Fraction(*value)


def four_finite(values):
    return (isinstance(values, (tuple, list)) and len(values) == 4
            and all(type(value) in (float, int) and abs(value) <= 65535 and isfinite(value) for value in values))


def prepare(capture):
    """Return canonical pairing fields or the report-compatible refusal."""
    make, model = (capture.get(key) for key in ('make', 'model'))
    mode, raw_format = capture.get('mode'), capture.get('format')
    pattern, dimensions = capture.get('bayer'), capture.get('dimensions_hw')
    black, white = capture.get('black_dn'), capture.get('white_dn')
    fingerprint, iso = capture.get('sha256'), capture.get('iso')
    order, role = capture.get('sequence'), capture.get('role')
    if (not all(isinstance(s, str) and s.strip() for s in (make, model))
            or mode not in MODES or raw_format not in FORMATS
            or not isinstance(fingerprint, str) or not FINGERPRINT.fullmatch(fingerprint)
            or not valid_iso(iso) or type(order) is not int or order < 0
            or not four_finite(black) or not four_finite(white)
            or not all(0 <= b < w <= 65535 for b, w in zip(black, white))
            or role not in (None, 'dark', 'flat')):
        return None, 'metadata_missing'
    if (pattern not in BAYER or not isinstance(dimensions, (tuple, list))
            or len(dimensions) != 2 or any(type(dim) is not int or dim < 4 for dim in dimensions)):
        return None, 'mosaic_unsupported'
    try:
        shutter = positive_fraction(capture.get('shutter'))
        aperture = positive_fraction(capture.get('aperture'))
    except ValueError:
        return None, 'metadata_missing'
    if role is None:
        means = capture.get('signal_dn')
        if not four_finite(means):
            return None, 'metadata_missing'
        role = 'dark' if max(map(abs, means)) <= DARK_SIGNAL_DN else 'flat'
    identity = (make.strip().casefold(), model.strip().casefold(), raw_format, mode, *dimensions, pattern)
    return dict(identity=identity, shutter=shutter, aperture=aperture,
                sequence=order, kind=role, white=tuple(white)), None


def reject(row, reason):
    row.update(role='excluded', reason=reason)


def pair_kind(rows, kind):
    """Pair successive eligible exposures of one kind in acquisition order."""
    items = [(row, metadata) for row, metadata in rows if metadata['kind'] == kind]
    pairs = []
    aperture = None
    i = 0
    while i + 1 < len(items):
        a, first = items[i]
        b, second = items[i + 1]
        shutter = first['shutter']
        opening = first['aperture']
        changed = shutter != second['shutter'] or opening != second['aperture']
        if changed and i + 2 < len(items):
            following = items[i + 2][1]
            if second['shutter'] == following['shutter'] and second['aperture'] == following['aperture']:
                # Preserve the next complete pair after an orphaned exposure.
                reject(a, 'exposure_drift')
                i += 1
                continue
        i += 2
        if kind == 'dark':
            changed = changed or shutter != DARK_SHUTTER
        elif aperture is not None:
            changed = changed or opening != aperture
        if changed:
            reject(a, 'exposure_drift')
            reject(b, 'exposure_drift')
            continue
        if aperture is None and kind == 'flat':
            aperture = opening
        pairs.append((shutter, a, b))
    if i < len(items):
        reject(items[i][0], 'dark_count' if kind == 'dark' else 'level_count')
    return pairs


def pair_entry(pair, role):
    shutter, a, b = pair
    a['role'] = b['role'] = role
    return {'shutter': [shutter.numerator, shutter.denominator], 'names': [a['name'], b['name']]}


def plan_iso(iso, rows):
    # One white-level table per ISO. Black may legitimately vary between
    # two captures and is subtracted separately downstream.
    if len({metadata['white'] for _, metadata in rows}) != 1:
        for row, _ in rows:
            reject(row, 'different_camera_or_mode')
        return dict(iso=iso, dark_fit=[], dark_reserved=[], flat_fit=[], flat_reserved=[],
                    reasons=['different_camera_or_mode'])
    darks = pair_kind(rows, 'dark')
    flats = pair_kind(rows, 'flat')
    levels = [(shutter, list(pairs)) for shutter, pairs in groupby(sorted(flats, key=lambda p: p[0]),
                                                                key=lambda p: p[0])]
    reserved_dark = darks[-1:] if len(darks) >= 2 else []
    reserved_level = levels[(len(levels) - 1) // 2][0] if len(levels) >= 3 else None
    dark_fit = [pair_entry(p, 'dark_fit') for p in (darks[:-1] if reserved_dark else darks)]
    dark_reserved = [pair_entry(p, 'dark_reserved') for p in reserved_dark]
    flat_fit, flat_reserved = [], []
    for shutter, pairs in levels:
        reserved = shutter == reserved_level
        entry = dict(shutter=[shutter.numerator, shutter.denominator],
                     pairs=[pair_entry(p, 'flat_reserved' if reserved else 'flat_fit')['names'] for p in pairs])
        (flat_reserved if reserved else flat_fit).append(entry)
    reasons = []
    if len(dark_fit) < 3 or not dark_reserved:
        reasons.append('dark_count')
    if len(flat_fit) < 6 or not flat_reserved:
        reasons.append('level_count')
    if reasons and any(row['reason'] == 'exposure_drift' for row, _ in rows):
        reasons.append('exposure_drift')
    return dict(iso=iso, dark_fit=dark_fit, dark_reserved=dark_reserved,
                flat_fit=flat_fit, flat_reserved=flat_reserved, reasons=reasons)


def plan_session(captures):
    """Return a pairing plan. The caller still measures and qualifies every ISO."""
    file_rows, valid = [], []
    for capture in sorted(captures, key=lambda c: c['name']):
        row = dict(name=capture['name'], sha256=capture.get('sha256'),
                   iso=capture['iso'] if valid_iso(capture.get('iso')) else None,
                   role='excluded', reason=None)
        file_rows.append(row)
        metadata, reason = prepare(capture)
        if reason:
            reject(row, reason)
        else:
            valid.append((row, metadata))
    valid.sort(key=lambda item: (item[1]['sequence'], item[0]['name']))
    fingerprints, eligible = set(), []
    for row, metadata in valid:
        if row['sha256'] in fingerprints:
            reject(row, 'duplicate_input')
        else:
            fingerprints.add(row['sha256'])
            eligible.append((row, metadata))
    if len({metadata['identity'] for _, metadata in eligible}) > 1:
        for row, _ in eligible:
            reject(row, 'different_camera_or_mode')
        return dict(reason='different_camera_or_mode', files=file_rows, isos=[])
    if not eligible:
        reasons = {row['reason'] for row in file_rows}
        reason = 'mosaic_unsupported' if reasons == {'mosaic_unsupported'} else 'metadata_missing'
        return dict(reason=reason, files=file_rows, isos=[])
    ordered = sorted(eligible, key=lambda item: item[0]['iso'])
    isos = [plan_iso(iso, list(rows)) for iso, rows in groupby(ordered, key=lambda item: item[0]['iso'])]
    return dict(reason=None, files=file_rows, isos=isos)


def plan_folder(directory, read_metadata):
    """Hash local RAW files and call a decoder/metadata adapter for each image.

    The adapter returns fields for prepare(), excluding name and sha256.
    The file's declared RAW mode is metadata, including for CR3.
    """
    captures = []
    for path in Path(directory).iterdir():
        if path.suffix[1:].upper() not in FORMATS or not path.is_file():
            continue
        fingerprint = None
        try:
            with path.open('rb') as stream:
                fingerprint = hashlib.file_digest(stream, 'sha256').hexdigest()
            metadata = read_metadata(path)
        except (OSError, ValueError):
            metadata = {}
        captures.append({**metadata, 'name': path.name, 'sha256': fingerprint})
    return plan_session(captures)
