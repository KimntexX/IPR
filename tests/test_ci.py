import importlib.util
import contextlib
import io
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('ipr_ci', ROOT / 'scripts/ci.py')
ci = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ci)


class DeploymentTests(unittest.TestCase):
    def test_neural_assets_require_both_paths(self):
        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit) as failure:
                ci.main(['--action', 'build', '--neural-model', 'model.onnx'])
        self.assertEqual(failure.exception.code, 2)

    def test_neural_paths_reach_cmake(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(ci, 'run') as run:
            self.assertEqual(ci.main(['--action', 'build', '--build-dir', folder,
                                      '--neural-sdk-dir', folder, '--neural-model', folder+'/model.onnx']), 0)
            command = [str(arg) for arg in run.call_args_list[0].args[0]]
            self.assertIn('-DIPR_ENABLE_ONNX_RUNTIME=ON', command)
            self.assertTrue(any(arg.startswith('-DIPR_NEURAL_MODEL=') for arg in command))
            self.assertTrue(any(arg.startswith('-DIPR_ONNXRUNTIME_ROOT=') for arg in command))

    def test_checksums_are_written_as_sha256sum_reads_them(self):
        with tempfile.TemporaryDirectory() as folder:
            package = Path(folder) / 'IPR-1.0.0-windows-x64-setup.exe'
            package.write_bytes(b'installer bytes')
            checksum = ci.write_checksum(package)
            self.assertEqual(checksum.name, package.name + '.sha256')
            # Exact bytes: lowercase digest, two spaces, the name, one LF and no CR, on every platform.
            self.assertEqual(checksum.read_bytes(), (ci.digest(package) + '  ' + package.name + '\n').encode('ascii'))
            self.assertNotIn(b'\r', checksum.read_bytes())
            package.write_bytes(b'other bytes')
            ci.write_checksum(package)
            self.assertTrue(checksum.read_text(encoding='ascii').startswith(ci.digest(package)))
            with self.assertRaises(FileExistsError):
                ci.write_checksum(package, exclusive=True)

    def test_version_phases(self):
        for label in ('v0.1.7-alpha', '0.2.1-beta', 'v0.3.2-beta', 'v1.0.0'):
            self.assertEqual(ci.release_version(label)[0], label.removeprefix('v'))
        for label in ('0.1.0', '0.1.0-beta', '0.2.0-alpha', '../../oops', '1.0.0-alpha'):
            with self.assertRaises(ValueError): ci.release_version(label)

    def test_private_payload_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            for filename in ('profile.DCP', 'lens.lcp', 'scene.cr3', 'raw-normalization.json'):
                file = stage / filename
                file.touch()
                with self.assertRaises(ValueError): ci.assert_public(stage)
                file.unlink()
            ci.assert_public(stage)

    def test_shipped_names_ignore_folder_case_and_library_version(self):
        self.assertEqual(ci.shipped_name('./lib/libQt6Core.so.6.8.3'), 'libqt6core.so')
        self.assertEqual(ci.shipped_name('libQt6Core.so.6'), 'libqt6core.so')
        self.assertEqual(ci.shipped_name('./bin/Qt6Core.dll'), 'qt6core.dll')

    def test_qt_notices_follow_the_shipped_libraries(self):
        def document(name, files, packages=(), extracted=()):
            return {'name': name, 'files': [{'fileName': f} for f in files],
                    'packages': list(packages), 'hasExtractedLicensingInfos': list(extracted)}
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            stage, sbom = root / 'stage', root / 'sbom'
            (stage / 'bin/qml/QtQuick').mkdir(parents=True)
            sbom.mkdir()
            for shipped in ('bin/Qt6Core.dll', 'bin/Qt6Pdf.dll', 'bin/qml/QtQuick/qmldir'):
                (stage / shipped).touch()
            documents = {
                'qtbase-6.8.3': document('qtbase', ['./bin/Qt6Core.dll', './bin/moc.exe'], [
                    {'name': 'Core', 'versionInfo': '6.8.3', 'licenseConcluded': 'LGPL-3.0-only',
                     'copyrightText': 'Copyright (C) The Qt Company Ltd.'},
                    {'name': 'moc', 'licenseConcluded': 'GPL-3.0-only WITH Qt-GPL-exception-1.0'},
                    {'name': 'BundledPcre2', 'licenseConcluded': 'LicenseRef-PCRE2'}],
                    [{'licenseId': 'LicenseRef-PCRE2', 'extractedText': 'PCRE2 terms'}]),
                'qtpdf-6.8.3': document('qtpdf', ['./bin/Qt6Pdf.dll']),
                'qtwebengine-chromium-pdf-6.8.3': document('chromium-pdf', [], [
                    {'name': 'pdfium', 'licenseConcluded': 'BSD-3-Clause'}]),
                # Only a qmldir in common with the package: not shipped.
                'qtmultimedia-6.8.3': document('qtmultimedia', ['./qml/QtQuick/qmldir', './bin/Qt6Multimedia.dll']),
            }
            for name, content in documents.items():
                (sbom / (name + '.spdx.json')).write_text(json.dumps(content), encoding='utf8')
            destination = root / 'licenses/Qt'
            chosen = ci.qt_notices(stage, sbom, destination)
            self.assertEqual(chosen, ['qtbase', 'qtpdf', 'qtwebengine-chromium-pdf'])
            self.assertEqual(sorted(p.name for p in destination.glob('*.spdx.json')),
                             ['qtbase-6.8.3.spdx.json', 'qtpdf-6.8.3.spdx.json',
                              'qtwebengine-chromium-pdf-6.8.3.spdx.json'])
            notices = (destination / 'THIRD-PARTY-NOTICES.txt').read_text(encoding='utf8')
            for expected in ('Core 6.8.3', 'Licence: LGPL-3.0-only', 'Copyright (C) The Qt Company Ltd.',
                             'pdfium', 'PCRE2 terms'):
                self.assertIn(expected, notices)
            self.assertNotIn('moc', notices)
            self.assertEqual(ci.qt_notices(stage, root / 'missing', root / 'other'), [])
            self.assertFalse((root / 'other').exists())

    @staticmethod
    def portable_executable(imports, delayed=()):
        """A minimal 64-bit PE image whose only section holds its import tables."""
        raw, rva = 0x200, 0x1000
        names_at = 20 * (len(imports) + 1) + 32 * (len(delayed) + 1)
        names = bytearray()

        def name_rva(name):
            at = rva + names_at + len(names)
            names.extend(name.encode('ascii') + b'\0')
            return at

        body = bytearray()
        for name in imports:
            body += struct.pack('<5I', 0, 0, 0, name_rva(name), 0)
        body += bytes(20)
        delay_rva = rva + len(body)
        for name in delayed:
            body += struct.pack('<8I', 1, name_rva(name), 0, 0, 0, 0, 0, 0)
        body += bytes(32) + names
        image = bytearray(raw)
        image[:2] = b'MZ'
        struct.pack_into('<I', image, 0x3c, 0x40)
        image[0x40:0x44] = b'PE\0\0'
        struct.pack_into('<HH', image, 0x44, 0x8664, 1)    # machine, one section
        struct.pack_into('<H', image, 0x54, 240)           # optional header size
        optional = 0x58
        struct.pack_into('<H', image, optional, 0x20b)     # PE32+
        struct.pack_into('<II', image, optional + 112 + 8, rva, 20 * (len(imports) + 1))
        if delayed:
            struct.pack_into('<II', image, optional + 112 + 8 * 13, delay_rva, 32 * (len(delayed) + 1))
        struct.pack_into('<4I', image, optional + 240 + 8, len(body), rva, len(body), raw)
        return bytes(image + body)

    def test_pe_imports_list_direct_and_delayed_dlls(self):
        with tempfile.TemporaryDirectory() as directory:
            binary, text = Path(directory) / 'a.dll', Path(directory) / 'qmldir'
            binary.write_bytes(self.portable_executable(['MSVCP140.dll', 'KERNEL32.dll'], ['VCRUNTIME140_1.dll']))
            text.write_text('module QtQuick\n', encoding='utf8')
            self.assertEqual(ci.pe_imports(binary), ['msvcp140.dll', 'kernel32.dll', 'vcruntime140_1.dll'])
            self.assertEqual(ci.pe_imports(text), [])

    def test_windows_package_carries_the_visual_cpp_runtime_it_imports(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            (stage / 'bin/plugins/platforms').mkdir(parents=True)
            (stage / 'bin/appIPR.exe').write_bytes(self.portable_executable(['MSVCP140.dll', 'KERNEL32.dll']))
            (stage / 'bin/plugins/platforms/qwindows.dll').write_bytes(
                self.portable_executable(['USER32.dll'], ['VCRUNTIME140_1.dll']))
            with self.assertRaisesRegex(ValueError, r'appIPR\.exe -> msvcp140\.dll.*qwindows\.dll -> vcruntime140_1\.dll'):
                ci.assert_windows_runtime(stage)
            for runtime in ('msvcp140.dll', 'vcruntime140_1.dll'):
                (stage / 'bin' / runtime).write_bytes(self.portable_executable(['KERNEL32.dll']))
            ci.assert_windows_runtime(stage)
            (stage / 'bin/debug.dll').write_bytes(self.portable_executable(['VCRUNTIME140D.dll']))
            with self.assertRaisesRegex(ValueError, 'Debug Visual C\\+\\+ runtime imported: debug.dll -> vcruntime140d.dll'):
                ci.assert_windows_runtime(stage)

    def test_only_the_own_styles_of_the_repository_are_public(self):
        with tempfile.TemporaryDirectory() as directory:
            stage = Path(directory)
            source = next((ROOT / 'profiles/dcp').glob('* IPR *.dcp'))
            file = stage / source.name
            file.write_bytes(source.read_bytes())
            ci.assert_public(stage)
            file.write_bytes(source.read_bytes() + b' ')
            with self.assertRaises(ValueError): ci.assert_public(stage)
            file.unlink()
            (stage / 'Camera Neutral.dcp').write_bytes(source.read_bytes())
            with self.assertRaises(ValueError): ci.assert_public(stage)

    def test_only_repository_audited_manifest_is_public(self):
        with tempfile.TemporaryDirectory() as directory:
            stage=Path(directory)
            file=stage/'raw-normalization.json'
            file.write_bytes((ROOT/'config/raw-normalization.json').read_bytes())
            ci.assert_public(stage)
            file.write_bytes(file.read_bytes()+b' ')
            with self.assertRaises(ValueError):ci.assert_public(stage)

    def test_macdeployqt_errors_tolerated_only_for_unused_sql_drivers(self):
        output = ('WARNING: Plugin "libqsqlodbc.dylib" uses private API\n'
                  'ERROR: no file at "/usr/local/lib/libmimerapi.dylib"\n'
                  'ERROR: no file at "/usr/local/opt/libiodbc/lib/libiodbc.2.dylib"\n')
        drivers = {'/usr/local/lib/libmimerapi.dylib', '/usr/local/opt/libiodbc/lib/libiodbc.2.dylib'}
        self.assertEqual(ci.unexplained_deploy_errors(output, drivers), [])
        # A missing file that no SQL driver links to, or any other error, still fails.
        self.assertEqual(ci.unexplained_deploy_errors(output, {'/usr/local/lib/libmimerapi.dylib'}),
                         ['ERROR: no file at "/usr/local/opt/libiodbc/lib/libiodbc.2.dylib"'])
        self.assertEqual(ci.unexplained_deploy_errors('ERROR: Could not find framework\n', drivers),
                         ['ERROR: Could not find framework'])
        self.assertEqual(ci.unexplained_deploy_errors('Log: deployed\n', set()), [])

    def test_bundled_libraries_are_referenced_inside_the_bundle(self):
        with tempfile.TemporaryDirectory() as directory:
            bundle = Path(directory) / 'appIPR.app'
            library = bundle / 'Contents/Frameworks/libraw.24.dylib'
            executable = bundle / 'Contents/MacOS/appIPR'
            framework = bundle / 'Contents/Frameworks/QtConcurrent.framework/Versions/A/QtConcurrent'
            for binary in (library, executable, framework):
                binary.parent.mkdir(parents=True, exist_ok=True)
                binary.write_bytes(b'\xcf\xfa\xed\xfe' + b'\0' * 12)
            brew = '/opt/homebrew/opt/libraw/lib/'
            staging = '/runner/dist/.staging/appIPR.app/Contents/Frameworks/QtConcurrent.framework/Versions/A/QtConcurrent'
            outputs = {
                ('-D', library): f'{library}:\n{brew}libraw.24.dylib\n',
                ('-D', executable): f'{executable}:\n',
                # A framework whose id still names the staging folder.
                ('-D', framework): f'{framework}:\n{staging}\n',
                ('-L', framework): f'{framework}:\n\t{staging} (compatibility)\n',
                ('-L', library): (f'{library}:\n\t{brew}libraw.24.dylib (compatibility)\n'
                                  f'\t{brew}libjpeg.8.dylib (compatibility)\n'),
                ('-L', executable): f'{executable}:\n\t{brew}libraw.24.dylib (compatibility)\n'
                                    '\t/usr/lib/libSystem.B.dylib (compatibility)\n',
            }
            with patch.object(ci.subprocess, 'check_output',
                              side_effect=lambda command, text: outputs[(command[1], Path(command[2]))]), \
                    patch.object(ci, 'run') as run:
                ci.relocate_bundled_references(bundle)
            calls = [call.args[0] for call in run.call_args_list]
            target = '@executable_path/../Frameworks/libraw.24.dylib'
            self.assertIn(['install_name_tool', '-id', target, library], calls)
            self.assertIn(['install_name_tool', '-change', brew + 'libraw.24.dylib', target, executable],
                          calls)
            self.assertIn(['install_name_tool', '-id',
                           '@executable_path/../Frameworks/QtConcurrent.framework/Versions/A/QtConcurrent', framework],
                          calls)
            # A library the bundle does not carry is left for the portability check to refuse.
            self.assertEqual(len(calls), 3)

    def test_offscreen_runtime(self):
        env = ci.runtime_environment()
        self.assertEqual(env['QT_QPA_PLATFORM'], 'offscreen')
        self.assertEqual(env['QT_QUICK_BACKEND'], 'software')

    def test_standalone_cleans_developer_environment(self):
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(ci, 'run') as run:
                run.return_value.stdout = ''
                run.return_value.stderr = ''
                env = ci.runtime_environment()
                env.update(QT_PLUGIN_PATH='private-qt', QML_IMPORT_PATH='private-qml',
                           IPR_RAW_NORMALIZATION_MANIFEST='private.json')
                ci.smoke(Path(directory), 'standalone', env)
                child = run.call_args.kwargs['env']
                self.assertNotIn('QT_PLUGIN_PATH', child)
                self.assertNotIn('IPR_RAW_NORMALIZATION_MANIFEST', child)
                self.assertNotEqual(run.call_args.kwargs['cwd'], str(ROOT))

    def test_manifest_dependencies(self):
        manifest = json.loads((ROOT / 'vcpkg.json').read_text())
        self.assertEqual(len(manifest['builtin-baseline']), 40)
        self.assertIn('libraw', manifest['dependencies'])

    def test_workflow_contracts(self):
        import yaml
        for path in (ROOT / '.github/workflows').glob('*.yml'):
            workflow = yaml.load(path.read_text(), Loader=yaml.BaseLoader)
            self.assertEqual(workflow['permissions'], {'contents': 'read'})
            self.assertNotIn('pull_request_target', workflow['on'])
            for job in workflow['jobs'].values():
                for step in job['steps']:
                    action = step.get('uses', '')
                    if action and not action.startswith('./'):
                        self.assertRegex(action, r'@[a-f0-9]{40}$')
        delivery = yaml.load((ROOT / '.github/workflows/delivery.yml').read_text(), Loader=yaml.BaseLoader)
        matrix = delivery['jobs']['archives']['strategy']['matrix']
        self.assertEqual(matrix, '${{ fromJSON(needs.approval.outputs.matrix) }}')
        self.assertEqual(delivery['jobs']['approval']['outputs']['matrix'], '${{ steps.approval.outputs.package_matrix }}')


if __name__ == '__main__': unittest.main()
