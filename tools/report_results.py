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
# Prints a test run's counts and every case that didn't pass, and exits 1 if
# any didn't.
#
#   tools/report_results.py RESULTS [--name NAME] [--summary FILE]
#
# RESULTS is a tools/run_cts.py .tsv (name<TAB>status), a glcts .qpa or an
# mgl_tests --json file. --summary appends a markdown version to FILE (for
# $GITHUB_STEP_SUMMARY).
import argparse
import json
import os
import re
import sys

# Khronos counts these as passing. Excluded cases are listed in
# tests/conformance/cts-exclude.txt; our own tests skip with a stated reason.
OK = {'Pass', 'NotSupported', 'QualityWarning', 'CompatibilityWarning', 'Excluded', 'Skip'}
SUMMARY_LIMIT = 50


def load(path):
    res = {}
    if path.endswith('.json'):
        names = {'pass': 'Pass', 'fail': 'Fail', 'skip': 'Skip', 'crash': 'Crash'}
        for t in json.load(open(path))['tests']:
            res[t['suite'] + '.' + t['name']] = names.get(t['status'], t['status'])
    elif path.endswith('.qpa'):
        name = None
        for line in open(path, errors='replace'):
            if line.startswith('#beginTestCaseResult '):
                name = line.split(None, 1)[1].strip()
                res[name] = 'Incomplete'
            m = re.search(r'<Result StatusCode="([^"]+)"', line)
            if m and name:
                res[name] = m.group(1)
            if line.startswith('#endTestCaseResult'):
                name = None
    else:
        for line in open(path):
            if line.strip() and not line.startswith('#'):
                parts = line.rstrip('\n').split('\t')
                res[parts[0]] = parts[1] if len(parts) > 1 else 'Pass'
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('results')
    ap.add_argument('--name')
    ap.add_argument('--summary', help='append a markdown summary here (e.g. $GITHUB_STEP_SUMMARY)')
    a = ap.parse_args()

    name = a.name or os.path.splitext(os.path.basename(a.results))[0]
    if not os.path.exists(a.results):
        print(f'{name}: no results at {a.results}')
        if a.summary:
            with open(a.summary, 'a') as f:
                f.write(f'### {name}: FAILED\n\nNo results at `{a.results}`.\n\n')
        return 1

    res = load(a.results)
    counts = {}
    for status in res.values():
        counts[status] = counts.get(status, 0) + 1
    bad = sorted((n, s) for n, s in res.items() if s not in OK)
    failed = bool(bad) or not res

    print(f'{name}: {len(res)} cases, ' + ', '.join(f'{k} {v}' for k, v in sorted(counts.items())))
    for n, s in bad:
        print(f'  {s:<12} {n}')

    if a.summary:
        with open(a.summary, 'a') as f:
            f.write(f'### {name}: {"FAILED" if failed else "passed"}\n\n')
            f.write('| Status | Cases |\n| --- | ---: |\n')
            for k, v in sorted(counts.items()):
                f.write(f'| {k} | {v} |\n')
            f.write('\n')
            for n, s in bad[:SUMMARY_LIMIT]:
                f.write(f'- {s}: `{n}`\n')
            if len(bad) > SUMMARY_LIMIT:
                f.write(f'- and {len(bad) - SUMMARY_LIMIT} more; see the uploaded results\n')
            f.write('\n')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
