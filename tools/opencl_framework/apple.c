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
 * apple.c
 * MooCL.framework's own part: what Apple's OpenCL.framework exports beyond
 * OpenCL itself. The rest comes from libmoocl, re-exported.
 */

#define CL_TARGET_OPENCL_VERSION 120
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#include <CL/cl.h>
#include <CL/cl_gl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <limits.h>
#include <pthread.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <stdbool.h>
#include <CoreFoundation/CoreFoundation.h>

#define CL_CGL_DEVICE_FOR_CURRENT_VIRTUAL_SCREEN_APPLE 0x10000002
#define CL_CGL_DEVICES_FOR_SUPPORTED_VIRTUAL_SCREENS_APPLE 0x10000003
#define CL_INVALID_GL_CONTEXT_APPLE -1000
#define CL_INVALID_ARG_NAME_APPLE -1060

typedef cl_bitfield cl_queue_properties_APPLE;

/* MooGL draws on the one GPU, so it is the device for any GL context */
cl_int clGetGLContextInfoAPPLE(cl_context context, void *platform_gl_ctx, cl_uint param_name,
                               size_t param_value_size, void *param_value,
                               size_t *param_value_size_ret)
{
    cl_platform_id plat;
    cl_device_id dev;

    if (!platform_gl_ctx)
        return CL_INVALID_GL_CONTEXT_APPLE;
    if (param_name != CL_CGL_DEVICE_FOR_CURRENT_VIRTUAL_SCREEN_APPLE
        && param_name != CL_CGL_DEVICES_FOR_SUPPORTED_VIRTUAL_SCREENS_APPLE)
        return CL_INVALID_VALUE;
    if (clGetPlatformIDs(1, &plat, NULL) || clGetDeviceIDs(plat, CL_DEVICE_TYPE_GPU, 1, &dev, NULL))
        return CL_INVALID_GL_CONTEXT_APPLE;
    if (param_value_size_ret)
        *param_value_size_ret = sizeof dev;
    if (param_value) {
        if (param_value_size < sizeof dev)
            return CL_INVALID_VALUE;
        memcpy(param_value, &dev, sizeof dev);
    }
    (void)context;
    return CL_SUCCESS;
}

cl_int clSetMemObjectDestructorAPPLE(cl_mem memobj, void (CL_CALLBACK *pfn)(cl_mem, void *),
                                     void *user_data)
{
    return clSetMemObjectDestructorCallback(memobj, pfn, user_data);
}

void clLogMessagesToSystemLogAPPLE(const char *errstr, const void *info, size_t cb, void *user)
{
    syslog(LOG_ERR, "OpenCL: %s", errstr);
}

void clLogMessagesToStdoutAPPLE(const char *errstr, const void *info, size_t cb, void *user)
{
    fprintf(stdout, "%s\n", errstr);
}

void clLogMessagesToStderrAPPLE(const char *errstr, const void *info, size_t cb, void *user)
{
    fprintf(stderr, "%s\n", errstr);
}

cl_command_queue clCreateCommandQueueWithPropertiesAPPLE(cl_context context, cl_device_id device,
                                                         const cl_queue_properties_APPLE *props,
                                                         cl_int *errcode_ret)
{
    cl_command_queue_properties flags = 0;

    // Apple's priority and other hints have no OpenCL 1.2 equivalent
    for (; props && props[0]; props += 2)
        if (props[0] == CL_QUEUE_PROPERTIES)
            flags = props[1];
    return clCreateCommandQueue(context, device, flags, errcode_ret);
}

cl_int clCreateContextAndCommandQueueAPPLE(const cl_context_properties *properties,
                                           cl_uint num_devices, const cl_device_id *devices,
                                           void (CL_CALLBACK *pfn)(const char *, const void *, size_t, void *),
                                           void *user_data, cl_command_queue_properties queue_properties,
                                           cl_context *context, cl_command_queue *queues)
{
    cl_int err;

    if (!context || !queues)
        return CL_INVALID_VALUE;
    *context = clCreateContext(properties, num_devices, devices, pfn, user_data, &err);
    if (!*context)
        return err;
    for (cl_uint i = 0; i < num_devices; i++) {
        queues[i] = clCreateCommandQueue(*context, devices[i], queue_properties, &err);
        if (!queues[i]) {
            while (i--)
                clReleaseCommandQueue(queues[i]);
            clReleaseContext(*context);
            *context = NULL;
            return err;
        }
    }
    return CL_SUCCESS;
}

