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
 * test_cl_gl.c
 * MooCL and MooGL sharing a buffer and a texture through a CGL share group.
 */

#define CL_TARGET_OPENCL_VERSION 300
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include "GL/glcorearb.h"
#include <CL/cl.h>
#include <CL/cl_gl.h>
#include <stdio.h>
#include <string.h>

#define CL_CONTEXT_PROPERTY_USE_CGL_SHAREGROUP_APPLE 0x10000000

static int failed;

#define CHECK(c, ...) do { if (!(c)) { printf("  FAIL  %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); failed++; return; } } while (0)
#define CL_OK(e) CHECK((e) == CL_SUCCESS, "%s = %d", #e, (int)(e))

static cl_context ctx;
static cl_command_queue queue;
static cl_device_id dev;

static cl_kernel build(const char *src, const char *name)
{
    cl_int err;
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &err);
    cl_kernel k = NULL;

    if (p && clBuildProgram(p, 1, &dev, NULL, NULL, NULL) == CL_SUCCESS)
        k = clCreateKernel(p, name, &err);
    clReleaseProgram(p);
    return k;
}

static void shared_buffer(void)
{
    int data[64], back[64];
    GLuint buf;
    cl_int err;
    cl_gl_object_type type = 0;
    cl_GLuint name = 0;
    size_t g = 64;

    for (int i = 0; i < 64; i++)
        data[i] = i;
    glCreateBuffers(1, &buf);
    glNamedBufferData(buf, sizeof data, data, GL_DYNAMIC_DRAW);
    glFinish();

    cl_mem m = clCreateFromGLBuffer(ctx, CL_MEM_READ_WRITE, buf, &err);
    CHECK(m && err == CL_SUCCESS, "clCreateFromGLBuffer: %d", err);
    CL_OK(clGetGLObjectInfo(m, &type, &name));
    CHECK(type == CL_GL_OBJECT_BUFFER && name == buf, "object info %x %u", type, name);
    cl_kernel k = build("kernel void k(global int *a) { a[get_global_id(0)] = a[get_global_id(0)] * 3 + 1; }", "k");
    CHECK(k, "build failed");
    CL_OK(clSetKernelArg(k, 0, sizeof m, &m));
    CL_OK(clEnqueueAcquireGLObjects(queue, 1, &m, 0, NULL, NULL));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReleaseGLObjects(queue, 1, &m, 0, NULL, NULL));
    CL_OK(clFinish(queue));

    glGetNamedBufferSubData(buf, 0, sizeof back, back);
    for (int i = 0; i < 64; i++)
        CHECK(back[i] == i * 3 + 1, "GL buffer [%d] = %d", i, back[i]);
    clReleaseKernel(k);
    clReleaseMemObject(m);
    glDeleteBuffers(1, &buf);
    printf("  ok    shared_buffer\n");
}

static void shared_texture(void)
{
    enum { W = 16, H = 8 };
    float px[W * H * 4], back[W * H * 4];
    GLuint tex;
    GLenum target = 0;
    cl_int err;
    size_t g[2] = { W, H };

    for (int i = 0; i < W * H * 4; i++)
        px[i] = (float)i;
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_RGBA32F, W, H);
    glTextureSubImage2D(tex, 0, 0, 0, W, H, GL_RGBA, GL_FLOAT, px);
    glFinish();

    cl_mem img = clCreateFromGLTexture(ctx, CL_MEM_READ_WRITE, GL_TEXTURE_2D, 0, tex, &err);
    CHECK(img && err == CL_SUCCESS, "clCreateFromGLTexture: %d", err);
    CL_OK(clGetGLTextureInfo(img, CL_GL_TEXTURE_TARGET, sizeof target, &target, NULL));
    CHECK(target == GL_TEXTURE_2D, "target %x", target);
    cl_kernel k = build(
        "kernel void k(read_only image2d_t in, write_only image2d_t out) {\n"
        "  int2 p = (int2)(get_global_id(0), get_global_id(1));\n"
        "  write_imagef(out, p, read_imagef(in, p) + 0.5f);\n"
        "}\n", "k");
    CHECK(k, "build failed");
    /* a second image to read from, so the kernel writes the shared one */
    cl_image_format f = { CL_RGBA, CL_FLOAT };
    cl_image_desc d = { CL_MEM_OBJECT_IMAGE2D, W, H };
    cl_mem src = clCreateImage(ctx, CL_MEM_READ_WRITE, &f, &d, NULL, &err);
    size_t origin[3] = { 0 }, region[3] = { W, H, 1 };
    CL_OK(clEnqueueAcquireGLObjects(queue, 1, &img, 0, NULL, NULL));
    CL_OK(clEnqueueCopyImage(queue, img, src, origin, origin, region, 0, NULL, NULL));
    CL_OK(clSetKernelArg(k, 0, sizeof src, &src));
    CL_OK(clSetKernelArg(k, 1, sizeof img, &img));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 2, NULL, g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReleaseGLObjects(queue, 1, &img, 0, NULL, NULL));
    CL_OK(clFinish(queue));

    glGetTextureImage(tex, 0, GL_RGBA, GL_FLOAT, sizeof back, back);
    for (int i = 0; i < W * H * 4; i++)
        CHECK(back[i] == px[i] + 0.5f, "GL texture [%d] = %f", i, back[i]);
    clReleaseKernel(k);
    clReleaseMemObject(src);
    clReleaseMemObject(img);
    glDeleteTextures(1, &tex);
    printf("  ok    shared_texture\n");
}

