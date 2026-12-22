# Testing tiers and conformance

MooGL is tested in two tiers. [coverage.md](coverage.md) shows which tests cover each part of the GL 4.6 spec.

## Fast tier

The core suite (`tests/gpu` and `tests/unit`), built normally and again without the compatibility profile. It gives reasonable confidence that MooGL follows GL 4.6 core and the compatibility features it supports, without checking every edge case. It must always pass.

```bash
make test-fast
```

The second build lives in `build/nocompat`, so it doesn't replace `build/libmoogl.dylib`. `--require-gpu` makes the run fail when there is no Metal device, rather than skipping every GPU test.

It runs on every push to any branch, including `main`, in the macOS container on GitHub's hosted Linux runner (`.github/workflows/fast.yml`).

The macOS container is `ctrhub.bhaley.net/macos-container`, and its Metal runs in software on the CPU. A `tests/gpu` test that fails there but passes on a Mac is a `REAL_GPU_TEST`, with a comment saying why: `make test-fast` leaves it out, and the full tier runs it (`make test-fast REAL_GPU=1`). Make it a `GPU_TEST` again once the container can run it.

## Full tier

Everything in the fast tier, including its `REAL_GPU_TEST` cases, plus:

- the extended tests in `tests/spec`, both builds (`make spec-check`). These are spec-derived checks, including edge cases.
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

It runs on the self-hosted Mac mini for pull requests, for tags, and by hand (`.github/workflows/full.yml`). For version tags, `release.yml` runs it first, then builds the SDK on the same Mac mini. A release is published only if the tests pass; a pre-release such as `v1.2.3-rc1` is published either way. Pull requests from forks are skipped, so outside code never runs on the Mac mini; run those by hand after reading them.

Khronos also runs `KHR-GL46` and `KHR-GL42-COMPAT` at other surface sizes and on window surfaces. The full tier runs each list once, in the first FBO config listed above.

The closed `GTF-GL46` list, which Khronos needs for a conformance submission, is only available to Khronos members. [coverage.md](coverage.md) says which of our tests stand in for its areas.

## Pass or fail

Every step fails if any case in it doesn't pass. Khronos counts `NotSupported`, `QualityWarning` and `CompatibilityWarning` as passing, and so do we. Our own tests may skip, but only with a stated reason. `tools/report_results.py` lists each case that didn't pass and writes the counts to the job summary.

## Running the CTS lists

`tools/run_cts.py` builds the list's cases, leaves out those in [cts-exclude.txt](cts-exclude.txt), and runs `glcts` under `caffeinate`. It records a crash, a case that stops making progress for 15 minutes, or a `glcts` that grows past 12 GB against that one case, then carries on with the cases after it. The results go to `tests/results/<list>.tsv`, with the raw `glcts` logs beside them.

`cts-exclude.txt` is only for cases that hang or crash the machine. A case that just fails stays in, and fails the run.

`make cts CTS_CASE='KHR-GL46.<group>.*'` still runs part of `KHR-GL46` by hand, writing `tests/results/TestResults.qpa`.

## The FBO config

`rgba8888d24s8` is the only config Khronos's must-pass list runs an FBO surface with. With no config, the suite's FBO gets a `DEPTH32F_STENCIL8` depth-stencil buffer. Two cases that hard-code `DEPTH24_STENCIL8` then blit depth or stencil between the two formats, which GL 4.6 §18.3.1 makes `GL_INVALID_OPERATION`, so they fail, correctly:

- `KHR-GL46.framebuffer_blit.multisampled_to_singlesampled_blit_depth_config_test`
- `KHR-GL46.framebuffer_blit.scissor_blit`

## A caution about the cube group

On a busy machine, macOS can kill two cases of the `texture_cube_map_array` group as a GPU hang (a long copy loop in one vertex invocation). The GPU restart that follows also throws away other programs' GPU work. On a quiet machine the group passes, so the Mac mini should run nothing else during the full tier.
