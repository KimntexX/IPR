import hashlib
import importlib.util
import json
import os
from pathlib import Path
import tempfile
import sys
import unittest
import zipfile
from unittest.mock import MagicMock, patch

ROOT = Path(__file__).resolve().parents[1]
# The builder imports its neighbours (ci, delivery_policy) as the scripts folder's own modules.
sys.path.insert(0, str(ROOT / 'scripts'))
spec = importlib.util.spec_from_file_location('windows_installer', ROOT / 'scripts/windows_installer.py')
installer = importlib.util.module_from_spec(spec)
spec.loader.exec_module(installer)


def fixture(stage):
    for name in ('bin/appIPR.exe', 'plugins/platforms/qwindows.dll', 'bin/config/ipr-ui.ini'):
        path = stage / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b'test fixture, not executable')
    path = stage / 'bin/profiles/index.json'
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('{"version":1,"entries":[]}', encoding='utf8')
    manifest = dict(version='0.1.20-alpha', mode='standalone', private_profiles=False,
                    smoke=dict(startup='passed'), files=[dict(path=p.relative_to(stage).as_posix(),
                    bytes=p.stat().st_size, sha256=installer.digest(p)) for p in stage.rglob('*') if p.is_file()])
    (stage / 'package-manifest.json').write_text(json.dumps(manifest), encoding='utf8')


