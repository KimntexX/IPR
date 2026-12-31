"""Build IPR's Windows installer with the Qt Installer Framework, from an already verified public standalone.

The payload is split into components (#89): the application, the AI models, IPR's camera profiles
and the Lensfun lens corrections by brand. The maintenance tool installed beside IPR adds, removes
and updates them later.
"""
import argparse
import ctypes
from ctypes import wintypes
from dataclasses import dataclass, field
from datetime import date
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import tempfile
import time
import urllib.request
import uuid
import zipfile
from xml.sax.saxutils import escape, quoteattr

ROOT = Path(__file__).resolve().parents[1]
LABEL = re.compile(r'(0\.1\.\d+-alpha|0\.(?:[2-9]|[1-9]\d+)\.\d+-beta|1\.\d+\.\d+)(?:\+[A-Za-z0-9.-]+)?\Z')
EXCLUDED = {'bin/config/ipr-ui.ini', 'package-manifest.json'}
DESCRIPTION = ROOT / 'packaging/windows/components.json'
SCRIPTS = ROOT / 'packaging/windows/ifw'
# The wizard's look, beside config.xml: icon, images and style sheet.
ART = ('ipr.ico', 'window.png', 'banner.png', 'pagelist.png', 'style.qss')
LENSFUN = ROOT / 'config/lensfun-database.json'
TOOLS = ('binarycreator.exe', 'repogen.exe')
PRODUCT = 'IPR - Image Processing Room'
SLUG = re.compile(r'[^a-z0-9]+')


