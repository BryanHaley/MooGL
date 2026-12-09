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
 * test_cl.c
 * MooCL's own tests: the things real OpenCL programs lean on.
 * Usage: mcl_tests [name-substring ...]
 */

#define CL_TARGET_OPENCL_VERSION 300
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#include <CL/cl.h>
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "il_kernels.h"

static double now(void);
static cl_context ctx;
static cl_command_queue queue;
static cl_device_id dev;
static int failed_checks;

#define CHECK(c, ...) do { if (!(c)) { printf("    FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); failed_checks++; return; } } while (0)
#define CL_OK(e) CHECK((e) == CL_SUCCESS, "%s = %d", #e, (int)(e))

static cl_kernel build(const char *src, const char *name)
{
    cl_int err;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    cl_kernel k;

    if (!p)
        return NULL;
    if (clBuildProgram(p, 1, &dev, NULL, NULL, NULL) != CL_SUCCESS) {
        char log[8192] = "";
        clGetProgramBuildInfo(p, dev, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL);
        printf("    build log:\n%s\n", log);
        clReleaseProgram(p);
        return NULL;
    }
    k = clCreateKernel(p, name, &err);
    clReleaseProgram(p);
    return k;
}

static cl_mem buffer(size_t size, const void *data)
{
    return clCreateBuffer(ctx, data ? CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR : CL_MEM_READ_WRITE, size, (void *)data, NULL);
}

static void platform_and_device_answer_queries(void)
{
    char name[256] = "", version[128] = "";
    cl_platform_id plat;
    cl_uint n = 0;
    size_t group = 0;

    CL_OK(clGetPlatformIDs(1, &plat, &n));
    CHECK(n == 1, "%u platforms", n);
    CL_OK(clGetPlatformInfo(plat, CL_PLATFORM_VERSION, sizeof version, version, NULL));
    CHECK(!strncmp(version, "OpenCL ", 7), "version '%s'", version);
    /* named as Apple's platform is, so apps turn it on; the vendor says who */
    CL_OK(clGetPlatformInfo(plat, CL_PLATFORM_NAME, sizeof name, name, NULL));
    CHECK(!strcmp(name, "Apple"), "platform name '%s'", name);
    CL_OK(clGetPlatformInfo(plat, CL_PLATFORM_VENDOR, sizeof name, name, NULL));
    CHECK(!strcmp(name, "The MooGL Project"), "platform vendor '%s'", name);
    cl_device_id first;
    cl_device_type type = 0;
    CL_OK(clGetDeviceIDs(plat, CL_DEVICE_TYPE_ALL, 1, &first, NULL));
    CL_OK(clGetDeviceInfo(first, CL_DEVICE_TYPE, sizeof type, &type, NULL));
    CHECK(type == CL_DEVICE_TYPE_GPU, "device 0 is not the GPU");
    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_NAME, sizeof name, name, NULL));
    CHECK(name[0], "empty device name");
    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_MAX_WORK_GROUP_SIZE, sizeof group, &group, NULL));
    CHECK(group >= 64, "max work-group size %zu", group);
    /* one space between names: parsers may read an empty name as any */
    char ext[8192] = "";
    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_EXTENSIONS, sizeof ext, ext, NULL));
    CHECK(!strstr(ext, "  ") && ext[0] != ' ', "extension list '%s'", ext);
}

static void vector_add(void)
{
    const char *src =
        "kernel void add(global const float *a, global const float *b, global float *c)\n"
        "{ size_t i = get_global_id(0); c[i] = a[i] + b[i]; }\n";
    enum { N = 100000 };
    float *a = malloc(N * 4), *b = malloc(N * 4), *c = calloc(N, 4);
    cl_kernel k = build(src, "add");
    size_t g = N;

    for (int i = 0; i < N; i++) {
        a[i] = (float)i;
        b[i] = 0.5f * (float)i;
    }
    CHECK(k, "build failed");
    cl_mem ma = buffer(N * 4, a), mb = buffer(N * 4, b), mc = buffer(N * 4, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof ma, &ma));
    CL_OK(clSetKernelArg(k, 1, sizeof mb, &mb));
    CL_OK(clSetKernelArg(k, 2, sizeof mc, &mc));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, mc, CL_TRUE, 0, N * 4, c, 0, NULL, NULL));
    for (int i = 0; i < N; i++)
        CHECK(c[i] == 1.5f * (float)i, "c[%d] = %g", i, c[i]);
    clReleaseMemObject(ma);
    clReleaseMemObject(mb);
    clReleaseMemObject(mc);
    clReleaseKernel(k);
    free(a);
    free(b);
    free(c);
}

static void scalar_arguments_and_global_offset(void)
{
    const char *src =
        "kernel void axpb(global int *out, int scale, float bias, char tag)\n"
        "{ size_t i = get_global_id(0); out[i] = (int)i * scale + (int)bias + tag; }\n";
    int out[64] = { 0 };
    cl_kernel k = build(src, "axpb");
    int scale = 3;
    float bias = 10.0f;
    char tag = 2;
    size_t off = 16, g = 32, l = 8;

    CHECK(k, "build failed");
    cl_mem m = buffer(sizeof out, out);
    CL_OK(clSetKernelArg(k, 0, sizeof m, &m));
    CL_OK(clSetKernelArg(k, 1, sizeof scale, &scale));
    CL_OK(clSetKernelArg(k, 2, sizeof bias, &bias));
    CL_OK(clSetKernelArg(k, 3, sizeof tag, &tag));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, &off, &g, &l, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, m, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    for (int i = 0; i < 64; i++) {
        int want = i >= 16 && i < 48 ? i * 3 + 12 : 0;
        CHECK(out[i] == want, "out[%d] = %d, want %d", i, out[i], want);
    }
    clReleaseMemObject(m);
    clReleaseKernel(k);
}

// A 3-element vector argument is the size of a 4-element one on the host.
static void three_element_vector_arguments(void)
{
    const char *src =
        "kernel void v3(global float *out, char3 c, float3 f)\n"
        "{ out[0] = c.x + c.y + c.z; out[1] = f.x * f.y * f.z; }\n";
    float out[2] = { 0 };
    cl_kernel k = build(src, "v3");
    cl_char3 c = { { 1, 2, 3 } };
    cl_float3 f = { { 2.0f, 3.0f, 4.0f } };
    size_t g = 1;

    CHECK(k, "build failed");
    cl_mem m = buffer(sizeof out, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof m, &m));
    CL_OK(clSetKernelArg(k, 1, sizeof c, &c));
    CL_OK(clSetKernelArg(k, 2, sizeof f, &f));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, m, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    CHECK(out[0] == 6.0f && out[1] == 24.0f, "got %g and %g", out[0], out[1]);
    clReleaseMemObject(m);
    clReleaseKernel(k);
}

static void ids_in_two_dimensions(void)
{
    const char *src =
        "kernel void ids(global uint *out)\n"
        "{\n"
        "    size_t x = get_global_id(0), y = get_global_id(1), w = get_global_size(0);\n"
        "    out[y * w + x] = (uint)(get_group_id(0) | get_group_id(1) << 4 | get_local_id(0) << 8 |\n"
        "                     get_local_id(1) << 12 | get_local_size(0) << 16 | get_num_groups(1) << 24);\n"
        "}\n";
    enum { W = 16, H = 12 };
    unsigned out[W * H];
    cl_kernel k = build(src, "ids");
    size_t g[2] = { W, H }, l[2] = { 4, 3 };

    CHECK(k, "build failed");
    cl_mem m = buffer(sizeof out, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof m, &m));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 2, NULL, g, l, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, m, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    for (unsigned y = 0; y < H; y++)
        for (unsigned x = 0; x < W; x++) {
            unsigned want = (x / 4) | (y / 3) << 4 | (x % 4) << 8 | (y % 3) << 12 | 4u << 16 | 4u << 24;
            CHECK(out[y * W + x] == want, "(%u,%u) = %#x, want %#x", x, y, out[y * W + x], want);
        }
    clReleaseMemObject(m);
    clReleaseKernel(k);
}

static void local_memory_reduction(void)
{
    const char *src =
        "kernel void sum(global const int *in, global int *out, local int *tmp)\n"
        "{\n"
        "    size_t l = get_local_id(0), n = get_local_size(0);\n"
        "    tmp[l] = in[get_global_id(0)];\n"
        "    barrier(CLK_LOCAL_MEM_FENCE);\n"
        "    for (size_t s = n / 2; s > 0; s /= 2) {\n"
        "        if (l < s) tmp[l] += tmp[l + s];\n"
        "        barrier(CLK_LOCAL_MEM_FENCE);\n"
        "    }\n"
        "    if (l == 0) out[get_group_id(0)] = tmp[0];\n"
        "}\n";
    enum { N = 1024 };
    int in[N], out[N];
    cl_kernel k = build(src, "sum");
    size_t g = N, max = 0;

    for (int i = 0; i < N; i++)
        in[i] = i;
    CHECK(k, "build failed");
    CL_OK(clGetKernelWorkGroupInfo(k, dev, CL_KERNEL_WORK_GROUP_SIZE, sizeof max, &max, NULL));
    cl_mem mi = buffer(sizeof in, in), mo = buffer(sizeof out, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof mi, &mi));
    CL_OK(clSetKernelArg(k, 1, sizeof mo, &mo));
    // the __local array's length changes with the work-group size
    for (size_t l = 16; l <= 256 && l <= max; l *= 4) {
        CL_OK(clSetKernelArg(k, 2, l * sizeof(int), NULL));
        CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, &l, 0, NULL, NULL));
        CL_OK(clEnqueueReadBuffer(queue, mo, CL_TRUE, 0, N / l * sizeof(int), out, 0, NULL, NULL));
        for (size_t b = 0; b < N / l; b++) {
            int want = 0;
            for (size_t i = b * l; i < (b + 1) * l; i++)
                want += (int)i;
            CHECK(out[b] == want, "size %zu, group %zu = %d, want %d", l, b, out[b], want);
        }
    }
    clReleaseMemObject(mi);
    clReleaseMemObject(mo);
    clReleaseKernel(k);
}