cl_int clCreateProgramAndKernelsWithSourceAPPLE(cl_context context, cl_uint count, const char **strings,
                                                const size_t *lengths, cl_uint num_devices,
                                                const cl_device_id *devices, const char *options,
                                                cl_uint num_kernels, const char **kernel_names,
                                                cl_program *program, cl_kernel *kernels)
{
    cl_int err;

    if (!program || (num_kernels && (!kernel_names || !kernels)))
        return CL_INVALID_VALUE;
    *program = clCreateProgramWithSource(context, count, strings, lengths, &err);
    if (!*program)
        return err;
    if ((err = clBuildProgram(*program, num_devices, devices, options, NULL, NULL)))
        return err;
    for (cl_uint i = 0; i < num_kernels; i++)
        if (!(kernels[i] = clCreateKernel(*program, kernel_names[i], &err)))
            return err;
    return CL_SUCCESS;
}

cl_int clSetKernelArgByNameAPPLE(cl_kernel kernel, const char *name, size_t size, const void *value)
{
    cl_uint n = 0;
    char arg[256];

    if (!name)
        return CL_INVALID_ARG_NAME_APPLE;
    clGetKernelInfo(kernel, CL_KERNEL_NUM_ARGS, sizeof n, &n, NULL);
    for (cl_uint i = 0; i < n; i++)
        if (clGetKernelArgInfo(kernel, i, CL_KERNEL_ARG_NAME, sizeof arg, arg, NULL) == CL_SUCCESS
            && !strcmp(arg, name))
            return clSetKernelArg(kernel, i, size, value);
    return CL_INVALID_ARG_NAME_APPLE;
}

/* each argument is its index, size and value pointer */
cl_int clSetKernelArgsVaListAPPLE(cl_kernel kernel, cl_uint num_args, va_list ap)
{
    for (cl_uint i = 0; i < num_args; i++) {
        cl_uint index = va_arg(ap, cl_uint);
        size_t size = va_arg(ap, size_t);
        const void *value = va_arg(ap, const void *);
        cl_int err = clSetKernelArg(kernel, index, size, value);

        if (err)
            return err;
    }
    return CL_SUCCESS;
}

cl_int clSetKernelArgsListAPPLE(cl_kernel kernel, cl_uint num_args, ...)
{
    va_list ap;
    cl_int err;

    va_start(ap, num_args);
    err = clSetKernelArgsVaListAPPLE(kernel, num_args, ap);
    va_end(ap);
    return err;
}

/* an image over a surface plane's own memory: MooCL's CPU device works in it
   directly (CoreUI's controls are drawn into IOSurfaces this way) */
static cl_mem image_on_surface(cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h,
                               void *s, size_t plane, cl_int *errcode_ret)
{
    size_t (*planes)(void *) = dlsym(RTLD_DEFAULT, "IOSurfaceGetPlaneCount");
    void *(*base)(void *, size_t) = dlsym(RTLD_DEFAULT, "IOSurfaceGetBaseAddressOfPlane");
    size_t (*row)(void *, size_t) = dlsym(RTLD_DEFAULT, "IOSurfaceGetBytesPerRowOfPlane");
    size_t (*width)(void *, size_t) = dlsym(RTLD_DEFAULT, "IOSurfaceGetWidthOfPlane");
    size_t (*height)(void *, size_t) = dlsym(RTLD_DEFAULT, "IOSurfaceGetHeightOfPlane");
    void *(*base0)(void *) = dlsym(RTLD_DEFAULT, "IOSurfaceGetBaseAddress");
    size_t (*row0)(void *) = dlsym(RTLD_DEFAULT, "IOSurfaceGetBytesPerRow");
    size_t (*width0)(void *) = dlsym(RTLD_DEFAULT, "IOSurfaceGetWidth");
    size_t (*height0)(void *) = dlsym(RTLD_DEFAULT, "IOSurfaceGetHeight");
    if (!s || !planes || !base || !row || !width || !height || !base0 || !row0 || !width0 || !height0) {
        if (errcode_ret)
            *errcode_ret = CL_INVALID_VALUE;
        return NULL;
    }
    /* 8-bit channels only: Core Image's software renderer crashed MooCL's CPU device
       on half-float ones, and falls back when this fails */
    if (fmt->image_channel_data_type != CL_UNORM_INT8) {
        if (errcode_ret)
            *errcode_ret = CL_INVALID_OPERATION;
        return NULL;
    }
    bool planar = planes(s) > 0; /* a surface without planes is plane 0 */
    cl_image_desc d = { CL_MEM_OBJECT_IMAGE2D };
    d.image_width = w ? w : planar ? width(s, plane) : width0(s);
    d.image_height = h ? h : planar ? height(s, plane) : height0(s);
    d.image_row_pitch = planar ? row(s, plane) : row0(s);
    return clCreateImage(c, f | CL_MEM_USE_HOST_PTR, fmt, &d, planar ? base(s, plane) : base0(s), errcode_ret);
}