def digest(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            result.update(block)
    return result.hexdigest()


def own_profile(path):
    """One of IPR's own base styles, as the repository holds it (scripts/build_ipr_profiles.py)."""
    source = ROOT / 'profiles/dcp' / path.name
    return ' IPR ' in path.name and source.is_file() and source.read_bytes() == path.read_bytes()


def installed_manifest(stage, label):
    """Validate provenance and every file, then inventory the installed variant."""
    if not LABEL.fullmatch(label):
        raise ValueError('Invalid release label')
    manifest = json.loads((stage / 'package-manifest.json').read_text(encoding='utf8'))
    if manifest.get('mode') != 'standalone' or manifest.get('version') != label or manifest.get('private_profiles') is not False:
        raise ValueError('Installer requires a matching public standalone manifest')
    if manifest.get('smoke', {}).get('startup') != 'passed':
        raise ValueError('Standalone smoke test must have succeeded')
    actual = {}
    for path in stage.rglob('*'):
        if path.is_symlink():
            raise ValueError('Symlinks are forbidden in installer payload')
        if path.is_file() and path.name != 'package-manifest.json':
            actual[path.relative_to(stage).as_posix()] = path
    recorded = {}
    for item in manifest.get('files', []):
        relative = item['path']
        if relative in recorded or PurePosixPath(relative).is_absolute() or '..' in PurePosixPath(relative).parts:
            raise ValueError('Invalid/duplicate payload path')
        recorded[relative] = item
    if set(recorded) != set(actual):
        raise ValueError('Payload inventory mismatch')
    for name, path in actual.items():
        if digest(path) != recorded[name]['sha256'] or path.stat().st_size != recorded[name]['bytes']:
            raise ValueError('Payload modified after smoke/inventory: ' + name)
        if path.suffix.lower() in ('.dcp', '.lcp', '.cr2', '.cr3', '.ipr') and not own_profile(path):
            raise ValueError('Private profile/image/sidecar in installer')
    required = ('bin/appIPR.exe', 'bin/config/ipr-ui.ini', 'bin/profiles/index.json')
    if any(name not in actual for name in required):
        raise ValueError('Incomplete Windows standalone')
    if not any(name in actual for name in ('plugins/platforms/qwindows.dll',
                                           'bin/platforms/qwindows.dll', 'bin/plugins/platforms/qwindows.dll')):
        raise ValueError('Windows Qt platform plugin missing')
    if json.loads((stage / 'bin/profiles/index.json').read_text(encoding='utf8')).get('entries') != []:
        raise ValueError('Public profile index must be empty')
    manifest['distribution'] = 'windows-ifw-installer-per-user'
    manifest['source_portable_manifest_sha256'] = digest(stage / 'package-manifest.json')
    manifest['files'] = [item for item in manifest['files'] if item['path'] not in EXCLUDED]
    manifest['preferences'] = 'Qt AppConfigLocation/ipr-ui.ini; user data is not installer-owned'
    manifest['signed_release'] = False
    return manifest


@dataclass
class Component:
    """One entry of the installer's tree. Groups carry no file; leaves may carry none (Adobe)."""
    id: str
    name: dict
    description: dict
    version: str = '1.0.0'
    files: dict = field(default_factory=dict)   # installed POSIX path -> source file
    default: bool = False
    forced: bool = False
    leaf: bool = True
    script: str = ''
    licences: tuple = ()                        # (name, source file)
    sorting: int = 0


def describe():
    return json.loads(DESCRIPTION.read_text(encoding='utf8'))


def numeric(label):
    return label.split('-')[0].split('+')[0]


def slug(text):
    return SLUG.sub('', text.lower())


def content_digest(files):
    """What a component holds: a new digest needs a new version, or the update would not reach users."""
    result = hashlib.sha256()
    for name in sorted(files):
        result.update(f'{name}\t{digest(files[name])}\n'.encode('utf8'))
    return result.hexdigest()


def lensfun_release():
    return json.loads(LENSFUN.read_text(encoding='utf8'))


def lensfun_version(release):
    year, month, day = (int(part) for part in release['date'].split('-'))
    return f'{year}.{month}.{day}'


def lensfun_place(name, description):
    """(brand key, leaf key, leaf names) of a pinned Lensfun file; brand 'other' for no single brand."""
    stem = name.removesuffix('.xml')
    other = description['lensfun_other'].get(stem)
    if other:
        return 'other', other['id'], {'en': other['en'], 'fr': other['fr']}
    kind, _, brand = stem.partition('-')
    if stem == 'om-system':
        kind, brand = 'mil', stem
    kinds = description['lensfun_kinds']
    if kind not in kinds or not brand:
        raise ValueError('Unknown Lensfun file, describe it in packaging/windows/components.json: ' + name)
    return brand, kind, kinds[kind]


def brand_names(brand, description):
    known = description['brand_names'].get(brand)
    if known:
        return known
    text = brand.replace('-', ' ').title()
    return {'en': text, 'fr': text}


def fetch_lensfun(folder, release):
    """The pinned Lensfun files, each checked against its size and SHA-256; a wrong file is never kept."""
    folder.mkdir(parents=True, exist_ok=True)
    for item in release['files']:
        target = folder / item['name']
        if not target.is_file():
            with urllib.request.urlopen(release['url'].replace('%1', item['name']), timeout=60) as response:
                data = response.read(item['bytes'] + 1)
            if len(data) != item['bytes'] or hashlib.sha256(data).hexdigest() != item['sha256']:
                raise ValueError('Lensfun file differs from the pinned one: ' + item['name'])
            partial = target.with_suffix('.part')
            partial.write_bytes(data)
            partial.replace(target)
        if target.stat().st_size != item['bytes'] or digest(target) != item['sha256']:
            raise ValueError('Lensfun file differs from the pinned one: ' + item['name'])
    return folder


def split_payload(stage, files, label, lensfun, release, description):
    """The installer's components; every installed file belongs to exactly one of them."""
    groups = description['groups']
    components = {}

    def add(identifier, names, **values):
        if identifier not in components:
            components[identifier] = Component(identifier, names['name'], names['description'], **values)
        return components[identifier]

    def brand(key, sorting):
        names = brand_names(key, description)
        add('ipr.profiles', groups['ipr.profiles'], leaf=False, sorting=70)
        add(f'ipr.profiles.{slug(key)}', {'name': names, 'description': {
            'en': f'{names["en"]} camera profiles and lens corrections.',
            'fr': f'Profils de boîtiers et corrections d’objectifs {names["fr"]}.'}}, leaf=False, sorting=sorting)

    licence = stage / 'share/IPR/licenses/IPR-AGPL-3.0.txt'
    add('ipr.app', groups['ipr.app'], version=numeric(label), default=True, forced=True,
        script='installscript.qs', licences=(('GNU AGPL 3.0', licence),), sorting=100)
    add('ipr.desktop', groups['ipr.desktop'], script='desktopscript.qs', sorting=90)

    denoise = json.loads((ROOT / 'packaging/neural-model.json').read_text(encoding='utf8'))['model_id']
    segmentation = json.loads((ROOT / 'packaging/segmentation-model.json').read_text(encoding='utf8'))['model_id']
    owners = {f'bin/models/{denoise}.onnx': 'ipr.ai.denoise',
              f'bin/models/{segmentation}-encoder.onnx': 'ipr.ai.segmentation',
              f'bin/models/{segmentation}-decoder.onnx': 'ipr.ai.segmentation'}
    for relative in sorted(files):
        owner = owners.get(relative)
        if owner:
            add('ipr.ai', groups['ipr.ai'], leaf=False, sorting=80)
            add(owner, groups[owner], default=True)
        elif relative.endswith('.dcp'):
            camera = PurePosixPath(relative).name.split(' IPR ')[0]
            make, _, model = camera.partition(' ')
            brand(make.lower(), 0)
            names = description['brand_groups']['ipr']
            add(f'ipr.profiles.{slug(make)}.ipr', names, leaf=False, sorting=2)
            owner = f'ipr.profiles.{slug(make)}.ipr.{slug(model)}'
            add(owner, {'name': {'en': model, 'fr': model}, 'description': {
                'en': f'Colour profiles of the {camera}.', 'fr': f'Profils couleur du {camera}.'}}, default=True)
        components[owner or 'ipr.app'].files[relative] = stage / relative
    for model in set(owners.values()):
        shipped = [name in files for name, owner in owners.items() if owner == model]
        if any(shipped) and not all(shipped):
            raise ValueError(f'{model}: its model is only partly in the payload')

    lenses = {}
    for item in release['files']:
        key, leaf, names = lensfun_place(item['name'], description)
        add('ipr.profiles', groups['ipr.profiles'], leaf=False, sorting=70)
        if key == 'other':
            add('ipr.profiles.other', groups['ipr.profiles.other'], leaf=False, sorting=-1)
            identifier = f'ipr.profiles.other.{leaf}'
        else:
            brand(key, 0)
            add(f'ipr.profiles.{slug(key)}.lensfun', description['brand_groups']['lensfun'], leaf=False, sorting=1)
            identifier = f'ipr.profiles.{slug(key)}.lensfun.{leaf}'
        lenses.setdefault(identifier, (names, {}))[1][f'bin/lensfun/{release["commit"]}/{item["name"]}'] = \
            lensfun / item['name']
    for identifier, (names, held) in lenses.items():
        listed = ', '.join(PurePosixPath(name).name for name in sorted(held))
        add(identifier, {'name': names, 'description': {'en': 'Lensfun database: ' + listed,
                                                        'fr': 'Base Lensfun : ' + listed}},
            version=lensfun_version(release), files=held,
            licences=((description['lensfun_licence'], lensfun / 'LICENCE.txt'),))
    add('ipr.profiles.adobe', groups['ipr.profiles.adobe'], sorting=-2)

    records = description['versions']
    for component in components.values():
        if component.id.startswith('ipr.ai.') or '.ipr.' in component.id:
            found = content_digest(component.files)
            record = records.get(component.id)
            if not record or record.get('content') != found:
                raise ValueError(f'{component.id} changed: give it a new version in {DESCRIPTION.name}, '
                                 f'with content {found}')
            component.version = record['version']
    return sorted(components.values(), key=lambda component: component.id)


def write_licence_notice(lensfun, release):
    (lensfun / 'LICENCE.txt').write_text(
        f'Lensfun lens database, commit {release["commit"]} ({release["date"]})\n{release["credit"]}\n'
        f'{release["licence"]}\n{release["licence_url"]}\n', encoding='utf8')


def localized(tag, values):
    return [f'    <{tag}>{escape(values["en"])}</{tag}>',
            f'    <{tag} xml:lang="fr">{escape(values["fr"])}</{tag}>']


def package_xml(component, released):
    lines = ['<?xml version="1.0" encoding="UTF-8"?>', '<Package>']
    lines += localized('DisplayName', component.name) + localized('Description', component.description)
    lines += [f'    <Version>{escape(component.version)}</Version>', f'    <ReleaseDate>{released}</ReleaseDate>',
              f'    <SortingPriority>{component.sorting}</SortingPriority>']
    if component.leaf:
        lines.append(f'    <Default>{"true" if component.default else "false"}</Default>')
    if component.forced:
        lines.append('    <ForcedInstallation>true</ForcedInstallation>')
    if component.script:
        lines += [f'    <Script>{component.script}</Script>',
                  '    <Translations><Translation>fr.qm</Translation></Translations>']
    if component.licences:
        lines.append('    <Licenses>')
        lines += [f'        <License name={quoteattr(name)} file={quoteattr(source.name)}/>'
                  for name, source in component.licences]
        lines.append('    </Licenses>')
    lines.append('</Package>')
    return '\n'.join(lines) + '\n'


def config_xml(label, description):
    return '\n'.join([
        '<?xml version="1.0" encoding="UTF-8"?>', '<Installer>',
        f'    <Name>{PRODUCT}</Name>', f'    <Version>{numeric(label)}</Version>',
        f'    <Title>IPR {escape(label)}</Title>', '    <Publisher>IPR contributors</Publisher>',
        '    <ProductUrl>https://ipr.drive-photo.fr</ProductUrl>',
        '    <StartMenuDir>IPR</StartMenuDir>',
        '    <TargetDir>@HomeDir@/AppData/Local/Programs/IPR</TargetDir>',
        '    <MaintenanceToolName>maintenancetool</MaintenanceToolName>',
        '    <ControlScript>controlscript.qs</ControlScript>',
        '    <RunProgram>@TargetDir@/bin/appIPR.exe</RunProgram>',
        '    <WizardStyle>Modern</WizardStyle>', '    <AllowNonAsciiCharacters>true</AllowNonAsciiCharacters>',
        # IPR's look (scripts/installer_art.py draws the images from its icon).
        '    <InstallerApplicationIcon>ipr</InstallerApplicationIcon>',
        '    <InstallerWindowIcon>window.png</InstallerWindowIcon>',
        '    <Banner>banner.png</Banner>', '    <PageListPixmap>pagelist.png</PageListPixmap>',
        '    <TitleColor>#f1c27d</TitleColor>', '    <StyleSheet>style.qss</StyleSheet>',
        '    <WizardDefaultHeight>580</WizardDefaultHeight>',
        '    <RemoteRepositories>', '        <Repository>',
        f'            <Url>{escape(description["repository"])}</Url>',
        '            <Enabled>1</Enabled>', '            <DisplayName>IPR</DisplayName>',
        '        </Repository>', '    </RemoteRepositories>', '</Installer>']) + '\n'


def find_tool(names, explicit=None, variable=None, subfolder=''):
    """The folder holding every named tool: the explicit one, the variable's, or the PATH's."""
    candidates = [explicit, os.environ.get(variable) if variable else None]
    candidates += [str(Path(found).parent) for found in [shutil.which(names[0])] if found]
    for candidate in candidates:
        if candidate:
            folder = Path(candidate) / subfolder
            if all((folder / name).is_file() for name in names):
                return folder.resolve()
    raise FileNotFoundError(f'{", ".join(names)} missing; set {variable or "PATH"}')


def find_ifw(explicit=None):
    return find_tool(TOOLS, explicit, 'IPR_IFW')


def find_lrelease(qt_root=None):
    name = 'lrelease.exe' if os.name == 'nt' else 'lrelease'
    return find_tool((name,), qt_root and str(Path(qt_root) / 'bin'), 'IPR_LRELEASE') / name


def write_tree(work, stage, label, manifest, lensfun, release, qt_root=None, repository_url=None):
    """config/ and packages/ as binarycreator and repogen read them."""
    description = describe()
    if repository_url:
        # A trial build reads its own repository instead of the published one.
        description = dict(description, repository=repository_url)
    work.mkdir(parents=True)
    write_licence_notice(lensfun, release)
    payload = {item['path'] for item in manifest['files']}
    components = split_payload(stage, payload, label, lensfun, release, description)
    manifest = dict(manifest, components={c.id: sorted(c.files) for c in components if c.files})
    installed = work / 'package-manifest.json'
    installed.write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding='utf8')
    application = next(c for c in components if c.id == 'ipr.app')
    application.files['package-manifest.json'] = installed
    # The maintenance tool is the framework's program: its notice goes with it.
    application.files['share/IPR/licenses/Qt-Installer-Framework.txt'] = SCRIPTS / 'Qt-Installer-Framework.txt'
    config = work / 'config'
    config.mkdir()
    # No language list in config.xml: IFW then follows Windows' language for its own pages, and loads
    # a package's fr.qm when that language is French. A list would force one language on everyone.
    translation = work / 'fr.qm'
    subprocess.run([str(find_lrelease(qt_root)), '-silent', str(SCRIPTS / 'ifw_fr.ts'), '-qm', str(translation)],
                   check=True, timeout=120)
    (config / 'config.xml').write_text(config_xml(label, description), encoding='utf8')
    for name in ('controlscript.qs',) + ART:
        shutil.copy2(SCRIPTS / name, config / name)
    released = date.today().isoformat()
    packages = work / 'packages'
    for component in components:
        meta = packages / component.id / 'meta'
        meta.mkdir(parents=True)
        (meta / 'package.xml').write_text(package_xml(component, released), encoding='utf8')
        if component.script:
            shutil.copy2(SCRIPTS / component.script, meta / component.script)
            shutil.copy2(translation, meta / 'fr.qm')
        for _, source in component.licences:
            shutil.copy2(source, meta / source.name)
        for relative, source in component.files.items():
            target = packages / component.id / 'data' / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)
    return config, packages, components