static void program_scope_constants(void)
{
    const char *src =
        "constant int table[8] = { 3, 1, 4, 1, 5, 9, 2, 6 };\n"
        "kernel void look(global int *out) { size_t i = get_global_id(0); out[i] = table[i % 8] * 10; }\n";
    int out[32];
    cl_kernel k = build(src, "look");
    size_t g = 32;
    static const int table[8] = { 3, 1, 4, 1, 5, 9, 2, 6 };

    CHECK(k, "build failed");
    cl_mem m = buffer(sizeof out, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof m, &m));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, m, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    for (int i = 0; i < 32; i++)
        CHECK(out[i] == table[i % 8] * 10, "out[%d] = %d", i, out[i]);
    clReleaseMemObject(m);
    clReleaseKernel(k);
}

static void global_atomics(void)
{
    const char *src =
        "kernel void count(global int *hist, global const int *v)\n"
        "{ atomic_add(&hist[v[get_global_id(0)] & 7], 1); atomic_max(&hist[8], v[get_global_id(0)]); }\n";
    enum { N = 4096 };
    int v[N], hist[9] = { 0 }, want[9] = { 0 };
    cl_kernel k = build(src, "count");
    size_t g = N;

    for (int i = 0; i < N; i++) {
        v[i] = (i * 2654435761u) >> 20;
        want[v[i] & 7]++;
        if (v[i] > want[8])
            want[8] = v[i];
    }
    CHECK(k, "build failed");
    cl_mem mh = buffer(sizeof hist, hist), mv = buffer(sizeof v, v);
    CL_OK(clSetKernelArg(k, 0, sizeof mh, &mh));
    CL_OK(clSetKernelArg(k, 1, sizeof mv, &mv));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, mh, CL_TRUE, 0, sizeof hist, hist, 0, NULL, NULL));
    for (int i = 0; i < 9; i++)
        CHECK(hist[i] == want[i], "bin %d = %d, want %d", i, hist[i], want[i]);
    clReleaseMemObject(mh);
    clReleaseMemObject(mv);
    clReleaseKernel(k);
}

static void math_builtins(void)
{
    const char *src =
        "kernel void m(global const float *x, global float *out)\n"
        "{ size_t i = get_global_id(0); float v = x[i];\n"
        "  out[4*i] = sqrt(v); out[4*i+1] = exp(v * 0.01f); out[4*i+2] = sin(v); out[4*i+3] = fma(v, 2.0f, 1.0f); }\n";
    enum { N = 256 };
    float x[N], out[4 * N];
    cl_kernel k = build(src, "m");
    size_t g = N;

    for (int i = 0; i < N; i++)
        x[i] = (float)i * 0.75f;
    CHECK(k, "build failed");
    cl_mem mx = buffer(sizeof x, x), mo = buffer(sizeof out, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof mx, &mx));
    CL_OK(clSetKernelArg(k, 1, sizeof mo, &mo));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, mo, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    for (int i = 0; i < N; i++) {
        float want[4] = { sqrtf(x[i]), expf(x[i] * 0.01f), sinf(x[i]), x[i] * 2.0f + 1.0f };
        for (int j = 0; j < 4; j++) {
            float d = out[4 * i + j] - want[j];
            CHECK(d < 1e-4f * (1 + want[j] * (want[j] < 0 ? -1 : 1)) && -d < 1e-4f * (1 + want[j] * (want[j] < 0 ? -1 : 1)),
                  "x=%g fn %d: %.8g, want %.8g", x[i], j, out[4 * i + j], want[j]);
        }
    }
    clReleaseMemObject(mx);
    clReleaseMemObject(mo);
    clReleaseKernel(k);
}

static void events_copy_fill_and_map(void)
{
    const char *src = "kernel void dbl(global int *a) { a[get_global_id(0)] *= 2; }\n";
    enum { N = 1000 };
    int pattern = 21, *mapped;
    cl_kernel k = build(src, "dbl");
    size_t g = N;
    cl_event done;
    cl_int status = 0, err;

    CHECK(k, "build failed");
    cl_mem a = buffer(N * 4, NULL), b = buffer(N * 4, NULL);
    CL_OK(clEnqueueFillBuffer(queue, a, &pattern, sizeof pattern, 0, N * 4, 0, NULL, NULL));
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, &done));
    CL_OK(clWaitForEvents(1, &done));
    CL_OK(clGetEventInfo(done, CL_EVENT_COMMAND_EXECUTION_STATUS, sizeof status, &status, NULL));
    CHECK(status == CL_COMPLETE, "status %d after wait", status);
    clReleaseEvent(done);
    CL_OK(clEnqueueCopyBuffer(queue, a, b, 0, 0, N * 4, 0, NULL, NULL));
    mapped = clEnqueueMapBuffer(queue, b, CL_TRUE, CL_MAP_READ, 0, N * 4, 0, NULL, NULL, &err);
    CL_OK(err);
    for (int i = 0; i < N; i++)
        CHECK(mapped[i] == 42, "b[%d] = %d", i, mapped[i]);
    CL_OK(clEnqueueUnmapMemObject(queue, b, mapped, 0, NULL, NULL));
    CL_OK(clFinish(queue));
    clReleaseMemObject(a);
    clReleaseMemObject(b);
    clReleaseKernel(k);
}

static void build_errors_come_back_in_the_log(void)
{
    const char *src = "kernel void broken(global int *a) { a[0] = not_declared; }\n";
    char log[4096] = "";
    cl_build_status st = CL_BUILD_NONE;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, NULL);

    CHECK(p, "no program");
    CHECK(clBuildProgram(p, 1, &dev, NULL, NULL, NULL) == CL_BUILD_PROGRAM_FAILURE, "build did not fail");
    CL_OK(clGetProgramBuildInfo(p, dev, CL_PROGRAM_BUILD_STATUS, sizeof st, &st, NULL));
    CHECK(st == CL_BUILD_ERROR, "status %d", st);
    CL_OK(clGetProgramBuildInfo(p, dev, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL));
    CHECK(strstr(log, "not_declared"), "log does not name the error: %s", log);
    clReleaseProgram(p);
}

static void bad_arguments_are_rejected(void)
{
    const char *src = "kernel void k(global int *a, int b) { a[0] = b; }\n";
    cl_kernel k = build(src, "k");
    cl_int err;
    size_t g = 3, l = 2;
    int v = 1;

    CHECK(k, "build failed");
    CHECK(clSetKernelArg(k, 2, sizeof v, &v) == CL_INVALID_ARG_INDEX, "index 2 accepted");
    CHECK(clSetKernelArg(k, 1, 2, &v) == CL_INVALID_ARG_SIZE, "short int accepted");
    CHECK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL) == CL_INVALID_KERNEL_ARGS, "unset args accepted");
    cl_mem m = buffer(16, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof m, &m));
    CL_OK(clSetKernelArg(k, 1, sizeof v, &v));
    CHECK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, &l, 0, NULL, NULL) == CL_INVALID_WORK_GROUP_SIZE, "3 split in 2s accepted");
    CHECK(clCreateKernel(NULL, "k", &err) == NULL && err == CL_INVALID_PROGRAM, "null program accepted");
    clReleaseMemObject(m);
    clReleaseKernel(k);
}

static cl_mem image(cl_mem_object_type type, cl_channel_order order, cl_channel_type ctype,
                    size_t w, size_t h, size_t d, const void *data)
{
    cl_image_format f = { order, ctype };
    cl_image_desc desc = { 0 };
    cl_int err;

    desc.image_type = type;
    desc.image_width = w;
    desc.image_height = h;
    desc.image_depth = type == CL_MEM_OBJECT_IMAGE3D ? d : 1;
    desc.image_array_size = type == CL_MEM_OBJECT_IMAGE2D_ARRAY ? d : 1;
    return clCreateImage(ctx, data ? CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR : CL_MEM_READ_WRITE,
                         &f, &desc, (void *)data, &err);
}

/* RGBA8 in, through a sampler argument, RGBA float out */
static void images_2d_through_a_kernel(void)
{
    const char *src =
        "kernel void k(read_only image2d_t in, sampler_t s, write_only image2d_t out) {\n"
        "  int2 p = (int2)(get_global_id(0), get_global_id(1));\n"
        "  float4 v = read_imagef(in, s, p);\n"
        "  v.w = get_image_width(in) + get_image_channel_order(in) * 0.0f;\n"
        "  write_imagef(out, p, v * 2.0f);\n"
        "}\n";
    enum { W = 37, H = 19 };
    unsigned char px[W * H * 4];
    float back[W * H * 4];
    cl_bool has = CL_FALSE;
    cl_int err;
    size_t g[2] = { W, H }, origin[3] = { 0 }, region[3] = { W, H, 1 };

    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_IMAGE_SUPPORT, sizeof has, &has, NULL));
    CHECK(has, "no image support");
    for (int i = 0; i < W * H * 4; i++)
        px[i] = (unsigned char)(i * 7);
    cl_kernel k = build(src, "k");
    CHECK(k, "build failed");
    cl_mem in = image(CL_MEM_OBJECT_IMAGE2D, CL_RGBA, CL_UNORM_INT8, W, H, 1, px);
    cl_mem out = image(CL_MEM_OBJECT_IMAGE2D, CL_RGBA, CL_FLOAT, W, H, 1, NULL);
    cl_sampler s = clCreateSampler(ctx, CL_FALSE, CL_ADDRESS_CLAMP_TO_EDGE, CL_FILTER_NEAREST, &err);
    CHECK(in && out && s, "image or sampler creation failed");
    CL_OK(clSetKernelArg(k, 0, sizeof in, &in));
    CL_OK(clSetKernelArg(k, 1, sizeof s, &s));
    CL_OK(clSetKernelArg(k, 2, sizeof out, &out));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 2, NULL, g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadImage(queue, out, CL_TRUE, origin, region, 0, 0, back, 0, NULL, NULL));
    for (int i = 0; i < W * H * 4; i++) {
        float want = i % 4 == 3 ? W * 2.0f : px[i] / 255.0f * 2.0f;
        CHECK(fabsf(back[i] - want) < 1e-5f, "out[%d] = %f, want %f", i, back[i], want);
    }
    clReleaseSampler(s);
    clReleaseMemObject(in);
    clReleaseMemObject(out);
    clReleaseKernel(k);
}

