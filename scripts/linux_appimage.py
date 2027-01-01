"""AppImage of the Linux standalone package: one file that runs IPR without installing it.

The AppDir is a copy of the verified standalone stage, plus AppRun, the desktop entry and the
icon. appimagetool and the type 2 runtime are pinned in packaging/appimage.json and checked by
SHA-256 before use; neither runs from the network at build time.
"""
import json
import os
import shutil
import stat
import subprocess
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

from ci import check_smoke_output, digest

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / 'packaging/appimage.json'
DESKTOP = ROOT / 'packaging/linux/fr.drive_photo.IPR.desktop'
ICON = ROOT / 'packaging/linux/fr.drive_photo.IPR.svg'
# Started by the runtime from the mounted (or extracted) image: libraries of the package first.
APPRUN = '''#!/bin/sh
HERE="$(dirname "$(readlink -f "$0")")"
export LD_LIBRARY_PATH="$HERE/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$HERE/bin/appIPR" "$@"
'''


def appimage_name(label):
    return 'IPR-' + label + '-linux-x86_64.AppImage'


def transient(error):
    """True for a network failure worth retrying: no answer, or a server error (5xx)."""
    if isinstance(error, urllib.error.HTTPError):
        return error.code >= 500
    return isinstance(error, OSError)


def download_with_retries(url, path, download, attempts=4, wait=time.sleep):
    """Downloads `url` to `path`, retrying transient failures; no partial file is left on failure."""
    for attempt in range(attempts):
        try:
            download(url, path)
            return
        except OSError as error:
            Path(path).unlink(missing_ok=True)
            if attempt == attempts - 1 or not transient(error):
                raise
            wait(5 * 2 ** attempt)


def fetch_tool(name, cache, download=urllib.request.urlretrieve, wait=time.sleep):
    """Path of a pinned tool in `cache`, downloaded once and always checked."""
    tool = json.loads(TOOLS.read_text(encoding='utf8'))['tools'][name]
    path = Path(cache) / (name + '-' + tool['version'])
    if not path.is_file():
        path.parent.mkdir(parents=True, exist_ok=True)
        partial = path.with_name(path.name + '.part')
        download_with_retries(tool['url'], partial, download, wait=wait)
        partial.replace(path)
    if digest(path) != tool['sha256']:
        path.unlink()
        raise ValueError(f'{name} does not match its pinned SHA-256; removed, download it again')
    path.chmod(path.stat().st_mode | stat.S_IXUSR)
    return path


PORTABLE_PREFERENCES = 'bin/config/ipr-ui.ini'


def make_appdir(stage, appdir):
    """AppDir from a standalone stage (bin/appIPR, lib, plugins, qml, share)."""
    if not (Path(stage) / 'bin/appIPR').is_file():
        raise ValueError('The standalone stage has no bin/appIPR')
    shutil.copytree(stage, appdir, symlinks=True)
    # The image is mounted read only: a portable preferences file beside the program would never
    # be saved (#96). Without it, IPR keeps them in the user's configuration folder.
    portable = Path(appdir) / PORTABLE_PREFERENCES
    if portable.exists():
        portable.unlink()
    apprun = Path(appdir) / 'AppRun'
    apprun.write_text(APPRUN, encoding='utf8', newline='\n')
    apprun.chmod(0o755)
    shutil.copy2(DESKTOP, Path(appdir) / DESKTOP.name)
    shutil.copy2(ICON, Path(appdir) / ICON.name)
    # The icon the desktop shows for the running image.
    (Path(appdir) / '.DirIcon').symlink_to(ICON.name)
    return Path(appdir)


def smoke(image, env):
    """Start the image as a user would, extracted since CI runners have no FUSE."""
    child = env.copy()
    child['APPIMAGE_EXTRACT_AND_RUN'] = '1'
    child['PATH'] = '/usr/bin:/bin'
    for key in ('LD_LIBRARY_PATH', 'QT_PLUGIN_PATH', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH'):
        child.pop(key, None)
    with tempfile.TemporaryDirectory(prefix='ipr-appimage-smoke-') as directory:
        child['TMPDIR'] = directory
        completed = subprocess.run([str(image), '--smoke-test'], cwd=directory, env=child,
                                   capture_output=True, text=True, timeout=90)
    if completed.returncode != 0:
        raise RuntimeError(f'AppImage startup failed (exit {completed.returncode}): '
                           + completed.stdout + completed.stderr)
    check_smoke_output(completed.stdout + completed.stderr)


def build_appimage(stage, output, label, env, cache, verify_only=False):
    """Builds and starts the AppImage; keeps it unless verify_only (the caller writes its checksum)."""
    output = Path(output).resolve()
    artifact = output / appimage_name(label)
    if artifact.exists() or artifact.with_name(artifact.name + '.sha256').exists():
        raise FileExistsError('AppImage output already exists')
    tool = fetch_tool('appimagetool', cache)
    runtime = fetch_tool('runtime', cache)
    with tempfile.TemporaryDirectory(prefix='ipr-appimage-') as temporary:
        work = Path(temporary)
        appdir = make_appdir(stage, work / 'IPR.AppDir')
        built = work / artifact.name
        tool_env = env.copy()
        tool_env.update(ARCH='x86_64', APPIMAGE_EXTRACT_AND_RUN='1')
        subprocess.run([str(tool), '--no-appstream', '--runtime-file', str(runtime), str(appdir), str(built)],
                       check=True, env=tool_env, timeout=900)
        if not built.is_file():
            raise RuntimeError('appimagetool did not produce the AppImage')
        smoke(built, env)
        if verify_only:
            return None
        output.mkdir(parents=True, exist_ok=True)
        # Exclusive creation protects an existing output even after a concurrent build.
        with artifact.open('xb') as destination, built.open('rb') as source:
            shutil.copyfileobj(source, destination)
        artifact.chmod(0o755)
    return artifact