class _WindowsProcessJob:
    """Owned Win32 job and start gate; children cannot escape before assignment."""
    def __init__(self):
        class BasicLimits(ctypes.Structure):
            _fields_ = [('ProcessTime', ctypes.c_int64), ('JobTime', ctypes.c_int64),
                ('Flags', wintypes.DWORD), ('MinimumWorkingSet', ctypes.c_size_t),
                ('MaximumWorkingSet', ctypes.c_size_t), ('ActiveLimit', wintypes.DWORD),
                ('Affinity', ctypes.c_size_t), ('Priority', wintypes.DWORD), ('Scheduling', wintypes.DWORD)]

        class ExtendedLimits(ctypes.Structure):
            _fields_ = [('Basic', BasicLimits), ('IoCounters', ctypes.c_uint64*6),
                ('ProcessMemory', ctypes.c_size_t), ('JobMemory', ctypes.c_size_t),
                ('PeakProcessMemory', ctypes.c_size_t), ('PeakJobMemory', ctypes.c_size_t)]

        class Accounting(ctypes.Structure):
            _fields_ = [('Times', ctypes.c_int64*4), ('PageFaults', wintypes.DWORD),
                ('Total', wintypes.DWORD), ('Active', wintypes.DWORD), ('Terminated', wintypes.DWORD)]

        self.accounting_type = Accounting
        self.kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        signatures = {
            'CreateJobObjectW': ([ctypes.c_void_p, wintypes.LPCWSTR], wintypes.HANDLE),
            'SetInformationJobObject': ([wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD], wintypes.BOOL),
            'QueryInformationJobObject': ([wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p], wintypes.BOOL),
            'CreateEventW': ([ctypes.c_void_p, wintypes.BOOL, wintypes.BOOL, wintypes.LPCWSTR], wintypes.HANDLE),
            'SetEvent': ([wintypes.HANDLE], wintypes.BOOL),
            'OpenProcess': ([wintypes.DWORD, wintypes.BOOL, wintypes.DWORD], wintypes.HANDLE),
            'AssignProcessToJobObject': ([wintypes.HANDLE, wintypes.HANDLE], wintypes.BOOL),
            'TerminateJobObject': ([wintypes.HANDLE, wintypes.UINT], wintypes.BOOL),
            'CreateFileW': ([wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                             wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE], wintypes.HANDLE),
            'CloseHandle': ([wintypes.HANDLE], wintypes.BOOL)}
        for name, (arguments, result) in signatures.items():
            function = getattr(self.kernel, name)
            function.argtypes, function.restype = arguments, result
        self.job = self.event = None
        self.event_name = 'Local\\IPR-installer-' + uuid.uuid4().hex
        try:
            self.job = self.check(self.kernel.CreateJobObjectW(None, None))
            limits = ExtendedLimits()
            limits.Basic.Flags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
            self.check(self.kernel.SetInformationJobObject(self.job, 9, ctypes.byref(limits), ctypes.sizeof(limits)))
            self.event = self.check(self.kernel.CreateEventW(None, True, False, self.event_name))
        except BaseException:
            self.close()
            raise

    @staticmethod
    def check(result):
        if not result:
            raise ctypes.WinError(ctypes.get_last_error())
        return result

    def attach_and_start(self, pid):
        handle = self.check(self.kernel.OpenProcess(0x0101, False, pid))  # SET_QUOTA | TERMINATE
        try:
            self.check(self.kernel.AssignProcessToJobObject(self.job, handle))
        finally:
            self.kernel.CloseHandle(handle)
        self.check(self.kernel.SetEvent(self.event))

    def files_released(self, paths):
        for path in paths:
            handle = self.kernel.CreateFileW(str(path), 0x80000000, 0, None, 3, 0x80, None)
            if handle == ctypes.c_void_p(-1).value:
                error = ctypes.get_last_error()
                if error == 2:  # A failing launch may not have created its log.
                    continue
                if error in (32, 33):  # Sharing/lock violation, never ignore it.
                    return False
                raise ctypes.WinError(error)
            self.kernel.CloseHandle(handle)
        return True

    def wait_empty(self, timeout, completion_files=()):
        deadline = time.monotonic() + timeout
        while True:
            accounting = self.accounting_type()
            self.check(self.kernel.QueryInformationJobObject(self.job, 1, ctypes.byref(accounting), ctypes.sizeof(accounting), None))
            if not accounting.Active and self.files_released(completion_files):
                return
            if time.monotonic() >= deadline:
                raise subprocess.TimeoutExpired('Windows installer process tree', timeout)
            time.sleep(min(0.05, max(0, deadline-time.monotonic())))

    def stop(self, completion_files=()):
        self.check(self.kernel.TerminateJobObject(self.job, 1))
        self.wait_empty(15, completion_files)

    def close(self):
        for name in ('event', 'job'):
            handle = getattr(self, name)
            if handle:
                self.kernel.CloseHandle(handle)
                setattr(self, name, None)

    def __enter__(self):
        return self

    def __exit__(self, *exception):
        self.close()


