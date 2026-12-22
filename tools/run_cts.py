#!/usr/bin/env python3
# Copyright (C) The MooGL Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# Runs one conformance list with glcts and writes tests/results/<suite>.tsv
# (name<TAB>status for every case).
#
#   tools/run_cts.py SUITE [--lib build/libmoogl.dylib] [--mem-gb 12]
#                          [--case-timeout 900] [--timeout 28800]
#
# SUITE is one of the names in SUITES below. Cases listed in
# tests/conformance/cts-exclude.txt are not run and are recorded as Excluded.
# A crash, a case that makes no progress for --case-timeout seconds or a
# glcts that grows past --mem-gb is recorded against that case, and the run
# carries on with the cases after it.
import argparse
import fnmatch
import os
import re
import shutil
import signal
import subprocess
import sys
import time

from report_results import OK

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
CTS = os.path.join(ROOT, 'submodules/VK-GL-CTS')
BIN_DIR = os.path.join(CTS, 'build/external/openglcts/modules')
MUSTPASS = os.path.join(CTS, 'external/openglcts/data/gl_cts/data/mustpass/gl')
EXCLUDE = os.path.join(ROOT, 'tests/conformance/cts-exclude.txt')

# Khronos's first configuration for each list. The KHR lists run on an FBO
# surface; the dEQP lists don't name one, and their default framebuffer
# queries need the context's own.
FBO_64 = ['--deqp-surface-type=fbo', '--deqp-gl-config-name=rgba8888d24s8',
          '--deqp-surface-width=64', '--deqp-surface-height=64', '--deqp-base-seed=1']
DEQP_256_MS0 = ['--deqp-gl-config-name=rgba8888d24s8ms0', '--deqp-surface-width=256',
                '--deqp-surface-height=256']

SUITES = {
    'KHR-GL46':        {'pattern': 'KHR-GL46.*', 'args': FBO_64},
    'KHR-GL42-COMPAT': {'pattern': 'KHR-GL42-COMPAT.*', 'args': FBO_64},
    'KHR-Single-GL46': {'pattern': 'KHR-Single-GL46.*', 'args': FBO_64},
    'dEQP-GL45-ES3':   {'list': 'aosp_mustpass/main/gl45-es3-main.txt', 'args': DEQP_256_MS0},
    'dEQP-GL45-ES31':  {'list': 'aosp_mustpass/main/gl45-es31-main.txt', 'args': DEQP_256_MS0},
}

FINAL = re.compile(r'<Result StatusCode="([^"]+)"')

PROGRESS_SECONDS = 60


def read_excludes():
    rules = []
    if os.path.exists(EXCLUDE):
        for line in open(EXCLUDE):
            line = line.split('#', 1)[0].strip()
            if line:
                rules.append(line.split()[0])
    return rules


def excluded(name, rules):
    return any(fnmatch.fnmatchcase(name, r) for r in rules)


def glcts_env(lib):
    env = dict(os.environ)
    env['MGL_LIBRARY_PATH'] = lib
    # the conformance tests want GLSL as the spec has it
    env['MGL_LENIENT_GLSL'] = '0'
    return env


def list_cases(suite, lib):
    s = SUITES[suite]
    if 'list' in s:
        return [l.strip() for l in open(os.path.join(MUSTPASS, s['list'])) if l.strip()]

    # glcts reads its data files from its own folder, even to list cases
    # and some groups read the surface's pixel format while listing
    out = subprocess.run([os.path.join(BIN_DIR, 'glcts'), '--deqp-runmode=stdout-caselist',
                          '--deqp-case=' + s['pattern']] + s['args'], cwd=BIN_DIR, env=glcts_env(lib),
                         capture_output=True, text=True, check=True).stdout
    return [l.split(':', 1)[1].strip() for l in out.splitlines() if l.startswith('TEST:')]


def parse_qpa(path):
    """Returns ({case: status}, case still running when the log ended)."""
    res, name = {}, None
    if not os.path.exists(path):
        return res, None
    for line in open(path, errors='replace'):
        if line.startswith('#beginTestCaseResult '):
            name = line.split(None, 1)[1].strip()
            continue
        m = FINAL.search(line)
        if m and name:
            res[name] = m.group(1)
        if line.startswith('#terminateTestCaseResult') and name:
            res[name] = 'Crash'
            name = None
        if line.startswith('#endTestCaseResult'):
            name = None
    if name and name in res:
        name = None
    return res, name


def rss_kb(pid):
    out = subprocess.run(['ps', '-o', 'rss=', '-p', str(pid)], capture_output=True, text=True).stdout.strip()
    return int(out) if out.isdigit() else 0


