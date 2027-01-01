"""GitHub native runner adapter; keeps dependency arguments out of YAML shells."""
import os
from pathlib import Path
import platform
import subprocess
import sys

def native_arguments():
    if platform.system() == 'Windows':
        root = Path(os.environ['IPR_VCPKG_ROOT'])
        return ['--cmake-arg=-DCMAKE_TOOLCHAIN_FILE=' + str(root / 'scripts/buildsystems/vcpkg.cmake'),
                '--cmake-arg=-DVCPKG_TARGET_TRIPLET=x64-windows',
                '--runtime-dir', 'build-ci/vcpkg_installed/x64-windows/bin',
                # LibRaw uses manual-link rather than a CMake config package.
                '--cmake-arg=-DLIBRAW_LIBRARY=' + str(Path('build-ci/vcpkg_installed/x64-windows/lib/manual-link/raw.lib').resolve())]
    if platform.system() == 'Darwin':
        prefix = subprocess.check_output(['brew', '--prefix'], text=True).strip()
        qt = os.environ['QT_ROOT_DIR']
        if not prefix or not qt:
            raise ValueError('The Homebrew and selected Qt prefixes must be explicit')
        raw, tiff = (prefix + '/opt/' + name for name in ('libraw', 'libtiff'))
        # A broad /opt/homebrew/include (or /usr/local/include) exposes another
        # Qt version before framework headers. Scope the two header search
        # roots to their formulae; retain the selected Qt in both build modes.
        return ['--cmake-arg=-DQt6_DIR=' + qt + '/lib/cmake/Qt6',
                '--cmake-arg=-DLIBRAW_INCLUDE_DIR=' + raw + '/include',
                '--cmake-arg=-DLIBRAW_LIBRARY=' + raw + '/lib/libraw.dylib',
                '--cmake-arg=-DTIFF_INCLUDE_DIR=' + tiff + '/include',
                '--cmake-arg=-DCMAKE_PREFIX_PATH=' + ';'.join((qt, raw, tiff))]
    if platform.system() == 'Linux' and os.environ.get('IPR_LIBRAW_ROOT'):
        # The LibRaw built by scripts/build_libraw.py, not the distribution's (#96).
        raw = Path(os.environ['IPR_LIBRAW_ROOT'])
        return ['--cmake-arg=-DLIBRAW_INCLUDE_DIR=' + str(raw / 'include'),
                '--cmake-arg=-DLIBRAW_LIBRARY=' + str(raw / 'lib/libraw.so')]
    return []


def neural_arguments(folder=Path('build-ci/neural')):
    """The AI runtime and models of a Windows package, fetched and checked against their
    manifests (scripts/neural_assets.py)."""
    if platform.system() != 'Windows':
        raise ValueError('--with-neural packages the DirectML runtime: Windows only')
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import neural_assets
    paths = neural_assets.prepare(folder)
    return ['--neural-sdk-dir', str(paths['sdk'].resolve()), '--neural-model', str(paths['model'].resolve()),
            '--cmake-arg=-DIPR_SEGMENTATION_MODEL_DIR=' + str(paths['segmentation'].resolve())]


def main(arguments=None):
    forwarded = list(sys.argv[1:] if arguments is None else arguments)
    neural = '--with-neural' in forwarded
    forwarded = [argument for argument in forwarded if argument != '--with-neural']
    args = [sys.executable, 'scripts/ci.py'] + forwarded
    return subprocess.call(args + native_arguments() + (neural_arguments() if neural else []))


if __name__ == '__main__':
    sys.exit(main())
