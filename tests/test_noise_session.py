import json
from pathlib import Path
import tempfile
import unittest

from noise_bench.session import plan_folder, plan_session


FIXTURE = Path(__file__).parent / 'fixtures/noise-session-parity-v1.json'


def names(pair):
    return [Path(name).stem for name in pair]


def abbreviated_groups(groups):
    return [[iso['iso'], iso['reasons'],
             *[[names(p['names']) for p in iso[key]] for key in ('dark_fit', 'dark_reserved')],
             *[[[level['shutter'], [names(p) for p in level['pairs']]] for level in iso[key]]
               for key in ('flat_fit', 'flat_reserved')]] for iso in groups]


class NoiseSessionTests(unittest.TestCase):
    def test_metadata_parity(self):
        fixture = json.loads(FIXTURE.read_text(encoding='utf-8'))
        for case in fixture['cases']:
            with self.subTest(case=case['name']):
                captures = [dict(fixture['defaults'], **dict(name=f'{name}.CR3',
                                 sequence=order, sha256=f'{order + 1:064x}')) | overrides
                            for name, order, overrides in case['captures']]
                actual = plan_session(captures)
                self.assertEqual(actual, plan_session(reversed(captures)))
                self.assertEqual(actual['reason'], case['reason'])
                self.assertEqual({Path(row['name']).stem: row['reason'] for row in actual['files']
                                  if row['role'] == 'excluded'}, case['excluded'])
                self.assertEqual(abbreviated_groups(actual['isos']), case['isos'])
                assigned = {}
                for iso in actual['isos']:
                    for role in ('dark_fit', 'dark_reserved'):
                        for pair in iso[role]:
                            for name in pair['names']:
                                self.assertNotIn(name, assigned)
                                assigned[name] = role
                    for role in ('flat_fit', 'flat_reserved'):
                        for level in iso[role]:
                            for pair in level['pairs']:
                                for name in pair:
                                    self.assertNotIn(name, assigned)
                                    assigned[name] = role
                self.assertEqual({row['name']: row['role'] for row in actual['files'] if not row['reason']},
                                 assigned)

    def test_folder_hashes_files_skips_unrelated_artifacts_and_handles_bad_raw(self):
        fixture = json.loads(FIXTURE.read_text(encoding='utf-8'))
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name, data in {'1.CR3': b'one', '2.cr3': b'two', '3.CR3': b'one',
                               'bad.CR3': b'not decodable', 'receipt.ipr': b'receipt'}.items():
                (root / name).write_bytes(data)
            (root / 'nested.CR3').mkdir()

            def read_metadata(path):
                if path.stem == 'bad':
                    raise ValueError('bad RAW')
                return fixture['defaults'] | {'sequence': int(path.stem)}

            result = plan_folder(root, read_metadata)
        self.assertEqual([(row['name'], row['role'], row['reason']) for row in result['files']],
                         [('1.CR3', 'dark_fit', None), ('2.cr3', 'dark_fit', None),
                          ('3.CR3', 'excluded', 'duplicate_input'), ('bad.CR3', 'excluded', 'metadata_missing')])
        self.assertEqual(result['files'][0]['sha256'], result['files'][2]['sha256'])
        self.assertNotEqual(result['files'][0]['sha256'], result['files'][1]['sha256'])

    def test_empty_session(self):
        self.assertEqual(plan_session([]), dict(reason='metadata_missing', files=[], isos=[]))