def run_process_tree(command, timeout=120, completion_files=()):
    """Wait for the maintenance tool's relaunched child as well as its original launcher.

    Arguments are environment data, not interpolated PowerShell code. A start
    gate keeps the launcher idle until its kill-on-close job owns it. The job
    joins or terminates even orphaned descendants before temporary cleanup.
    """
    if os.name != 'nt':
        raise RuntimeError('Process-tree waiting requires Windows')
    shell = shutil.which('powershell.exe')
    if not shell:
        raise FileNotFoundError('Windows PowerShell is required for the installer smoke')
    env = os.environ.copy()
    env['IPR_SMOKE_EXECUTABLE'] = str(command[0])
    env['IPR_SMOKE_ARGUMENTS'] = subprocess.list2cmdline(list(map(str, command[1:])))
    script = ("$ErrorActionPreference = 'Stop'; "
              "$gate = [System.Threading.EventWaitHandle]::OpenExisting($env:IPR_SMOKE_START_GATE); "
              "try { if (-not $gate.WaitOne(30000)) { throw 'Installer start gate timed out' } } "
              "finally { $gate.Dispose() }; "
              "$info = New-Object System.Diagnostics.ProcessStartInfo; "
              "$info.FileName = $env:IPR_SMOKE_EXECUTABLE; "
              "$info.Arguments = $env:IPR_SMOKE_ARGUMENTS; "
              "$info.UseShellExecute = $false; $info.CreateNoWindow = $true; "
              "$child = [System.Diagnostics.Process]::Start($info); "
              "try { $child.WaitForExit(); exit $child.ExitCode } finally { $child.Dispose() }")
    # CREATE_NO_WINDOW: this helper never opens an interactive shell window.
    with _WindowsProcessJob() as job:
        env['IPR_SMOKE_START_GATE'] = job.event_name
        with subprocess.Popen([shell, '-NoProfile', '-NonInteractive', '-Command', script],
                              env=env, creationflags=0x08000000) as process:
            deadline = time.monotonic() + timeout
            try:
                job.attach_and_start(process.pid)
                code = process.wait(timeout=max(0, deadline-time.monotonic()))
                job.wait_empty(max(0, deadline-time.monotonic()), completion_files)
            except BaseException:
                try:
                    job.stop(completion_files)
                finally:
                    if process.poll() is None:
                        process.kill()
                    process.wait(timeout=15)
                raise
    if code:
        raise subprocess.CalledProcessError(code, command)


