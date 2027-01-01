#!/usr/bin/env python3
"""IPAEngine S20 capture. Python 3.9+ and Android platform-tools. No root.
Run with --video to include the display, or --snapshot for existing evidence only.
No game interaction, package update, settings change or network upload.
"""
import argparse
import collections
import datetime
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
import xml.etree.ElementTree as ET

PKG = 'dev.wenli767.ipaengine.experimental'
BUILD = 'adb9b3ae1d758096f650b42b2a04191fbf9e2a41'
SLOTS = (4096, 65536, 131072, 131072, 65536, 32768, 16384, 65536)
MAGIC = 0x4950415045524633
CURRENT = 'files/performance/current.bin'
VALID = (set(range(1,14)), set(range(20,32)) | {97,109,110,115,116,120,122,125},
         set(range(40,54)) | {92,94,95,96,98,99,117,118,119,121,123,124,127}
         | set(range(100,108)) | set(range(112,115)) | set(range(128,140)),
         set(range(60,78)), set(range(80,87)), {27,42,44,46,51,53,64,68},
         {40,41,49,60,61,62,70,85,108,111}, set(range(87,92)) | {93} | set(range(32,40)))

def decode(data, path, start, end):
    """Match PerformanceCapture.export schema 3, including the non-wrapping journal."""
    if len(data) != 8192 + 64*sum(SLOTS):
        raise ValueError('Unexpected recorder size')
    magic, boot, origin, wall, hz = struct.unpack_from('<5q', data)
    if magic != MAGIC or boot <= 0:
        raise ValueError('Missing or unsupported recorder header')
    counters = struct.unpack_from('<16q', data, 64)
    if min(counters) < 0:
        raise ValueError('Invalid recorder counters')
    parts, clocks, audio, marks = [], [], [], []
    counts = collections.Counter()
    with path.open('w', encoding='ascii', newline='\n') as out:
        def emit(obj):
            out.write(json.dumps(obj, separators=(',',':')) + '\n')
        emit(dict(schema=3, boot=boot, clock='monotonic_ns', origin=origin,
                  wall_ms=wall, cpu_ticks_per_second=hz))
        at = 8192
        for p, slots in enumerate(SLOTS):
            cutoff = counters[p]
            last = min(cutoff, slots) if p == 6 else cutoff
            first = max(1, last-slots+1)
            missing = 0
            for seq in range(first, last+1):
                off = at + ((seq-1) % slots)*64
                n, t, t2, event, src, a, b, c = struct.unpack_from('<8q', data, off)
                if n != seq or event not in VALID[p]:
                    missing += 1
                    continue
                emit([p,seq,event,t,t2,src,a,b,c])
                counts[event] += 1
                if event == 20:
                    clocks.append((t,b))
                if event == 97 and a == 14:
                    audio.append((t,src,b,c))
                if event == 12:
                    marks.append((t,a,b))
            row = dict(partition=p,cutoff=cutoff,overwritten=first-1,
                       missing=missing,dropped=counters[8+p])
            parts.append(row)
            emit(row)
            at += slots*64
    # Match Android elapsed time to monotonic records using this boot's clock pairs.
    # Report only observed deltas per connection, never add cumulative totals.
    pairs = [(t,e) for t,e in clocks if start <= e <= end]
    samples = collections.defaultdict(list)
    if len(pairs) >= 2:
        for t,src,primes,underruns in audio:
            if pairs[0][0] <= t <= pairs[-1][0]:
                samples[src].append((t,primes,underruns))
    changes = []
    for src, values in samples.items():
        t0,p0,u0 = values[0]
        t1,p1,u1 = values[-1]
        if t1 > t0:
            changes.append(dict(connection=src, first_ns=t0,last_ns=t1,
                                reprimes=p1-p0 if p1>=p0 else None,
                                underruns=u1-u0 if u1>=u0>=0 else None))
    return dict(boot=boot,partitions=parts,event_counts=dict(counts),
                markers_monotonic_ns_kind_round=marks,clock_samples_in_window=len(pairs),
                observed_audio_deltas=changes)

