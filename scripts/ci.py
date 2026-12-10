"""Native CI build/tests and public deployment for Windows, Linux and macOS."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
from datetime import datetime, timezone

ROOT = Path(__file__).resolve().parents[1]
VERSION = re.compile(r"v?(\d+)\.(\d+)\.(\d+)(?:-(alpha|beta))?(?:\+[A-Za-z0-9.-]+)?\Z")


def load_test_plan(path):
    if path is None:
        return None  # Delivery/manual runner defaults to the complete suite.
    plan = json.loads(path.read_text(encoding='utf8'))
    rules = json.loads((ROOT / 'scripts/test-rules.json').read_text(encoding='utf8'))
    if not isinstance(plan, dict) or plan.get('schema') != 1 or type(plan.get('full')) is not bool:
        raise ValueError('Invalid CI test plan')
    for key, allowed in [('tests', rules['targets']), ('python', rules['python_suites'])]:
        values = plan.get(key)
        if not isinstance(values, list) or any(not isinstance(v, str) or v not in allowed for v in values):
            raise ValueError('Unknown selection in CI plan: ' + key)
    expected = sorted({rules['targets'][test] for test in plan['tests']})
    if plan.get('targets') != expected:
        raise ValueError('CI build targets do not match selected tests')
    return plan


def run_python_tests(plan, env):
    rules = json.loads((ROOT / 'scripts/test-rules.json').read_text(encoding='utf8'))
    patterns = ['test_*.py'] if plan is None or plan['full'] else [rules['python_suites'][s] for s in plan['python']]
    for pattern in patterns:
        if not list((ROOT / 'tests').glob(pattern)):
            raise ValueError('Python test suite missing: ' + pattern)
        run([sys.executable, '-m', 'unittest', 'discover', '-s', 'tests', '-p', pattern], cwd=ROOT, env=env)


def run_native_tests(build, test_dir, plan, env):
    if plan is not None and not plan['full'] and not plan['tests']:
        return
    command = ['ctest', '--test-dir', build, '-C', 'Release', '--output-on-failure',
               '--no-tests=error', '--timeout', '180', '--output-junit', test_dir / 'ctest.xml']
    if plan is not None and not plan['full']:
        registered = json.loads(subprocess.check_output(
            ['ctest', '--test-dir', str(build), '-C', 'Release', '--show-only=json-v1'], env=env, text=True))
        names = {test['name'] for test in registered['tests']}
        missing = set(plan['tests']) - names
        if missing:
            raise ValueError('Selected CTest tests missing: ' + ', '.join(sorted(missing)))
        command += ['-R', '^(' + '|'.join(re.escape(test) for test in plan['tests']) + ')$']
    run(command, cwd=ROOT, env=env)


def run(command, **kwargs):
    print('+', ' '.join(map(str, command)), flush=True)
    return subprocess.run(list(map(str, command)), check=True, **kwargs)


def digest(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def write_checksum(path, exclusive=False):
    """Writes PATH.sha256 as sha256sum writes it, with a LF on every platform, and returns its path.

    exclusive: never replace an existing file."""
    path = Path(path)
    checksum = path.with_name(path.name + '.sha256')
    with checksum.open('x' if exclusive else 'w', encoding='ascii', newline='\n') as stream:
        stream.write(digest(path) + '  ' + path.name + '\n')
    return checksum


def release_version(label):
    match = VERSION.fullmatch(label)
    if not match:
        raise ValueError('Expected v0.1.X-alpha, v0.Y.X-beta or v1.Y.X (optional +build)')
    major, minor, patch = map(int, match.group(1, 2, 3))
    phase = match.group(4)
    if not ((major == 0 and minor == 1 and phase == 'alpha') or
            (major == 0 and minor >= 2 and phase == 'beta') or
            (major >= 1 and phase is None)):
        raise ValueError('Version is incompatible with IPR alpha/beta/stable rules')
    return label.removeprefix('v'), f'{major}.{minor}.{patch}'


def cache(build):
    result = {}
    for line in (build / 'CMakeCache.txt').read_text(encoding='utf8').splitlines():
        if not line.startswith(('#', '//')) and ':' in line and '=' in line:
            key, value = line.split('=', 1)
            result[key.split(':', 1)[0]] = value
    return result


def runtime_environment(qt_root=None, runtime_dirs=()):
    env = os.environ.copy()
    directories = [str(Path(directory).resolve()) for directory in runtime_dirs]
    if qt_root:
        qt_root = Path(qt_root)
        directories.insert(0, str(qt_root / 'bin'))
        if (qt_root / 'plugins').is_dir(): env['QT_PLUGIN_PATH'] = str(qt_root / 'plugins')
        if (qt_root / 'qml').is_dir(): env['QML_IMPORT_PATH'] = str(qt_root / 'qml')
    env['PATH'] = os.pathsep.join(directories + [env.get('PATH', '')])
    env.update(QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software',
               QT_QUICK_CONTROLS_STYLE='Basic')
    return env


def smoke(stage, mode, env):
    if platform.system() == 'Darwin':
        binary = stage / 'appIPR.app/Contents/MacOS/appIPR'
    else:
        binary = stage / 'bin' / ('appIPR.exe' if os.name == 'nt' else 'appIPR')
    child = env.copy()
    for key in ('IPR_RAW_NORMALIZATION_MANIFEST', 'IPR_ADOBE_CAMERARAW_DIR'):
        child.pop(key, None)
    if mode == 'standalone':
        for key in ('QT_PLUGIN_PATH', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH',
                    'QT_ROOT_DIR', 'CMAKE_PREFIX_PATH', 'DYLD_LIBRARY_PATH', 'DYLD_FRAMEWORK_PATH'):
            child.pop(key, None)
        if os.name == 'nt':
            system = Path(child.get('SystemRoot', 'C:/Windows'))
            child['PATH'] = os.pathsep.join(map(str, [system / 'System32', system]))
        else:
            child['PATH'] = '/usr/bin:/bin'
            child['LD_LIBRARY_PATH'] = str(stage / 'lib') if platform.system() == 'Linux' else ''
    try:
        with tempfile.TemporaryDirectory(prefix='ipr-package-smoke-') as directory:
            completed = run([binary, '--smoke-test'], cwd=directory, env=child,
                            capture_output=True, text=True, timeout=45)
    except subprocess.CalledProcessError as error:
        raise RuntimeError(f'Package startup failed (exit {error.returncode}): '
                           + (error.stdout or '') + (error.stderr or '')) from error
    output = completed.stdout + completed.stderr
    if re.search(r'failed to load|is not installed|Type .* unavailable|ReferenceError|Error:', output, re.I):
        raise RuntimeError('QML/runtime smoke errors: ' + output)
    print(output, flush=True)
    return {'startup': 'passed', 'platform': 'offscreen', 'cwd': 'outside repository',
            'developer_search_paths_removed': mode == 'standalone',
            'scope': 'QML startup only, not hardware/GPU/RAW/clean-machine certification'}


def own_profile(path):
    """One of IPR's own base styles, as the repository holds it (scripts/build_ipr_profiles.py)."""
    source = ROOT / 'profiles/dcp' / path.name
    return ' IPR ' in path.name and source.is_file() and source.read_bytes() == path.read_bytes()


