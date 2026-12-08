#!/bin/bash
# Fetches the LLVM, SPIRV-Headers and SPIRV-Tools commits that clspv pins in
# its deps.json, one commit deep, into submodules/clspv/third_party.
set -eu
cd "$(dirname "$0")/../submodules/clspv"
python3 -I - <<'PY' | bash
import json
for c in json.load(open("deps.json"))["commits"]:
    d, u = c["subdir"], "https://github.com/" + c["subrepo"] + ".git"
    print(f'[ -d {d}/.git ] || (mkdir -p {d} && cd {d} && git init -q && git remote add origin {u} && git fetch -q --depth 1 origin {c["commit"]} && git checkout -q FETCH_HEAD && echo fetched {c["name"]}) &')
print("wait")
PY
