"""Flatpak of IPR: built on Flathub's KDE runtime, bundled in one file, installed and started (#88).

Run inside Flathub's builder container (flatpak-builder and the KDE SDK). The manifest in
packaging/flatpak builds the checked-out sources; for a release the label is added to its CMake
options, so that the application shows the published version. The bundle names Flathub as the
repository of its runtime: installing the file also fetches the KDE runtime.
"""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

from ci import check_smoke_output, digest, release_version, write_checksum

ROOT = Path(__file__).resolve().parents[1]
APP_ID = 'fr.drive_photo.IPR'
MANIFEST = ROOT / 'packaging/flatpak' / (APP_ID + '.yml')
FLATHUB = 'https://dl.flathub.org/repo/flathub.flatpakrepo'
LABEL_ANCHOR = '      - -DIPR_DEPLOY_MODE=system\n'
SOURCE_ANCHOR = '        path: ../..\n'
SMOKE = 'smoke.json'


def flatpak_name(label):
    return 'IPR-' + label + '-linux-x86_64.flatpak'


def build_manifest(text, source, label=None):
    """The manifest to build: sources named by absolute path, and the release label if any."""
    text = text.replace('\r\n', '\n')
    for anchor in (LABEL_ANCHOR, SOURCE_ANCHOR):
        if text.count(anchor) != 1:
            raise ValueError('Flatpak manifest anchor not found exactly once: ' + anchor.strip())
    text = text.replace(SOURCE_ANCHOR, '        path: ' + json.dumps(str(source)) + '\n')
    if label is not None:
        text = text.replace(LABEL_ANCHOR, LABEL_ANCHOR + '      - -DIPR_RELEASE_LABEL=' + label + '\n')
    return text


def cmake_cache(work):
    """The CMake cache of IPR's module, kept by --keep-build-dirs: the release's evidence."""
    found = sorted((Path(work) / 'state/build').glob('ipr-*/_flatpak_build/CMakeCache.txt'))
    if len(found) != 1:
        raise RuntimeError('Expected one kept CMake build of IPR, found ' + str(len(found)))
    return found[0].parent


def smoke_command(bundle):
    return [['flatpak', '--user', 'install', '-y', '--noninteractive', str(bundle)],
            ['flatpak', '--user', 'run', '--env=QT_QPA_PLATFORM=offscreen',
             '--env=QT_QUICK_BACKEND=software', APP_ID, '--smoke-test']]


def smoke(bundle, run=subprocess.run):
    """Install the bundle and start IPR as a user would; returns the evidence of the start."""
    install, start = smoke_command(bundle)
    run(install, check=True, timeout=1800)
    completed = run(start, capture_output=True, text=True, timeout=120)
    if completed.returncode != 0:
        raise RuntimeError(f'Flatpak startup failed (exit {completed.returncode}): '
                           + completed.stdout + completed.stderr)
    check_smoke_output(completed.stdout + completed.stderr)
    return {'startup': 'passed', 'bundle': Path(bundle).name, 'bundle_sha256': digest(bundle)}


def build(output, work, label=None, run=subprocess.run):
    """Builds, bundles and starts the Flatpak; returns the bundle beside its checksum."""
    output, work = Path(output).resolve(), Path(work).resolve()
    bundle = output / flatpak_name(label or 'check')
    if bundle.exists() or bundle.with_name(bundle.name + '.sha256').exists():
        raise FileExistsError('Flatpak output already exists')
    work.mkdir(parents=True, exist_ok=False)
    manifest = work / (APP_ID + '.yml')
    manifest.write_text(build_manifest(MANIFEST.read_text(encoding='utf-8'), ROOT, label), encoding='utf-8')
    run(['flatpak', 'remote-add', '--user', '--if-not-exists', 'flathub', FLATHUB], check=True, timeout=300)
    # rofiles-fuse needs FUSE, which CI containers lack; the build directories are kept as evidence.
    run(['flatpak-builder', '--user', '--install-deps-from=flathub', '--disable-rofiles-fuse',
         '--keep-build-dirs', '--state-dir=' + str(work / 'state'), '--repo=' + str(work / 'repo'),
         str(work / 'app'), str(manifest)], check=True, timeout=5400)
    output.mkdir(parents=True, exist_ok=True)
    run(['flatpak', 'build-bundle', '--runtime-repo=' + FLATHUB, str(work / 'repo'), str(bundle), APP_ID],
        check=True, timeout=900)
    if not bundle.is_file():
        raise RuntimeError('flatpak build-bundle did not produce the bundle')
    evidence = smoke(bundle, run)
    (work / SMOKE).write_text(json.dumps(evidence), encoding='utf-8')
    write_checksum(bundle, exclusive=True)
    return bundle


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--version', help='Release label; without it, a check build named "check"')
    parser.add_argument('--output-dir', type=Path, default=Path('dist'))
    parser.add_argument('--work-dir', type=Path,
                        default=Path(tempfile.gettempdir()) / 'ipr-flatpak')
    args = parser.parse_args(argv)
    label = release_version(args.version)[0] if args.version else None
    print(build(args.output_dir, args.work_dir, label))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
