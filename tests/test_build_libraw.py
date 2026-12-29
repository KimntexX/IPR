"""The LibRaw build of the Linux packages (#96), without downloading or compiling."""
import hashlib
import io
from pathlib import Path
import re
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import build_libraw


def write_archive(path, members):
    """A gzip tar holding `members`: name -> bytes, or a (type, target) pair for a link."""
    with tarfile.open(path, 'w:gz') as stream:
        for name, content in members.items():
            info = tarfile.TarInfo(name)
            if isinstance(content, tuple):
                info.type, info.linkname = content
                stream.addfile(info)
            else:
                info.size = len(content)
                stream.addfile(info, io.BytesIO(content))


def install_tree(prefix):
    (prefix / 'include/libraw').mkdir(parents=True)
    (prefix / 'include/libraw/libraw.h').write_text('', encoding='utf8')
    (prefix / 'lib').mkdir()
    (prefix / 'lib/libraw.so').write_text('', encoding='utf8')


class BuildLibRawTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)

    def tearDown(self):
        self.temporary.cleanup()

    def test_pin_is_the_one_of_the_flatpak_and_of_the_cmake_check(self):
        manifest = (ROOT / 'packaging/flatpak/fr.drive_photo.IPR.yml').read_text(encoding='utf8')
        self.assertIn('url: ' + build_libraw.URL, manifest)
        self.assertIn('sha256: ' + build_libraw.SHA256, manifest)
        self.assertIn('LibRaw-' + build_libraw.VERSION + '.tar.gz', build_libraw.URL)
        cmake = (ROOT / 'CMakeLists.txt').read_text(encoding='utf8')
        self.assertRegex(cmake, r'IPR_LIBRAW_VALIDATED_VERSION "' + re.escape(build_libraw.VERSION) + '"')

    def test_installed_needs_the_matching_stamp_headers_and_library(self):
        prefix = self.root / 'prefix'
        self.assertFalse(build_libraw.installed(prefix))
        install_tree(prefix)
        self.assertFalse(build_libraw.installed(prefix))
        stamp = prefix / build_libraw.STAMP
        stamp.write_text('0.21.2 ' + ' '.join(build_libraw.CONFIGURE) + '\n', encoding='utf8')
        self.assertFalse(build_libraw.installed(prefix))
        stamp.write_text(build_libraw.VERSION + ' --enable-openmp\n', encoding='utf8')
        self.assertFalse(build_libraw.installed(prefix))
        stamp.write_text(build_libraw.VERSION + ' ' + ' '.join(build_libraw.CONFIGURE) + '\n', encoding='utf8')
        self.assertTrue(build_libraw.installed(prefix))
        (prefix / 'lib/libraw.so').unlink()
        self.assertFalse(build_libraw.installed(prefix))

    def test_extract_returns_the_single_top_folder(self):
        archive = self.root / 'a.tar.gz'
        write_archive(archive, {'LibRaw-0.22.3/configure': b'#!/bin/sh\n'})
        folder = build_libraw.extract(archive, self.root / 'out')
        self.assertEqual(folder.name, 'LibRaw-0.22.3')
        self.assertTrue((folder / 'configure').is_file())

    def test_extract_refuses_paths_outside_and_absolute_links(self):
        for index, members in enumerate(({'../evil': b'x'},
                                         {'LibRaw/link': (tarfile.SYMTYPE, '/etc/passwd')})):
            with self.subTest(members=list(members)):
                archive = self.root / f'bad{index}.tar.gz'
                write_archive(archive, members)
                with self.assertRaises(tarfile.FilterError):
                    build_libraw.extract(archive, self.root / f'bad{index}')
                self.assertFalse((self.root / 'evil').exists())

    def test_extract_refuses_several_top_folders(self):
        archive = self.root / 'two.tar.gz'
        write_archive(archive, {'a/x': b'', 'b/y': b''})
        with self.assertRaises(ValueError):
            build_libraw.extract(archive, self.root / 'two')

    def fake_download(self, content):
        def download(url, path):
            self.assertEqual(url, build_libraw.URL)
            write_archive(path, content)
        return download

    def test_build_configures_compiles_installs_then_stamps(self):
        archive = self.root / 'ref.tar.gz'
        members = {'LibRaw-0.22.3/configure': b'#!/bin/sh\n'}
        write_archive(archive, members)
        commands = []

        def run(command, cwd, check):
            self.assertTrue(check)
            self.assertEqual(Path(cwd).name, 'LibRaw-0.22.3')
            commands.append(command)
            if command[:2] == ['make', 'install']:
                install_tree(self.root / 'prefix')

        def download(url, path):
            Path(path).write_bytes(archive.read_bytes())

        with patch.object(build_libraw, 'SHA256', build_libraw.digest(archive)):
            prefix = build_libraw.build(self.root / 'prefix', download=download, run=run)
            self.assertEqual(commands[0][0], './configure')
            self.assertEqual(commands[0][1], '--prefix=' + str(prefix))
            self.assertEqual(commands[0][2:], build_libraw.CONFIGURE)
            self.assertEqual(commands[1][:2], ['make', '-j'])
            self.assertEqual(commands[2], ['make', 'install'])
            self.assertTrue(build_libraw.installed(prefix))
            # The cache already holds it: nothing is downloaded or compiled again.
            build_libraw.build(prefix, download=lambda *a: self.fail('downloaded'),
                               run=lambda *a, **k: self.fail('compiled'))

    def test_build_refuses_an_archive_that_does_not_match_its_pin(self):
        prefix = self.root / 'prefix'
        install_tree(prefix)
        with self.assertRaises(ValueError):
            build_libraw.build(prefix, download=self.fake_download({'LibRaw-0.22.3/x': b'other'}),
                               run=lambda *a, **k: self.fail('compiled'))
        # The previous tree is untouched when the archive is refused.
        self.assertTrue((prefix / 'lib/libraw.so').exists())

    def test_digest_is_sha256(self):
        path = self.root / 'f'
        path.write_bytes(b'ipr')
        self.assertEqual(build_libraw.digest(path), hashlib.sha256(b'ipr').hexdigest())


if __name__ == '__main__':
    unittest.main()