def registered(winreg):
    """Whether Windows lists an installed IPR for this user, whatever installed it."""
    base = 'Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall'
    try:
        root = winreg.OpenKey(winreg.HKEY_CURRENT_USER, base)
    except FileNotFoundError:
        return False
    with root:
        for index in range(winreg.QueryInfoKey(root)[0]):
            with winreg.OpenKey(root, winreg.EnumKey(root, index)) as entry:
                try:
                    name = winreg.QueryValueEx(entry, 'DisplayName')[0]
                except FileNotFoundError:
                    continue
                if name.startswith('IPR'):
                    return True
    return False


def installed_components(destination):
    """The component names the maintenance tool recorded in components.xml."""
    import xml.etree.ElementTree as ElementTree
    tree = ElementTree.parse(destination / 'components.xml')
    return {element.text for element in tree.getroot().iter('Name') if element.text}


def exercise_installer(binary, repository, work, components):
    """Disposable GitHub-hosted Windows runner only, never the developer's PC."""
    if os.name != 'nt' or os.environ.get('GITHUB_ACTIONS') != 'true' or os.environ.get('RUNNER_ENVIRONMENT') != 'github-hosted':
        raise RuntimeError('Installation smoke test requires a disposable GitHub-hosted Windows runner')
    import winreg
    if registered(winreg):
        raise RuntimeError('Refusing to replace an existing IPR installation during smoke test')
    destination = work / 'installed'
    tool = destination / 'maintenancetool.exe'
    common = ['--accept-licenses', '--default-answer', '--confirm-command']
    local = ['--set-temp-repository', repository.as_uri()]
    by_id = {component.id: component for component in components}

    def run(program, *arguments, log):
        with (work / log).open('w', encoding='utf8') as stream:
            subprocess.run([str(program), '--verbose', *map(str, arguments)], check=True, timeout=600,
                           stdout=stream, stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)

    def present(identifier):
        return all((destination / name).is_file() for name in by_id[identifier].files)

    def absent(identifier):
        return not any((destination / name).exists() for name in by_id[identifier].files)

    sibling = work / 'outside.keep'
    sibling.write_bytes(b'not the installer\'s')
    try:
        run(binary, '--root', destination, *common, 'install', log='install.log')
        chosen = installed_components(destination)
        for component in components:
            if component.leaf and component.files and component.default != present(component.id):
                raise RuntimeError(f'Default selection wrong for {component.id}')
            if component.leaf and component.default and component.id not in chosen:
                raise RuntimeError(f'{component.id} missing from components.xml')
        if (destination / 'bin/config/ipr-ui.ini').exists():
            raise RuntimeError('Installed application must not use the portable preferences file')
        from ci import smoke, runtime_environment
        smoke(destination, 'standalone', runtime_environment())

        # Taken away, then brought back from the repository: the maintenance tool's own work.
        if 'ipr.ai.segmentation' in by_id:
            run(tool, *local, *common, 'remove', 'ipr.ai.segmentation', log='remove.log')
            if not absent('ipr.ai.segmentation') or 'ipr.ai.segmentation' in installed_components(destination):
                raise RuntimeError('Removing a component left its files')
            if not present('ipr.ai.denoise'):
                raise RuntimeError('Removing a component touched another one')
        lenses = next(c.id for c in components if '.lensfun.' in c.id and c.files)
        run(tool, *local, *common, 'install', lenses, log='add.log')
        if not present(lenses) or lenses not in installed_components(destination):
            raise RuntimeError('Adding a component from the repository failed')
        smoke(destination, 'standalone', runtime_environment())
    finally:
        if tool.is_file():
            log = work / 'purge.log'
            run_process_tree([str(tool), *common, 'purge'], timeout=300, completion_files=(log,))
    if (destination / 'bin/appIPR.exe').exists() or (destination.exists() and any(destination.iterdir())):
        raise RuntimeError('Uninstalling left files in the installation folder')
    if registered(winreg):
        raise RuntimeError('Uninstalling left the Windows uninstall entry')
    if sibling.read_bytes() != b'not the installer\'s':
        raise RuntimeError('Uninstalling touched a file outside the installation folder')
    print('Installer install/remove/add/startup/uninstall smoke passed', flush=True)