/* a sampler written in the source, filtering between two pixels */
static void image_linear_sampling(void)
{
    const char *src =
        "constant sampler_t s = CLK_NORMALIZED_COORDS_TRUE | CLK_ADDRESS_CLAMP_TO_EDGE | CLK_FILTER_LINEAR;\n"
        "kernel void k(read_only image2d_t in, global float *out) {\n"
        "  out[0] = read_imagef(in, s, (float2)(0.25f, 0.5f)).x;\n"
        "  out[1] = read_imagef(in, s, (float2)(0.375f, 0.5f)).x;\n"
        "}\n";
    float px[4] = { 0, 1, 0, 0 }, back[2];
    size_t g = 1;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    cl_mem in = image(CL_MEM_OBJECT_IMAGE2D, CL_R, CL_FLOAT, 4, 1, 1, px);
    cl_mem out = buffer(sizeof back, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof in, &in));
    CL_OK(clSetKernelArg(k, 1, sizeof out, &out));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, out, CL_TRUE, 0, sizeof back, back, 0, NULL, NULL));
    CHECK(fabsf(back[0] - 0.5f) < 1e-3f, "between pixels 0 and 1: %f, want 0.5", back[0]);
    CHECK(fabsf(back[1] - 1.0f) < 1e-3f, "pixel 1's center: %f, want 1", back[1]);
    clReleaseMemObject(in);
    clReleaseMemObject(out);
    clReleaseKernel(k);
}

/* 3D and 2D array images, read and written by a kernel. One sampler
   argument for both crashes clspv, hence two. */
static void images_3d_and_arrays(void)
{
    const char *src =
        "kernel void k(read_only image3d_t a, read_only image2d_array_t b, write_only image2d_array_t c,\n"
        "              sampler_t s, sampler_t s2, global int *out) {\n"
        "  int x = get_global_id(0), y = get_global_id(1), z = get_global_id(2);\n"
        "  int va = read_imagei(a, s, (int4)(x, y, z, 0)).x;\n"
        "  int vb = read_imagei(b, s2, (int4)(x, y, z, 0)).x;\n"
        "  out[(z * 3 + y) * 4 + x] = va * 1000 + vb;\n"
        "  write_imagei(c, (int4)(x, y, z, 0), (int4)(va + vb, 0, 0, 0));\n"
        "}\n";
    enum { W = 4, H = 3, D = 2, N = W * H * D };
    int va[N], vb[N], back[N], cback[N];
    size_t g[3] = { W, H, D }, origin[3] = { 0 }, region[3] = { W, H, D };
    cl_int err;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    for (int i = 0; i < N; i++) {
        va[i] = i + 1;
        vb[i] = 100 + i;
    }
    cl_mem a = image(CL_MEM_OBJECT_IMAGE3D, CL_R, CL_SIGNED_INT32, W, H, D, va);
    cl_mem b = image(CL_MEM_OBJECT_IMAGE2D_ARRAY, CL_R, CL_SIGNED_INT32, W, H, D, vb);
    cl_mem c = image(CL_MEM_OBJECT_IMAGE2D_ARRAY, CL_R, CL_SIGNED_INT32, W, H, D, NULL);
    cl_mem out = buffer(sizeof back, NULL);
    cl_sampler s = clCreateSampler(ctx, CL_FALSE, CL_ADDRESS_NONE, CL_FILTER_NEAREST, &err);
    CHECK(a && b && c && s, "image or sampler creation failed");
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clSetKernelArg(k, 1, sizeof b, &b));
    CL_OK(clSetKernelArg(k, 2, sizeof c, &c));
    CL_OK(clSetKernelArg(k, 3, sizeof s, &s));
    CL_OK(clSetKernelArg(k, 4, sizeof s, &s));
    CL_OK(clSetKernelArg(k, 5, sizeof out, &out));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 3, NULL, g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, out, CL_TRUE, 0, sizeof back, back, 0, NULL, NULL));
    CL_OK(clEnqueueReadImage(queue, c, CL_TRUE, origin, region, 0, 0, cback, 0, NULL, NULL));
    for (int i = 0; i < N; i++) {
        CHECK(back[i] == va[i] * 1000 + vb[i], "out[%d] = %d, want %d", i, back[i], va[i] * 1000 + vb[i]);
        CHECK(cback[i] == va[i] + vb[i], "c[%d] = %d, want %d", i, cback[i], va[i] + vb[i]);
    }
    clReleaseSampler(s);
    clReleaseMemObject(a);
    clReleaseMemObject(b);
    clReleaseMemObject(c);
    clReleaseMemObject(out);
    clReleaseKernel(k);
}

/* binding 1 is an image in one kernel and a buffer in the other */
static void image_and_buffer_kernels_in_one_program(void)
{
    const char *src =
        "kernel void img(global float *a, read_only image2d_t i) { a[0] = read_imagef(i, (int2)(0, 0)).x; }\n"
        "kernel void cpy(global float *a, global const float *b) { a[get_global_id(0)] = b[get_global_id(0)] + 1.0f; }\n";
    float in[4] = { 1, 2, 3, 4 }, back[4];
    size_t g = 4;
    cl_kernel k = build(src, "cpy");

    CHECK(k, "build failed");
    cl_mem a = buffer(sizeof back, NULL), b = buffer(sizeof in, in);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clSetKernelArg(k, 1, sizeof b, &b));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, a, CL_TRUE, 0, sizeof back, back, 0, NULL, NULL));
    for (int i = 0; i < 4; i++)
        CHECK(back[i] == in[i] + 1, "a[%d] = %f", i, back[i]);
    clReleaseMemObject(a);
    clReleaseMemObject(b);
    clReleaseKernel(k);
}

/* a buffer picked from a private array of pointers at run time */
static void pointer_array_indexed_at_run_time(void)
{
    const char *src =
        "kernel void k(global float *a, global float *b, global float *c, global float *d, int s) {\n"
        "  global float *p[4] = { a, b, c, d };\n"
        "  int x = get_global_id(0);\n"
        "  for (int i = 0; i < 4; i++) {\n"
        "    const int j = (x % 3 == s) ? 1 : 0;\n"
        "    p[i ^ j][x] = i;\n"
        "  }\n"
        "}\n";
    enum { N = 6 };
    float back[4][N];
    cl_mem m[4];
    int s = 1;
    size_t g = N;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    for (int i = 0; i < 4; i++) {
        m[i] = buffer(sizeof back[0], NULL);
        CL_OK(clSetKernelArg(k, i, sizeof m[i], &m[i]));
    }
    CL_OK(clSetKernelArg(k, 4, sizeof s, &s));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    for (int i = 0; i < 4; i++)
        CL_OK(clEnqueueReadBuffer(queue, m[i], CL_TRUE, 0, sizeof back[0], back[i], 0, NULL, NULL));
    for (int i = 0; i < 4; i++)
        for (int x = 0; x < N; x++) {
            int j = x % 3 == s;
            CHECK(back[i][x] == (float)(i ^ j), "buffer %d [%d] = %f, want %d", i, x, back[i][x], i ^ j);
        }
    for (int i = 0; i < 4; i++)
        clReleaseMemObject(m[i]);
    clReleaseKernel(k);
}

/* __local and __global pointers picked in a loop, as darktable's X-Trans
   demosaic does */
static void pointers_picked_in_a_loop(void)
{
    const char *src =
        "kernel void k(global float *out, global const char2 *off, local float *buf, int stride) {\n"
        "  int l = get_local_id(0);\n"
        "  for (int i = 0; i < 8; i++) buf[l * 8 + i] = l * 8 + i;\n"
        "  barrier(CLK_LOCAL_MEM_FENCE);\n"
        "  local float *b = buf + l + stride;\n"
        "  local float *p = b;\n"
        "  global const char2 *h = off;\n"
        "  for (int n = 0; n < 4; n++) {\n"
        "    if (off[n].x == 1) continue;\n"
        "    p = b + mad24(off[n].y, stride, off[n].x);\n"
        "    h = off + n * 8;\n"
        "  }\n"
        "  float s = 0.0f;\n"
        "  for (int c = 0; c < 6; c++) s += p[mad24(h[c].y, stride, h[c].x)];\n"
        "  out[get_global_id(0)] = s;\n"
        "}\n";
    enum { L = 8 };
    cl_char2 off[32];
    float back[L];
    int stride = 1;
    size_t g = L, l = L;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    for (int i = 0; i < 32; i++) {
        off[i].s[0] = (cl_char)(i % 3);
        off[i].s[1] = (cl_char)(i % 2);
    }
    off[1].s[0] = off[3].s[0] = 1;
    cl_mem out = buffer(sizeof back, NULL), o = buffer(sizeof off, off);
    CL_OK(clSetKernelArg(k, 0, sizeof out, &out));
    CL_OK(clSetKernelArg(k, 1, sizeof o, &o));
    CL_OK(clSetKernelArg(k, 2, L * 8 * sizeof(float), NULL));
    CL_OK(clSetKernelArg(k, 3, sizeof stride, &stride));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, &l, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, out, CL_TRUE, 0, sizeof back, back, 0, NULL, NULL));
    for (int x = 0; x < L; x++) {
        int b = x + stride, p = b, h = 0;
        float want = 0;
        for (int n = 0; n < 4; n++) {
            if (off[n].s[0] == 1)
                continue;
            p = b + off[n].s[1] * stride + off[n].s[0];
            h = n * 8;
        }
        for (int c = 0; c < 6; c++)
            want += p + off[h + c].s[1] * stride + off[h + c].s[0];
        CHECK(back[x] == want, "out[%d] = %f, want %f", x, back[x], want);
    }
    clReleaseMemObject(out);
    clReleaseMemObject(o);
    clReleaseKernel(k);
}

