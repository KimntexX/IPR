"""Build config/noise-laws.json from the measured sensor noise proofs, never by hand.

For every camera, ISO and CFA position: the shot slope (DN of variance per DN
of signal) and the read variance (DN^2). A slope the measurement could not fit
stays null; the engine interpolates it between measured ISOs. The catalogue
records each proof file and its SHA-256 so a law can always be traced to its
measurement.

- Canon EOS R6 Mark III: the neural sensor noise bank of 5 November 2026, the
  read variance being the reference dark variance used by the neural training.
- Canon EOS 60D: the camera qualification of 13 November 2026 (136 RAW,
  ISO 100 to 6400, tests/qualify_camera_noise.py), the fit with the read
  variance fixed by the darks. Added to the catalogue on the user's decision
  of 2 December 2026.
"""
import argparse
import hashlib
import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
BANK = ROOT/'docs/validation/raw/neural-sensor-noise-v001-20261105T173608Z.json'
QUALIFICATION_60D = ROOT/'docs/validation/raw/camera-noise-qualification-eos60d-v001-20261113T134737Z.json'
OUTPUT = ROOT/'config/noise-laws.json'
POSITIONS = 'raster order of the 2x2 CFA cell: (0,0), (0,1), (1,0), (1,1)'


def position(slope, read, iso):
    if slope is not None and slope <= 0:
        raise ValueError(f'Non-positive shot slope at ISO {iso}')
    if read <= 0:
        raise ValueError(f'Non-positive read variance at ISO {iso}')
    return dict(shot_slope_dn=slope, read_variance_dn2=read)


def camera(make, model, by_iso, proof_path, status):
    if any(len(planes) != 4 or None in planes for planes in by_iso.values()):
        raise ValueError(f'{model}: every ISO needs its four CFA positions')
    return dict(make=make, model=model, positions=POSITIONS,
                isos=[dict(iso=iso, positions=planes) for iso, planes in sorted(by_iso.items())],
                provenance=dict(proof=proof_path.relative_to(ROOT).as_posix(),
                                sha256=hashlib.sha256(proof_path.read_bytes()).hexdigest(),
                                status=status))


def from_bank(bank_path, make, model):
    bank = json.loads(bank_path.read_text(encoding='utf-8'))
    by_iso = {}
    for fit in bank['fits']:
        if fit['plane'] not in range(4):
            raise ValueError('CFA position outside the 2x2 cell')
        by_iso.setdefault(fit['iso'], [None]*4)[fit['plane']] = position(
            fit['fit'].get('shot_slope_dn'), fit['reference_dark_variance_dn2'], fit['iso'])
    return camera(make, model, by_iso, bank_path, 'descriptive fits of lit pairs and darks, R6 III, 5 November 2026')


def from_qualification(proof_path, make, model):
    proof = json.loads(proof_path.read_text(encoding='utf-8'))
    if proof['positions'] != POSITIONS:
        raise ValueError(f'{model}: unexpected CFA position order')
    by_iso = {}
    for iso, measured in proof['isos'].items():
        sites = measured['positions']
        if len(sites) != 4:
            raise ValueError(f'{model}: ISO {iso} needs its four CFA positions')
        by_iso[int(iso)] = [position(site['fit_dark_read']['shot_slope_dn'], site['fit_dark_read']['read_variance_dn2'],
                                     iso) for site in sites]
    return camera(make, model, by_iso, proof_path,
                  'hand-held qualification of lens-cap darks and flat pairs, EOS 60D, 13 November 2026')


def build(bank_path, qualification_60d):
    return dict(schema_version=1, cameras=[from_bank(bank_path, 'Canon', 'EOS R6 Mark III'),
                                           from_qualification(qualification_60d, 'Canon', 'EOS 60D')])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bank', type=Path, default=BANK)
    parser.add_argument('--qualification-60d', type=Path, default=QUALIFICATION_60D)
    parser.add_argument('--output', type=Path, default=OUTPUT)
    args = parser.parse_args()
    catalogue = build(args.bank.resolve(), args.qualification_60d.resolve())
    args.output.write_text(json.dumps(catalogue, indent=2)+'\n', encoding='utf-8')
