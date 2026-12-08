/*
 * Copyright (C) The MooGL Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * test_gcl.c
 * An app in the shape Xcode builds for GCD OpenCL: kernel blocks generated
 * by Apple's openclc, linked to Apple's OpenCL.framework, then moved onto
 * MooCL.framework by tools/moogl-dropin. Apple's own gcl runs nothing on
 * Apple silicon.
 */

#include <OpenCL/opencl.h>
#include <math.h>
#include <stdio.h>

#include "gcl_kernels.cl.h"

enum { N = 256, LOCAL = 64, W = 16, H = 8 };

static int failed;

static void check(const char *name, int ok)
{
    printf("  %-5s %s\n", ok ? "ok" : "FAIL", name);
    failed |= !ok;
}

int main(void)
{
    dispatch_queue_t q = gcl_create_dispatch_queue(CL_DEVICE_TYPE_GPU, NULL);

    check("dispatch queue on a device", q && gcl_get_device_id_with_dispatch_queue(q));
    if (!q)
        return 1;

    static float in[N], out[N];
    for (int i = 0; i < N; i++)
        in[i] = i * 0.5f;
    float *gin = gcl_malloc(sizeof in, in, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR);
    float *gout = gcl_malloc(sizeof out, NULL, CL_MEM_READ_WRITE);
    __block float mapped = -1;
    dispatch_sync(q, ^{
        cl_ndrange r = { 1, { 0 }, { N }, { 0 } };
        square_kernel(&r, gin, gout);
        gcl_memcpy(out, gout, sizeof out);
        float *m = gcl_map_ptr(gout, CL_MAP_READ, sizeof out);
        mapped = m[3];
        gcl_unmap(m);
    });
    int bad = 0;
    for (int i = 0; i < N; i++)
        bad += out[i] != in[i] * in[i];
    check("buffer kernel block", !bad);
    check("map a gcl pointer", mapped == in[3] * in[3]);

    int *count = gcl_malloc(sizeof(int), NULL, CL_MEM_READ_WRITE);
    __block int n = -1;
    dispatch_sync(q, ^{
        int zero = 0;
        cl_ndrange r = { 1, { 0 }, { N }, { LOCAL } };
        gcl_memcpy(count, &zero, sizeof zero);
        builtins_kernel(&r, gin, gout, sizeof(float) * LOCAL, count);
        gcl_memcpy(out, gout, sizeof out);
        gcl_memcpy(&n, count, sizeof n);
    });
    bad = 0;
    for (int i = 0; i < N; i++) {
        int j = i - i % LOCAL + (i % LOCAL + 1) % LOCAL;
        bad += fabsf(out[i] - (sqrtf(in[j]) + in[j] + in[1])) > 1e-4f;
    }
    check("math, local memory and atomics", !bad && n == N);

    static float px[W * H * 4], res[W * H * 4];
    for (int i = 0; i < W * H * 4; i++)
        px[i] = i;
    cl_image_format f = { CL_RGBA, CL_FLOAT };
    cl_image src = gcl_create_image(&f, W, H, 1, NULL), dst = gcl_create_image(&f, W, H, 1, NULL);
    int *size = gcl_malloc(sizeof(int), NULL, CL_MEM_READ_WRITE);
    __block int wh = 0;
    dispatch_sync(q, ^{
        size_t origin[3] = { 0 }, region[3] = { W, H, 1 };
        cl_ndrange r = { 2, { 0 }, { W, H }, { 0 } };
        gcl_copy_ptr_to_image(src, px, origin, region);
        shift_kernel(&r, src, dst, CLK_NORMALIZED_COORDS_FALSE | CLK_ADDRESS_CLAMP_TO_EDGE | CLK_FILTER_NEAREST,
                     size);
        gcl_copy_image_to_ptr(res, dst, origin, region);
        gcl_memcpy(&wh, size, sizeof wh);
    });
    bad = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int c = 0; c < 4; c++) {
                int right = x + 1 < W ? x + 1 : W - 1;
                bad += res[(y * W + x) * 4 + c] != px[(y * W + right) * 4 + c] + px[(y * W + x) * 4 + c];
            }
    check("image kernel block with samplers", !bad && wh == W * 1000 + H);

    /* the same kernel block on the CPU device */
    dispatch_queue_t cq = gcl_create_dispatch_queue(CL_DEVICE_TYPE_CPU, NULL);
    cl_device_type type = 0;
    if (cq)
        clGetDeviceInfo(gcl_get_device_id_with_dispatch_queue(cq), CL_DEVICE_TYPE, sizeof type, &type, NULL);
    if (cq && type == CL_DEVICE_TYPE_CPU) {
        dispatch_sync(cq, ^{
            cl_ndrange r = { 1, { 0 }, { N }, { 0 } };
            square_kernel(&r, gin, gout);
            gcl_memcpy(out, gout, sizeof out);
        });
        bad = 0;
        for (int i = 0; i < N; i++)
            bad += out[i] != in[i] * in[i];
        dispatch_release(cq);
    }
    check("kernel block on the CPU device", cq && type == CL_DEVICE_TYPE_CPU && !bad);

    gcl_release_image(src);
    gcl_release_image(dst);
    gcl_free(gin);
    gcl_free(gout);
    gcl_free(count);
    gcl_free(size);
    dispatch_release(q);
    printf("gcl: %s\n", failed ? "FAILED" : "passed");
    return failed;
}