cl_mem clCreateImageFromIOSurface2DAPPLE(cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h,
                                         void *iosurface, cl_int *errcode_ret)
{
    return image_on_surface(c, f, fmt, w, h, iosurface, 0, errcode_ret);
}

cl_mem clCreateImageFromIOSurfaceWithPropertiesAPPLE(cl_context c, cl_mem_flags f, const cl_image_format *fmt,
                                                     const cl_image_desc *desc, intptr_t *props, cl_int *errcode_ret)
{
    void *s = NULL;
    size_t plane = 0;
    for (; props && props[0]; props += 2)
        if (props[0] == 0x10000019) /* CL_IOSURFACE_REF_APPLE */
            s = (void *)props[1];
        else if (props[0] == 0x1000001a) /* CL_IOSURFACE_PLANE_APPLE */
            plane = (size_t)props[1];
    return image_on_surface(c, f, fmt, desc ? desc->image_width : 0, desc ? desc->image_height : 0, s, plane,
                            errcode_ret);
}

cl_event clCreateEventFromGLsyncKHR(cl_context context, cl_GLsync sync, cl_int *errcode_ret)
{
    if (errcode_ret)
        *errcode_ret = CL_INVALID_OPERATION;
    return NULL;
}

cl_program clCreateProgramPortableBinaryAPPLE(void)
{
    return NULL;
}

/* private to Apple's own frameworks */
void *clCreateDAGAPPLE(void) { return NULL; }
void *clGetDAGNodeAPPLE(void) { return NULL; }
cl_kernel clCreateKernelFromDAGAPPLE(void) { return NULL; }
cl_int clReleaseDAGAPPLE(void) { return CL_INVALID_OPERATION; }
cl_int clGetMemoryAnnotationListAPPLE(void) { return CL_INVALID_OPERATION; }

/* gcl_*: Apple's GCD front end. Each dispatch queue made here carries a
   command queue; gcl calls inside a block run on the queue that runs it. */

typedef cl_bitfield cl_queue_flags;
typedef cl_bitfield cl_malloc_flags;
typedef cl_mem cl_image;
typedef uintptr_t sampler_t;
typedef unsigned int GLuint;
typedef unsigned int GLenum;

#define CL_DEVICE_TYPE_USE_ID ((cl_ulong)1 << 61)

typedef struct _cl_ndrange {
    size_t work_dim;
    size_t global_work_offset[3];
    size_t global_work_size[3];
    size_t local_work_size[3];
} cl_ndrange;

typedef struct {
    void *block_ptr;
    cl_kernel kernel;
} block_kernel_pair;

typedef struct block_kernel_map {
    cl_program program;
    const size_t num_kernels;
    void (*initBlocks)(void);
    block_kernel_pair *map;
} block_kernel_map;

typedef struct kargs_struct {
    cl_bitfield *arg_flags;
    size_t *arg_sizes;
    void **arg_values;
} kargs_struct;

typedef struct {
    cl_device_id device;
    cl_command_queue queue;
} gcl_queue;

static pthread_mutex_t gcl_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t gcl_once = PTHREAD_ONCE_INIT;
static char gcl_key;
static cl_context gcl_ctx;
static cl_device_id gcl_gpu, gcl_cpu;
static gcl_queue gcl_default;
static void *gcl_sharegroup;

/* the gcl_malloc pointers are cl_mems; these tell them from host pointers */
static cl_mem *gcl_mems;
static size_t gcl_nmems, gcl_capmems;

typedef struct {
    void *ptr;
    cl_mem mem;
    cl_command_queue queue;
} gcl_mapping;
static gcl_mapping *gcl_maps;
static size_t gcl_nmaps, gcl_capmaps;

static block_kernel_map **gcl_blocks;
static size_t gcl_nblocks, gcl_capblocks;

static int grow(void **items, size_t *cap, size_t n, size_t size)
{
    if (n < *cap)
        return 1;
    size_t c = *cap ? *cap * 2 : 16;
    void *p = realloc(*items, c * size);
    if (!p)
        return 0;
    *items = p;
    *cap = c;
    return 1;
}

