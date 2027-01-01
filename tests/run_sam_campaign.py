"""Owned-process supervisor; checkpoints/results first, optional Windows sleep last."""
import argparse
import datetime
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import time
import psutil
from run_conv_campaign import stop_owned


def atomic_status(path,status):
    temporary=path.with_suffix('.tmp')
    temporary.write_text(json.dumps(status,indent=2),encoding='utf-8');temporary.replace(path)


def run(path):
    data=json.loads(path.read_text(encoding='utf-8'));root=(Path.cwd()/'build-patch_detection').resolve()
    if not path.resolve().is_relative_to(root):raise ValueError('Campaign outside this build')
    if not time.time()<data['deadline_unix']<=time.time()+36000:raise ValueError('Deadline must be within ten hours')
    status={'state':'running','started_utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),'jobs':[]}
    status_path=path.parent/'runner-status.json'
    try:
        for job in data['jobs']:
            if job['script'] not in ('tests/study_sam_transfer.py','tests/evaluate_sam_transfer.py'):
                raise ValueError('Unknown campaign job')
            remaining=min(data['deadline_unix']-time.time(),job['max_seconds']+120)
            if remaining<120:raise TimeoutError('No remaining job budget')
            record={'name':job['name'],'state':'starting'};status['jobs'].append(record)
            atomic_status(status_path,status)
            with (path.parent/(job['name']+'.log')).open('x',encoding='utf-8') as log:
                process=subprocess.Popen([sys.executable,'-u',job['script'],job['plan'],job['result']],
                    stdout=log,stderr=subprocess.STDOUT)
                try:
                    record.update(state='running',pid=process.pid);atomic_status(status_path,status)
                    try:code=process.wait(timeout=max(1,remaining-30))
                    except subprocess.TimeoutExpired:
                        Path(job['cancel_flag']).touch(exist_ok=True)
                        try:process.wait(timeout=45)
                        except subprocess.TimeoutExpired:pass
                        raise TimeoutError('Owned job watchdog reached')
                finally:stop_owned(process)
            record.update(state='complete' if code==0 else 'failed',exit_code=code)
            atomic_status(status_path,status)
            if code:raise RuntimeError('Job failed; subsequent jobs not launched')
        status['state']='complete'
    except Exception as exc:
        status.update(state='stopped',error=type(exc).__name__+': '+str(exc))
        if status['jobs'] and status['jobs'][-1]['state']=='running':status['jobs'][-1]['state']='stopped'
    finally:
        status['finished_utc']=datetime.datetime.now(datetime.timezone.utc).isoformat()
        status['sleep']='pending' if data.get('sleep_on_completion') else 'disabled'
        atomic_status(status_path,status)
    if data.get('sleep_on_completion'):
        # Give in-flight file writes/desktop actions time to settle; no spin loop.
        time.sleep(30)
        if Path(data['cancel_sleep_flag']).exists() or Path(data['inhibit_sleep_flag']).exists():
            status['sleep']='cancelled_by_flag';atomic_status(status_path,status);return status
        # Other agents may have started a computation. Do not kill or suspend it.
        foreign=[]
        own={psutil.Process().pid,*[p.pid for p in psutil.Process().parents()]}
        for proc in psutil.process_iter(['pid','name']):
            if proc.pid in own:continue
            if proc.info['name'].lower() in ('python.exe','pythonw.exe','cl.exe','msbuild.exe','ninja.exe','cmake.exe'):
                try:
                    initial=proc.cpu_times();foreign.append((proc,initial.user+initial.system))
                except (psutil.NoSuchProcess,psutil.AccessDenied):pass
        time.sleep(10)
        busy=[]
        for proc,initial in foreign:
            try:
                current=proc.cpu_times()
                if current.user+current.system-initial>1:busy.append(proc.pid)
            except (psutil.NoSuchProcess,psutil.AccessDenied):pass
        if busy:
            status.update(sleep='deferred_other_compute',busy_process_ids=busy)
        elif Path(data['cancel_sleep_flag']).exists() or Path(data['inhibit_sleep_flag']).exists():
            status['sleep']='cancelled_by_flag'
        else:
            status['sleep']='requested';atomic_status(status_path,status)
            try:
                expected=data.get('sleep_script_sha256')
                if expected and hashlib.sha256(Path(data['sleep_script']).read_bytes()).hexdigest()!=expected:
                    raise ValueError('Sleep script changed')
                done=subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',data['sleep_script']],
                                    capture_output=True,text=True,timeout=90,creationflags=subprocess.CREATE_NO_WINDOW)
                status.update(sleep='request_returned' if done.returncode==0 else 'failed',
                              sleep_exit_code=done.returncode,sleep_error=done.stderr[-1200:])
            except Exception as exc:
                status.update(sleep='failed',sleep_error=type(exc).__name__+': '+str(exc))
        atomic_status(status_path,status)
    return status


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('manifest',type=Path)
    a=p.parse_args();r=run(a.manifest);raise SystemExit(0 if r['state']=='complete' else 1)
