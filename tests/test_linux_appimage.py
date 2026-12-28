import configparser
import hashlib
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import linux_appimage as appimage  # noqa: E402


class AppImageTest(unittest.TestCase):
    def test_tools_are_pinned_by_version_and_checksum(self):
        tools = json.loads(appimage.TOOLS.read_text(encoding='utf8'))['tools']
        self.assertEqual(set(tools), {'appimagetool', 'runtime'})
        for tool in tools.values():
            self.assertRegex(tool['sha256'], r'^[0-9a-f]{64}$')
            self.assertTrue(tool['url'].startswith('https://github.com/AppImage/'))
            self.assertIn(tool['version'], tool['url'])
            self.assertNotIn('continuous', tool['url'])

    def test_a_tool_is_downloaded_once_then_checked(self):
        with tempfile.TemporaryDirectory() as cache:
            payload = b'pinned tool'
            calls = []

            def download(url, path):
                calls.append(url)
                Path(path).write_bytes(payload)

            pinned = {'tools': {'runtime': {'version': '1', 'url': 'https://github.com/AppImage/x/1/runtime',
                                            'sha256': hashlib.sha256(payload).hexdigest()}}}
            with patch.object(appimage, 'TOOLS') as tools:
                tools.read_text.return_value = json.dumps(pinned)
                path = appimage.fetch_tool('runtime', cache, download)
                self.assertEqual(path.read_bytes(), payload)
                self.assertEqual(appimage.fetch_tool('runtime', cache, download), path)
                self.assertEqual(len(calls), 1)
                # A file changed in the cache is refused and removed.
                path.write_bytes(b'tampered')
                with self.assertRaises(ValueError):
                    appimage.fetch_tool('runtime', cache, download)
                self.assertFalse(path.exists())

    def test_a_transient_download_failure_is_retried(self):
        failures = [appimage.urllib.error.HTTPError('u', 502, 'Bad Gateway', {}, None),
                    appimage.urllib.error.URLError('reset')]
        waits = []
        with tempfile.TemporaryDirectory() as directory:
            target = Path(directory) / 'tool.part'

            def download(url, path):
                Path(path).write_bytes(b'partial')
                if failures:
                    raise failures.pop(0)
                Path(path).write_bytes(b'tool')

            appimage.download_with_retries('u', target, download, wait=waits.append)
            self.assertEqual(target.read_bytes(), b'tool')
            self.assertEqual(waits, [5, 10])

    def test_a_lasting_or_client_download_failure_is_raised_without_partial_file(self):
        with tempfile.TemporaryDirectory() as directory:
            target = Path(directory) / 'tool.part'
            for code, calls_expected in ((404, 1), (503, 3)):
                calls = []

                def download(url, path, code=code, calls=calls):
                    calls.append(url)
                    Path(path).write_bytes(b'partial')
                    raise appimage.urllib.error.HTTPError(url, code, 'failure', {}, None)

                with self.assertRaises(appimage.urllib.error.HTTPError):
                    appimage.download_with_retries('u', target, download, attempts=3, wait=lambda _: None)
                self.assertEqual(len(calls), calls_expected)
                self.assertFalse(target.exists())

    def test_desktop_entry_starts_the_application_with_its_icon(self):
        entry = configparser.ConfigParser(interpolation=None)
        entry.optionxform = str
        entry.read(appimage.DESKTOP, encoding='utf8')
        desktop = entry['Desktop Entry']
        self.assertEqual(desktop['Type'], 'Application')
        self.assertEqual(desktop['Exec'], 'appIPR')
        self.assertEqual(desktop['Icon'], appimage.ICON.stem)
        self.assertEqual(appimage.DESKTOP.stem, appimage.ICON.stem)
        self.assertIn('Photography;', desktop['Categories'])
        self.assertTrue(appimage.ICON.read_text(encoding='utf8').lstrip().startswith('<svg'))

    def test_artifact_name(self):
        self.assertEqual(appimage.appimage_name('0.9.201-beta'), 'IPR-0.9.201-beta-linux-x86_64.AppImage')

    @unittest.skipUnless(os.name == 'posix', 'the AppDir holds a symbolic link and executable modes')
    def test_appdir_holds_the_stage_and_its_launcher(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory) / 'stage'
            (stage / 'bin').mkdir(parents=True)
            (stage / 'bin/appIPR').write_bytes(b'binary')
            (stage / 'lib').mkdir()
            (stage / 'bin/config').mkdir()
            (stage / 'bin/config/ipr-ui.ini').write_text('[meta]\n', encoding='utf8')
            (stage / 'bin/config/noise-laws.json').write_text('{}', encoding='utf8')
            appdir = appimage.make_appdir(stage, Path(directory) / 'IPR.AppDir')
            self.assertTrue((appdir / 'bin/appIPR').is_file())
            # Read only once mounted: the preferences go to the user's folder (#96).
            self.assertFalse((appdir / appimage.PORTABLE_PREFERENCES).exists())
            self.assertTrue((appdir / 'bin/config/noise-laws.json').is_file())
            self.assertTrue((stage / 'bin/config/ipr-ui.ini').is_file())
            apprun = appdir / 'AppRun'
            self.assertTrue(os.access(apprun, os.X_OK))
            self.assertIn('exec "$HERE/bin/appIPR" "$@"', apprun.read_text(encoding='utf8'))
            self.assertTrue((appdir / appimage.DESKTOP.name).is_file())
            self.assertEqual(os.readlink(appdir / '.DirIcon'), appimage.ICON.name)

    def test_a_stage_without_the_application_is_refused(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(ValueError):
                appimage.make_appdir(Path(directory), Path(directory) / 'IPR.AppDir')


if __name__ == '__main__':
    unittest.main()