def assert_public(stage):
    private = [str(p) for p in stage.rglob('*') if p.suffix.lower() in ('.dcp', '.lcp', '.cr2', '.cr3') and not own_profile(p)]
    audited = ROOT / 'config/raw-normalization.json'
    private += [str(p) for p in stage.rglob('raw-normalization.json')
                if not audited.is_file() or p.read_bytes() != audited.read_bytes()]
    if private: raise ValueError('Private profiles/calibration in public package: ' + ', '.join(private))


def pe_imports(path):
    """The DLL names a Windows binary imports, delay-loaded ones included, in lower case;
    empty for a file that is not a PE image."""
    data = Path(path).read_bytes()
    if len(data) < 0x40 or data[:2] != b'MZ': return []
    header = struct.unpack_from('<I', data, 0x3c)[0]
    if data[header:header + 4] != b'PE\0\0': return []
    sections, optional_size = struct.unpack_from('<H', data, header + 6)[0], struct.unpack_from('<H', data, header + 20)[0]
    optional = header + 24
    directories = optional + (112 if struct.unpack_from('<H', data, optional)[0] == 0x20b else 96)
    table = optional + optional_size
    spans = [struct.unpack_from('<IIII', data, table + 40 * i + 8) for i in range(sections)]

    def offset(rva):
        for size, address, _, raw in spans:
            if address <= rva < address + max(size, 1): return rva - address + raw
        raise ValueError(f'{Path(path).name}: import table outside its sections')

    names = []
    for index, name_field, step in ((1, 12, 20), (13, 4, 32)):   # imports, delay-load imports
        rva = struct.unpack_from('<I', data, directories + 8 * index)[0]
        if not rva: continue
        entry = offset(rva)
        while name_rva := struct.unpack_from('<I', data, entry + name_field)[0]:
            start = offset(name_rva)
            names.append(data[start:data.index(b'\0', start)].decode('ascii').lower())
            entry += step
    return names


