"""IPR's own base styles, written as DCP files: profiles/dcp/<camera> IPR <style>.dcp.

A photo developed without any other profile opens with them. Nothing here comes from another
program's profile:

- the colour matrix of a camera is the one LibRaw publishes and IPR already used without a profile;
- its correction is measured on raw files of the camera beside the JPEG the same camera made of them,
  in its Neutral picture style (docs/validation/analyses/analyse-profils-ipr.md);
- the tone curve is computed below from two numbers, its contrast and the place of the middle grey;
- the saturation of a style is one table of a few values, also written below.

The files are deterministic: `--check` verifies that those of the repository are the ones this
script writes.
"""
import argparse
import struct
import sys
from dataclasses import dataclass
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FOLDER = ROOT / 'profiles/dcp'

# matrix: XYZ to camera under D65, times 10000, from LibRaw.
# correction: linear Rec.2020 to linear Rec.2020, after that matrix. Each row adds up to 1, so that a
# grey stays the same grey.
# middle_grey: what a metered grey gives in the signal of the sensor, 1 being its clipping level.
CAMERAS = {
    'Canon EOS 60D': dict(
        matrix=(6719, -994, -925, -4408, 12426, 2211, -887, 2129, 6051),
        correction=(0.688, 0.234, 0.078, 0.094, 0.679, 0.227, -0.008, -0.002, 1.010),
        middle_grey=0.090),
    'Canon EOS R6 Mark III': dict(
        matrix=(9539, -2795, -1224, -4175, 11998, 2458, -465, 1755, 6048),
        correction=(0.754, 0.101, 0.145, -0.009, 0.694, 0.315, -0.070, -0.029, 1.099),
        middle_grey=0.060),
}


@dataclass(frozen=True)
class Style:
    contrast: float            # slope of the curve in the deep tones, in stops per stop
    saturation: tuple = ()     # factor of the saturation, from a grey to a pure colour


STYLES = {
    'Neutral': Style(contrast=1.45),
    'Standard': Style(contrast=1.60, saturation=(1.12, 1.10, 1.06, 1.00)),
    'Vivid': Style(contrast=1.72, saturation=(1.30, 1.24, 1.13, 1.00)),
}

DISPLAY_GREY = 0.18   # linear value a metered grey card takes on the screen
CURVE_POINTS = 129


def tone(x, contrast, middle_grey):
    """Scene to display, both linear: (1 + k) x^n / (x^n + k).

    A power in the deep tones, a soft shoulder in the bright ones, 0 and 1 unchanged; k puts the
    middle grey of the scene on the display's.
    """
    if x <= 0.0:
        return 0.0
    grey = middle_grey ** contrast
    k = (1.0 - DISPLAY_GREY) * grey / (DISPLAY_GREY - grey)
    power = x ** contrast
    return (1.0 + k) * power / (power + k)


def curve_points(contrast, middle_grey):
    """Closer points in the shadows: the positions follow a square."""
    positions = [(i / (CURVE_POINTS - 1)) ** 2 for i in range(CURVE_POINTS)]
    return [(x, tone(x, contrast, middle_grey)) for x in positions]


# Colour science of the matrices, row by row: linear Rec.2020 (D65) to XYZ, Bradford's cone responses
# and the two white points.
REC2020_TO_XYZ = ((0.6369580, 0.1446169, 0.1688810), (0.2627002, 0.6779981, 0.0593017), (0.0, 0.0280727, 1.0609851))
BRADFORD = ((0.8951, 0.2664, -0.1614), (-0.7502, 1.7135, 0.0367), (0.0389, -0.0685, 1.0296))
D50 = (0.96422, 1.0, 0.82521)


def product(a, b):
    return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))


def applied(a, v):
    return tuple(sum(a[i][k] * v[k] for k in range(3)) for i in range(3))


def inverse(m):
    (a, b, c), (d, e, f), (g, h, i) = m
    det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    return tuple(tuple(v / det for v in row) for row in (
        (e * i - f * h, c * h - b * i, b * f - c * e), (f * g - d * i, a * i - c * g, c * d - a * f), (d * h - e * g, b * g - a * h, a * e - b * d)))


