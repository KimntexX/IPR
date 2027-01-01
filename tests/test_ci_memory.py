import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import ci_memory


class MemoryChecks(unittest.TestCase):
    def test_a_fault_stops_the_program(self):
        env = ci_memory.environment('/qt', {'LD_LIBRARY_PATH': '/other', 'HOME': '/home/me'})
        self.assertIn('detect_leaks=1', env['ASAN_OPTIONS'])
        self.assertIn('halt_on_error=1', env['UBSAN_OPTIONS'])
        self.assertEqual(env['LD_LIBRARY_PATH'].split(ci_memory.os.pathsep), [str(Path('/qt/lib')), '/other'])
        self.assertEqual(env['HOME'], '/home/me')
        self.assertIn('-fno-sanitize-recover=all', (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8'))

    def test_every_test_is_run_on_the_watched_build(self):
        configure, build, test = ci_memory.commands(Path('b'), Path('/qt'), 3)
        self.assertIn('-DIPR_SANITIZERS=address,undefined,float-cast-overflow', configure)
        self.assertEqual(build[-1], '3')
        self.assertIn('--no-tests=error', test)
        self.assertFalse({'-L', '-R', '-E', '-LE'} & set(test))
        self.assertFalse([a for a in configure if 'LIBRAW' in a])

    def test_the_validated_libraw_is_used_when_built(self):
        configure, _, _ = ci_memory.commands(Path('b'), None, 2, '/libraw')
        self.assertIn('-DLIBRAW_INCLUDE_DIR=' + str(Path('/libraw/include')), configure)
        self.assertIn('-DLIBRAW_LIBRARY=' + str(Path('/libraw/lib/libraw.so')), configure)

    def test_never_in_a_package(self):
        for name in ('scripts/ci.py', 'scripts/github_build.py', 'scripts/windows_installer.py'):
            self.assertNotIn('IPR_SANITIZERS', (ROOT / name).read_text(encoding='utf-8'), name)


if __name__ == '__main__':
    unittest.main()
