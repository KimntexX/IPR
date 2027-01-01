"""Reference for the 328-byte Canon CTMD type 14 lens payload.

The CTMD track and record framing are the responsibility of the container
reader. The public ExifTool LensCorrectionInfo table describes these words.
The three Q14 curves are kept in their original order with unknown semantics.
"""

from dataclasses import dataclass
from math import isfinite
import struct


@dataclass(frozen=True)
class LensCurves:
    positions: tuple[int, ...]
    peripheral_illumination: tuple[int, ...]
    curves_q14: tuple[tuple[int, ...], ...]


def decode_lens_payload(payload: bytes) -> LensCurves:
    """Decode a detached type 14 payload, excluding the CTMD record header."""
    if len(payload) != 328:
        raise ValueError('Unsupported CTMD lens payload size')
    words = struct.unpack('<164H', payload)
    count = words[0]
    if not 15 <= count <= 17:
        raise ValueError('Unsupported CTMD lens point count')
    positions = (0, *words[27:27 + count - 1])
    if any(b <= a for a, b in zip(positions, positions[1:])):
        raise ValueError('CTMD lens positions must increase strictly')
    return LensCurves(positions, words[3:3 + count],
                      tuple(words[first:first + count] for first in (49, 72, 118)))


def r6_iii_full_frame_vignette_knots(data: LensCurves, focal_mm: float):
    """Return (radius, transmission) knots for the tested R6 III + RF zoom.

    The radius calibration was measured on full-frame stills made with the
    RF24-105mm F2.8 L IS USM Z. Transmission is 1 at the centre for the
    measured samples. A zero value cannot be inverted into a finite gain.
    """
    if not isfinite(focal_mm) or not 24 <= focal_mm <= 105:
        raise ValueError('Expected a focal length in the tested 24–105 mm range')
    samples_per_unit = 188.22625 * focal_mm
    return tuple((position / samples_per_unit, value / 8191.0)
                 for position, value in zip(data.positions, data.peripheral_illumination, strict=True))