static void gcl_init(void)
{
    cl_platform_id plat;
    cl_device_id devs[2];
    cl_uint n = 0;
    cl_context_properties props[] = { 0x10000000 /* CL_CONTEXT_PROPERTY_USE_CGL_SHAREGROUP_APPLE */,
                                      (cl_context_properties)gcl_sharegroup, 0 };

    if (clGetPlatformIDs(1, &plat, NULL))
        return;
    if (!clGetDeviceIDs(plat, CL_DEVICE_TYPE_GPU, 1, &gcl_gpu, NULL))
        devs[n++] = gcl_gpu;
    if (!clGetDeviceIDs(plat, CL_DEVICE_TYPE_CPU, 1, &gcl_cpu, NULL))
        devs[n++] = gcl_cpu;
    gcl_ctx = clCreateContext(gcl_sharegroup ? props : NULL, n, devs, NULL, NULL, NULL);
    gcl_default.device = n ? devs[0] : NULL;
    if (gcl_ctx)
        gcl_default.queue = clCreateCommandQueue(gcl_ctx, gcl_default.device, 0, NULL);
}

static cl_context context(void)
{
    pthread_once(&gcl_once, gcl_init);
    return gcl_ctx;
}

/* the queue of the dispatch queue running this block */
static gcl_queue *current(void)
{
    gcl_queue *q;

    context();
    q = dispatch_get_specific(&gcl_key);
    return q ? q : &gcl_default;
}

static int is_gcl(const void *p)
{
    int found = 0;

    pthread_mutex_lock(&gcl_lock);
    for (size_t i = 0; i < gcl_nmems && !found; i++)
        found = gcl_mems[i] == (cl_mem)p;
    pthread_mutex_unlock(&gcl_lock);
    return found;
}

static void *track(cl_mem m)
{
    if (!m)
        return NULL;
    pthread_mutex_lock(&gcl_lock);
    if (grow((void **)&gcl_mems, &gcl_capmems, gcl_nmems, sizeof *gcl_mems))
        gcl_mems[gcl_nmems++] = m;
    pthread_mutex_unlock(&gcl_lock);
    return m;
}

static int is_gl(cl_mem m)
{
    return m && clGetGLObjectInfo(m, NULL, NULL) == CL_SUCCESS;
}

static void free_queue(void *p)
{
    gcl_queue *q = p;

    clReleaseCommandQueue(q->queue);
    free(q);
}

dispatch_queue_t gcl_create_dispatch_queue(cl_queue_flags flags, cl_device_id device_id)
{
    gcl_queue *q;
    dispatch_queue_t dq;

    if (!context() || !(q = calloc(1, sizeof *q)))
        return NULL;
    q->device = (flags & CL_DEVICE_TYPE_USE_ID) && device_id ? device_id
                : (flags & CL_DEVICE_TYPE_CPU) && gcl_cpu ? gcl_cpu
                                                         : gcl_default.device;
    if (!(q->queue = clCreateCommandQueue(gcl_ctx, q->device, 0, NULL))) {
        free(q);
        return NULL;
    }
    dq = dispatch_queue_create("com.moogl.moocl.gcl", NULL);
    dispatch_queue_set_specific(dq, &gcl_key, q, free_queue);
    return dq;
}

cl_device_id gcl_get_device_id_with_dispatch_queue(dispatch_queue_t queue)
{
    gcl_queue *q = dispatch_queue_get_specific(queue, &gcl_key);

    return q ? q->device : NULL;
}

cl_context gcl_get_context(void)
{
    return context();
}

void *gcl_malloc(size_t bytes, void *host_ptr, cl_malloc_flags flags)
{
    if (!host_ptr)
        flags &= ~(cl_malloc_flags)(CL_MEM_USE_HOST_PTR | CL_MEM_COPY_HOST_PTR);
    if (!context())
        return NULL;
    return track(clCreateBuffer(gcl_ctx, flags, bytes, host_ptr, NULL));
}

void gcl_free(void *ptr)
{
    pthread_mutex_lock(&gcl_lock);
    for (size_t i = 0; i < gcl_nmems; i++)
        if (gcl_mems[i] == (cl_mem)ptr) {
            gcl_mems[i] = gcl_mems[--gcl_nmems];
            break;
        }
    pthread_mutex_unlock(&gcl_lock);
    clReleaseMemObject((cl_mem)ptr);
}

cl_mem gcl_create_buffer_from_ptr(void *ptr)
{
    return is_gcl(ptr) ? (cl_mem)ptr : NULL;
}

static void acquire(cl_command_queue q, cl_mem m)
{
    if (is_gl(m))
        clEnqueueAcquireGLObjects(q, 1, &m, 0, NULL, NULL);
}

static void release(cl_command_queue q, cl_mem m)
{
    if (is_gl(m))
        clEnqueueReleaseGLObjects(q, 1, &m, 0, NULL, NULL);
}