def adapted(matrix):
    """The matrix to XYZ with its white, what it gives of (1, 1, 1), brought to D50 (Bradford)."""
    source, target = applied(BRADFORD, applied(matrix, (1.0, 1.0, 1.0))), applied(BRADFORD, D50)
    scale = tuple(tuple(target[i] / source[i] if i == j else 0.0 for j in range(3)) for i in range(3))
    return product(inverse(BRADFORD), product(scale, product(BRADFORD, matrix)))


def rows(values):
    return tuple(tuple(values[3 * i:3 * i + 3]) for i in range(3))


def forward_matrix(matrix, correction):
    """White-balanced camera to XYZ D50: LibRaw's matrix, then the measured correction."""
    camera_to_xyz = adapted(inverse(rows([v / 10000 for v in matrix])))
    working_to_xyz = adapted(REC2020_TO_XYZ)
    return product(working_to_xyz, product(rows(correction), product(inverse(working_to_xyz), camera_to_xyz)))


ASCII, SHORT, LONG, SRATIONAL, FLOAT = 2, 3, 4, 10, 11


def dcp(camera, matrix, correction, middle_grey, name, style):
    """The bytes of a DNG camera profile (DNG specification, chapter 6)."""
    def text(value):
        data = value.encode('ascii') + b'\0'
        return ASCII, len(data), data

    def rationals(values):
        fractions = [Fraction(round(v * 1000000), 1000000) for v in values]
        return SRATIONAL, len(fractions), b''.join(struct.pack('<ii', f.numerator, f.denominator) for f in fractions)

    def floats(values):
        return FLOAT, len(values), struct.pack(f'<{len(values)}f', *values)

    tags = {
        50708: text(camera),                                                   # UniqueCameraModel
        50721: rationals([v / 10000 for v in matrix]),                         # ColorMatrix1
        50778: (SHORT, 1, struct.pack('<H', 21)),                              # CalibrationIlluminant1: D65
        50936: text(name),                                                     # ProfileName
        50940: floats([v for point in curve_points(style.contrast, middle_grey) for v in point]),  # ProfileToneCurve
        50941: (LONG, 1, struct.pack('<I', 0)),                                # ProfileEmbedPolicy: allow copying
        50942: text('IPR contributors, AGPL-3.0-or-later'),                    # ProfileCopyright
        50964: rationals([v for row in forward_matrix(matrix, correction) for v in row]),  # ForwardMatrix1
        51110: (LONG, 1, struct.pack('<I', 1)),                                # DefaultBlackRender: none
    }
    if style.saturation:
        tags[50981] = (LONG, 3, struct.pack('<3I', 1, len(style.saturation), 1))   # hue, saturation, value
        tags[50982] = floats([v for factor in style.saturation for v in (0.0, factor, 1.0)])
    entries, data = b'', b''
    offset = 8 + 2 + 12 * len(tags) + 4
    for tag in sorted(tags):
        kind, count, value = tags[tag]
        if len(value) <= 4:
            place = value.ljust(4, b'\0')
        else:
            place = struct.pack('<I', offset + len(data))
            data += value + b'\0' * (len(value) % 2)
        entries += struct.pack('<HHI', tag, kind, count) + place
    return b'II' + struct.pack('<HI', 0x4352, 8) + struct.pack('<H', len(tags)) + entries + struct.pack('<I', 0) + data


def profiles():
    for camera, data in CAMERAS.items():
        for label, style in STYLES.items():
            yield f'{camera} IPR {label}.dcp', dcp(camera, name=f'IPR {label}', style=style, **data)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', action='store_true', help='fail when the files are not the ones this script writes')
    parser.add_argument('--folder', type=Path, default=FOLDER)
    options = parser.parse_args()
    wanted = dict(profiles())
    if options.check:
        present = {p.name for p in options.folder.glob('* IPR *.dcp')}
        wrong = sorted({n for n in wanted if n not in present or (options.folder / n).read_bytes() != wanted[n]} | (present - set(wanted)))
        print('IPR profiles:', 'up to date' if not wrong else 'different: ' + ', '.join(wrong))
        return 1 if wrong else 0
    options.folder.mkdir(parents=True, exist_ok=True)
    for name, data in wanted.items():
        (options.folder / name).write_bytes(data)
        print(name, len(data))
    return 0


if __name__ == '__main__':
    sys.exit(main())
