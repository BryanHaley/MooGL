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
# Compares a run with its expected results.
#
#   tools/check_results.py EXPECTED ACTUAL [--name NAME] [--summary FILE]
#   tools/check_results.py EXPECTED ACTUAL --record
#
# ACTUAL is a .tsv (name<TAB>status), a glcts .qpa or an mgl_tests --json file.
# EXPECTED is a .tsv whose optional third column says why a case is expected to
# fail. --record writes it from ACTUAL, keeping a still-failing case's note and
# otherwise taking it from the comment (or section heading) above our own test
# or from the first matching line of tests/conformance/known-failures.tsv.
#
# The check fails on a case that newly fails, crashes or hangs, on a case that
# did not run, and on a passing case that becomes unsupported. A known failure
# that now passes is listed, so the expected file can be updated.
import argparse
import fnmatch
import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
KNOWN = os.path.join(ROOT, 'tests/conformance/known-failures.tsv')

GOOD = {'Pass', 'NotSupported', 'QualityWarning', 'CompatibilityWarning', 'Excluded', 'Skip'}
WORSE = {'Crash', 'Timeout', 'MemoryLimit', 'Terminated', 'Incomplete', 'NotRun', 'InternalError',
         'ResourceError'}


def load(path):
    res = {}
    if path.endswith('.json'):
        data = json.load(open(path))
        names = {'pass': 'Pass', 'fail': 'Fail', 'skip': 'Skip'}
        for t in data['tests']:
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


def known_rules():
    rules = []
    if os.path.exists(KNOWN):
        for line in open(KNOWN):
            if line.strip() and not line.startswith('#'):
                parts = line.rstrip('\n').split('\t')
                rules.append((parts[0], '\t'.join(p for p in parts[1:] if p)))
    return rules


def test_comments():
    """The comment above each of our tests, which names the spec section it checks."""
    notes = {}
    for d in ('tests/spec', 'tests/gpu'):
        folder = os.path.join(ROOT, d)
        for f in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
            if not f.endswith(('.c', '.cpp')):
                continue
            lines = open(os.path.join(folder, f), errors='replace').read().split('\n')
            heading = ''
            for i, line in enumerate(lines):
                h = re.match(r'(?:/\* -+|// -{3,}) (.+?) -+(?: \*/)?$', line)
                if h:
                    heading = h.group(1)
                m = re.match(r'GPU_TEST\((\w+),\s*(\w+)\)', line)
                if not m:
                    continue
                text, j = [], i - 1
                while j >= 0 and lines[j].lstrip().startswith('//'):
                    text.insert(0, lines[j].strip().lstrip('/').strip())
                    j -= 1
                if text or heading:
                    notes[m.group(1) + '.' + m.group(2)] = (' '.join(text) or heading)[:200]
    return notes


def old_notes(path):
    notes = {}
    if os.path.exists(path):
        for line in open(path):
            parts = line.rstrip('\n').split('\t')
            if len(parts) > 2 and not line.startswith('#'):
                notes[parts[0]] = parts[2]
    return notes


def record(expected, actual, ours):
    rules = known_rules()
    kept = old_notes(expected)
    comments = test_comments() if ours else {}
    missing = 0
    with open(expected, 'w') as f:
        f.write('# name\tstatus\twhy it fails (spec section, cause)\n')
        for name in sorted(actual):
            status = actual[name]
            note = ''
            if status not in GOOD:
                note = (kept.get(name) or comments.get(name)
                        or next((n for pat, n in rules if fnmatch.fnmatchcase(name, pat)), ''))
                missing += not note
            f.write(f'{name}\t{status}' + (f'\t{note}' if note else '') + '\n')
    print(f'wrote {expected}: {len(actual)} cases'
          + (f', {missing} failures without a note in tests/conformance/known-failures.tsv' if missing else ''))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('expected')
    ap.add_argument('actual')
    ap.add_argument('--name')
    ap.add_argument('--summary', help='append a markdown summary here (e.g. $GITHUB_STEP_SUMMARY)')
    ap.add_argument('--record', action='store_true', help='write EXPECTED from ACTUAL')
    a = ap.parse_args()

    actual = load(a.actual)
    if a.record:
        record(a.expected, actual, a.actual.endswith('.json'))
        return 0

    name = a.name or os.path.splitext(os.path.basename(a.expected))[0]
    expected = load(a.expected) if os.path.exists(a.expected) else {}
    if not expected:
        print(f'{name}: no expected results at {a.expected}; every failure counts as new')

    new, fixed, missing, added = [], [], [], []
    for case in sorted(set(expected) | set(actual)):
        e, r = expected.get(case), actual.get(case)
        if r is None:
            if e != 'Excluded':
                missing.append(case)
        elif e is None:
            if r in GOOD:
                added.append(case)
            else:
                new.append((case, '-', r))
        elif e in GOOD and r not in GOOD:
            new.append((case, e, r))
        elif e == 'Pass' and r == 'NotSupported':
            new.append((case, e, r))
        elif e not in GOOD and r in GOOD:
            fixed.append((case, e, r))
        elif e not in GOOD and r != e and r in WORSE:
            new.append((case, e, r))

    passed = sum(1 for s in actual.values() if s == 'Pass')
    known = sum(1 for c, s in actual.items() if s not in GOOD and expected.get(c) not in GOOD | {None})
    ok = not new and not missing

    print(f'{name}: {len(actual)} cases, {passed} pass, {known} known failures, '
          f'{len(new)} new failures, {len(missing)} missing, {len(fixed)} now passing')
    for c, e, r in new[:200]:
        print(f'  NEW    {c}: expected {e}, got {r}')
    for c in missing[:200]:
        print(f'  MISSING {c}')
    for c, e, r in fixed[:200]:
        print(f'  FIXED  {c}: expected {e}, got {r}')
    if added:
        print(f'  {len(added)} cases not in the expected file passed')

    if a.summary:
        with open(a.summary, 'a') as f:
            f.write(f'### {name}: {"passed" if ok else "FAILED"}\n\n'
                    f'| Cases | Pass | Known failures | New failures | Missing | Now passing |\n'
                    f'| ---: | ---: | ---: | ---: | ---: | ---: |\n'
                    f'| {len(actual)} | {passed} | {known} | {len(new)} | {len(missing)} | {len(fixed)} |\n\n')
            for c, e, r in new[:50]:
                f.write(f'- new failure: `{c}` ({e} → {r})\n')
            for c in missing[:50]:
                f.write(f'- did not run: `{c}`\n')
            for c, e, r in fixed[:50]:
                f.write(f'- now passing: `{c}`\n')
            f.write('\n')

    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
