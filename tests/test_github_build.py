"""Native CI argument isolation, without installing or changing dependencies."""
import os
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import github_build as build


class GithubBuildTests(unittest.TestCase):
    def test_macos_dependency_headers_do_not_expose_global_homebrew_qt(self):
        for prefix, qt in (('/opt/homebrew', '/aqt/Qt/6.8.3/macos'),
                           ('/usr/local', '/usr/local/opt/qt')):
            with self.subTest(prefix=prefix), patch.object(build.platform,'system',return_value='Darwin'), patch.object(build.subprocess,'check_output',return_value=prefix+'\n'), patch.dict(os.environ,QT_ROOT_DIR=qt):
                args = build.native_arguments()
            config = dict(arg.removeprefix('--cmake-arg=-D').split('=',1) for arg in args)
            self.assertEqual(config['Qt6_DIR'], qt+'/lib/cmake/Qt6')
            self.assertEqual(config['LIBRAW_INCLUDE_DIR'],prefix+'/opt/libraw/include')
            self.assertEqual(config['TIFF_INCLUDE_DIR'],prefix+'/opt/libtiff/include')
            self.assertNotIn(prefix,config['CMAKE_PREFIX_PATH'].split(';'))
            self.assertEqual(config['CMAKE_PREFIX_PATH'].split(';')[0],qt)
            self.assertEqual(config['LIBRAW_LIBRARY'],prefix+'/opt/libraw/lib/libraw.dylib')

    def test_windows_manual_link_contract_is_unchanged(self):
        with patch.object(build.platform,'system',return_value='Windows'), patch.dict(os.environ,IPR_VCPKG_ROOT='vcpkg'):
            args=build.native_arguments()
        self.assertIn('--cmake-arg=-DVCPKG_TARGET_TRIPLET=x64-windows',args)
        self.assertIn('build-ci/vcpkg_installed/x64-windows/bin',args)
        self.assertTrue(any(arg.endswith('manual-link/raw.lib') or arg.endswith('manual-link\\raw.lib') for arg in args))

    def test_linux_without_built_libraw_requires_no_adapter_arguments(self):
        with patch.object(build.platform,'system',return_value='Linux'), patch.object(build.subprocess,'check_output') as call, patch.dict(os.environ,IPR_LIBRAW_ROOT=''):
            self.assertEqual(build.native_arguments(),[])
        call.assert_not_called()

    def test_linux_uses_the_libraw_built_for_the_packages(self):
        root = Path('/home/runner/libraw')
        with patch.object(build.platform,'system',return_value='Linux'), patch.dict(os.environ,IPR_LIBRAW_ROOT=str(root)):
            args = build.native_arguments()
        config = dict(arg.removeprefix('--cmake-arg=-D').split('=',1) for arg in args)
        self.assertEqual(config, {'LIBRAW_INCLUDE_DIR': str(root / 'include'),
                                  'LIBRAW_LIBRARY': str(root / 'lib/libraw.so')})

    def test_user_arguments_are_preserved_as_distinct_tokens(self):
        args=['--action','all','--profile','production','--mode','standalone']
        with patch.object(build,'native_arguments',return_value=['--cmake-arg=-DQt6_DIR=/SDK with space/Qt']), patch.object(build.subprocess,'call',return_value=7) as call:
            self.assertEqual(build.main(args),7)
        self.assertEqual(call.call_args.args[0][2:2+len(args)],args)
        self.assertEqual(call.call_args.args[0][-1],'--cmake-arg=-DQt6_DIR=/SDK with space/Qt')

    def test_missing_qt_is_an_error_not_an_implicit_homebrew_fallback(self):
        with patch.object(build.platform,'system',return_value='Darwin'), patch.object(build.subprocess,'check_output',return_value='/opt/homebrew'), patch.dict(os.environ,QT_ROOT_DIR=''), self.assertRaises(ValueError):
            build.native_arguments()

    def test_neural_option_adds_the_checked_assets_and_is_not_forwarded(self):
        paths = {'sdk': Path('n/sdk'), 'model': Path('n/model/denoise.onnx'), 'segmentation': Path('n/segmentation')}
        with patch.object(build.platform,'system',return_value='Windows'), patch.object(build,'native_arguments',return_value=[]),              patch('neural_assets.prepare',return_value=paths) as prepare, patch.object(build.subprocess,'call',return_value=0) as call:
            self.assertEqual(build.main(['--action','all','--with-neural','--mode','standalone']),0)
        prepare.assert_called_once()
        command = call.call_args.args[0]
        self.assertNotIn('--with-neural',command)
        self.assertEqual(command[command.index('--neural-sdk-dir')+1],str(paths['sdk'].resolve()))
        self.assertEqual(command[command.index('--neural-model')+1],str(paths['model'].resolve()))
        self.assertIn('--cmake-arg=-DIPR_SEGMENTATION_MODEL_DIR='+str(paths['segmentation'].resolve()),command)

    def test_neural_option_is_windows_only(self):
        with patch.object(build.platform,'system',return_value='Linux'), patch.object(build.subprocess,'call') as call, self.assertRaises(ValueError):
            build.main(['--with-neural'])
        call.assert_not_called()


if __name__ == '__main__':
    unittest.main()