# The Visual C++ runtime: not part of Windows, so a standalone package carries what it imports.
VC_RUNTIME = re.compile(r'^(msvcp140[a-z0-9_]*|vcruntime140[a-z0-9_]*|concrt140|vccorlib140|vcomp140)\.dll$')
DEBUG_RUNTIME = re.compile(r'^(msvcp140d[a-z0-9_]*|vcruntime140[a-z0-9_]*d|vcruntime140d[a-z0-9_]*|ucrtbased|concrt140d|vcomp140d)\.dll$')


def assert_windows_runtime(stage):
    """Every Visual C++ runtime DLL a shipped binary imports sits in bin/, beside appIPR.exe,
    where the loader looks first; a debug runtime, which may not be redistributed, is refused."""
    bin_dir = stage / 'bin'
    shipped = {p.name.lower() for p in bin_dir.glob('*.dll')}
    missing, debug = set(), set()
    for binary in sorted(p for p in stage.rglob('*') if p.suffix.lower() in ('.exe', '.dll')):
        for name in pe_imports(binary):
            if DEBUG_RUNTIME.match(name): debug.add(f'{binary.name} -> {name}')
            elif VC_RUNTIME.match(name) and name not in shipped: missing.add(f'{binary.name} -> {name}')
    if debug: raise ValueError('Debug Visual C++ runtime imported: ' + ', '.join(sorted(debug)))
    if missing: raise ValueError('Visual C++ runtime missing from bin/: ' + ', '.join(sorted(missing)))


def shipped_name(name):
    """A file name without its folder, case or shared-library version: Qt6Core.dll and
    libQt6Core.so.6.8.3 compare as the package and the SBOM write them."""
    base = Path(name).name.lower()
    return base[:base.index('.so') + 3] if '.so.' in base else base


# Documents with no file of their own, holding the attributions of another repository's files.
QT_COMPANION_SBOM = {'qtpdf': ('qtwebengine-chromium-pdf',)}


def qt_notices(stage, sbom, destination):
    """Copy the SPDX documents of the Qt repositories whose files the package ships, with a
    readable list of their components, licences and copyrights. Returns the copied documents."""
    if not sbom.is_dir(): return []
    # Libraries and plugins only: qmldir and other shared names would match unrelated modules.
    shipped = {shipped_name(p.name) for p in stage.rglob('*') if p.is_file()}
    shipped = {name for name in shipped if name.endswith(('.dll', '.so', '.dylib'))}
    documents = {}
    for path in sorted(sbom.glob('*.spdx.json')):
        document = json.loads(path.read_text(encoding='utf8'))
        documents[path.name.rsplit('-', 1)[0]] = (path, document)
    chosen = [name for name, (_, document) in documents.items()
              if any(shipped_name(f.get('fileName', '')) in shipped for f in document.get('files', []))]
    for name in list(chosen):
        chosen += [c for c in QT_COMPANION_SBOM.get(name, ()) if c in documents and c not in chosen]
    if not chosen: return []
    destination.mkdir(parents=True, exist_ok=True)
    lines = ['Qt components shipped with IPR, from the SPDX documents (SBOM) of the Qt build.',
             'Qt itself is used under the LGPL-3.0 option (LGPL-3.0.txt and GPL-3.0.txt beside this folder).',
             'Licence texts named by their SPDX identifier: https://spdx.org/licenses/', '']
    for name in chosen:
        path, document = documents[name]
        shutil.copy2(path, destination / path.name)
        lines += ['== ' + document.get('name', name), '']
        for item in document.get('packages', []):
            licence = item.get('licenseConcluded') or item.get('licenseDeclared') or 'NOASSERTION'
            if 'Qt-GPL-exception' in licence: continue  # moc, rcc and the other build tools
            lines += [item.get('name', '?') + ' ' + item.get('versionInfo', ''), '  Licence: ' + licence]
            copyright_text = (item.get('copyrightText') or '').strip()
            if copyright_text and copyright_text != 'NOASSERTION':
                lines += ['  ' + line for line in copyright_text.splitlines()]
            lines.append('')
        for extracted in document.get('hasExtractedLicensingInfos', []):
            lines += ['-- ' + extracted.get('licenseId', ''), extracted.get('extractedText', ''), '']
    (destination / 'THIRD-PARTY-NOTICES.txt').write_text('\n'.join(lines), encoding='utf8', newline='\n')
    return chosen


