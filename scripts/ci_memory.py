"""Build IPR with the sanitizers and run every test under them (GCC or Clang, Linux).

    python scripts/ci_memory.py [--build-dir DIR] [--qt-root DIR] [--jobs N]

AddressSanitizer sees the reads and writes out of bounds, the uses after a release and the leaks;
UndefinedBehaviorSanitizer the overflows and the conversions without a result. A fault fails the test that
makes it, its stack in the log. The build is never packaged.
"""
import argparse
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SANITIZERS = 'address,undefined,float-cast-overflow'


def environment(qt_root=None, base=None):
    env = dict(os.environ if base is None else base)
    env.update(
        QT_QPA_PLATFORM='offscreen',
        ASAN_OPTIONS='detect_leaks=1:detect_stack_use_after_return=1:strict_string_checks=1:'
                     'check_initialization_order=1:allocator_may_return_null=1',
        UBSAN_OPTIONS='print_stacktrace=1:halt_on_error=1')
    if qt_root:
        env['LD_LIBRARY_PATH'] = os.pathsep.join(filter(None, (str(Path(qt_root) / 'lib'), env.get('LD_LIBRARY_PATH'))))
    return env


def commands(build, qt_root, jobs, libraw_root=None):
    configure = ['cmake', '-S', str(ROOT), '-B', str(build), '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=RelWithDebInfo',
                 '-DIPR_SANITIZERS=' + SANITIZERS]
    if qt_root:
        configure.append('-DCMAKE_PREFIX_PATH=' + str(qt_root))
    if libraw_root:
        # The LibRaw built by scripts/build_libraw.py (the setup action's IPR_LIBRAW_ROOT), not the distribution's.
        configure += ['-DLIBRAW_INCLUDE_DIR=' + str(Path(libraw_root) / 'include'),
                      '-DLIBRAW_LIBRARY=' + str(Path(libraw_root) / 'lib/libraw.so')]
    return (configure, ['cmake', '--build', str(build), '--parallel', str(jobs)],
            ['ctest', '--test-dir', str(build), '--output-on-failure', '--no-tests=error', '--parallel', str(jobs),
             '--output-junit', str(Path(build).resolve() / 'memory.xml')])


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--build-dir', type=Path, default=ROOT / 'build-memory')
    parser.add_argument('--qt-root', type=Path, default=os.environ.get('QT_ROOT_DIR'))
    parser.add_argument('--jobs', type=int, default=os.cpu_count() or 2)
    options = parser.parse_args(argv)
    if not sys.platform.startswith('linux'):
        parser.error('these sanitizers are run on Linux')
    env = environment(options.qt_root)
    for command in commands(options.build_dir, options.qt_root, options.jobs, os.environ.get('IPR_LIBRAW_ROOT')):
        print('+', ' '.join(command), flush=True)
        subprocess.run(command, check=True, env=env)


if __name__ == '__main__':
    main()