class Progress:
    """Counts finished cases as glcts adds them to its log."""

    def __init__(self, qpa, done, failed, total):
        self.qpa, self.done, self.failed, self.total = qpa, done, failed, total
        self.offset, self.rest = 0, ''

    def show(self):
        if not os.path.exists(self.qpa):
            return
        with open(self.qpa, 'rb') as f:
            f.seek(self.offset)
            data = f.read()
        self.offset += len(data)
        # the last line may be half written
        text, _, self.rest = (self.rest + data.decode(errors='replace')).rpartition('\n')
        statuses = FINAL.findall(text)
        self.done += len(statuses)
        self.failed += sum(s not in OK for s in statuses)
        print(f'  {time.strftime("%H:%M")}  {self.done} of {self.total} done '
              f'({100 * self.done // self.total}%), {self.failed} failed', flush=True)


def run_part(suite, cases, part, args, lib, out_dir, mem_kb, case_timeout, deadline, done, failed):
    """Runs glcts over cases; returns (results, why it stopped)."""
    lst = os.path.join(out_dir, f'{suite}.part{part}.txt')
    qpa = os.path.join(out_dir, f'{suite}.part{part}.qpa')
    with open(lst, 'w') as f:
        f.write('\n'.join(cases) + '\n')
    if os.path.exists(qpa):
        os.remove(qpa)

    cmd = [os.path.join(BIN_DIR, 'glcts'), '--deqp-caselist-file=' + lst, '--deqp-log-filename=' + qpa,
           '--deqp-screen-rotation=unspecified', '--deqp-watchdog=disable'] + SUITES[suite]['args'] + args
    log = open(os.path.join(out_dir, f'{suite}.part{part}.log'), 'w')
    p = subprocess.Popen(cmd, cwd=BIN_DIR, env=glcts_env(lib), stdout=log, stderr=subprocess.STDOUT)
    awake = subprocess.Popen(['caffeinate', '-dimsu', '-w', str(p.pid)]) if shutil.which('caffeinate') else None

    progress = Progress(qpa, done, failed, done + len(cases))
    next_show = time.time() + PROGRESS_SECONDS
    stopped, last_size, last_change = None, -1, time.time()
    while p.poll() is None:
        time.sleep(2)
        size = os.path.getsize(qpa) if os.path.exists(qpa) else 0
        if size != last_size:
            last_size, last_change = size, time.time()
        if time.time() >= next_show:
            progress.show()
            next_show = time.time() + PROGRESS_SECONDS
        if rss_kb(p.pid) > mem_kb:
            stopped = 'MemoryLimit'
        elif time.time() - last_change > case_timeout:
            stopped = 'Timeout'
        elif time.time() > deadline:
            stopped = 'SuiteTimeout'
        if stopped:
            p.send_signal(signal.SIGKILL)
            p.wait()
    if awake:
        awake.wait()
    log.close()

    res, running = parse_qpa(qpa)
    if running and stopped != 'SuiteTimeout':
        res[running] = stopped or 'Crash'
    return res, stopped, p.returncode


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('suite', choices=sorted(SUITES))
    ap.add_argument('--lib', default=os.path.join(ROOT, 'build/libmoogl.dylib'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'tests/results'))
    ap.add_argument('--mem-gb', type=float, default=12)
    ap.add_argument('--case-timeout', type=int, default=900)
    ap.add_argument('--timeout', type=int, default=8 * 3600)
    ap.add_argument('--case', help='only cases matching this glob')
    ap.add_argument('extra', nargs='*', help='more glcts arguments, after --')
    a = ap.parse_args()

    os.makedirs(a.out, exist_ok=True)
    lib = os.path.abspath(a.lib)
    deadline = time.time() + a.timeout

    cases = list_cases(a.suite, lib)
    if a.case:
        cases = [c for c in cases if fnmatch.fnmatchcase(c, a.case)]

    rules = read_excludes()
    results = {c: 'Excluded' for c in cases if excluded(c, rules)}
    todo = [c for c in cases if c not in results]
    print(f'{a.suite}: {len(todo)} cases to run, {len(results)} excluded', flush=True)

    part, total = 0, len(todo)
    while todo and time.time() < deadline:
        res, stopped, code = run_part(a.suite, todo, part, a.extra, lib, a.out,
                                      a.mem_gb * 1024 * 1024, a.case_timeout, deadline, total - len(todo),
                                      sum(s not in OK for s in results.values()))
        results.update(res)
        left = [c for c in todo if c not in results]
        print(f'  part {part}: {len(res)} results, {len(left)} left'
              f'{", stopped: " + stopped if stopped else ""}{", exit " + str(code) if code else ""}', flush=True)
        if stopped == 'SuiteTimeout' or len(left) == len(todo):
            break
        todo, part = left, part + 1

    tsv = os.path.join(a.out, a.suite + '.tsv')
    with open(tsv, 'w') as f:
        for c in sorted(cases):
            f.write(f'{c}\t{results.get(c, "NotRun")}\n')

    counts = {}
    for c in cases:
        counts[results.get(c, 'NotRun')] = counts.get(results.get(c, 'NotRun'), 0) + 1
    print(f'{a.suite}: ' + ', '.join(f'{k} {v}' for k, v in sorted(counts.items())))
    print(f'wrote {tsv}')
    return 0 if 'NotRun' not in counts else 1


if __name__ == '__main__':
    sys.exit(main())