/* the device says 3.x and builds and runs OpenCL C 3.0 */
static void opencl_3_builds(void)
{
    char version[256] = "";
    const char *src =
        "kernel void k(global int *a) {\n"
        "#if __OPENCL_C_VERSION__ >= 300 && defined(__opencl_c_int64)\n"
        "  a[get_global_id(0)] = 30;\n"
        "#endif\n"
        "}\n";
    int v[4] = { 0 };
    size_t g = 4;
    cl_int err;

    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_VERSION, sizeof version, version, NULL));
    CHECK(!strncmp(version, "OpenCL 3.", 9), "version %s", version);
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", NULL, NULL));
    cl_kernel k = clCreateKernel(p, "k", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel: %d", err);
    cl_mem a = buffer(sizeof v, v);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, a, CL_TRUE, 0, sizeof v, v, 0, NULL, NULL));
    for (int i = 0; i < 4; i++)
        CHECK(v[i] == 30, "a[%d] = %d", i, v[i]);
    clReleaseMemObject(a);
    clReleaseKernel(k);
}

/* a range that isn't a multiple of the local size: the last groups are
   smaller, on devices that support it */
static void non_uniform_work_groups(void)
{
    const char *src =
        "kernel void k(global uint *out) {\n"
        "  uint i = get_global_id(1) * get_global_size(0) + get_global_id(0);\n"
        "  out[4 * i + 0] = get_local_size(0) * 100 + get_local_size(1);\n"
        "  out[4 * i + 1] = get_group_id(0) * 100 + get_group_id(1);\n"
        "  out[4 * i + 2] = get_enqueued_local_size(0) * 100 + get_num_groups(0);\n"
        "  out[4 * i + 3] = get_local_id(0) * 100 + get_local_id(1);\n"
        "}\n";
    enum { W = 37, H = 5, LW = 8, LH = 4 };
    size_t g[2] = { W, H }, l[2] = { LW, LH };
    cl_uint out[W * H * 4];
    cl_bool supported = CL_FALSE;
    cl_int err;

    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_NON_UNIFORM_WORK_GROUP_SUPPORT, sizeof supported,
                          &supported, NULL));
    if (!supported)
        return;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", NULL, NULL));
    cl_kernel k = clCreateKernel(p, "k", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel: %d", err);
    memset(out, 0xff, sizeof out);
    cl_mem b = buffer(sizeof out, out);
    CL_OK(clSetKernelArg(k, 0, sizeof b, &b));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 2, NULL, g, l, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const cl_uint *o = out + 4 * (y * W + x);
            cl_uint lw = x < W / LW * LW ? LW : W % LW, lh = y < H / LH * LH ? LH : H % LH;
            CHECK(o[0] == lw * 100 + lh, "(%d,%d) local size %u", x, y, o[0]);
            CHECK(o[1] == (cl_uint)(x / LW * 100 + y / LH), "(%d,%d) group %u", x, y, o[1]);
            CHECK(o[2] == LW * 100 + (W + LW - 1) / LW, "(%d,%d) enqueued %u", x, y, o[2]);
            CHECK(o[3] == (cl_uint)(x % LW * 100 + y % LH), "(%d,%d) local id %u", x, y, o[3]);
        }
    clReleaseMemObject(b);
    clReleaseKernel(k);
}

/* sub-group sizes and sums, with a last sub-group that isn't full and a
   64-bit sum, on devices with sub-groups. clGetKernelSubGroupInfo is looked
   up at run time, as Apple's OpenCL has none. */
static void sub_groups(void)
{
    const char *src =
        "#pragma OPENCL EXTENSION cl_khr_subgroups : enable\n"
        "kernel void k(global uint *out, global ulong *big) {\n"
        "  uint i = get_global_id(0);\n"
        "  out[2 * i] = get_sub_group_size();\n"
        "  out[2 * i + 1] = sub_group_reduce_add(get_sub_group_local_id() + 1);\n"
        "  big[i] = sub_group_reduce_add((ulong)i << 33);\n"
        "}\n";
    enum { N = 40 };
    size_t g = N, l = N;
    cl_uint out[2 * N];
    cl_ulong big[N];
    cl_uint max_sub_groups = 0;
    cl_int err;

    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_MAX_NUM_SUB_GROUPS, sizeof max_sub_groups,
                          &max_sub_groups, NULL));
    if (!max_sub_groups)
        return;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", NULL, NULL));
    cl_kernel k = clCreateKernel(p, "k", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel: %d", err);
    cl_int (*sub_group_info)(cl_kernel, cl_device_id, cl_kernel_sub_group_info, size_t,
                             const void *, size_t, void *, size_t *)
        = (cl_int (*)(cl_kernel, cl_device_id, cl_kernel_sub_group_info, size_t, const void *,
                      size_t, void *, size_t *))dlsym(RTLD_DEFAULT, "clGetKernelSubGroupInfo");
    size_t sg_size = 0;
    CHECK(sub_group_info, "no clGetKernelSubGroupInfo");
    CL_OK(sub_group_info(k, dev, CL_KERNEL_MAX_SUB_GROUP_SIZE_FOR_NDRANGE, sizeof l, &l,
                         sizeof sg_size, &sg_size, NULL));
    CHECK(sg_size > 0 && sg_size <= N, "sub-group size %zu", sg_size);
    cl_mem b = buffer(sizeof out, NULL), bb = buffer(sizeof big, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof b, &b));
    CL_OK(clSetKernelArg(k, 1, sizeof bb, &bb));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, &l, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, bb, CL_TRUE, 0, sizeof big, big, 0, NULL, NULL));
    for (cl_uint i = 0; i < N; i++) {
        cl_uint first = i / sg_size * sg_size, n = N - first < sg_size ? N - first : sg_size;
        cl_ulong sum = 0;
        for (cl_uint j = first; j < first + n; j++)
            sum += (cl_ulong)j << 33;
        CHECK(out[2 * i] == n, "item %u: sub-group size %u, want %u", i, out[2 * i], n);
        CHECK(out[2 * i + 1] == n * (n + 1) / 2, "item %u: sum %u", i, out[2 * i + 1]);
        CHECK(big[i] == sum, "item %u: 64-bit sum %llx", i, (unsigned long long)big[i]);
    }
    clReleaseMemObject(b);
    clReleaseMemObject(bb);
    clReleaseKernel(k);
}

static int has_feature(const char *name)
{
    cl_name_version features[64];
    size_t size = 0;

    if (clGetDeviceInfo(dev, CL_DEVICE_OPENCL_C_FEATURES, sizeof features, features, &size))
        return 0;
    for (size_t i = 0; i < size / sizeof features[0]; i++)
        if (!strcmp(features[i].name, name))
            return 1;
    return 0;
}

/* program-scope variables keep their values between launches, start from
   their initializers, and can point at each other */
static void program_scope_variables(void)
{
    const char *src =
        "global int counter = 5;\n"
        "global float table[4] = { 1, 2, 3, 4 };\n"
        "global int *where = &counter;\n"
        "kernel void bump(global int *out) {\n"
        "  counter += 1;\n"
        "  out[0] = counter;\n"
        "  out[1] = *where;\n"
        "  out[2] = (int)table[2];\n"
        "}\n";
    int out[3];
    size_t g = 1, total = 0;
    cl_int err;

    if (!has_feature("__opencl_c_program_scope_global_variables"))
        return;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    CHECK(p, "no program");
    err = clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", NULL, NULL);
    if (err != CL_SUCCESS) {
        char log[4096] = "";
        clGetProgramBuildInfo(p, dev, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL);
        CHECK(0, "build failed %d: %s", err, log);
    }
    CL_OK(clGetProgramBuildInfo(p, dev, CL_PROGRAM_BUILD_GLOBAL_VARIABLE_TOTAL_SIZE,
                                sizeof total, &total, NULL));
    CHECK(total >= 4 + 16 + 8, "total size %zu", total);
    cl_kernel k = clCreateKernel(p, "bump", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel: %d", err);
    cl_mem b = buffer(sizeof out, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof b, &b));
    for (int run = 1; run <= 2; run++) {
        CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
        CL_OK(clEnqueueReadBuffer(queue, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
        CHECK(out[0] == 5 + run && out[1] == 5 + run && out[2] == 3,
              "run %d: %d %d %d", run, out[0], out[1], out[2]);
    }
    clReleaseMemObject(b);
    clReleaseKernel(k);
}

/* work-group reductions, scans and broadcasts across several sub-groups,
   with a last one that isn't full */
static void work_group_functions(void)
{
    const char *src =
        "kernel void k(global int *out) {\n"
        "  int x = (int)get_local_id(0) * 7 % 13 - 5;\n"
        "  uint i = get_global_id(0);\n"
        "  out[4 * i] = work_group_reduce_add(x);\n"
        "  out[4 * i + 1] = work_group_scan_inclusive_max(x);\n"
        "  out[4 * i + 2] = work_group_scan_exclusive_add(x);\n"
        "  out[4 * i + 3] = work_group_broadcast(x, (size_t)37);\n"
        "}\n";
    enum { N = 100 };
    size_t g = N, l = N;
    int out[4 * N];
    cl_int err;

    if (!has_feature("__opencl_c_work_group_collective_functions"))
        return;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", NULL, NULL));
    cl_kernel k = clCreateKernel(p, "k", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel: %d", err);
    cl_mem b = buffer(sizeof out, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof b, &b));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, &l, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    int sum = 0, max = -100, before = 0;
    for (int i = 0; i < N; i++)
        sum += i * 7 % 13 - 5;
    for (int i = 0; i < N; i++) {
        int x = i * 7 % 13 - 5;
        max = x > max ? x : max;
        CHECK(out[4 * i] == sum, "item %d: sum %d, want %d", i, out[4 * i], sum);
        CHECK(out[4 * i + 1] == max, "item %d: max %d, want %d", i, out[4 * i + 1], max);
        CHECK(out[4 * i + 2] == before, "item %d: exclusive %d, want %d", i, out[4 * i + 2], before);
        CHECK(out[4 * i + 3] == 37 * 7 % 13 - 5, "item %d: broadcast %d", i, out[4 * i + 3]);
        before += x;
    }
    clReleaseMemObject(b);
    clReleaseKernel(k);
}

/* half arithmetic and math on devices with cl_khr_fp16 */
static void half_precision(void)
{
    const char *src =
        "#pragma OPENCL EXTENSION cl_khr_fp16 : enable\n"
        "kernel void k(global ushort *out, float f) {\n"
        "  half a = (half)f, b = a + 0.75h;\n"
        "  out[0] = as_ushort(a * b);\n"
        "  out[1] = as_ushort(sqrt(b));\n"
        "  out[2] = as_ushort(fma(a, b, a));\n"
        "  vstore_half(convert_float(a * b), 3, (global half *)out);\n"
        "}\n";
    char ext[4096] = "";
    cl_ushort out[4];
    float f = 1.5f;
    size_t g = 1;
    cl_int err;

    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_EXTENSIONS, sizeof ext, ext, NULL));
    if (!strstr(ext, "cl_khr_fp16"))
        return;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, NULL, NULL, NULL));
    cl_kernel k = clCreateKernel(p, "k", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel: %d", err);
    cl_mem b = buffer(sizeof out, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof b, &b));
    CL_OK(clSetKernelArg(k, 1, sizeof f, &f));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    /* 1.5 * 2.25 = 3.375, sqrt(2.25) = 1.5, 1.5 * 2.25 + 1.5 = 4.875 */
    CHECK(out[0] == 0x42c0 && out[1] == 0x3e00 && out[2] == 0x44e0 && out[3] == 0x42c0,
          "got %04x %04x %04x %04x", out[0], out[1], out[2], out[3]);
    clReleaseMemObject(b);
    clReleaseKernel(k);
}