static void shared_renderbuffer(void)
{
    enum { W = 8, H = 4 };
    unsigned char back[W * H * 4];
    GLuint rb, fbo;
    cl_int err;
    size_t g[2] = { W, H };

    glCreateRenderbuffers(1, &rb);
    glNamedRenderbufferStorage(rb, GL_RGBA8, W, H);
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferRenderbuffer(fbo, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    glClearNamedFramebufferfv(fbo, GL_COLOR, 0, (const float[4]){ 0.2f, 0.4f, 0.6f, 0.8f });
    glFinish();

    cl_mem img = clCreateFromGLRenderbuffer(ctx, CL_MEM_READ_WRITE, rb, &err);
    CHECK(img && err == CL_SUCCESS, "clCreateFromGLRenderbuffer: %d", err);
    cl_kernel k = build(
        "kernel void k(write_only image2d_t out) {\n"
        "  int2 p = (int2)(get_global_id(0), get_global_id(1));\n"
        "  write_imagef(out, p, (float4)(p.x / 255.0f, p.y / 255.0f, 1.0f, 0.0f));\n"
        "}\n", "k");
    CHECK(k, "build failed");
    unsigned char seen[4] = { 0 };
    size_t origin[3] = { 0 }, one[3] = { 1, 1, 1 };
    CL_OK(clEnqueueAcquireGLObjects(queue, 1, &img, 0, NULL, NULL));
    CL_OK(clEnqueueReadImage(queue, img, CL_TRUE, origin, one, 0, 0, seen, 0, NULL, NULL));
    CHECK(seen[0] == 51 && seen[3] == 204, "CL saw (%d, %d, %d, %d) of the clear", seen[0], seen[1], seen[2], seen[3]);
    CL_OK(clSetKernelArg(k, 0, sizeof img, &img));
    CL_OK(clEnqueueNDRangeKernel(queue, k, 2, NULL, g, NULL, 0, NULL, NULL));
    CL_OK(clEnqueueReleaseGLObjects(queue, 1, &img, 0, NULL, NULL));
    CL_OK(clFinish(queue));

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, back);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            unsigned char *p = &back[(y * W + x) * 4];
            CHECK(p[0] == x && p[1] == y && p[2] == 255 && p[3] == 0, "(%d, %d) = %d %d %d %d", x, y, p[0], p[1], p[2], p[3]);
        }
    clReleaseKernel(k);
    clReleaseMemObject(img);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
    printf("  ok    shared_renderbuffer\n");
}

int main(void)
{
    CGLPixelFormatAttribute attrs[] = {
        kCGLPFAAccelerated, kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core,
        (CGLPixelFormatAttribute)0
    };
    CGLPixelFormatObj pix;
    CGLContextObj gl;
    GLint npix = 0;
    cl_platform_id plat;
    cl_int err;
    cl_device_id gl_dev = NULL;

    if (CGLChoosePixelFormat(attrs, &pix, &npix) || CGLCreateContext(pix, NULL, &gl)) {
        printf("no GL context\n");
        return 1;
    }
    CGLSetCurrentContext(gl);

    cl_context_properties props[] = {
        CL_CONTEXT_PROPERTY_USE_CGL_SHAREGROUP_APPLE, (cl_context_properties)CGLGetShareGroup(gl), 0
    };
    clGetPlatformIDs(1, &plat, NULL);
    clGetGLContextInfoKHR(props, CL_CURRENT_DEVICE_FOR_GL_CONTEXT_KHR, sizeof gl_dev, &gl_dev, NULL);
    clGetDeviceIDs(plat, CL_DEVICE_TYPE_GPU, 1, &dev, NULL);
    if (gl_dev != dev) {
        printf("  FAIL  the GL context's device is not the GPU\n");
        return 1;
    }
    ctx = clCreateContext(props, 1, &dev, NULL, NULL, &err);
    queue = ctx ? clCreateCommandQueueWithProperties(ctx, dev, NULL, &err) : NULL;
    if (!queue) {
        printf("no CL context with the share group (%d)\n", err);
        return 1;
    }

    shared_buffer();
    shared_texture();
    shared_renderbuffer();

    clReleaseCommandQueue(queue);
    clReleaseContext(ctx);
    CGLSetCurrentContext(NULL);
    CGLDestroyContext(gl);
    printf("CL-GL: %s\n", failed ? "FAILED" : "passed");
    return failed ? 1 : 0;
}
