"""Bounded sequential supervisor: wall-clock deadline shared by every trial."""
import argparse
import datetime
import json
from pathlib import Path
import subprocess
import sys
import time
import psutil


def remaining_seconds(deadline, now, per_run_limit):
    if not 0 < per_run_limit <= 18000:
        raise ValueError('Invalid per-run watchdog budget')
    return max(0., min(deadline-now, per_run_limit))


def stop_owned(process):
    """Terminate only descendants of this owned Popen; bounded cleanup on every exit."""
    children = []
    try:
        children = psutil.Process(process.pid).children(recursive=True)
    except psutil.NoSuchProcess:
        pass
    for child in reversed(children):
        try:
            child.kill()
        except psutil.NoSuchProcess:
            pass
    if process.poll() is None:
        process.kill()
    process.wait(timeout=15)
    _, alive = psutil.wait_procs(children, timeout=15)
    if alive:
        raise RuntimeError('Owned descendants did not exit within cleanup budget')


def run(manifest):
    path = Path(manifest).resolve()
    root = (Path.cwd()/'build-patch_detection').resolve()
    if not path.is_relative_to(root):
        raise ValueError('Campaign must live inside this worktree build')
    data = json.loads(path.read_text(encoding='utf-8'))
    deadline = data['deadline_unix']
    if not time.time() < deadline <= time.time()+36000:
        raise ValueError('Deadline must be within the next ten hours')
    status = {'started_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
              'deadline_unix': deadline, 'runs': [], 'state': 'running'}

    def save():
        temporary = path.parent/'runner-status.tmp'
        temporary.write_text(json.dumps(status, indent=2), encoding='utf-8')
        temporary.replace(path.parent/'runner-status.json')

    save()
    try:
        for trial in data['runs']:
            script = trial.get('script', 'tests/study_conv_duration.py')
            if script not in ('tests/study_conv_duration.py', 'tests/study_sam_photo_fit.py'):
                raise ValueError('Unexpected supervised experiment script')
            available = remaining_seconds(deadline, time.time(), data['per_run_watchdog_seconds'])
            if available <= 30:
                raise TimeoutError('Campaign deadline leaves no time for another trial')
            record = {'seed': trial['seed'], 'name': trial['name'], 'state': 'starting'}
            status['runs'].append(record)
            save()
            with (path.parent/(trial['name']+'.log')).open('x', encoding='utf-8') as log:
                process = subprocess.Popen([sys.executable, script,
                                            trial['plan'], trial['result']], stdout=log, stderr=subprocess.STDOUT)
                try:
                    record.update(state='running', pid=process.pid)
                    save()
                    # Reserve cleanup time so the limit also covers process termination.
                    code = process.wait(timeout=max(1., available-30))
                finally:
                    stop_owned(process)
            record.update(state='complete' if code == 0 else 'failed', exit_code=code)
            save()
            if code:
                raise RuntimeError('Trial stopped; subsequent trials are not launched')
        status['state'] = 'complete'
    except Exception as exc:
        status.update(state='stopped', error=type(exc).__name__+': '+str(exc))
        if status['runs'] and status['runs'][-1]['state'] == 'running':
            status['runs'][-1]['state'] = 'stopped'
    finally:
        status['finished_utc'] = datetime.datetime.now(datetime.timezone.utc).isoformat()
        save()
    return status


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    args = parser.parse_args()
    result = run(args.manifest)
    raise SystemExit(0 if result['state'] == 'complete' else 1)
