"""Offline tests of the Flatpak build script: manifest, evidence and the commands it runs (#88)."""
import json
from pathlib import Path, PurePosixPath
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import linux_flatpak as flatpak
from ci import digest

CLEAN_START = 'IPR smoke test passed\n'


class FakeRun:
    """Stands for subprocess.run: records the commands, makes the bundle, answers the start."""

    def __init__(self, start_output=CLEAN_START, start_code=0):
        self.commands = []
        self.start_output, self.start_code = start_output, start_code

    def __call__(self, command, **options):
        self.commands.append(command)
        if command[:2] == ['flatpak', 'build-bundle']:
            Path(command[-2]).write_bytes(b'bundle')
        if command[:3] == ['flatpak', '--user', 'run']:
            return subprocess.CompletedProcess(command, self.start_code, self.start_output, '')
        return subprocess.CompletedProcess(command, 0, '', '')


class ManifestTests(unittest.TestCase):
    def test_the_release_manifest_names_the_sources_and_the_label(self):
        text = flatpak.MANIFEST.read_text(encoding='utf-8')
        built = flatpak.build_manifest(text, PurePosixPath('/work/IPR'), '0.9.208-beta')
        self.assertIn('        path: "/work/IPR"\n', built)
        self.assertNotIn('path: ../..', built)
        self.assertIn('      - -DIPR_DEPLOY_MODE=system\n      - -DIPR_RELEASE_LABEL=0.9.208-beta\n', built)
        self.assertIn('    builddir: true\n', built)

    def test_a_check_build_has_no_label_and_crlf_sources_are_read(self):
        text = flatpak.MANIFEST.read_text(encoding='utf-8').replace('\n', '\r\n')
        built = flatpak.build_manifest(text, PurePosixPath('/work/IPR'))
        self.assertNotIn('IPR_RELEASE_LABEL', built)
        self.assertNotIn('\r', built)

    def test_a_manifest_without_its_anchors_is_refused(self):
        text = flatpak.MANIFEST.read_text(encoding='utf-8')
        for anchor in (flatpak.LABEL_ANCHOR, flatpak.SOURCE_ANCHOR):
            with self.subTest(anchor=anchor.strip()), self.assertRaises(ValueError):
                flatpak.build_manifest(text.replace(anchor, ''), PurePosixPath('/work'), '0.9.208-beta')
            with self.subTest(twice=anchor.strip()), self.assertRaises(ValueError):
                flatpak.build_manifest(text + anchor, PurePosixPath('/work'), '0.9.208-beta')


class EvidenceTests(unittest.TestCase):
    def test_one_kept_cmake_build_is_the_evidence(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            with self.assertRaises(RuntimeError):
                flatpak.cmake_cache(work)
            first = work / 'state/build/ipr-1/_flatpak_build'
            first.mkdir(parents=True)
            (first / 'CMakeCache.txt').write_text('', encoding='utf-8')
            # LibRaw's build is kept too, and is not IPR's.
            (work / 'state/build/libraw-1').mkdir(parents=True)
            self.assertEqual(flatpak.cmake_cache(work), first)
            second = work / 'state/build/ipr-2/_flatpak_build'
            second.mkdir(parents=True)
            (second / 'CMakeCache.txt').write_text('', encoding='utf-8')
            with self.assertRaises(RuntimeError):
                flatpak.cmake_cache(work)

    def test_a_failed_or_erroneous_start_is_refused(self):
        with tempfile.TemporaryDirectory() as temporary:
            bundle = Path(temporary) / flatpak.flatpak_name('check')
            bundle.write_bytes(b'bundle')
            evidence = flatpak.smoke(bundle, FakeRun())
            self.assertEqual(evidence, {'startup': 'passed', 'bundle': bundle.name,
                                        'bundle_sha256': digest(bundle)})
            for run in (FakeRun(start_code=1), FakeRun('qrc:/Main.qml: Type Panel unavailable\n')):
                with self.subTest(code=run.start_code), self.assertRaises(RuntimeError):
                    flatpak.smoke(bundle, run)


class BuildTests(unittest.TestCase):
    def test_build_bundles_with_flathub_starts_and_writes_its_checksum(self):
        with tempfile.TemporaryDirectory() as temporary:
            output, work = Path(temporary) / 'dist', Path(temporary) / 'work'
            run = FakeRun()
            bundle = flatpak.build(output, work, '0.9.208-beta', run)
            self.assertEqual(bundle.name, 'IPR-0.9.208-beta-linux-x86_64.flatpak')
            self.assertEqual(bundle.with_name(bundle.name + '.sha256').read_text(encoding='ascii'),
                             digest(bundle) + '  ' + bundle.name + '\n')
            builder = next(command for command in run.commands if command[0] == 'flatpak-builder')
            self.assertIn('--keep-build-dirs', builder)
            self.assertIn('--state-dir=' + str(work.resolve() / 'state'), builder)
            bundling = next(command for command in run.commands if command[:2] == ['flatpak', 'build-bundle'])
            self.assertIn('--runtime-repo=' + flatpak.FLATHUB, bundling)
            self.assertIn('-DIPR_RELEASE_LABEL=0.9.208-beta', (work / (flatpak.APP_ID + '.yml')).read_text(encoding='utf-8'))
            evidence = json.loads((work / flatpak.SMOKE).read_text(encoding='utf-8'))
            self.assertEqual(evidence['bundle_sha256'], digest(bundle))
            self.assertEqual(run.commands[-1][:3], ['flatpak', '--user', 'run'])

    def test_an_existing_output_or_work_folder_is_never_reused(self):
        with tempfile.TemporaryDirectory() as temporary:
            output, work = Path(temporary) / 'dist', Path(temporary) / 'work'
            output.mkdir()
            (output / flatpak.flatpak_name('check')).write_bytes(b'old')
            with self.assertRaises(FileExistsError):
                flatpak.build(output, work, None, FakeRun())
            self.assertFalse(work.exists())
            work.mkdir()
            with self.assertRaises(FileExistsError):
                flatpak.build(Path(temporary) / 'other', work, None, FakeRun())

    def test_a_refused_start_leaves_no_checksum(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'dist'
            with self.assertRaises(RuntimeError):
                flatpak.build(output, Path(temporary) / 'work', None, FakeRun(start_code=3))
            self.assertEqual(list(output.glob('*.sha256')), [])


if __name__ == '__main__':
    unittest.main()
