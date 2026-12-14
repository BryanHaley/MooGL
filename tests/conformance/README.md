# Conformance baseline

`khr-gl46-baseline.tsv` is this library's result for every case of the Khronos GL CTS `KHR-GL46` list: one line per case, `name<TAB>status`, sorted.

To compare a new run against it:

```bash
make cts
python3 tools/cts_results.py tests/results/TestResults.qpa > /tmp/results.tsv
diff tests/conformance/khr-gl46-baseline.tsv /tmp/results.tsv
```

`make cts` runs `glcts` from `submodules/VK-GL-CTS/build/external/openglcts/modules` with an FBO surface of 64x64 and the `rgba8888d24s8` config. `CTS_CASE='KHR-GL46.<group>.*'` runs one group. A run of part of the list only matches the lines for that part.

## Result

Machine: Apple M1 Pro, macOS 27.

| Status | Cases |
| --- | ---: |
| Pass | 17,988 |
| Fail | 0 |
| NotSupported | 1,728 |
| Total | 19,716 |

## The config

`rgba8888d24s8` is the only config Khronos's must-pass list runs an FBO surface with. With no config (`make cts CTS_CONFIG=`), the suite's FBO gets a `DEPTH32F_STENCIL8` depth-stencil buffer. Two cases that hard-code `DEPTH24_STENCIL8` then blit depth or stencil between the two formats, which GL 4.6 §18.3.1 makes `GL_INVALID_OPERATION`, so they fail, correctly:

- `KHR-GL46.framebuffer_blit.multisampled_to_singlesampled_blit_depth_config_test`
- `KHR-GL46.framebuffer_blit.scissor_blit`

## A caution about the cube group

On a busy machine, macOS can kill two cases of the `texture_cube_map_array` group as a GPU hang (a long copy loop in one vertex invocation). The GPU restart that follows also throws away other programs' GPU work. On a quiet machine the group passes. Run it alone, on a quiet machine: `make cts CTS_CASE='KHR-GL46.texture_cube_map_array.*'`.
