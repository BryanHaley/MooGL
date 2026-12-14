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
# Prints name<TAB>status for every case in the glcts logs given, sorted.
# Usage: tools/cts_results.py tests/results/TestResults.qpa [more.qpa ...]
import re
import sys

res = {}
for path in sys.argv[1:]:
    name = None
    for line in open(path, errors='replace'):
        m = re.match(r'#beginTestCaseResult (\S+)', line)
        if m:
            name = m.group(1)
            res[name] = 'Incomplete'
            continue
        m = re.search(r'<Result StatusCode="([^"]+)"', line)
        if m and name:
            res[name] = m.group(1)
        if line.startswith('#terminateTestCaseResult') and name:
            res[name] = 'Terminated'
        if line.startswith('#endTestCaseResult'):
            name = None

for k in sorted(res):
    print(f'{k}\t{res[k]}')