void gcl_memcpy(void *dst, const void *src, size_t size)
{
    cl_command_queue q = current()->queue;
    int d = is_gcl(dst), s = is_gcl(src);

    if (d)
        acquire(q, dst);
    if (s)
        acquire(q, (cl_mem)src);
    if (d && s)
        clEnqueueCopyBuffer(q, (cl_mem)src, dst, 0, 0, size, 0, NULL, NULL);
    else if (d)
        clEnqueueWriteBuffer(q, dst, CL_FALSE, 0, size, src, 0, NULL, NULL);
    else if (s)
        clEnqueueReadBuffer(q, (cl_mem)src, CL_FALSE, 0, size, dst, 0, NULL, NULL);
    else
        memcpy(dst, src, size);
    if (d)
        release(q, dst);
    if (s)
        release(q, (cl_mem)src);
    clFinish(q);
}

void gcl_memcpy_rect(void *dst, const void *src, const size_t dst_origin[3], const size_t src_origin[3],
                     const size_t region[3], size_t dst_row_pitch, size_t dst_slice_pitch,
                     size_t src_row_pitch, size_t src_slice_pitch)
{
    cl_command_queue q = current()->queue;
    int d = is_gcl(dst), s = is_gcl(src);

    if (d && s)
        clEnqueueCopyBufferRect(q, (cl_mem)src, dst, src_origin, dst_origin, region, src_row_pitch,
                                src_slice_pitch, dst_row_pitch, dst_slice_pitch, 0, NULL, NULL);
    else if (d)
        clEnqueueWriteBufferRect(q, dst, CL_FALSE, dst_origin, src_origin, region, dst_row_pitch,
                                 dst_slice_pitch, src_row_pitch, src_slice_pitch, src, 0, NULL, NULL);
    else if (s)
        clEnqueueReadBufferRect(q, (cl_mem)src, CL_FALSE, src_origin, dst_origin, region, src_row_pitch,
                                src_slice_pitch, dst_row_pitch, dst_slice_pitch, dst, 0, NULL, NULL);
    else
        for (size_t z = 0; z < region[2]; z++)
            for (size_t y = 0; y < region[1]; y++)
                memcpy((char *)dst + dst_origin[0] + (dst_origin[1] + y) * dst_row_pitch
                           + (dst_origin[2] + z) * dst_slice_pitch,
                       (const char *)src + src_origin[0] + (src_origin[1] + y) * src_row_pitch
                           + (src_origin[2] + z) * src_slice_pitch,
                       region[0]);
    clFinish(q);
}

cl_image gcl_create_image(const cl_image_format *image_format, size_t image_width, size_t image_height,
                          size_t image_depth, void *io_surface)
{
    cl_image_desc desc = { image_depth > 1 ? CL_MEM_OBJECT_IMAGE3D : CL_MEM_OBJECT_IMAGE2D,
                           image_width, image_height, image_depth > 1 ? image_depth : 1 };

    if (io_surface) {
        fprintf(stderr, "MooCL: gcl_create_image can't use an IOSurface\n");
        return NULL;
    }
    return context() ? clCreateImage(gcl_ctx, CL_MEM_READ_WRITE, image_format, &desc, NULL, NULL) : NULL;
}

void gcl_retain_image(cl_image image)
{
    clRetainMemObject(image);
}

void gcl_release_image(cl_image image)
{
    clReleaseMemObject(image);
}

void gcl_get_supported_image_formats(cl_device_id device_id, cl_mem_object_type image_type,
                                     unsigned int num_entries, cl_image_format *image_formats,
                                     unsigned int *num_image_formats)
{
    if (context())
        clGetSupportedImageFormats(gcl_ctx, CL_MEM_READ_WRITE, image_type, num_entries, image_formats,
                                   num_image_formats);
}

void gcl_copy_image(cl_image dst_image, cl_image src_image, const size_t dst_origin[3],
                    const size_t src_origin[3], const size_t region[3])
{
    cl_command_queue q = current()->queue;

    clEnqueueCopyImage(q, src_image, dst_image, src_origin, dst_origin, region, 0, NULL, NULL);
    clFinish(q);
}

void gcl_copy_ptr_to_image(cl_mem dst_image, void *src_ptr, const size_t dst_origin[3],
                           const size_t region[3])
{
    cl_command_queue q = current()->queue;

    if (is_gcl(src_ptr))
        clEnqueueCopyBufferToImage(q, src_ptr, dst_image, 0, dst_origin, region, 0, NULL, NULL);
    else
        clEnqueueWriteImage(q, dst_image, CL_FALSE, dst_origin, region, 0, 0, src_ptr, 0, NULL, NULL);
    clFinish(q);
}