/* coarse-grain SVM: a linked list the host builds and the kernel walks,
   and a pointer the kernel stores that the host follows. The SVM calls are
   looked up at run time, as Apple's OpenCL has none. */
typedef struct svm_node { int value; struct svm_node *next; } svm_node;

static void svm_linked_list(void)
{
    const char *src =
        "typedef struct node { int value; global struct node *next; } node;\n"
        "kernel void walk(global node *head, global ulong *out) {\n"
        "  int sum = 0;\n"
        "  for (global node *n = head; n; n = n->next) sum += n->value;\n"
        "  out[0] = sum;\n"
        "  out[1] = (ulong)head->next;\n"
        "  head[3].next = head;\n"
        "}\n";
    void *(*svm_alloc)(cl_context, cl_svm_mem_flags, size_t, cl_uint) =
        (void *(*)(cl_context, cl_svm_mem_flags, size_t, cl_uint))dlsym(RTLD_DEFAULT, "clSVMAlloc");
    void (*svm_free)(cl_context, void *) = (void (*)(cl_context, void *))dlsym(RTLD_DEFAULT, "clSVMFree");
    cl_int (*set_arg)(cl_kernel, cl_uint, const void *) =
        (cl_int (*)(cl_kernel, cl_uint, const void *))dlsym(RTLD_DEFAULT, "clSetKernelArgSVMPointer");
    cl_int (*map)(cl_command_queue, cl_bool, cl_map_flags, void *, size_t, cl_uint, const cl_event *, cl_event *) =
        (cl_int (*)(cl_command_queue, cl_bool, cl_map_flags, void *, size_t, cl_uint, const cl_event *, cl_event *))
            dlsym(RTLD_DEFAULT, "clEnqueueSVMMap");
    cl_int (*unmap)(cl_command_queue, void *, cl_uint, const cl_event *, cl_event *) =
        (cl_int (*)(cl_command_queue, void *, cl_uint, const cl_event *, cl_event *))dlsym(RTLD_DEFAULT, "clEnqueueSVMUnmap");
    cl_device_svm_capabilities caps = 0;
    size_t g = 1;
    cl_int err;

    if (clGetDeviceInfo(dev, CL_DEVICE_SVM_CAPABILITIES, sizeof caps, &caps, NULL) || !caps)
        return;
    CHECK(svm_alloc && svm_free && set_arg && map && unmap, "no SVM calls");
    svm_node *nodes = svm_alloc(ctx, CL_MEM_READ_WRITE, 4 * sizeof *nodes, 0);
    cl_ulong *out = svm_alloc(ctx, CL_MEM_READ_WRITE, 2 * sizeof *out, 0);
    CHECK(nodes && out, "clSVMAlloc failed");
    CL_OK(map(queue, CL_TRUE, CL_MAP_WRITE, nodes, 4 * sizeof *nodes, 0, NULL, NULL));
    for (int i = 0; i < 4; i++) {
        nodes[i].value = 10 * (i + 1);
        nodes[i].next = i < 3 ? &nodes[i + 1] : NULL;
    }
    CL_OK(unmap(queue, nodes, 0, NULL, NULL));
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", NULL, NULL));
    cl_kernel k = clCreateKernel(p, "walk", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel: %d", err);
    CL_OK(set_arg(k, 0, nodes));
    CL_OK(set_arg(k, 1, out));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(map(queue, CL_TRUE, CL_MAP_READ, out, 2 * sizeof *out, 0, NULL, NULL));
    CL_OK(map(queue, CL_TRUE, CL_MAP_READ, nodes, 4 * sizeof *nodes, 0, NULL, NULL));
    CHECK(out[0] == 100, "sum %llu", (unsigned long long)out[0]);
    CHECK(out[1] == (cl_ulong)(uintptr_t)&nodes[1], "kernel saw %llx, host %p",
          (unsigned long long)out[1], (void *)&nodes[1]);
    CHECK(nodes[3].next == &nodes[0], "kernel stored %p, want %p", (void *)nodes[3].next,
          (void *)&nodes[0]);
    CL_OK(unmap(queue, out, 0, NULL, NULL));
    CL_OK(unmap(queue, nodes, 0, NULL, NULL));
    CL_OK(clFinish(queue));
    clReleaseKernel(k);
    svm_free(ctx, nodes);
    svm_free(ctx, out);
}

/* a read_write image a kernel reads and writes in place, and a depth image
   read as one float, on devices with those features */
static void read_write_and_depth_images(void)
{
    const char *src =
        "kernel void rw(read_write image2d_t img) {\n"
        "  int2 p = (int2)(get_global_id(0), get_global_id(1));\n"
        "  write_imagef(img, p, read_imagef(img, p) + 0.5f);\n"
        "}\n";
    const char *depth_src =
        "kernel void depth(read_only image2d_depth_t d, write_only image2d_depth_t out) {\n"
        "  int2 p = (int2)(get_global_id(0), get_global_id(1));\n"
        "  write_imagef(out, p, read_imagef(d, p) * 2.0f);\n"
        "}\n";
    enum { W = 8, H = 4 };
    float px[W * H], back[W * H];
    size_t g[2] = { W, H }, origin[3] = { 0 }, region[3] = { W, H, 1 };
    char ext[4096] = "";
    cl_int err;

    if (!has_feature("__opencl_c_read_write_images"))
        return;
    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_EXTENSIONS, sizeof ext, ext, NULL));
    for (int i = 0; i < W * H; i++)
        px[i] = 0.25f * i;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", NULL, NULL));
    cl_image_format f = { CL_R, CL_FLOAT };
    cl_image_desc desc = { CL_MEM_OBJECT_IMAGE2D, W, H };
    cl_mem img = clCreateImage(ctx, CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR, &f, &desc, px, &err);
    CHECK(img, "no image: %d", err);
    cl_kernel k = clCreateKernel(p, "rw", &err);
    CHECK(k, "no kernel: %d", err);
    CL_OK(clSetKernelArg(k, 0, sizeof img, &img));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 2, NULL, g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadImage(queue, img, CL_TRUE, origin, region, 0, 0, back, 0, NULL, NULL));
    for (int i = 0; i < W * H; i++)
        CHECK(back[i] == px[i] + 0.5f, "read_write %d: %g", i, back[i]);
    clReleaseKernel(k);
    clReleaseMemObject(img);

    if (strstr(ext, "cl_khr_depth_images")) {
        cl_image_format df = { CL_DEPTH, CL_FLOAT };
        cl_mem d = clCreateImage(ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, &df, &desc, px, &err);
        cl_mem out = clCreateImage(ctx, CL_MEM_WRITE_ONLY, &df, &desc, NULL, &err);
        CHECK(d && out, "no depth images: %d", err);
        clReleaseProgram(p);
        p = clCreateProgramWithSource(ctx, 1, &depth_src, NULL, &err);
        CHECK(p, "no program");
        CL_OK(clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", NULL, NULL));
        k = clCreateKernel(p, "depth", &err);
        CHECK(k, "no kernel: %d", err);
        CL_OK(clSetKernelArg(k, 0, sizeof d, &d));
        CL_OK(clSetKernelArg(k, 1, sizeof out, &out));
        CL_OK(clEnqueueNDRangeKernel(queue, k, 2, NULL, g, NULL, 0, NULL, NULL));
        CL_OK(clEnqueueReadImage(queue, out, CL_TRUE, origin, region, 0, 0, back, 0, NULL, NULL));
        for (int i = 0; i < W * H; i++)
            CHECK(back[i] == px[i] * 2.0f, "depth %d: %g", i, back[i]);
        clReleaseKernel(k);
        clReleaseMemObject(d);
        clReleaseMemObject(out);
    }
    clReleaseProgram(p);
}

/* cl_khr_extended_bit_ops and cl_khr_integer_dot_product, which OpenCL 3.1
   requires */
