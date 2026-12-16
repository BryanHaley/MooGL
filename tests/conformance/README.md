# Testing tiers and conformance

MooGL is tested in two tiers. [coverage.md](coverage.md) shows which tests cover each part of the GL 4.6 spec.

## Fast tier

The core suite (`tests/gpu` and `tests/unit`), built normally and again without the compatibility profile. It gives reasonable confidence that MooGL follows GL 4.6 core and the compatibility features it supports, without checking every edge case. It must always pass.

```bash
make test-fast
```

The second build lives in `build/nocompat`, so it doesn't replace `build/libmoogl.dylib`. `--require-gpu` makes the run fail when there is no Metal device, rather than skipping every GPU test.

It runs on every push to any branch, including `main`, on GitHub's hosted macOS runner (`.github/workflows/fast.yml`).

## Full tier

Everything in the fast tier, plus:

- the extended tests in `tests/spec`, both builds (`make spec-check`). These are spec-derived checks, including edge cases and known gaps.
- the window tests (`make window-test`). These need a logged-in desktop.
- five Khronos conformance lists, run with `glcts` (`make cts-check SUITE=<name>`):

| List | What it covers | Khronos config used |
| --- | --- | --- |
| `KHR-GL46` | GL 4.x features and shaders | FBO 64x64, `rgba8888d24s8`, seed 1 |
| `KHR-GL42-COMPAT` | compatibility-profile shaders | FBO 64x64, `rgba8888d24s8`, seed 1 |
| `KHR-Single-GL46` | subgroups, enhanced layouts, arrays of arrays, mesh shaders | FBO 64x64, `rgba8888d24s8`, seed 1 |
| `dEQP-GL45-ES3` | ES 3.0 state queries, error codes, indexed draw buffers, on a desktop context | FBO 256x256, `rgba8888d24s8ms0` |
| `dEQP-GL45-ES31` | ES 3.1 textures, framebuffers, buffers, program interfaces, debug output and more | FBO 256x256, `rgba8888d24s8ms0` |

```bash
tools/build_cts.sh              # once, and after the CTS submodule moves
make test-full                  # everything; runs every step, then reports which failed
tools/test_full.sh spec KHR-GL46   # just some steps
```

It runs on the self-hosted Mac mini for pull requests, for tags, and by hand (`.github/workflows/full.yml`). For version tags, `release.yml` runs it first and publishes only if it passes. Pull requests from forks are skipped, so outside code never runs on the Mac mini; run those by hand after reading them.

Khronos also runs `KHR-GL46` and `KHR-GL42-COMPAT` at other surface sizes and on window surfaces. The full tier runs each list once, in the first FBO config listed above.

The closed `GTF-GL46` list, which Khronos needs for a conformance submission, is only available to Khronos members. [coverage.md](coverage.md) says which of our tests stand in for its areas.

## Expected results

Each step of the full tier is compared with a file in `expected/`: one line per case, `name<TAB>status`, and for a known failure a third column saying why it fails (spec section and cause). `tools/check_results.py` fails the step when:

- a case newly fails, crashes, hangs or runs out of memory;
- a case doesn't run;
- a passing case becomes unsupported.

A known failure that starts passing is listed, so its line can be updated. Known failures are allowed for now; fixing them is separate work.

To refresh an expected file from a run:

```bash
python3 tools/check_results.py --record tests/conformance/expected/KHR-GL46.tsv tests/results/KHR-GL46.tsv
```

`--record` takes each failure's reason from the first matching line of [known-failures.tsv](known-failures.tsv). The expected files come from runs on the Mac mini.

## Running the CTS lists

`tools/run_cts.py` builds the list's cases, leaves out those in [cts-exclude.txt](cts-exclude.txt), and runs `glcts` under `caffeinate`. It records a crash, a case that stops making progress for 15 minutes, or a `glcts` that grows past 12 GB against that one case, then carries on with the cases after it. The results go to `tests/results/<list>.tsv`, with the raw `glcts` logs beside them.

`cts-exclude.txt` is only for cases that hang or crash the machine. A case that just fails stays in, as a known failure.

`make cts CTS_CASE='KHR-GL46.<group>.*'` still runs part of `KHR-GL46` by hand, writing `tests/results/TestResults.qpa`.

## The FBO config

`rgba8888d24s8` is the only config Khronos's must-pass list runs an FBO surface with. With no config, the suite's FBO gets a `DEPTH32F_STENCIL8` depth-stencil buffer. Two cases that hard-code `DEPTH24_STENCIL8` then blit depth or stencil between the two formats, which GL 4.6 §18.3.1 makes `GL_INVALID_OPERATION`, so they fail, correctly:

- `KHR-GL46.framebuffer_blit.multisampled_to_singlesampled_blit_depth_config_test`
- `KHR-GL46.framebuffer_blit.scissor_blit`

## A caution about the cube group

On a busy machine, macOS can kill two cases of the `texture_cube_map_array` group as a GPU hang (a long copy loop in one vertex invocation). The GPU restart that follows also throws away other programs' GPU work. On a quiet machine the group passes, so the Mac mini should run nothing else during the full tier.