void gcl_copy_image_to_ptr(void *dst_ptr, cl_image src_image, const size_t src_origin[3],
                           const size_t region[3])
{
    cl_command_queue q = current()->queue;

    if (is_gcl(dst_ptr))
        clEnqueueCopyImageToBuffer(q, src_image, dst_ptr, src_origin, region, 0, 0, NULL, NULL);
    else
        clEnqueueReadImage(q, src_image, CL_FALSE, src_origin, region, 0, 0, dst_ptr, 0, NULL, NULL);
    clFinish(q);
}

static void *mapped(void *ptr, cl_mem mem, cl_command_queue q)
{
    if (!ptr)
        return NULL;
    pthread_mutex_lock(&gcl_lock);
    if (grow((void **)&gcl_maps, &gcl_capmaps, gcl_nmaps, sizeof *gcl_maps))
        gcl_maps[gcl_nmaps++] = (gcl_mapping){ ptr, mem, q };
    pthread_mutex_unlock(&gcl_lock);
    return ptr;
}

void *gcl_map_ptr(void *ptr, cl_map_flags map_flags, size_t cb)
{
    cl_command_queue q = current()->queue;

    return mapped(clEnqueueMapBuffer(q, ptr, CL_TRUE, map_flags, 0, cb, 0, NULL, NULL, NULL), ptr, q);
}

void *gcl_map_image(cl_image image, cl_map_flags map_flags, const size_t origin[3], const size_t region[3])
{
    cl_command_queue q = current()->queue;
    size_t row, slice;

    return mapped(clEnqueueMapImage(q, image, CL_TRUE, map_flags, origin, region, &row, &slice, 0, NULL,
                                    NULL, NULL),
                  image, q);
}

void gcl_unmap(void *ptr)
{
    gcl_mapping m = { NULL };

    pthread_mutex_lock(&gcl_lock);
    for (size_t i = 0; i < gcl_nmaps; i++)
        if (gcl_maps[i].ptr == ptr) {
            m = gcl_maps[i];
            gcl_maps[i] = gcl_maps[--gcl_nmaps];
            break;
        }
    pthread_mutex_unlock(&gcl_lock);
    if (m.ptr) {
        clEnqueueUnmapMemObject(m.queue, m.mem, ptr, 0, NULL, NULL);
        clFinish(m.queue);
    }
}

typedef struct {
    void (*fn)(void *, void *);
    void *object, *user_data;
} gcl_finalizer;

static void CL_CALLBACK run_finalizer(cl_mem mem, void *p)
{
    gcl_finalizer *f = p;

    f->fn(f->object, f->user_data);
    free(f);
}

void gcl_set_finalizer(void *object, void (*cl_pfn_finalizer)(void *, void *), void *user_data)
{
    gcl_finalizer *f = malloc(sizeof *f);

    if (!f)
        return;
    *f = (gcl_finalizer){ cl_pfn_finalizer, object, user_data };
    if (clSetMemObjectDestructorCallback(object, run_finalizer, f))
        free(f);
}

/* MooGL's share group; set before the first gcl call to share with GL */
void gcl_gl_set_sharegroup(void *share)
{
    gcl_sharegroup = share;
}

void *gcl_gl_create_ptr_from_buffer(GLuint bufobj)
{
    return context() ? track(clCreateFromGLBuffer(gcl_ctx, CL_MEM_READ_WRITE, bufobj, NULL)) : NULL;
}

cl_image gcl_gl_create_image_from_texture(GLenum texture_target, GLuint texture)
{
    return context() ? clCreateFromGLTexture(gcl_ctx, CL_MEM_READ_WRITE, texture_target, 0, texture, NULL)
                     : NULL;
}

cl_image gcl_gl_create_image_from_renderbuffer(GLuint render_buffer)
{
    return context() ? clCreateFromGLRenderbuffer(gcl_ctx, CL_MEM_READ_WRITE, render_buffer, NULL) : NULL;
}

/* kernel blocks: the code openclc generates calls these */

void gclRegisterBlockKernelMap(block_kernel_map *map)
{
    pthread_mutex_lock(&gcl_lock);
    if (grow((void **)&gcl_blocks, &gcl_capblocks, gcl_nblocks, sizeof *gcl_blocks))
        gcl_blocks[gcl_nblocks++] = map;
    pthread_mutex_unlock(&gcl_lock);
}

static cl_kernel block_kernel(void *block)
{
    for (size_t i = 0; i < gcl_nblocks; i++)
        for (size_t k = 0; k < gcl_blocks[i]->num_kernels; k++)
            if (gcl_blocks[i]->map[k].block_ptr == block) {
                if (!gcl_blocks[i]->map[k].kernel && gcl_blocks[i]->initBlocks)
                    gcl_blocks[i]->initBlocks();
                return gcl_blocks[i]->map[k].kernel;
            }
    return NULL;
}

