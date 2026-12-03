from optional_dependencies import require
require('torch')
import tempfile
import unittest
import subprocess
import sys
from itertools import islice
from conv_sampling import batches
from conv_fit_checkpoints import save_slot, latest_slot
from run_conv_campaign import remaining_seconds, stop_owned


class OvernightTests(unittest.TestCase):
    def test_owned_process_is_reaped_on_stop(self):
        process = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(60)'])
        try:
            stop_owned(process)
            self.assertIsNotNone(process.poll())
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=15)

    def test_deadline_limits_remaining_runs(self):
        self.assertEqual(remaining_seconds(36000, 35000, 18000), 1000)
        self.assertEqual(remaining_seconds(36000, 1, 18000), 18000)
        self.assertEqual(remaining_seconds(36000, 36001, 18000), 0)
        with self.assertRaises(ValueError):
            remaining_seconds(36000, 0, 36000)

    def test_long_budget_checkpoint_is_explicit(self):
        with tempfile.TemporaryDirectory() as directory:
            save_slot(directory, 'resume-a.pt', dict(plan_sha256='p', code_sha256={},
                      model_id='current', completed_steps=40960))
            _, state, _ = latest_slot(directory, 'p', {}, 'current', max_steps=40960)
            self.assertEqual(state['completed_steps'], 40960)
            with self.assertRaises(ValueError):
                latest_slot(directory, 'p', {}, 'current')

    def test_sampling_continues_augmented_parent_without_restart(self):
        rows = [dict(split='train', capture_id=str(i % 3)) for i in range(7)]
        full = list(islice(batches(rows, 1729, 'mixed_photo_object'), 1100))
        continuation = list(islice(batches(rows, 1729, 'mixed_photo_object', 1024), 76))
        self.assertEqual(full[1024:], continuation)
