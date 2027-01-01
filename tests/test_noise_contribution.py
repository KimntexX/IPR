from copy import deepcopy
import json
from pathlib import Path
import sys
import unittest

from optional_dependencies import require

require('jsonschema')

from jsonschema import Draft202012Validator, RefResolver

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
from validate_noise_contribution import MAX_BYTES, SCHEMA, validate_bytes


def contribution():
    plane = dict(black_dn=2048, shot_slope_dn=.5, read_variance_dn2=100, signal_min_dn=150,
                 signal_max_dn=7800, fit_rms_relative=.01, reserved_abs_relative_median=.02,
                 reserved_dark_abs_relative=.03)
    return dict(kind='ipr.noise.contribution', schema_version=1, algorithm='paired-cfa-v1',
                camera=dict(make='Canon', model='EOS 60D', firmware=None),
                raw=dict(format='CR2', mode='raw', bayer='RGGB', bits=14,
                         visible_width_px=5202, visible_height_px=3464),
                isos=[dict(iso=100, white_dn=12048, dark_pairs_fit=3, dark_pairs_reserved=1,
                           flat_levels_fit=6, flat_levels_reserved=1, positions=[deepcopy(plane) for _ in range(4)])])


class NoiseContributionTests(unittest.TestCase):
    def test_local_report_schema_resolves_without_network(self):
        path = SCHEMA.with_name('noise-qualification-v1.schema.json')
        schema = json.loads(path.read_text(encoding='utf-8'))
        Draft202012Validator.check_schema(schema)
        Draft202012Validator.check_schema(json.loads(SCHEMA.read_text(encoding='utf-8')))
        resolver = RefResolver(path.resolve().as_uri(), schema)
        evaluator = Draft202012Validator(schema, resolver=resolver)
        payload = contribution()
        roles = ['dark_fit'] * 6 + ['dark_reserved'] * 2 + ['flat_fit'] * 12 + ['flat_reserved'] * 2
        files = [dict(name=f'{index}.CR2', sha256=f'{index:064x}', iso=100, role=role, reason=None)
                 for index, role in enumerate(roles)]
        report = dict(kind='ipr.noise.qualification', schema_version=1, algorithm='paired-cfa-v1',
                      status='qualified', measured_at_utc='2026-11-30T12:00:00Z',
                      camera=payload['camera'], raw=payload['raw'], input=files, rejected_isos=[],
                      qualified_isos=payload['isos'])
        evaluator.validate(report)
        report['status'] = 'cancelled'
        self.assertFalse(evaluator.is_valid(report))

    def test_accept_valid_payload(self):
        payload = contribution()
        self.assertEqual(validate_bytes(json.dumps(payload).encode()), payload)

    def test_reject_private_or_out_of_range_data(self):
        for mutation in (
            lambda p: p['camera'].update(serial='123'),
            lambda p: p['isos'].append(p['isos'][0]),
            lambda p: p['isos'][0]['positions'][1].update(signal_max_dn=12000),
            lambda p: p['isos'][0]['positions'][1].update(shot_slope_dn=float('nan')),
            lambda p: p['isos'][0].update(flat_levels_reserved=0),
            lambda p: p.update(kind='ipr.noise.qualification'),
            lambda p: p['raw'].update(mode='c-raw'),
        ):
            payload = contribution()
            mutation(payload)
            with self.assertRaises(ValueError):
                validate_bytes(json.dumps(payload).encode())

    def test_bound_raw_payload_before_validation(self):
        with self.assertRaisesRegex(ValueError, 'UTF-8 bytes'):
            validate_bytes(b' ' * (MAX_BYTES + 1))
        with self.assertRaisesRegex(ValueError, 'Duplicate JSON member'):
            validate_bytes(b'{"schema_version":1,"schema_version":1}')