cl_kernel gcl_create_kernel_from_block(void *kernel_block_ptr)
{
    cl_kernel k = block_kernel(kernel_block_ptr);

    if (k)
        clRetainKernel(k);
    return k;
}

void gcl_get_kernel_block_workgroup_info(void *kernel_block_ptr, cl_kernel_work_group_info param_name,
                                         size_t param_value_size, void *param_value,
                                         size_t *param_value_size_ret)
{
    cl_kernel k = block_kernel(kernel_block_ptr);

    if (k)
        clGetKernelWorkGroupInfo(k, current()->device, param_name, param_value_size, param_value,
                                 param_value_size_ret);
}

/* a file from the app's bundle, or beside the executable */
static char *bundle_file(const char *bundle_id, const char *name, size_t *size)
{
    char dir[PATH_MAX] = "", path[PATH_MAX];
    CFBundleRef b = bundle_id && bundle_id[0]
                        ? CFBundleGetBundleWithIdentifier(
                              CFStringCreateWithCString(NULL, bundle_id, kCFStringEncodingUTF8))
                        : CFBundleGetMainBundle();
    CFURLRef url = b ? CFBundleCopyResourcesDirectoryURL(b) : NULL;
    FILE *f;
    char *data = NULL;

    if (url) {
        CFURLGetFileSystemRepresentation(url, true, (UInt8 *)dir, sizeof dir);
        CFRelease(url);
    }
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!(f = fopen(path, "rb")))
        return NULL;
    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    rewind(f);
    if ((data = malloc(*size + 1)) && fread(data, 1, *size, f) == *size)
        data[*size] = 0;
    else {
        free(data);
        data = NULL;
    }
    fclose(f);
    return data;
}

static int build_log(cl_program p, cl_device_id d, const char *what, int err)
{
    char log[4096] = "";

    if (err) {
        clGetProgramBuildInfo(p, d, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL);
        fprintf(stderr, "MooCL: building %s failed (%d)\n%s", what, err, log);
    }
    return err;
}

/* openclc's GPU bitcode (gpu_32 in 32-bit apps), which MooCL translates for each of its devices */
int gclBuildProgramBinaryAPPLE(const char *filename, const char *bundle_id, block_kernel_map *map,
                               const char *build_opts)
{
    char name[PATH_MAX];
    cl_device_id devs[2];
    const unsigned char *bins[2];
    size_t size, sizes[2];
    cl_uint n = 0;
    char *bc;
    cl_int err;

    if (!context())
        return CL_DEVICE_NOT_FOUND;
    snprintf(name, sizeof name, "%s.gpu_%d.bc", filename, (int)sizeof(void *) * 8);
    if (!(bc = bundle_file(bundle_id, name, &size))) {
        fprintf(stderr, "MooCL: %s is missing\n", name);
        return CL_INVALID_BINARY;
    }
    if (gcl_gpu)
        devs[n++] = gcl_gpu;
    if (gcl_cpu)
        devs[n++] = gcl_cpu;
    for (cl_uint i = 0; i < n; i++) {
        bins[i] = (const unsigned char *)bc;
        sizes[i] = size;
    }
    map->program = clCreateProgramWithBinary(gcl_ctx, n, devs, sizes, bins, NULL, &err);
    free(bc);
    if (!map->program)
        return err;
    return build_log(map->program, current()->device, filename,
                     clBuildProgram(map->program, n, devs, build_opts, NULL, NULL));
}

/* OpenCL C source in the bundle */
int gclBuildProgramAPPLE(char *filename, block_kernel_map *map)
{
    size_t size;
    char *src;
    cl_int err;

    if (!context())
        return CL_DEVICE_NOT_FOUND;
    if (!(src = bundle_file(NULL, filename, &size)))
        return CL_INVALID_VALUE;
    map->program = clCreateProgramWithSource(gcl_ctx, 1, (const char **)&src, &size, &err);
    free(src);
    if (!map->program)
        return err;
    return build_log(map->program, current()->device, filename,
                     clBuildProgram(map->program, 0, NULL, NULL, NULL, NULL));
}

void gclCreateArgsAPPLE(cl_kernel k, kargs_struct *args)
{
    cl_uint n = 0;

    clGetKernelInfo(k, CL_KERNEL_NUM_ARGS, sizeof n, &n, NULL);
    args->arg_flags = calloc(n ? n : 1, sizeof *args->arg_flags);
    args->arg_sizes = calloc(n ? n : 1, sizeof *args->arg_sizes);
    args->arg_values = calloc(n ? n : 1, sizeof *args->arg_values);
}