static void bit_ops_and_dot_products(void)
{
    const char *src =
        "kernel void k(global uint *o, uint x) {\n"
        "  o[0] = bitfield_insert(0xffffffffu, x, 4u, 8u);\n"
        "  o[1] = bitfield_extract_unsigned(0xabcdu, 4u, 8u);\n"
        "  o[2] = (uint)bitfield_extract_signed(0xf0u, 4u, 4u);\n"
        "  o[3] = bit_reverse(x);\n"
        "  o[4] = dot((uchar4)(1, 2, 3, 4), (uchar4)(5, 6, 7, 8));\n"
        "  o[5] = dot_4x8packed_uu_uint(0x01020304u, 0x05060708u);\n"
        "}\n";
    char ext[4096] = "";
    cl_uint o[6], x = 5;
    size_t g = 1;
    cl_int err;

    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_EXTENSIONS, sizeof ext, ext, NULL));
    if (!strstr(ext, "cl_khr_extended_bit_ops") || !strstr(ext, "cl_khr_integer_dot_product"))
        return;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, "-cl-std=CL3.0", NULL, NULL));
    cl_kernel k = clCreateKernel(p, "k", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel: %d", err);
    cl_mem b = buffer(sizeof o, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof b, &b));
    CL_OK(clSetKernelArg(k, 1, sizeof x, &x));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, b, CL_TRUE, 0, sizeof o, o, 0, NULL, NULL));
    CHECK(o[0] == 0xfffff05f && o[1] == 0xbc && o[2] == 0xffffffff && o[3] == 0xa0000000 &&
          o[4] == 70 && o[5] == 70,
          "got %x %x %x %x %u %u", o[0], o[1], o[2], o[3], o[4], o[5]);
    clReleaseMemObject(b);
    clReleaseKernel(k);
}

/* SPIR-V made by clang and llvm-spirv, as offline compilers ship it.
   Looked up at run time, since Apple's OpenCL has no such call. */
static void program_from_spirv(void)
{
    cl_program (*create_with_il)(cl_context, const void *, size_t, cl_int *)
        = (cl_program (*)(cl_context, const void *, size_t, cl_int *))
              dlsym(RTLD_DEFAULT, "clCreateProgramWithIL");
    int a[64], b[64];
    size_t g = 64, l = 16;
    cl_int err;

    CHECK(create_with_il, "no clCreateProgramWithIL");
    cl_program p = create_with_il(ctx, il_kernels_spv, il_kernels_spv_len, &err);
    CHECK(p, "SPIR-V rejected: %d", err);
    err = clBuildProgram(p, 1, &dev, NULL, NULL, NULL);
    if (err != CL_SUCCESS) {
        char log[4096] = "";
        clGetProgramBuildInfo(p, dev, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL);
        CHECK(0, "build failed %d: %s", err, log);
    }
    cl_kernel k = clCreateKernel(p, "add_ints", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel: %d", err);
    for (int i = 0; i < 64; i++) {
        a[i] = i;
        b[i] = 100 * i;
    }
    cl_mem ba = buffer(sizeof a, a), bb = buffer(sizeof b, b);
    CL_OK(clSetKernelArg(k, 0, sizeof ba, &ba));
    CL_OK(clSetKernelArg(k, 1, sizeof bb, &bb));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, &l, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, ba, CL_TRUE, 0, sizeof a, a, 0, NULL, NULL));
    for (int i = 0; i < 64; i++)
        CHECK(a[i] == 101 * i + 16, "a[%d] = %d", i, a[i]);
    clReleaseMemObject(ba);
    clReleaseMemObject(bb);
    clReleaseKernel(k);
}

/* the binary clGetProgramInfo returns builds again, as darktable's kernel
   cache does; a binary from somewhere else fails cleanly */
static void program_binaries_round_trip(void)
{
    const char *src = "kernel void k(global int *a) { a[get_global_id(0)] += 5; }\n";
    const unsigned char junk[64] = { 0xca, 0xfe, 0xba, 0xbe };
    const unsigned char *bins[1];
    unsigned char *bin;
    size_t size = 0, g = 4, junk_size = sizeof junk;
    cl_int err, status = 0;
    int v[4] = { 1, 2, 3, 4 };
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);

    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, NULL, NULL, NULL));
    CL_OK(clGetProgramInfo(p, CL_PROGRAM_BINARY_SIZES, sizeof size, &size, NULL));
    CHECK(size > 0, "empty binary");
    bin = malloc(size);
    bins[0] = bin;
    CL_OK(clGetProgramInfo(p, CL_PROGRAM_BINARIES, sizeof bins, bins, NULL));
    clReleaseProgram(p);

    p = clCreateProgramWithBinary(ctx, 1, &dev, &size, bins, &status, &err);
    free(bin);
    CHECK(p && err == CL_SUCCESS && status == CL_SUCCESS, "binary rejected: %d %d", err, status);
    CL_OK(clBuildProgram(p, 1, &dev, NULL, NULL, NULL));
    cl_kernel k = clCreateKernel(p, "k", &err);
    clReleaseProgram(p);
    CHECK(k, "no kernel from the binary: %d", err);
    cl_mem a = buffer(sizeof v, v);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, a, CL_TRUE, 0, sizeof v, v, 0, NULL, NULL));
    for (int i = 0; i < 4; i++)
        CHECK(v[i] == i + 6, "a[%d] = %d", i, v[i]);
    clReleaseMemObject(a);
    clReleaseKernel(k);

    bins[0] = junk;
    p = clCreateProgramWithBinary(ctx, 1, &dev, &junk_size, bins, &status, &err);
    CHECK(!p && err == CL_INVALID_BINARY, "junk binary gave %d", err);
}

/* every kernel of a program runs, not only the first */
static void every_kernel_of_a_program_runs(void)
{
    const char *src =
        "kernel void one(global int *a) { a[0] = 1; }\n"
        "kernel void two(global int *a) { a[0] = 2; }\n"
        "kernel void three(global int *a) { a[0] = 3; }\n";
    const char *names[3] = { "one", "two", "three" };
    cl_int err;
    size_t g = 1;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);

    CHECK(p, "no program");
    CL_OK(clBuildProgram(p, 1, &dev, NULL, NULL, NULL));
    cl_mem a = buffer(4, NULL);
    for (int i = 0; i < 3; i++) {
        int v = 0;
        cl_kernel k = clCreateKernel(p, names[i], &err);
        CHECK(k, "no kernel %s", names[i]);
        CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
        CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
        CL_OK(clEnqueueReadBuffer(queue, a, CL_TRUE, 0, 4, &v, 0, NULL, NULL));
        CHECK(v == i + 1, "%s wrote %d", names[i], v);
        clReleaseKernel(k);
    }
    clReleaseMemObject(a);
    clReleaseProgram(p);
}

/* 1D, 1D array and 1D buffer images through a kernel */
static void images_1d(void)
{
    const char *src =
        "kernel void k(read_only image1d_t a, read_only image1d_array_t b, read_only image1d_buffer_t c,\n"
        "              write_only image1d_t d, global float *out) {\n"
        "  int x = get_global_id(0);\n"
        "  float v = read_imagef(a, x).x + read_imagef(b, (int2)(x, 1)).x + read_imagef(c, x).x;\n"
        "  out[x] = v;\n"
        "  write_imagef(d, x, (float4)(v, 0, 0, 1));\n"
        "}\n";
    enum { W = 40 };
    float va[W], vb[2 * W], vc[W], back[W], dback[W];
    cl_image_format f = { CL_R, CL_FLOAT };
    cl_image_desc desc = { 0 };
    size_t g = W, origin[3] = { 0 }, region[3] = { W, 1, 1 };
    cl_int err;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    for (int i = 0; i < W; i++) {
        va[i] = i;
        vb[i] = -1000;
        vb[W + i] = 100 * i;
        vc[i] = 10000 * i;
    }
    desc.image_type = CL_MEM_OBJECT_IMAGE1D;
    desc.image_width = W;
    cl_mem a = clCreateImage(ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, &f, &desc, va, &err);
    cl_mem d = clCreateImage(ctx, CL_MEM_WRITE_ONLY, &f, &desc, NULL, &err);
    desc.image_type = CL_MEM_OBJECT_IMAGE1D_ARRAY;
    desc.image_array_size = 2;
    cl_mem b = clCreateImage(ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, &f, &desc, vb, &err);
    cl_mem cbuf = buffer(sizeof vc, vc);
    desc.image_type = CL_MEM_OBJECT_IMAGE1D_BUFFER;
    desc.image_array_size = 0;
    desc.buffer = cbuf;
    cl_mem c = clCreateImage(ctx, CL_MEM_READ_ONLY, &f, &desc, NULL, &err);
    cl_mem out = buffer(sizeof back, NULL);
    CHECK(a && b && c && d, "image creation failed");
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clSetKernelArg(k, 1, sizeof b, &b));
    CL_OK(clSetKernelArg(k, 2, sizeof c, &c));
    CL_OK(clSetKernelArg(k, 3, sizeof d, &d));
    CL_OK(clSetKernelArg(k, 4, sizeof out, &out));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, out, CL_TRUE, 0, sizeof back, back, 0, NULL, NULL));
    CL_OK(clEnqueueReadImage(queue, d, CL_TRUE, origin, region, 0, 0, dback, 0, NULL, NULL));
    for (int i = 0; i < W; i++) {
        float want = va[i] + vb[W + i] + vc[i];
        CHECK(back[i] == want && dback[i] == want, "x %d: %f and %f, want %f", i, back[i], dback[i], want);
    }
    clReleaseMemObject(a);
    clReleaseMemObject(b);
    clReleaseMemObject(c);
    clReleaseMemObject(cbuf);
    clReleaseMemObject(d);
    clReleaseMemObject(out);
    clReleaseKernel(k);
}

