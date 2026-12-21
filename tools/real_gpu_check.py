#!/usr/bin/env python3
# Copyright (C) The MooGL Project
#
# Runs the REAL_GPU_TEST cases one suite at a time and writes one line per
# test: name, result (pass, fail, skip, crash or hang) and the first failure
# message. A crash or hang only costs that test; the rest of its suite runs
# again without it. Meant for the macOS Container, to see which tests can
# become GPU_TEST again.
#
#   tools/real_gpu_check.py [build/mgl_tests] [results.tsv]

import collections, json, os, re, subprocess, sys, tempfile

exe = sys.argv[1] if len(sys.argv) > 1 else 'build/mgl_tests'
out_path = sys.argv[2] if len(sys.argv) > 2 else 'tests/results/real_gpu.tsv'
hang_seconds = int(os.environ.get('HANG_SECONDS', '600'))

listing = subprocess.run([exe, '--list'], capture_output=True, text=True).stdout
tests = [l.split()[0] for l in listing.splitlines() if l.endswith('[real gpu]')]
suites = collections.OrderedDict()
for t in tests:
    suites.setdefault(t.split('.')[0], []).append(t)

entry = re.compile(r'"suite": "([^"]*)", "name": "([^"]*)", "status": "([^"]*)"')
results = {}
out = open(out_path, 'w')

def record(name, status, message=''):
    results[name] = status
    out.write(f'{name}\t{status}\t{message}\n')
    out.flush()

def first_failure(log, name):
    # a test's FAIL lines come just before its "  fail <name> (...)" line
    first = ''
    for l in log.splitlines():
        s = l.strip()
        if s.startswith('FAIL') and not first:
            first = s[:300]
        elif s.startswith(('pass ', 'skip ', 'fail ')):
            if s.startswith('fail ' + name + ' '):
                return first
            first = ''
    return first

for suite, names in suites.items():
    left = list(names)
    while left:
        with tempfile.NamedTemporaryFile(suffix='.json', delete=False) as j:
            jpath = j.name
        try:
            p = subprocess.run([exe, '--require-gpu', '--filter', ','.join(left), '--json', jpath],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace',
                               timeout=hang_seconds)
            log, timed_out = p.stdout, False
        except subprocess.TimeoutExpired as e:
            log = (e.stdout or b'').decode(errors='replace') if isinstance(e.stdout, bytes) else (e.stdout or '')
            timed_out = True
        done = [(s + '.' + n, st) for s, n, st in entry.findall(open(jpath, errors='replace').read())]
        os.unlink(jpath)
        for name, st in done:
            if name in left:
                record(name, st, first_failure(log, name) if st in ('fail', 'crash') else '')
                left.remove(name)
        if timed_out and left:
            record(left.pop(0), 'hang')
        elif not done:
            for name in left:
                record(name, 'crash', 'the run ended before this test')
            left = []
        print(f'{suite}: {len(names) - len(left)}/{len(names)}', flush=True)

counts = collections.Counter(results.values())
print(' '.join(f'{k} {v}' for k, v in sorted(counts.items())))