def platform_name():
    machine = platform.machine().lower()
    arch = {'amd64': 'x64', 'x86_64': 'x64', 'aarch64': 'arm64'}.get(machine, machine)
    name = platform.system().lower()
    if name == 'linux':
        release = platform.freedesktop_os_release()
        name = release.get('ID', 'linux') + '-' + release.get('VERSION_ID', 'rolling')
    return name + '-' + arch


def otool_names(flag, binary):
    """Install names `otool -D` (the binary's id) or `otool -L` (its dependencies) prints,
    once each. A universal binary gets a header line per architecture, `path (architecture
    arm64):`, which names the file itself, not a library: headers end with a colon."""
    names = []
    for line in subprocess.check_output(['otool', flag, str(binary)], text=True).splitlines():
        name = line.strip().split(' (', 1)[0]
        if line.rstrip().endswith(':') or not name or name in names:
            continue
        names.append(name)
    return names


def rewrite_homebrew(binary):
    for old in otool_names('-L', binary):
        new = re.sub(r'/Cellar/([^/]+)/[^/]+/', r'/opt/\1/', old)
        if new != old:
            if not Path(new).exists(): raise ValueError('Missing Homebrew opt dependency: ' + new)
            run(['install_name_tool', '-change', old, new, binary])


def unexplained_deploy_errors(output, explained):
    """macdeployqt ERROR lines, except missing files in `explained`."""
    unexplained = []
    for line in output.splitlines():
        if 'ERROR:' not in line:
            continue
        missing = re.search(r'ERROR: no file at "([^"]+)"', line)
        if not missing or missing.group(1) not in explained:
            unexplained.append(line.strip())
    return unexplained


def macos_dependencies(binaries):
    """Install names the binaries link to (otool -L)."""
    names = set()
    for binary in binaries:
        names.update(otool_names('-L', binary))
    return names


def deploy_macos(stage, env):
    bundle = stage / 'appIPR.app'
    qt_root = Path(env['QT_ROOT_DIR'])
    # The headless platform, as on Windows and Linux: macdeployqt deploys cocoa
    # only, the package's smoke test and command-line runs need offscreen.
    platforms = bundle / 'Contents/PlugIns/platforms'
    platforms.mkdir(parents=True, exist_ok=True)
    shutil.copy2(qt_root / 'plugins/platforms/libqoffscreen.dylib', platforms)
    extra = ['-executable=appIPR.app/Contents/PlugIns/platforms/libqoffscreen.dylib']
    # One deployment pass, from the bundle's parent. Scan only project imports;
    # deploying the whole Homebrew Qt tree pulled unrelated missing frameworks.
    # The generator is in development archives only (production: IPR_BUILD_TOOLS=OFF).
    if (bundle / 'Contents/MacOS/iprGenerateTests').is_file():
        extra.append('-executable=appIPR.app/Contents/MacOS/iprGenerateTests')
    # Libraries reached through @rpath (libwebp's libsharpyuv...) are looked up in
    # Qt's lib folder, then in Homebrew's.
    brew = shutil.which('brew')
    library_dirs = [qt_root / 'lib']
    if brew:
        library_dirs.append(Path(subprocess.check_output([brew, '--prefix'], text=True).strip()) / 'lib')
    completed = run([qt_root / 'bin/macdeployqt', 'appIPR.app', *extra,
                     '-qmldir=' + str(ROOT / 'src/qml'),
                     *('-libpath=' + str(path) for path in library_dirs), '-always-overwrite'],
                    cwd=stage, env=env, capture_output=True, text=True)
    output = completed.stdout + completed.stderr
    print(output, flush=True)
    # macdeployqt copies QML modules whole: QtQuick's LocalStorage brings QtSql,
    # hence every SQL driver, some linked to databases absent from the machine.
    # IPR uses no SQL driver: only their missing dependencies are tolerated, and
    # the drivers are removed before the portability check.
    drivers = bundle / 'Contents/PlugIns/sqldrivers'
    unused = sorted(drivers.glob('*.dylib')) if drivers.is_dir() else []
    unexplained = unexplained_deploy_errors(output, macos_dependencies(unused))
    if unexplained:
        raise RuntimeError('macdeployqt reported unresolved dependencies: ' + '; '.join(unexplained))
    if drivers.is_dir():
        shutil.rmtree(drivers)
    bundle_rpath_libraries(bundle, library_dirs)
    relocate_bundled_references(bundle)
    with (bundle / 'Contents/Info.plist').open('rb') as stream:
        executable = plistlib.load(stream)['CFBundleExecutable']
    if not (bundle / 'Contents/MacOS' / executable).is_file():
        raise ValueError('Bundle executable missing: ' + executable)
    broken = [str(p.relative_to(bundle)) for p in bundle.rglob('*') if p.is_symlink() and not p.exists()]
    if broken:
        raise ValueError('Broken bundle links: ' + ', '.join(broken))