/* the image commands: fill, copy, map, and a kernel seeing the result */
static void image_fill_copy_and_map(void)
{
    const char *src =
        "kernel void k(read_only image2d_t in, global uint *out) {\n"
        "  int x = get_global_id(0), y = get_global_id(1);\n"
        "  uint4 p = read_imageui(in, (int2)(x, y));\n"
        "  out[y * get_image_width(in) + x] = p.x | p.y << 8 | p.z << 16 | p.w << 24;\n"
        "}\n";
    enum { W = 9, H = 7 };
    cl_uint4 fill = { { 1, 2, 3, 4 } };
    unsigned back[W * H];
    size_t origin[3] = { 0 }, region[3] = { W, H, 1 }, sub_origin[3] = { 2, 3, 0 }, sub[3] = { 4, 2, 1 };
    size_t row = 0, g[2] = { W, H };
    cl_int err;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    cl_mem a = image(CL_MEM_OBJECT_IMAGE2D, CL_RGBA, CL_UNSIGNED_INT8, W, H, 1, NULL);
    cl_mem b = image(CL_MEM_OBJECT_IMAGE2D, CL_RGBA, CL_UNSIGNED_INT8, W, H, 1, NULL);
    cl_mem out = buffer(sizeof back, NULL);
    CL_OK(clEnqueueFillImage(queue, a, &fill, origin, region, 0, NULL, NULL));
    CL_OK(clEnqueueCopyImage(queue, a, b, origin, origin, region, 0, NULL, NULL));
    unsigned char *m = clEnqueueMapImage(queue, b, CL_TRUE, CL_MAP_WRITE, sub_origin, sub, &row, NULL, 0, NULL, NULL, &err);
    CL_OK(err);
    for (size_t y = 0; y < sub[1]; y++)
        for (size_t x = 0; x < sub[0] * 4; x++)
            m[y * row + x] = 9;
    CL_OK(clEnqueueUnmapMemObject(queue, b, m, 0, NULL, NULL));
    CL_OK(clSetKernelArg(k, 0, sizeof b, &b));
    CL_OK(clSetKernelArg(k, 1, sizeof out, &out));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 2, NULL, g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, out, CL_TRUE, 0, sizeof back, back, 0, NULL, NULL));
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int inside = x >= 2 && x < 6 && y >= 3 && y < 5;
            unsigned want = inside ? 0x09090909u : 0x04030201u;
            CHECK(back[y * W + x] == want, "(%d, %d) = %08x, want %08x", x, y, back[y * W + x], want);
        }
    clReleaseMemObject(a);
    clReleaseMemObject(b);
    clReleaseMemObject(out);
    clReleaseKernel(k);
}

/* a sampled array image clamps the layer: below 0 reads layer 0, even when
   the layer is an int made float */
static void array_layers_clamp(void)
{
    const char *src =
        "constant sampler_t s = CLK_NORMALIZED_COORDS_FALSE | CLK_ADDRESS_CLAMP_TO_EDGE | CLK_FILTER_NEAREST;\n"
        "kernel void k(read_only image2d_array_t img, global const int *layer, global float *out) {\n"
        "  int i = get_global_id(0);\n"
        "  out[i] = read_imagef(img, s, (float4)(0.5f, 0.5f, (float)layer[i], 0.0f)).x;\n"
        "}\n";
    float px[3] = { 10, 20, 30 }, back[3];
    int layers[3] = { -3, 1, 99 };
    size_t g = 3;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    cl_mem img = image(CL_MEM_OBJECT_IMAGE2D_ARRAY, CL_R, CL_FLOAT, 1, 1, 3, px);
    cl_mem out = buffer(sizeof back, NULL), l = buffer(sizeof layers, layers);
    CL_OK(clSetKernelArg(k, 0, sizeof img, &img));
    CL_OK(clSetKernelArg(k, 1, sizeof l, &l));
    CL_OK(clSetKernelArg(k, 2, sizeof out, &out));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, out, CL_TRUE, 0, sizeof back, back, 0, NULL, NULL));
    clReleaseMemObject(l);
    CHECK(back[0] == 10 && back[1] == 20 && back[2] == 30, "layers -3, 1, 99 read %g %g %g", back[0], back[1], back[2]);
    clReleaseMemObject(img);
    clReleaseMemObject(out);
    clReleaseKernel(k);
}

/* commands waiting on a user event that fails are dropped cleanly, and the
   queue keeps working afterwards */
static void failed_user_event_cancels_waiting_commands(void)
{
    const char *src = "kernel void k(global int *a) { a[get_global_id(0)] += 1; }\n";
    cl_kernel k = build(src, "k");
    size_t g = 4;
    int v[4] = { 0 };
    cl_int err, status = 0;
    cl_event done[3];

    CHECK(k, "build failed");
    cl_mem a = buffer(sizeof v, v);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    for (int round = 0; round < 3; round++) {
        cl_event gate = clCreateUserEvent(ctx, &err);
        CL_OK(err);
        for (int i = 0; i < 3; i++)
            CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 1, &gate, &done[i]));
        CL_OK(clSetUserEventStatus(gate, -1));
        for (int i = 0; i < 3; i++) {
            CL_OK(clGetEventInfo(done[i], CL_EVENT_COMMAND_EXECUTION_STATUS, sizeof status, &status, NULL));
            CHECK(status < 0, "command %d ran after its gate failed: %d", i, status);
            clReleaseEvent(done[i]);
        }
        clReleaseEvent(gate);
        CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
        CL_OK(clFinish(queue));
    }
    CL_OK(clEnqueueReadBuffer(queue, a, CL_TRUE, 0, sizeof v, v, 0, NULL, NULL));
    for (int i = 0; i < 4; i++)
        CHECK(v[i] == 3, "a[%d] = %d, want 3", i, v[i]);
    clReleaseMemObject(a);
    clReleaseKernel(k);
}

/* printf from a kernel reaches stdout, scalars, strings and vectors */
static void printf_from_a_kernel(void)
{
    const char *src =
        "kernel void k(int n) {\n"
        "  printf(\"n=%d f=%.2f s=%s v=%v4hld %%\\n\", n, n / 28.0f, \"hi\", (int4)(1, 2, 3, 4));\n"
        "}\n";
    char out[256] = "";
    int n = 42, saved;
    size_t g = 1;
    FILE *f = tmpfile();
    cl_kernel k = build(src, "k");

    CHECK(k && f, "build failed");
    CL_OK(clSetKernelArg(k, 0, sizeof n, &n));
    fflush(stdout);
    saved = dup(fileno(stdout));
    dup2(fileno(f), fileno(stdout));
    cl_int err = clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL);
    cl_int fin = clFinish(queue);
    fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);
    CL_OK(err);
    CL_OK(fin);
    rewind(f);
    fread(out, 1, sizeof out - 1, f);
    fclose(f);
    CHECK(!strcmp(out, "n=42 f=1.50 s=hi v=1,2,3,4 %\n"), "printed '%s'", out);
    clReleaseKernel(k);
}

/* an out-of-order queue runs commands once what they wait on is done */
static void out_of_order_queue(void)
{
    const char *src = "kernel void k(global int *a, int v) { a[get_global_id(0)] = a[get_global_id(0)] * 10 + v; }\n";
    cl_int err;
    /* the 1.2 call: Apple's OpenCL.framework, which these tests also link, has no other */
    cl_command_queue q = clCreateCommandQueue(ctx, dev, CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE, &err);
    cl_kernel k = build(src, "k");
    cl_event e[3];
    size_t g = 4;
    int v[4] = { 0 };

    CHECK(q && err == CL_SUCCESS, "no out-of-order queue: %d", err);
    CHECK(k, "build failed");
    cl_mem a = buffer(sizeof v, v);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    for (int i = 0; i < 3; i++) {
        int n = i + 1;
        CL_OK(clSetKernelArg(k, 1, sizeof n, &n));
        CL_OK(clEnqueueNDRangeKernel(q, k, 1, NULL, &g, NULL, i ? 1 : 0, i ? &e[i - 1] : NULL, &e[i]));
    }
    CL_OK(clEnqueueReadBuffer(q, a, CL_TRUE, 0, sizeof v, v, 1, &e[2], NULL));
    for (int i = 0; i < 4; i++)
        CHECK(v[i] == 123, "a[%d] = %d, want 123", i, v[i]);
    for (int i = 0; i < 3; i++)
        clReleaseEvent(e[i]);
    clReleaseMemObject(a);
    clReleaseKernel(k);
    clReleaseCommandQueue(q);
}

/* clCompileProgram with an embedded header, a library, then clLinkProgram */
static void separate_compile_and_link(void)
{
    const char *header = "#define SCALE 3\nint scale(int v);\n";
    const char *lib_src = "#include \"scale.h\"\nint scale(int v) { return v * SCALE; }\n";
    const char *main_src = "#include \"scale.h\"\nkernel void k(global int *a) { a[get_global_id(0)] = scale(a[get_global_id(0)]) + SCALE; }\n";
    const char *names[1] = { "scale.h" };
    cl_int err;
    int v[4] = { 1, 2, 3, 4 };
    size_t g = 4;
    cl_program h = clCreateProgramWithSource(ctx, 1, &header, NULL, &err);
    cl_program pl = clCreateProgramWithSource(ctx, 1, &lib_src, NULL, &err);
    cl_program pm = clCreateProgramWithSource(ctx, 1, &main_src, NULL, &err);

    CL_OK(clCompileProgram(pl, 1, &dev, NULL, 1, &h, names, NULL, NULL));
    CL_OK(clCompileProgram(pm, 1, &dev, NULL, 1, &h, names, NULL, NULL));
    cl_program lib = clLinkProgram(ctx, 1, &dev, "-create-library", 1, &pl, NULL, NULL, &err);
    CHECK(lib && err == CL_SUCCESS, "library link failed: %d", err);
    cl_program both[2] = { pm, lib };
    cl_program exe = clLinkProgram(ctx, 1, &dev, NULL, 2, both, NULL, NULL, &err);
    CHECK(exe && err == CL_SUCCESS, "link failed: %d", err);
    cl_kernel k = clCreateKernel(exe, "k", &err);
    CHECK(k, "no kernel: %d", err);
    cl_mem a = buffer(sizeof v, v);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, a, CL_TRUE, 0, sizeof v, v, 0, NULL, NULL));
    for (int i = 0; i < 4; i++)
        CHECK(v[i] == (i + 1) * 3 + 3, "a[%d] = %d", i, v[i]);
    clReleaseMemObject(a);
    clReleaseKernel(k);
    clReleaseProgram(exe);
    clReleaseProgram(lib);
    clReleaseProgram(pm);
    clReleaseProgram(pl);
    clReleaseProgram(h);
}

/* an ICD loader finds the platform through clIcdGetPlatformIDsKHR, and every
   object starts with the dispatch table */