class WindowsInstallerTests(unittest.TestCase):
    def test_uninstaller_waits_for_the_tree_without_interpolating_paths(self):
        command = ['C:/path with spaces/unins000.exe', '/LOG=C:/path with spaces/uninstall.log', '/NORESTART']
        process = MagicMock()
        process.wait.return_value = 0
        popen = MagicMock()
        popen.return_value.__enter__.return_value = process
        job_context = MagicMock()
        job = job_context.__enter__.return_value
        job.event_name = 'fixture-event'
        with patch.object(installer.os, 'name', 'nt'), patch.object(installer.shutil, 'which', return_value='powershell.exe'), patch.object(installer.subprocess, 'Popen', popen), patch.object(installer, '_WindowsProcessJob', return_value=job_context), patch.object(installer.time, 'monotonic', return_value=10):
            installer.run_process_tree(command)
        arguments = popen.call_args.args[0]
        script = arguments[-1]
        self.assertIn('$info.UseShellExecute = $false', script)
        self.assertIn('$info.CreateNoWindow = $true', script)
        self.assertNotIn(command[0], script)
        self.assertEqual(popen.call_args.kwargs['env']['IPR_SMOKE_EXECUTABLE'], command[0])
        self.assertEqual(popen.call_args.kwargs['env']['IPR_SMOKE_ARGUMENTS'], installer.subprocess.list2cmdline(command[1:]))
        self.assertEqual(popen.call_args.kwargs['creationflags'], 0x08000000)
        process.wait.assert_called_once_with(timeout=120)
        job.attach_and_start.assert_called_once_with(process.pid)
        job.wait_empty.assert_called_once_with(120, ())
        self.assertEqual(popen.call_args.kwargs['env']['IPR_SMOKE_START_GATE'], 'fixture-event')

    def test_uninstaller_failure_and_timeout_are_not_ignored(self):
        for failure in ('exit', 'timeout'):
            process = MagicMock(pid=12345)
            if failure == 'exit':
                process.wait.return_value = 2
            else:
                process.wait.side_effect = [installer.subprocess.TimeoutExpired('fixture', 3), 0]
                process.poll.return_value = None
            popen = MagicMock()
            popen.return_value.__enter__.return_value = process
            error = installer.subprocess.CalledProcessError if failure == 'exit' else installer.subprocess.TimeoutExpired
            job_context=MagicMock()
            job=job_context.__enter__.return_value
            with self.subTest(failure=failure), patch.object(installer.os, 'name', 'nt'), patch.object(installer.shutil, 'which', return_value='powershell.exe'), patch.object(installer.subprocess, 'Popen', popen), patch.object(installer, '_WindowsProcessJob', return_value=job_context), self.assertRaises(error):
                installer.run_process_tree(['fixture.exe','/SILENT'], timeout=3)
            if failure == 'timeout':
                job.stop.assert_called_once_with(())
                process.kill.assert_called_once()
                self.assertEqual(process.wait.call_args.kwargs['timeout'],15)
            else:
                job.stop.assert_not_called()

    def test_missing_waiting_tool_is_not_silently_bypassed(self):
        with patch.object(installer.os, 'name', 'nt'), patch.object(installer.shutil, 'which', return_value=None), patch.object(installer.subprocess, 'Popen') as popen, self.assertRaises(FileNotFoundError):
            installer.run_process_tree(['fixture.exe','/SILENT'])
        popen.assert_not_called()

    @unittest.skipUnless(os.name == 'nt', 'Windows descendant-wait integration')
    def test_real_child_releases_log_before_temporary_cleanup(self):
        # No installation or registry changes: a short-lived Python launcher
        # leaves a child holding a log after the launcher has exited.
        with tempfile.TemporaryDirectory(prefix='ipr child wait ') as temporary:
            work = Path(temporary)
            child = work/'child.py'
            child.write_text('import sys,time\nfrom pathlib import Path\n'
                'with Path(sys.argv[1]).open("w") as log:\n'
                '    log.write("held"); log.flush(); time.sleep(0.6)\n'
                'Path(sys.argv[2]).write_text("closed")\n',encoding='utf8')
            launcher = work/'launcher.py'
            launcher.write_text('import subprocess,sys\n'
                'subprocess.Popen([sys.executable,*sys.argv[1:]])\n',encoding='utf8')
            log, marker = work/'uninstall.log', work/'finished.txt'
            installer.run_process_tree([sys.executable, str(launcher), str(child), str(log), str(marker)], timeout=20, completion_files=(log,))
            self.assertEqual(marker.read_text(), 'closed')
            log.unlink()  # Would fail with WinError 32 while the child held it.

    @unittest.skipUnless(os.name == 'nt', 'Windows process-tree timeout integration')
    def test_real_timeout_terminates_owned_child_and_releases_log(self):
        with tempfile.TemporaryDirectory(prefix='ipr child timeout ') as temporary:
            work = Path(temporary)
            child = work/'child.py'
            child.write_text('import sys,time\nfrom pathlib import Path\n'
                'with Path(sys.argv[1]).open("w") as log:\n'
                '    log.write("held"); log.flush(); time.sleep(30)\n',encoding='utf8')
            launcher = work/'launcher.py'
            launcher.write_text('import subprocess,sys\n'
                'subprocess.Popen([sys.executable,*sys.argv[1:]])\n',encoding='utf8')
            log = work/'uninstall.log'
            with self.assertRaises(installer.subprocess.TimeoutExpired):
                installer.run_process_tree([sys.executable, str(launcher), str(child), str(log)], timeout=5, completion_files=(log,))
            self.assertTrue(log.exists(), 'The held-log child must have run for this test to qualify cleanup')
            log.unlink()

    @unittest.skipUnless(os.name == 'nt', 'Windows exclusive log-handle integration')
    def test_log_handle_probe_detects_a_live_writer(self):
        with tempfile.TemporaryDirectory() as temporary, installer._WindowsProcessJob() as job:
            log=Path(temporary)/'uninstall.log'
            with log.open('w'):
                self.assertFalse(job.files_released((log,)))
            self.assertTrue(job.files_released((log,)))

    @unittest.skipUnless(os.name == 'nt', 'Windows process exit integration')
    def test_real_process_exit_code_is_propagated(self):
        with self.assertRaises(installer.subprocess.CalledProcessError) as error:
            installer.run_process_tree([sys.executable, '-c', 'import sys; sys.exit(7)'], timeout=20)
        self.assertEqual(error.exception.returncode, 7)

    def test_release_labels(self):
        for label in ('0.1.20-alpha', '0.2.1-beta', '0.10.2-beta', '1.0.0+dev.abcdef'):
            self.assertIsNotNone(installer.LABEL.fullmatch(label))
        for label in ('0.1.20', '0.1.20-alpha\n', '0.2.1-alpha', '../unsafe'):
            self.assertIsNone(installer.LABEL.fullmatch(label))

    def test_install_smoke_never_runs_on_developer_pc(self):
        with patch.dict(installer.os.environ, {'GITHUB_ACTIONS': 'false'}):
            with self.assertRaises(RuntimeError):
                installer.exercise_installer(Path('never-execute.exe'), Path('repository'), Path('.'), [])

    def test_installed_preferences_not_in_inventory(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp)
            fixture(stage)
            manifest = installer.installed_manifest(stage, '0.1.20-alpha')
            self.assertNotIn('bin/config/ipr-ui.ini', [p['path'] for p in manifest['files']])
            self.assertTrue((stage / 'bin/config/ipr-ui.ini').exists())
            self.assertEqual(manifest['distribution'], 'windows-ifw-installer-per-user')

    def test_tampered_payload_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp)
            fixture(stage)
            (stage / 'bin/appIPR.exe').write_bytes(b'changed')
            with self.assertRaises(ValueError): installer.installed_manifest(stage, '0.1.20-alpha')

    def test_extra_private_file_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp)
            fixture(stage)
            (stage / 'bin/private.dcp').touch()
            with self.assertRaises(ValueError): installer.installed_manifest(stage, '0.1.20-alpha')

    def test_version_and_system_mode_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp)
            fixture(stage)
            with self.assertRaises(ValueError): installer.installed_manifest(stage, '../../unsafe')
            with self.assertRaises(ValueError): installer.installed_manifest(stage, '0.1.21-alpha')
            path = stage / 'package-manifest.json'
            manifest = json.loads(path.read_text())
            manifest['mode'] = 'system'
            path.write_text(json.dumps(manifest))
            with self.assertRaises(ValueError): installer.installed_manifest(stage, '0.1.20-alpha')

    def test_failed_smoke_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp)
            fixture(stage)
            path = stage / 'package-manifest.json'
            manifest = json.loads(path.read_text())
            manifest['smoke']['startup'] = 'failed'
            path.write_text(json.dumps(manifest))
            with self.assertRaises(ValueError): installer.installed_manifest(stage, '0.1.20-alpha')

    def test_delivery_keeps_branch_restriction(self):
        import yaml
        workflow = yaml.load((ROOT / '.github/workflows/delivery.yml').read_text(), Loader=yaml.BaseLoader)
        self.assertEqual(workflow['on']['workflow_run']['branches'], ['dev', 'main'])
        packaging = (ROOT / '.github/workflows/ci.yml').read_text()
        self.assertIn('--verify-package-only "${installer[@]}"', packaging)
        self.assertNotIn('dist/*-setup.exe', packaging)

    def test_runner_gets_the_installer_framework(self):
        action = (ROOT / '.github/actions/setup/action.yml').read_text(encoding='utf8')
        self.assertIn('tools_ifw', action)
        self.assertIn('IPR_IFW=', action)
        self.assertNotIn('innosetup', action.lower())

    def test_every_shipped_file_belongs_to_one_component(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage, lensfun = Path(tmp) / 'stage', Path(tmp) / 'lensfun'
            files = payload(stage)
            release = lenses(lensfun)
            description = recorded(stage, files, release, lensfun)
            components = installer.split_payload(stage, files, '1.2.3', lensfun, release, description)
            owners = {}
            for component in components:
                for name in component.files:
                    self.assertNotIn(name, owners, name)
                    owners[name] = component.id
            self.assertTrue(set(files) <= set(owners))
            by_id = {c.id: c for c in components}
            self.assertEqual(owners['bin/models/' + DENOISE + '.onnx'], 'ipr.ai.denoise')
            self.assertEqual(owners['bin/models/' + SEGMENTATION + '-decoder.onnx'], 'ipr.ai.segmentation')
            self.assertEqual(owners['bin/profiles/dcp/Canon EOS 60D IPR Neutral.dcp'], 'ipr.profiles.canon.ipr.eos60d')
            self.assertEqual(owners['share/IPR/profiles/dcp/Canon EOS 60D IPR Neutral.dcp'],
                             'ipr.profiles.canon.ipr.eos60d')
            self.assertEqual(owners['bin/appIPR.exe'], 'ipr.app')
            commit = release['commit']
            self.assertEqual(owners[f'bin/lensfun/{commit}/slr-canon.xml'], 'ipr.profiles.canon.lensfun.slr')
            self.assertEqual(owners[f'bin/lensfun/{commit}/generic.xml'], 'ipr.profiles.other.generic')
            self.assertTrue(by_id['ipr.app'].forced and by_id['ipr.app'].version == '1.2.3')
            self.assertTrue(by_id['ipr.ai.denoise'].default and by_id['ipr.profiles.canon.ipr.eos60d'].default)
            self.assertFalse(by_id['ipr.profiles.canon.lensfun.slr'].default)
            self.assertFalse(by_id['ipr.profiles.adobe'].default or by_id['ipr.profiles.adobe'].files)
            self.assertFalse(by_id['ipr.ai'].leaf or by_id['ipr.profiles.canon'].leaf)
            self.assertEqual(by_id['ipr.profiles.canon.lensfun.slr'].version, '2026.12.3')

    def test_changed_model_needs_a_new_version(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage, lensfun = Path(tmp) / 'stage', Path(tmp) / 'lensfun'
            files = payload(stage)
            release = lenses(lensfun)
            description = recorded(stage, files, release, lensfun)
            (stage / 'bin/models' / (DENOISE + '.onnx')).write_bytes(b'retrained')
            with self.assertRaisesRegex(ValueError, 'ipr.ai.denoise changed'):
                installer.split_payload(stage, files, '1.2.3', lensfun, release, description)

    def test_half_a_model_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage, lensfun = Path(tmp) / 'stage', Path(tmp) / 'lensfun'
            files = payload(stage)
            files.remove('bin/models/' + SEGMENTATION + '-decoder.onnx')
            release = lenses(lensfun)
            with self.assertRaisesRegex(ValueError, 'only partly'):
                installer.split_payload(stage, files, '1.2.3', lensfun, release, installer.describe())

    def test_every_pinned_lensfun_file_has_a_place(self):
        description = installer.describe()
        places = {}
        for item in installer.lensfun_release()['files']:
            brand, leaf, names = installer.lensfun_place(item['name'], description)
            self.assertNotIn((brand, leaf), places, item['name'])
            places[brand, leaf] = item['name']
            self.assertTrue(names['en'] and names['fr'])
        self.assertEqual(places['om-system', 'mil'], 'om-system.xml')
        self.assertEqual(installer.brand_names('konica-minolta', description)['en'], 'Konica Minolta')
        with self.assertRaises(ValueError):
            installer.lensfun_place('unknown.xml', description)

    def test_package_description_is_localized_and_defaults_only_leaves(self):
        group = installer.Component('ipr.ai', {'en': 'AI', 'fr': 'IA'}, {'en': 'Models & co', 'fr': 'Modèles'},
                                    leaf=False)
        text = installer.package_xml(group, '2026-12-31')
        self.assertIn('<DisplayName xml:lang="fr">IA</DisplayName>', text)
        self.assertIn('Models &amp; co', text)
        self.assertNotIn('<Default>', text)
        forced = installer.Component('ipr.app', {'en': 'IPR', 'fr': 'IPR'}, {'en': 'x', 'fr': 'x'}, version='1.2.3',
                                     default=True, forced=True, script='installscript.qs',
                                     licences=(('GNU AGPL 3.0', Path('IPR-AGPL-3.0.txt')),))
        text = installer.package_xml(forced, '2026-12-31')
        for part in ('<Default>true</Default>', '<ForcedInstallation>true</ForcedInstallation>',
                     '<Script>installscript.qs</Script>', '<Translation>fr.qm</Translation>',
                     '<License name="GNU AGPL 3.0" file="IPR-AGPL-3.0.txt"/>', '<Version>1.2.3</Version>'):
            self.assertIn(part, text)

    def test_config_installs_per_user_and_points_at_the_repository(self):
        text = installer.config_xml('1.2.3', installer.describe())
        self.assertIn('<TargetDir>@HomeDir@/AppData/Local/Programs/IPR</TargetDir>', text)
        self.assertIn('<Version>1.2.3</Version>', text)
        self.assertIn('<Url>https://', text)
        self.assertIn('<MaintenanceToolName>maintenancetool</MaintenanceToolName>', text)
        self.assertIn('<ControlScript>controlscript.qs</ControlScript>', text)
        # A language list would force it on everyone and stop the packages' fr.qm from loading.
        self.assertNotIn('<Translations>', text)
        # IPR's look: every image and the style sheet the configuration names exist.
        for element, name in (('InstallerApplicationIcon', 'ipr.ico'), ('InstallerWindowIcon', 'window.png'),
                              ('Banner', 'banner.png'), ('PageListPixmap', 'pagelist.png'),
                              ('StyleSheet', 'style.qss')):
            self.assertIn(f'<{element}>{Path(name).stem if element == "InstallerApplicationIcon" else name}</{element}>', text)
            self.assertIn(name, installer.ART)
            self.assertTrue((ROOT / 'packaging/windows/ifw' / name).is_file(), name)
        for script in ('controlscript.qs', 'installscript.qs', 'desktopscript.qs', 'ifw_fr.ts'):
            self.assertTrue((ROOT / 'packaging/windows/ifw' / script).is_file(), script)

    def test_wrong_lensfun_download_is_not_kept(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            release = dict(url='https://example.invalid/%1', files=[dict(name='slr-canon.xml', bytes=4,
                           sha256=hashlib.sha256(b'good').hexdigest())])
            response = MagicMock()
            response.__enter__.return_value.read.return_value = b'evil'
            with patch.object(installer.urllib.request, 'urlopen', return_value=response):
                with self.assertRaisesRegex(ValueError, 'pinned'):
                    installer.fetch_lensfun(folder, release)
            self.assertEqual(list(folder.iterdir()), [])
            response.__enter__.return_value.read.return_value = b'good'
            with patch.object(installer.urllib.request, 'urlopen', return_value=response):
                installer.fetch_lensfun(folder, release)
            self.assertEqual((folder / 'slr-canon.xml').read_bytes(), b'good')

    def test_compiler_validation_leaves_no_artifact(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage, output, lensfun = Path(tmp) / 'stage', Path(tmp) / 'out', Path(tmp) / 'lensfun'
            stage.mkdir()
            fixture(stage)
            (stage / 'share/IPR/licenses').mkdir(parents=True)
            release = lenses(lensfun)
            commands, configs = [], []
            def tools_fake(command, **kwargs):
                commands.append(Path(command[0]).name)
                if Path(command[0]).name == 'lrelease.exe':
                    Path(command[-1]).write_bytes(b'qm')
                elif Path(command[0]).name == 'binarycreator.exe':
                    configs.append(Path(command[command.index('-c') + 1]).read_text(encoding='utf8'))
                    Path(command[-1]).write_bytes(b'not an executable')
                else:
                    Path(command[-1]).mkdir()
                    (Path(command[-1]) / 'Updates.xml').write_text('<Updates/>')
            licence = stage / 'share/IPR/licenses/IPR-AGPL-3.0.txt'
            licence.write_text('AGPL')
            manifest = json.loads((stage / 'package-manifest.json').read_text())
            manifest['files'].append(dict(path='share/IPR/licenses/IPR-AGPL-3.0.txt', bytes=4,
                                          sha256=installer.digest(licence)))
            (stage / 'package-manifest.json').write_text(json.dumps(manifest))
            with (patch.object(installer, 'find_ifw', return_value=Path('ifw')),
                  patch.object(installer, 'find_lrelease', return_value=Path('lrelease.exe')),
                  patch.object(installer, 'lensfun_release', return_value=release),
                  patch.object(installer.subprocess, 'run', side_effect=tools_fake)):
                self.assertIsNone(installer.build_installer(stage, output, '0.1.20-alpha', verify_only=True,
                                                            lensfun=lensfun, repository_url='file:///C:/trial'))
            self.assertEqual(commands, ['lrelease.exe', 'binarycreator.exe', 'repogen.exe'])
            # A trial build reads its own repository, not the published one.
            self.assertIn('<Url>file:///C:/trial</Url>', configs[0])
            self.assertEqual(list(output.iterdir()), [])
            # A delivered build also writes the repository archive the site serves, beside the installer.
            with (patch.object(installer, 'find_ifw', return_value=Path('ifw')),
                  patch.object(installer, 'find_lrelease', return_value=Path('lrelease.exe')),
                  patch.object(installer, 'lensfun_release', return_value=release),
                  patch.object(installer.subprocess, 'run', side_effect=tools_fake),
                  patch.dict(os.environ, {'GITHUB_ACTIONS': ''})):
                built = installer.build_installer(stage, output, '0.1.20-alpha', lensfun=lensfun)
                with self.assertRaises(FileExistsError):
                    installer.build_installer(stage, output, '0.1.20-alpha', lensfun=lensfun)
            archive = output / 'IPR-0.1.20-alpha-windows-x64-repository.zip'
            # Resolved on both sides: the runners' TEMP is a short 8.3 path, the builder's output a long one.
            self.assertEqual(built.resolve(), (output / 'IPR-0.1.20-alpha-windows-x64-setup.exe').resolve())
            with zipfile.ZipFile(archive) as stream:
                self.assertEqual(stream.namelist(), ['Updates.xml'])
            for path in (built, archive):
                self.assertTrue(path.with_name(path.name + '.sha256').is_file(), path.name)


DENOISE = json.loads((ROOT / 'packaging/neural-model.json').read_text(encoding='utf8'))['model_id']
SEGMENTATION = json.loads((ROOT / 'packaging/segmentation-model.json').read_text(encoding='utf8'))['model_id']


def payload(stage):
    """A staged IPR with its models and one camera's profiles, as relative paths."""
    names = {'bin/appIPR.exe': b'exe', 'bin/models/' + DENOISE + '.onnx': b'denoise',
             'bin/models/' + SEGMENTATION + '-encoder.onnx': b'encoder',
             'bin/models/' + SEGMENTATION + '-decoder.onnx': b'decoder'}
    for name, data in names.items():
        (stage / name).parent.mkdir(parents=True, exist_ok=True)
        (stage / name).write_bytes(data)
    for folder in ('bin/profiles/dcp', 'share/IPR/profiles/dcp'):
        (stage / folder).mkdir(parents=True, exist_ok=True)
        for style in ('Neutral', 'Standard'):
            (stage / folder / f'Canon EOS 60D IPR {style}.dcp').write_bytes(style.encode())
    return {p.relative_to(stage).as_posix() for p in stage.rglob('*') if p.is_file()}


def lenses(folder):
    """A two-file Lensfun release, already fetched."""
    folder.mkdir(parents=True, exist_ok=True)
    files = []
    for name in ('slr-canon.xml', 'generic.xml'):
        (folder / name).write_bytes(name.encode())
        files.append(dict(name=name, bytes=len(name), sha256=installer.digest(folder / name)))
    return dict(commit='0' * 40, date='2026-12-03', url='https://example.invalid/%1', licence='CC BY-SA 3.0',
                licence_url='https://creativecommons.org/licenses/by-sa/3.0/', credit='Lensfun', files=files)


def recorded(stage, files, release, lensfun):
    """The description with the payload's versioned components recorded."""
    description = installer.describe()
    description['versions'] = {}
    while True:
        try:
            installer.split_payload(stage, files, '1.2.3', lensfun, release, description)
            return description
        except ValueError as error:
            identifier, found = str(error).split(' ')[0], str(error).rsplit(' ', 1)[1]
            description['versions'][identifier] = dict(version='1.0.0', content=found)


if __name__ == '__main__':
    unittest.main()