def trace_config(seconds):
    events = ['sched/sched_switch','sched/sched_waking','sched/sched_wakeup_new',
              'sched/sched_process_exit','power/cpu_frequency','power/cpu_idle',
              'block/block_rq_issue','block/block_rq_complete']
    config = '''buffers { size_kb: 32768 fill_policy: RING_BUFFER }
write_into_file: true
file_write_period_ms: 1000
max_file_size_bytes: 268435456
data_sources { config { name: "linux.process_stats"
    process_stats_config { scan_all_processes_on_start: true } } }
data_sources { config { name: "linux.ftrace" ftrace_config {
'''
    config += ''.join('ftrace_events: "%s"\n' % name for name in events)
    config += ''.join('atrace_categories: "%s"\n' % cat for cat in ('gfx','view','input','audio'))
    return (config + '} } }\nduration_ms: %d\n' % (seconds*1000)).encode()

def run(cmd, timeout=20):
    result = subprocess.run(cmd, capture_output=True, timeout=timeout)
    if result.returncode:
        err = (result.stderr or result.stdout)[:250].decode(errors='replace')
        raise RuntimeError(err.strip() or 'ADB command failed')
    return result.stdout

def capture(args):
    exe = shutil.which('adb') or str(Path(__file__).resolve().with_name(
        'adb.exe' if os.name == 'nt' else 'adb'))
    adb = [exe]
    if args.serial:
        adb += ['-s',args.serial]
    if run(adb+['get-state']).strip() != b'device':
        raise RuntimeError('Connect one authorized device or select it with --serial.')
    # Pin all subsequent calls to the same device even if another phone connects.
    if not args.serial:
        adb += ['-s',run(adb+['get-serialno']).decode().strip()]
    def shell(*cmd, timeout=20):
        return run(adb+['shell',*cmd],timeout)
    def private(*cmd, timeout=20):
        return shell('run-as',PKG,*cmd,timeout=timeout)
    def uptime():
        return int(float(shell('cat','/proc/uptime').split()[0])*1e9)
    package = shell('dumpsys','package',PKG).decode(errors='replace')
    version = re.search(r'\bversionName=([^\s]+)',package)
    code = re.search(r'\bversionCode=(\d+)',package)
    if not version or not code or (version[1],code[1]) != ('0.3.30','103342'):
        raise RuntimeError('Expected IPAEngine 0.3.30 (103342). Check the installed experimental app.')
    try:
        prefs = ET.fromstring(private('cat','shared_prefs/performance_capture.xml'))
    except (RuntimeError,ET.ParseError) as exc:
        raise RuntimeError('Check ADB run-as access and enable Performance logging in IPAEngine.') from exc
    if prefs.find("./boolean[@name='enabled'][@value='true']") is None:
        raise RuntimeError('Enable Performance logging, tap Stop iOS, then reopen Frenzy.')
    token = secrets.token_hex(6)
    stem = 'IPAEngine-' + datetime.datetime.now().strftime('%Y%m%d-%H%M%S') + '-' + token
    dest = Path(args.output).resolve() / (stem+'.zip')
    dest.parent.mkdir(parents=True,exist_ok=True)
    trace = '/data/misc/perfetto-traces/'+stem+'.perfetto-trace'
    movie = '/sdcard/'+stem+'.mp4'
    meta = dict(package=PKG,version=version[1],version_code=int(code[1]),
                expected_release_source=BUILD,mode='snapshot' if args.snapshot else 'play',
                model=shell('getprop','ro.product.model').decode().strip(),
                android=shell('getprop','ro.build.version.release').decode().strip(),
                video_requested=args.video,warnings=[],timeline='device uptime in ns, ~10 ms resolution plus ADB latency')
    def warn(message):
        print('Warning -', message)
        meta['warnings'].append(str(message))
    def header():
        try:
            raw = private('head','-c','40',CURRENT)
            magic, boot = struct.unpack_from('<2q',raw)
            return boot if magic == MAGIC else None
        except (RuntimeError, struct.error):
            return None
    before = header()
    meta['boot_before'] = before
    if args.snapshot:
        print('Snapshot reads the most recent recorder on disk, which may be from an earlier session.')
    if not args.snapshot:
        active = prefs.find("./long[@name='active']")
        if not before or active is None or active.get('value') != str(before):
            raise RuntimeError('Tap Stop iOS in IPAEngine, reopen Frenzy and run capture again.')
        def sequence():
            return struct.unpack_from('<q',private('head','-c','80',CURRENT),72)[0]
        previous = sequence()
        time.sleep(1.6)
        if sequence() == previous or header() != before:
            raise RuntimeError('Recorder is stale or restarting. Open Frenzy and retry.')
    print('Local capture only. Keep private. System tracing can include other app names.')
    if args.video:
        print('Screen video includes notifications. Hide personal information first. No microphone.')
    if not args.snapshot:
        print('Stay in Frenzy just before opening Tiny You. Play normally once GO appears.')
        input('Press Enter when ready. ')
    with tempfile.TemporaryDirectory() as td:
        work = Path(td)
        jobs = []
        incomplete = False
        def start(name, cmd, remote, config=None):
            with (work/(name+'.status.txt')).open('wb') as log:
                proc = subprocess.Popen(adb+['shell',*cmd],stdin=subprocess.PIPE if config else subprocess.DEVNULL,
                                        stdout=log,stderr=subprocess.STDOUT)
                jobs.append((name,proc,remote))
                if config:
                    proc.stdin.write(config)
                    proc.stdin.close()
        def retrieve(name,proc,remote):
            nonlocal incomplete
            try:
                rc = proc.wait(timeout=22)
                if rc:
                    incomplete = True
                    warn(name+' command failed. See its status file.')
                run(adb+['pull',remote,str(work/name)],timeout=180)
                size = (work/name).stat().st_size
                if name.endswith('.perfetto-trace') and size >= 267386880:
                    warn('Trace near 256 MiB limit. Check its end time before interpreting gaps.')
                if size < 32:
                    incomplete = True
                    warn(name+' was empty or truncated.')
            except (OSError,RuntimeError,subprocess.TimeoutExpired) as e:
                incomplete = True
                warn(name+' unavailable: '+str(e))
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
                try:
                    shell('rm','-f',remote)
                except Exception:
                    warn('Temporary phone file may remain at '+remote)
        begin = uptime()
        meta['start_ns'] = begin
        try:
            if not args.snapshot:
                cfg = trace_config(args.seconds)
                (work/'trace.cfg').write_bytes(cfg)
                start('system.perfetto-trace',['perfetto','--txt','-c','-','-o',trace],trace,cfg)
                time.sleep(1)
                if jobs[0][1].poll() is not None:
                    incomplete = True
                    warn('Perfetto exited early. Collecting available game evidence.')
                if args.video:
                    meta['video_launch_request_ns'] = uptime()
                    start('screen.mp4',['screenrecord','--time-limit',str(args.seconds),
                                        '--bit-rate','4000000',movie],movie)
                    time.sleep(1)
                    if jobs[-1][1].poll() is not None:
                        incomplete = True
                        warn('Video unavailable. Continuing without the screen recording.')
                meta['go_ns'] = uptime()
                print('GO - open Tiny You now. Keep playing until the timer ends.',flush=True)
                time.sleep(max(0,args.seconds-(meta['go_ns']-begin)/1e9))
                print('Done playing. Keep IPAEngine open while the ZIP is saved.',flush=True)
            end = uptime()
            meta['end_ns'] = end
            try:
                # A short on-device copy avoids streaming the live ring across a slow link.
                tmp = 'files/performance/'+token+'.tmp'
                try:
                    private('cp',CURRENT,tmp)
                    data = private('cat',tmp,timeout=120)
                finally:
                    private('rm','-f',tmp)
                rec = decode(data,work/'performance-current.jsonl',begin,end)
                meta['recorder'] = rec
                if rec['boot'] != before or header() != rec['boot']:
                    incomplete = True
                    warn('Recorder changed boots. Do not combine timings across the restart.')
                if rec['clock_samples_in_window'] and not rec['observed_audio_deltas']:
                    warn('No paired audio samples. Audio starvation cannot be assessed from totals.')
                if not args.snapshot and rec['clock_samples_in_window'] < 2:
                    incomplete = True
                    warn('No usable clock overlap. Check performance logging and restart iOS.')
            except (OSError,RuntimeError,ValueError,subprocess.TimeoutExpired) as e:
                warn('No usable current recorder: '+str(e))
            for path in ['ikernel.log','gpu-host.log','gpu-probe.log','store.log','store-fetch.log',
                         'root/private/var/tmp/ipa-board.log']:
                try:
                    name = path.split('/')[-1]
                    (work/name).write_bytes(private('tail','-c','4194304','files/'+path))
                except (RuntimeError,OSError,subprocess.TimeoutExpired) as e:
                    warn('No '+name+': '+str(e))
            try:
                uid = private('id','-u').decode().strip()
                if uid.isdigit():
                    (work/'logcat.txt').write_bytes(shell('logcat','-d','--uid='+uid,
                                                          '-t','2500','-v','monotonic'))
            except (RuntimeError,OSError,subprocess.TimeoutExpired) as e:
                warn('App logcat unavailable: '+str(e))
        except (KeyboardInterrupt, RuntimeError, OSError, subprocess.TimeoutExpired) as e:
            incomplete = True
            warn('Interrupted or partial capture: '+str(e))
        finally:
            for job in jobs:
                retrieve(*job)
        meta['partial'] = incomplete or 'recorder' not in meta
        meta['notes'] = ['Recorder and app logs may span time before the measured window.',
                         'Clock event 20 links monotonic (start) to elapsed time (b).',
                         'Video start is approximate and recording can add load.',
                         'Check the trace for missing events and dropped packets before attribution.']
        (work/'session.json').write_text(json.dumps(meta,indent=2),encoding='utf-8')
        with zipfile.ZipFile(dest,'x',compression=zipfile.ZIP_DEFLATED,compresslevel=2) as z:
            for f in work.iterdir():
                if f.is_file():
                    z.write(f,f.name,compress_type=zipfile.ZIP_STORED if f.suffix=='.mp4' else zipfile.ZIP_DEFLATED)
        with zipfile.ZipFile(dest) as z:
            if z.testzip():
                raise RuntimeError('ZIP verification failed')
        print('Private evidence saved to',dest)
        if meta['partial']:
            print('Partial capture. See session.json for details.')
            return 2
        return 0

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--serial',help='ADB device when multiple are attached')
    p.add_argument('--output',default='.',help='local folder for private ZIPs')
    group = p.add_mutually_exclusive_group()
    group.add_argument('--snapshot',action='store_true',help='current app logs only, no gameplay or system trace')
    group.add_argument('--video',action='store_true',help='include display recording without sound')
    p.add_argument('--seconds',type=int,default=100,help='10 to 150, default 100')
    args = p.parse_args()
    if not 10 <= args.seconds <= 150:
        p.error('Use 10 to 150 seconds.')
    try:
        return capture(args)
    except (OSError, RuntimeError, subprocess.TimeoutExpired, EOFError, struct.error) as e:
        print('Capture failed -',e,file=sys.stderr)
        return 1

if __name__ == '__main__':
    sys.exit(main())
