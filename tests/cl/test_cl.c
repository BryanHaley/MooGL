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
 * Usage: mcl_tests [name-substring]
 */

#define CL_TARGET_OPENCL_VERSION 300
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#include <CL/cl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_NAME, sizeof name, name, NULL));
    CHECK(name[0], "empty device name");
    CL_OK(clGetDeviceInfo(dev, CL_DEVICE_MAX_WORK_GROUP_SIZE, sizeof group, &group, NULL));
    CHECK(group >= 64, "max work-group size %zu", group);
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

static const struct { const char *name; void (*fn)(void); } tests[] = {
#define T(f) { #f, f }
    T(platform_and_device_answer_queries),
    T(vector_add),
    T(scalar_arguments_and_global_offset),
    T(three_element_vector_arguments),
    T(ids_in_two_dimensions),
    T(local_memory_reduction),
    T(program_scope_constants),
    T(global_atomics),
    T(math_builtins),
    T(events_copy_fill_and_map),
    T(build_errors_come_back_in_the_log),
    T(bad_arguments_are_rejected),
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

        if (argc > 1 && !strstr(tests[i].name, argv[1]))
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