def build_installer(stage, output, label, ifw=None, verify_only=False, exercise_install=False,
                    qt_root=None, lensfun=None, repository=None, repository_url=None):
    """The offline installer; with repository, also the update repository the maintenance tool reads."""
    if os.environ.get('GITHUB_ACTIONS') == 'true' and not verify_only:
        from delivery_policy import verify_publication_environment
        verify_publication_environment()
    stage, output = Path(stage).resolve(), Path(output).resolve()
    manifest = installed_manifest(stage, label)
    tools = find_ifw(ifw)
    name = 'IPR-' + label + '-windows-x64-setup'
    artifact = output / (name + '.exe')
    # The component repository, published with the release for the site to serve (#89).
    archive = output / ('IPR-' + label + '-windows-x64-repository.zip')
    if any(path.exists() for path in (artifact, artifact.with_name(artifact.name + '.sha256'),
                                      archive, archive.with_name(archive.name + '.sha256'))):
        raise FileExistsError('Installer output already exists')
    if repository and Path(repository).exists():
        raise FileExistsError('Repository output already exists')
    output.mkdir(parents=True, exist_ok=True)
    release = lensfun_release()
    # Temporary compilation for validation never publishes a downloadable EXE.
    with tempfile.TemporaryDirectory(prefix='ipr-installer-') as temporary:
        work = Path(temporary)
        files = fetch_lensfun(Path(lensfun) if lensfun else work / 'lensfun', release)
        config, packages, components = write_tree(work / 'tree', stage, label, manifest, files, release, qt_root,
                                                repository_url)
        built = work / artifact.name
        subprocess.run([str(tools / 'binarycreator.exe'), '--offline-only', '-c', str(config / 'config.xml'),
                        '-p', str(packages), str(built)], check=True, timeout=1800)
        built_repository = work / 'repository'
        subprocess.run([str(tools / 'repogen.exe'), '-p', str(packages), str(built_repository)],
                       check=True, timeout=1800)
        if not built.is_file() or not (built_repository / 'Updates.xml').is_file():
            raise RuntimeError('The Qt Installer Framework did not produce the installer and its repository')
        if exercise_install:
            try:
                exercise_installer(built, built_repository, work, components)
            finally:
                logs = ROOT / 'ci-logs/windows-installer'
                logs.mkdir(parents=True, exist_ok=True)
                for log in work.glob('*.log'):
                    shutil.copy2(log, logs / log.name)
        if not verify_only:
            # Exclusive creation protects existing outputs even after a concurrent build.
            with artifact.open('xb') as destination, built.open('rb') as source:
                shutil.copyfileobj(source, destination)
            from ci import write_checksum
            write_checksum(artifact)
            with zipfile.ZipFile(archive, 'x', zipfile.ZIP_DEFLATED) as stream:
                for path in sorted(built_repository.rglob('*')):
                    if path.is_file():
                        stream.write(path, path.relative_to(built_repository).as_posix())
            write_checksum(archive)
            if repository:
                shutil.copytree(built_repository, repository)
    return None if verify_only else artifact


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, default=ROOT / 'dist')
    parser.add_argument('--version', required=True)
    parser.add_argument('--ifw', type=Path, help='Folder of binarycreator and repogen (default: IPR_IFW, PATH)')
    parser.add_argument('--qt-root', type=Path, default=os.environ.get('QT_ROOT_DIR'))
    parser.add_argument('--lensfun', type=Path, help='Folder of the pinned Lensfun files (default: downloaded)')
    parser.add_argument('--repository', type=Path, help='Also write the update repository there')
    parser.add_argument('--repository-url', help='Repository the maintenance tool reads, for a trial build '
                        '(default: the one in components.json)')
    parser.add_argument('--verify-only', action='store_true')
    args = parser.parse_args()
    if os.name != 'nt':
        parser.error('Installer compilation requires Windows')
    print(build_installer(args.stage, args.output_dir, args.version, args.ifw, args.verify_only,
                          qt_root=args.qt_root, lensfun=args.lensfun, repository=args.repository,
                          repository_url=args.repository_url))


if __name__ == '__main__':
    main()