void gclDeleteArgsAPPLE(cl_kernel k, kargs_struct *args)
{
    free(args->arg_flags);
    free(args->arg_sizes);
    free(args->arg_values);
}

int gclSetKernelArgAPPLE(cl_kernel k, cl_uint arg_index, size_t arg_size, const void *arg_value,
                         kargs_struct *args)
{
    return clSetKernelArg(k, arg_index, arg_size, arg_value);
}

/* the gcl pointer or image itself; GL ones are acquired around the kernel */
int gclSetKernelArgMemAPPLE(cl_kernel k, cl_uint arg_index, const void *arg_value, kargs_struct *args)
{
    cl_mem m = (cl_mem)arg_value;

    if (args && args->arg_values)
        args->arg_values[arg_index] = m;
    return clSetKernelArg(k, arg_index, sizeof m, &m);
}

/* Apple's sampler_t bits: addressing in 0-2, normalized 3, linear 4 */
int gclSetKernelArgSamplerAPPLE(cl_kernel k, cl_uint arg_index, const void *arg_value, kargs_struct *args,
                                cl_sampler *sampler)
{
    static const cl_addressing_mode address[] = { CL_ADDRESS_NONE, CL_ADDRESS_CLAMP, CL_ADDRESS_CLAMP_TO_EDGE,
                                                  CL_ADDRESS_REPEAT, CL_ADDRESS_MIRRORED_REPEAT };
    sampler_t s = *(const sampler_t *)arg_value;
    cl_int err;

    *sampler = clCreateSampler(context(), (s & 8) != 0, address[(s & 7) < 5 ? s & 7 : 0],
                               (s & 16) ? CL_FILTER_LINEAR : CL_FILTER_NEAREST, &err);
    return *sampler ? clSetKernelArg(k, arg_index, sizeof *sampler, sampler) : err;
}

int gclReleaseSampler(cl_sampler sampler)
{
    return sampler ? clReleaseSampler(sampler) : CL_SUCCESS;
}

int gclExecKernelAPPLE(cl_kernel k, const cl_ndrange *ndrange, kargs_struct *args)
{
    cl_command_queue q = current()->queue;
    cl_uint n = 0;
    int offset = 0, local = 0;
    cl_int err;

    for (size_t i = 0; i < ndrange->work_dim; i++) {
        offset |= ndrange->global_work_offset[i] != 0;
        local |= ndrange->local_work_size[i] != 0;
    }
    clGetKernelInfo(k, CL_KERNEL_NUM_ARGS, sizeof n, &n, NULL);
    for (cl_uint i = 0; args && args->arg_values && i < n; i++)
        acquire(q, args->arg_values[i]);
    err = clEnqueueNDRangeKernel(q, k, (cl_uint)ndrange->work_dim, offset ? ndrange->global_work_offset : NULL,
                                 ndrange->global_work_size, local ? ndrange->local_work_size : NULL, 0, NULL,
                                 NULL);
    for (cl_uint i = 0; args && args->arg_values && i < n; i++)
        release(q, args->arg_values[i]);
    clFinish(q);
    return err;
}

/* a timer in seconds, as Apple's */
#include <mach/mach_time.h>
uint64_t gcl_start_timer(void)
{
    return mach_absolute_time();
}

double gcl_stop_timer(uint64_t start)
{
    mach_timebase_info_data_t tb;

    mach_timebase_info(&tb);
    return (double)(mach_absolute_time() - start) * tb.numer / tb.denom / 1e9;
}

static void gcl_log(const char *kind, const char *fmt, va_list ap)
{
    fprintf(stderr, "gcl %s: ", kind);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
}

void gcl_log_warning(const char *fmt, ...) { va_list ap; va_start(ap, fmt); gcl_log("warning", fmt, ap); va_end(ap); }
void gcl_log_error(const char *fmt, ...) { va_list ap; va_start(ap, fmt); gcl_log("error", fmt, ap); va_end(ap); }
void gcl_log_cl_error(int err, const char *fmt, ...) { va_list ap; if (!err) return; va_start(ap, fmt); gcl_log("error", fmt, ap); va_end(ap); }
void gcl_log_cl_fatal(int err, const char *fmt, ...) { va_list ap; if (!err) return; va_start(ap, fmt); gcl_log("fatal", fmt, ap); va_end(ap); abort(); }
void gcl_log_fatal(const char *fmt, ...) { va_list ap; va_start(ap, fmt); gcl_log("fatal", fmt, ap); va_end(ap); abort(); }