MACHO_MAGIC = {b'\xfe\xed\xfa\xce', b'\xce\xfa\xed\xfe', b'\xfe\xed\xfa\xcf',
               b'\xcf\xfa\xed\xfe', b'\xca\xfe\xba\xbe', b'\xbe\xba\xfe\xca',
               b'\xca\xfe\xba\xbf', b'\xbf\xba\xfe\xca'}


def macho_files(bundle):
    for binary in sorted(bundle.rglob('*')):
        if binary.is_file() and not binary.is_symlink():
            with binary.open('rb') as stream:
                if stream.read(4) in MACHO_MAGIC:
                    yield binary


def external(path):
    return path.startswith('/') and not path.startswith(('/System/Library/', '/usr/lib/'))


def bundled_path(path, frameworks):
    """Path within Contents/Frameworks of the bundle's copy of a library or
    framework binary named by an absolute path, None if the bundle lacks it."""
    parts = Path(path).parts
    for index, part in enumerate(parts):
        if part.endswith('.framework'):
            relative = Path(*parts[index:])
            return relative.as_posix() if (frameworks / relative).is_file() else None
    return parts[-1] if parts and (frameworks / parts[-1]).is_file() else None


def rpath_library(name):
    """Library a `@rpath/...` install name asks for, relative to Contents/Frameworks."""
    return name[len('@rpath/'):] if name.startswith('@rpath/') else None


def bundle_rpath_libraries(bundle, library_dirs):
    """Copies into Contents/Frameworks the plain libraries a bundled binary asks for through
    @rpath and macdeployqt did not deploy (Homebrew's libwebp asks for @rpath/libsharpyuv),
    then theirs, until the bundle is closed. Frameworks are left to macdeployqt; a library
    found in none of `library_dirs` is left for assert_macos_portable to refuse."""
    frameworks = bundle / 'Contents/Frameworks'
    copied = True
    while copied:
        copied = False
        for binary in list(macho_files(bundle)):
            for dependency in otool_names('-L', binary):
                wanted = rpath_library(dependency)
                if not wanted or '/' in wanted or (frameworks / wanted).exists():
                    continue
                source = next((Path(folder) / wanted for folder in library_dirs
                               if (Path(folder) / wanted).is_file()), None)
                if source is None:
                    continue
                frameworks.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source.resolve(), frameworks / wanted)
                (frameworks / wanted).chmod(0o644)
                copied = True


def relocate_bundled_references(bundle):
    """Absolute install names and references to a library or framework the bundle
    carries point to that copy. macdeployqt leaves some behind (a Homebrew library's own
    ids, paths into the staging folder); references to libraries the bundle does not
    carry are left for assert_macos_portable to refuse."""
    frameworks = bundle / 'Contents/Frameworks'
    for binary in macho_files(bundle):
        ids = otool_names('-D', binary)
        own = ids[0] if ids else ''
        target = bundled_path(own, frameworks) if external(own) else None
        if target:
            run(['install_name_tool', '-id', '@executable_path/../Frameworks/' + target, binary])
        for dependency in otool_names('-L', binary):
            target = bundled_path(dependency, frameworks) if dependency != own and external(dependency) else None
            if target:
                run(['install_name_tool', '-change', dependency, '@executable_path/../Frameworks/' + target, binary])


def assert_macos_portable(bundle):
    """Every library a bundled binary links to is the system's or the bundle's own: no
    absolute path outside the system, no @rpath name missing from Contents/Frameworks."""
    frameworks = bundle / 'Contents/Frameworks'
    for binary in macho_files(bundle):
        ids = otool_names('-D', binary)
        own = ids[0] if ids else ''
        for dependency in otool_names('-L', binary):
            if external(dependency):
                raise ValueError(f'Standalone still uses an external library: {binary.name}: {dependency}')
            wanted = rpath_library(dependency)
            if wanted and dependency != own and not (frameworks / wanted).exists():
                raise ValueError(f'Standalone lacks a library it loads: {binary.name}: {dependency}')


