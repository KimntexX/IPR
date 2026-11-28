from optional_dependencies import require
require('psutil')
import json
import sys
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import patch,Mock
import tempfile
import time
from run_sam_campaign import run


class SupervisorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # The supervisor only accepts campaigns inside this build folder.
        Path('build-patch_detection').mkdir(exist_ok=True)

    def fixture(self,root):
        data={'deadline_unix':time.time()+600,'jobs':[],'sleep_on_completion':True,
              'cancel_sleep_flag':str(root/'cancel-sleep.flag'),'inhibit_sleep_flag':str(root/'inhibit.flag'),
              'sleep_script':str(root/'sleep.ps1')}
        path=root/'campaign.json';path.write_text(json.dumps(data));return path,data

    def test_cancel_flag_prevents_suspend(self):
        with tempfile.TemporaryDirectory(dir='build-patch_detection') as tmp:
            root=Path(tmp);path,data=self.fixture(root);Path(data['cancel_sleep_flag']).touch()
            with patch('run_sam_campaign.time.sleep'),patch('run_sam_campaign.subprocess.run') as suspend:
                result=run(path)
            self.assertEqual(result['state'],'complete');self.assertEqual(result['sleep'],'cancelled_by_flag')
            suspend.assert_not_called()

    def test_other_active_python_defers_suspend_without_killing_it(self):
        with tempfile.TemporaryDirectory(dir='build-patch_detection') as tmp:
            path,_=self.fixture(Path(tmp));foreign=Mock();foreign.pid=99999999
            foreign.info={'name':'python.exe'}
            foreign.cpu_times.side_effect=[SimpleNamespace(user=0,system=0),SimpleNamespace(user=2,system=0)]
            with patch('run_sam_campaign.time.sleep'),patch('run_sam_campaign.psutil.process_iter',return_value=[foreign]),patch('run_sam_campaign.subprocess.run') as suspend:
                result=run(path)
            self.assertEqual(result['sleep'],'deferred_other_compute');suspend.assert_not_called();foreign.kill.assert_not_called()

    @unittest.skipUnless(sys.platform == 'win32', 'the sleep request runs PowerShell on Windows')
    def test_idle_machine_requests_authorized_sleep(self):
        with tempfile.TemporaryDirectory(dir='build-patch_detection') as tmp:
            path,_=self.fixture(Path(tmp))
            with patch('run_sam_campaign.time.sleep'),patch('run_sam_campaign.psutil.process_iter',return_value=[]),patch('run_sam_campaign.subprocess.run',return_value=SimpleNamespace(returncode=0,stderr='')) as suspend:
                result=run(path)
            self.assertEqual(result['sleep'],'request_returned');suspend.assert_called_once()


if __name__=='__main__':unittest.main()