static void icd_entry_point(void)
{
    typedef cl_int (*get_ids_fn)(cl_uint, cl_platform_id *, cl_uint *);
    get_ids_fn get_ids = (get_ids_fn)clGetExtensionFunctionAddress("clIcdGetPlatformIDsKHR");
    cl_platform_id plat = NULL;
    cl_uint n = 0;
    char ext[2048] = "";

    CHECK(get_ids, "no clIcdGetPlatformIDsKHR");
    CL_OK(get_ids(1, &plat, &n));
    CHECK(n == 1 && plat, "%u platforms", n);
    CHECK(*(void **)plat != NULL, "platform has no dispatch table");
    CHECK(*(void **)ctx == *(void **)plat, "context has another dispatch table");
    CL_OK(clGetPlatformInfo(plat, CL_PLATFORM_EXTENSIONS, sizeof ext, ext, NULL));
    CHECK(strstr(ext, "cl_khr_icd"), "no cl_khr_icd in '%s'", ext);
}

/* enqueueing returns while the kernel still runs */
static void enqueue_does_not_wait_for_the_kernel(void)
{
    const char *src =
        "kernel void spin(global float *a, int n) {\n"
        "  float x = a[get_global_id(0)];\n"
        "  for (int i = 0; i < n; i++) x = x * 1.000001f + 0.5f;\n"
        "  a[get_global_id(0)] = x;\n"
        "}\n";
    cl_kernel k = build(src, "spin");
    cl_int status = CL_COMPLETE;
    cl_event e;
    size_t g = 64;
    int n = 5000000;
    double t0;

    CHECK(k, "build failed");
    cl_mem a = buffer(g * sizeof(float), NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clSetKernelArg(k, 1, sizeof n, &n));
    t0 = now();
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, &e));
    CL_OK(clGetEventInfo(e, CL_EVENT_COMMAND_EXECUTION_STATUS, sizeof status, &status, NULL));
    double enqueue_ms = (now() - t0) * 1000;
    CL_OK(clWaitForEvents(1, &e));
    double total_ms = (now() - t0) * 1000;
    CHECK(status != CL_COMPLETE, "the kernel had finished when enqueue returned (%.0f of %.0f ms)", enqueue_ms, total_ms);
    clReleaseEvent(e);
    clReleaseMemObject(a);
    clReleaseKernel(k);
}

/* a private array of 256 bytes read at run-time indices */
static void large_private_array(void)
{
    const char *src =
        "kernel void k(global const long *src, global const uint *offsets, global long *out) {\n"
        "  private long priv[32];\n"
        "  int tid = get_global_id(0);\n"
        "  for (int i = 0; i < 32; i++) priv[i] = src[i];\n"
        "  vstore3(vload3(offsets[tid], priv + 1), tid, out);\n"
        "}\n";
    cl_long in[32], out[6];
    cl_uint offs[2] = { 0, 2 };
    size_t g = 2;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    for (int i = 0; i < 32; i++)
        in[i] = 1000 + i;
    cl_mem a = buffer(sizeof in, in), o = buffer(sizeof offs, offs), b = buffer(sizeof out, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clSetKernelArg(k, 1, sizeof o, &o));
    CL_OK(clSetKernelArg(k, 2, sizeof b, &b));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    for (int t = 0; t < 2; t++)
        for (int i = 0; i < 3; i++)
            CHECK(out[t * 3 + i] == 1001 + offs[t] * 3 + i, "out[%d] = %lld", t * 3 + i, (long long)out[t * 3 + i]);
    clReleaseMemObject(a);
    clReleaseMemObject(o);
    clReleaseMemObject(b);
    clReleaseKernel(k);
}

/* a NULL buffer argument is NULL in the kernel */
static void null_buffer_argument(void)
{
    const char *src = "kernel void k(global float *src, global int *dst) { dst[get_global_id(0)] = src != 0; }\n";
    cl_kernel k = build(src, "k");
    cl_mem none = NULL;
    int v[2] = { 7, 7 };
    size_t g = 1;

    CHECK(k, "build failed");
    cl_mem a = buffer(4, NULL), d = buffer(sizeof v, v);
    CL_OK(clSetKernelArg(k, 1, sizeof d, &d));
    CL_OK(clSetKernelArg(k, 0, sizeof none, &none));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, d, CL_TRUE, 0, sizeof v, v, 0, NULL, NULL));
    CHECK(v[0] == 0, "NULL argument seen as %d", v[0]);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, d, CL_TRUE, 0, sizeof v, v, 0, NULL, NULL));
    CHECK(v[0] == 1, "a buffer seen as %d", v[0]);
    clReleaseMemObject(a);
    clReleaseMemObject(d);
    clReleaseKernel(k);
}

/* CL_MEM_USE_HOST_PTR shares the host's memory: kernel writes land there */
static void use_host_ptr_shares_memory(void)
{
    const char *src = "kernel void k(global int *a) { a[get_global_id(0)] += 100; }\n";
    static int host[1024] __attribute__((aligned(16384)));
    size_t g = 1024;
    cl_int err;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    for (int i = 0; i < 1024; i++)
        host[i] = i;
    cl_mem a = clCreateBuffer(ctx, CL_MEM_READ_WRITE | CL_MEM_USE_HOST_PTR, sizeof host, host, &err);
    CL_OK(err);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clFinish(queue));
    for (int i = 0; i < 1024; i++)
        CHECK(host[i] == i + 100, "host[%d] = %d", i, host[i]);
    clReleaseMemObject(a);
    clReleaseKernel(k);
}

/* 8- and 16-wide char vectors as arguments, among other arguments */
static void char_vector_arguments(void)
{
    const char *src =
        "kernel void k(uchar8 a, global int *out, char16 b, int c) {\n"
        "  out[0] = a.s0 + a.s7 * 10 + b.s0 * 100 + b.sf * 1000 + c * 10000;\n"
        "}\n";
    cl_uchar8 a = { { 1, 2, 3, 4, 5, 6, 7, 8 } };
    cl_char16 b = { { 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4 } };
    int c = 5, v = 0;
    size_t g = 1;
    cl_kernel k = build(src, "k");

    CHECK(k, "build failed");
    cl_mem out = buffer(sizeof v, NULL);
    CL_OK(clSetKernelArg(k, 0, sizeof a, &a));
    CL_OK(clSetKernelArg(k, 1, sizeof out, &out));
    CL_OK(clSetKernelArg(k, 2, sizeof b, &b));
    CL_OK(clSetKernelArg(k, 3, sizeof c, &c));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReadBuffer(queue, out, CL_TRUE, 0, sizeof v, &v, 0, NULL, NULL));
    CHECK(v == 1 + 80 + 300 + 4000 + 50000, "got %d", v);
    clReleaseMemObject(out);
    clReleaseKernel(k);
}

static const struct { const char *name; void (*fn)(void); } tests[] = {
#define T(f) { #f, f }
    T(platform_and_device_answer_queries),
    T(icd_entry_point),
    T(vector_add),
    T(null_buffer_argument),
    T(scalar_arguments_and_global_offset),
    T(three_element_vector_arguments),
    T(char_vector_arguments),
    T(large_private_array),
    T(ids_in_two_dimensions),
    T(local_memory_reduction),
    T(program_scope_constants),
    T(global_atomics),
    T(math_builtins),
    T(events_copy_fill_and_map),
    T(use_host_ptr_shares_memory),
    T(failed_user_event_cancels_waiting_commands),
    T(out_of_order_queue),
    T(enqueue_does_not_wait_for_the_kernel),
    T(build_errors_come_back_in_the_log),
    T(bad_arguments_are_rejected),
    T(images_2d_through_a_kernel),
    T(image_linear_sampling),
    T(images_3d_and_arrays),
    T(images_1d),
    T(array_layers_clamp),
    T(image_fill_copy_and_map),
    T(image_and_buffer_kernels_in_one_program),
    T(pointer_array_indexed_at_run_time),
    T(pointers_picked_in_a_loop),
    T(opencl_3_builds),
    T(program_from_spirv),
    T(non_uniform_work_groups),
    T(sub_groups),
    T(program_scope_variables),
    T(work_group_functions),
    T(half_precision),
    T(svm_linked_list),
    T(read_write_and_depth_images),
    T(bit_ops_and_dot_products),
    T(program_binaries_round_trip),
    T(separate_compile_and_link),
    T(every_kernel_of_a_program_runs),
    T(printf_from_a_kernel),
#undef T
};

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

int main(int argc, char **argv)
{
    cl_platform_id plat;
    cl_int err;
    int passed = 0, failed = 0;
    double start = now();

    const char *want = getenv("MCL_DEVICE");
    cl_device_type type = want && !strcmp(want, "cpu") ? CL_DEVICE_TYPE_CPU : CL_DEVICE_TYPE_GPU;

    if (clGetPlatformIDs(1, &plat, NULL) != CL_SUCCESS ||
        clGetDeviceIDs(plat, type, 1, &dev, NULL) != CL_SUCCESS) {
        printf("no OpenCL %s device\n", type == CL_DEVICE_TYPE_CPU ? "CPU" : "GPU");
        return 1;
    }
    ctx = clCreateContext(NULL, 1, &dev, NULL, NULL, &err);
    queue = ctx ? clCreateCommandQueue(ctx, dev, 0, &err) : NULL;
    if (!queue) {
        printf("no context or queue (%d)\n", err);
        return 1;
    }

    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        double t0;
        int before = failed_checks;

        int want = argc < 2;
        for (int a = 1; a < argc; a++)
            want |= strstr(tests[i].name, argv[a]) != NULL;
        if (!want)
            continue;
        t0 = now();
        tests[i].fn();
        if (failed_checks == before) {
            passed++;
            printf("  ok    %-40s %6.0f ms\n", tests[i].name, (now() - t0) * 1000);
        } else {
            failed++;
            printf("  FAIL  %s\n", tests[i].name);
        }
    }

    clReleaseCommandQueue(queue);
    clReleaseContext(ctx);
    printf("%d passed, %d failed, %.1f s\n", passed, failed, now() - start);
    return failed ? 1 : 0;
}