def arch_recipe(output, label):
    recipe = output / 'arch-recipe'
    recipe.mkdir(exist_ok=False)
    source = recipe / 'ipr-source.tar'
    run(['git', 'archive', '--format=tar', '--prefix=IPR/', '-o', source, 'HEAD'], cwd=ROOT)
    template = (ROOT / 'packaging/arch/PKGBUILD.in').read_text(encoding='utf8')
    template = template.replace('@VERSION@', label.replace('-', '_').replace('+', '_'))
    template = template.replace('@LABEL@', label).replace('@SHA256@', digest(source))
    template = template.replace('@NUMERIC@', release_version(label)[1])
    (recipe / 'PKGBUILD').write_text(template, encoding='utf8')
    return recipe


def package(build, output, label, mode, env, runtime_dirs, native_format=None, verify_only=False, approval=None, installer=False):
    if installer and (os.name != 'nt' or mode != 'standalone'):
        raise ValueError('Windows installer requires Windows standalone mode')
    if native_format and (mode != 'system' or platform.system() != 'Linux'):
        raise ValueError('Native packages require Linux system mode')
    name = 'IPR-' + label + '-' + platform_name() + '-' + mode
    stage = output / '.staging' / name
    archive = output / (name + ('.zip' if os.name == 'nt' else '.tar.gz'))
    if stage.exists() or archive.exists(): raise FileExistsError('Choose a fresh build/output; package already exists')
    output.mkdir(parents=True, exist_ok=True)
    run(['cmake', '--install', build, '--config', 'Release', '--prefix', stage], cwd=ROOT, env=env)
    if mode == 'standalone':
        if os.name == 'nt':
            if not runtime_dirs: raise ValueError('Windows standalone requires --runtime-dir for third-party DLLs')
            for directory in runtime_dirs:
                for dll in Path(directory).glob('*.dll'):
                    shutil.copy2(dll, stage / 'bin' / dll.name)
        if platform.system() != 'Darwin':
            shutil.copytree(stage / 'share/IPR/config', stage / 'bin/config')
            shutil.copytree(stage / 'share/IPR/profiles', stage / 'bin/profiles')
    if platform.system() == 'Darwin':
        if mode == 'standalone':
            if 'QT_ROOT_DIR' not in env: raise ValueError('macOS standalone requires QT_ROOT_DIR')
            deploy_macos(stage, env)
        else:
            for binary in (stage / 'appIPR.app/Contents/MacOS').iterdir():
                if binary.is_file(): rewrite_homebrew(binary)
    assert_public(stage)
    if os.name == 'nt' and mode == 'standalone':
        assert_windows_runtime(stage)
    licenses = stage / ('appIPR.app/Contents/Resources/licenses' if platform.system() == 'Darwin' else 'share/IPR/licenses')
    for directory in runtime_dirs:
        vcpkg_share = Path(directory).parent / 'share'
        if vcpkg_share.is_dir():
            for notice in vcpkg_share.glob('*/copyright'):
                # vcpkg-cmake and the like are build helpers, never shipped.
                if notice.parent.name.startswith('vcpkg-'): continue
                destination = licenses / ('vcpkg-' + notice.parent.name + '.txt')
                shutil.copy2(notice, destination)
    if mode == 'standalone':
        qt_root = env.get('QT_ROOT_DIR')
        documents = qt_notices(stage, Path(qt_root) / 'sbom', licenses / 'Qt') if qt_root else []
        if not documents and platform.system() != 'Darwin':
            raise ValueError('A standalone package ships Qt: QT_ROOT_DIR must hold the SBOM of its modules')
        if platform.system() == 'Linux':
            for folder in Path('/usr/share/doc').glob('*'):
                if folder.name.startswith(('libraw', 'libtiff', 'libjpeg', 'libpng', 'libwebp', 'zlib')):
                    if (folder / 'copyright').exists():
                        shutil.copy2(folder / 'copyright', licenses / (folder.name + '.txt'))
    if platform.system() == 'Darwin':
        if mode == 'standalone':
            assert_macos_portable(stage / 'appIPR.app')
        run(['codesign', '--force', '--deep', '--sign', '-', stage / 'appIPR.app'])
        run(['codesign', '--verify', '--deep', '--strict', stage / 'appIPR.app'])
    check = smoke(stage, mode, env)
    files = [{'path': p.relative_to(stage).as_posix(), 'bytes': p.stat().st_size, 'sha256': digest(p)}
             for p in sorted(stage.rglob('*')) if p.is_file()]
    commit = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip()
    dirty = bool(subprocess.check_output(['git', 'status', '--porcelain', '--untracked-files=no'], cwd=ROOT, text=True))
    manifest = {'schema_version': 1, 'created_at_utc': datetime.now(timezone.utc).isoformat(),
                'version': label, 'commit': commit, 'mode': mode, 'platform': platform_name(),
                'downloadable_archive_requested': not verify_only,
                'github_delivery_approval': approval,
                'source_dirty': dirty,
                'private_profiles': False, 'signed_release': False, 'smoke': check,
                'build_dependencies': {k: v for k, v in cache(build).items()
                    if k in ('Qt6_DIR', 'LIBRAW_LIBRARY', 'TIFF_LIBRARY_RELEASE', 'CMAKE_CXX_COMPILER')},
                'files': files}
    (stage / 'package-manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf8')
    installer_path = None
    if installer:
        from windows_installer import build_installer
        installer_path = build_installer(stage, output, label, verify_only=verify_only,
                                        exercise_install=os.environ.get('GITHUB_ACTIONS') == 'true')
    if verify_only:
        print('Packaging verification passed; no downloadable archive created.', flush=True)
        return
    if os.name == 'nt':
        shutil.make_archive(str(archive.with_suffix('')), 'zip', root_dir=stage.parent, base_dir=stage.name)
    else:
        with tarfile.open(archive, 'w:gz') as stream: stream.add(stage, arcname=name)
    packages = [archive] + ([installer_path] if installer_path else [])
    if native_format in ('deb', 'rpm'):
        if mode != 'system' or platform.system() != 'Linux': raise ValueError('Native packages require Linux system mode')
        before = set(output.iterdir())
        run(['cpack', '--config', build / 'CPackConfig.cmake', '-G', native_format.upper(), '-B', output], cwd=ROOT, env=env)
        packages += sorted(p for p in set(output.iterdir()) - before if p.suffix in ('.deb', '.rpm'))
        if len(packages) == 1: raise RuntimeError('CPack produced no native package')
    elif native_format == 'arch':
        recipe = arch_recipe(output, label)
        if os.environ.get('GITHUB_OUTPUT'):
            with open(os.environ['GITHUB_OUTPUT'], 'a', encoding='utf8') as stream:
                stream.write('arch_recipe=' + str(recipe) + '\n')
    for path in packages:
        write_checksum(path)
    print('Package:', archive, flush=True)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--action', choices=('build', 'test', 'python', 'package', 'all'), default='all')
    parser.add_argument('--test-plan', type=Path, help='Scope produced by ci_scope.py; omitted means full tests')
    parser.add_argument('--verify-package-only', action='store_true',
                        help='Exercise deployment/smoke but create no archive; for CI packaging tests')
    parser.add_argument('--mode', choices=('system', 'standalone'), default='system')
    parser.add_argument('--profile', choices=('ci', 'production'), default='ci',
                        help='production: no tests and no analysis tools, as published on main')
    parser.add_argument('--build-dir', type=Path, default=ROOT / 'build-ci')
    parser.add_argument('--output-dir', type=Path, default=ROOT / 'dist')
    parser.add_argument('--version', default='0.1.0-alpha')
    parser.add_argument('--qt-root', type=Path, default=os.environ.get('QT_ROOT_DIR'))
    parser.add_argument('--runtime-dir', type=Path, action='append', default=[])
    parser.add_argument('--neural-sdk-dir', type=Path,
                        help='Verified Windows x64 SDK directory prepared by scripts/neural_assets.py runtime')
    parser.add_argument('--neural-model', type=Path,
                        help='Optional ONNX model; requires --neural-sdk-dir and matching manifest SHA-256')
    parser.add_argument('--cmake-arg', action='append', default=[])
    parser.add_argument('--native', choices=('deb', 'rpm', 'arch'))
    parser.add_argument('--windows-installer', action='store_true',
                        help='Compile an Inno Setup installer as well as the Windows standalone ZIP')
    parser.add_argument('--jobs', type=int, default=2)
    args = parser.parse_args(argv)
    if bool(args.neural_sdk_dir) != bool(args.neural_model):
        parser.error('--neural-sdk-dir and --neural-model must be provided together')
    if args.neural_sdk_dir:
        sdk = args.neural_sdk_dir.resolve()
        runtime_spec = json.loads((ROOT / 'packaging/neural-runtime.json').read_text(encoding='utf-8'))
        packages = {item['id']: sdk / item['directory'] for item in runtime_spec['packages']}
        ort = packages['Microsoft.ML.OnnxRuntime.DirectML']
        dml = packages['Microsoft.AI.DirectML']
        args.cmake_arg += ['-DIPR_ENABLE_ONNX_RUNTIME=ON',
                           '-DIPR_ONNXRUNTIME_ROOT=' + str(ort),
                           '-DIPR_DIRECTML_ROOT=' + str(dml),
                           '-DIPR_NEURAL_MODEL=' + str(args.neural_model.resolve())]
        args.runtime_dir += [ort / 'runtimes/win-x64/native', dml / 'bin/x64-win']
    if args.windows_installer and (os.name != 'nt' or args.mode != 'standalone' or args.action not in ('all', 'package')):
        parser.error('--windows-installer requires Windows standalone all/package')
    if args.verify_package_only and (args.native or args.action not in ('all', 'package')):
        parser.error('Packaging verification requires all/package without native distro archives')
    if args.profile == 'production' and (args.action in ('test', 'python') or args.test_plan):
        parser.error('The production profile builds and packages without tests')
    if args.test_plan and args.action in ('all', 'package'):
        parser.error('Delivery packaging may not use a targeted test plan')
    plan = load_test_plan(args.test_plan)
    label, numeric = release_version(args.version)
    if args.jobs < 1: parser.error('--jobs must be positive')
    build = args.build_dir.resolve()
    env = runtime_environment(args.qt_root, args.runtime_dir)
    if args.qt_root: env['QT_ROOT_DIR'] = str(args.qt_root.resolve())
    if args.action in ('build', 'all'):
        testing = 'OFF' if args.profile == 'production' else 'ON'
        command = ['cmake', '-S', ROOT, '-B', build, '-DBUILD_TESTING=' + testing, '-DIPR_BUILD_TOOLS=' + testing,
                   '-DIPR_ENABLE_LIBRAW=ON',
                   '-DCMAKE_BUILD_TYPE=Release', '-DIPR_DEPLOY_MODE=' + args.mode,
                   '-DIPR_RELEASE_LABEL=' + label, '-DIPR_RELEASE_VERSION=' + numeric,
                   '-DCMAKE_INSTALL_LIBDIR=lib', '-DCMAKE_INSTALL_BINDIR=bin', '-DCMAKE_INSTALL_DATADIR=share']
        if args.qt_root: command.append('-DCMAKE_PREFIX_PATH=' + str(args.qt_root))
        if platform.system() == 'Linux': command.append('-DCMAKE_INSTALL_RPATH=$ORIGIN/../lib')
        if not (build / 'CMakeCache.txt').exists():
            command += ['-G', 'Visual Studio 17 2022', '-A', 'x64'] if os.name == 'nt' else ['-G', 'Ninja']
        run(command + args.cmake_arg, cwd=ROOT, env=env)
        command = ['cmake', '--build', build, '--config', 'Release', '-j', args.jobs]
        if plan is not None and not plan['full']:
            if not plan['targets']:
                raise ValueError('A native build requires selected targets')
            command += ['--target'] + plan['targets']
        run(command, cwd=ROOT, env=env)
    testing = args.profile != 'production'
    if args.action in ('test', 'all') and testing:
        test_dir = build / 'test-results'
        test_dir.mkdir(parents=True, exist_ok=True)
        run_native_tests(build, test_dir, plan, env)
    if args.action in ('test', 'python', 'all') and testing:
        # Full native integrations exercise generator/render server -> group
        # analyser on a tiny temporary fixture. Python-only scopes do not use a
        # stale binary.
        if args.action in ('test', 'all') and (plan is None or plan['full']):
            for variable, name in (('IPR_GENERATOR_TEST_BIN', 'iprGenerateTests'),
                                   ('IPR_RENDER_SERVER_BIN', 'iprRenderServer')):
                binary = build / ('Release/' + name + '.exe' if os.name == 'nt' else name)
                if binary.is_file():
                    env[variable] = str(binary)
        run_python_tests(plan, env)
    if args.action in ('package', 'all'):
        state = cache(build)
        if state.get('IPR_DEPLOY_MODE') != args.mode: raise ValueError('Build/package mode mismatch')
        if state.get('IPR_RELEASE_LABEL') != label: raise ValueError('Build/package version mismatch')
        approval = None
        if os.environ.get('GITHUB_ACTIONS') == 'true' and not args.verify_package_only:
            from delivery_policy import verify_publication_environment
            approval = verify_publication_environment()
        package(build, args.output_dir.resolve(), label, args.mode, env, args.runtime_dir,
                args.native, args.verify_package_only, approval, args.windows_installer)
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        print('CI/deployment failed:', error, file=sys.stderr)
        sys.exit(1)
