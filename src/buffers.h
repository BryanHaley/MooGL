//
//  buffers.h
//  MGL
//
//  Created by Toshit Chawda on 8/19/22.
//

#ifndef buffers_h
#define buffers_h

#if defined (__i386__) || defined (__x86_64__)
#include <mach/i386/kern_return.h>
#else
#include <mach/arm/kern_return.h>
#endif

kern_return_t initBufferData(GLMContext ctx, Buffer *ptr, GLsizeiptr size, const void *data, bool isUniformConstant);
Buffer *newBuffer(GLMContext ctx, GLenum target, GLuint name);
void mglReleaseBufferStorage(GLMContext ctx, Buffer *ptr);

// glReadPixels into a pixel pack buffer, collected when the bytes are needed
bool mglBufferDefersReads(GLMContext ctx, Buffer *ptr);
bool mglBufferDeferRead(GLMContext ctx, Buffer *ptr, void *handle, size_t offset, size_t bytes, GLuint pitch,
                        GLenum format, GLenum type, GLsizei width, GLsizei height, GLuint pixel_size, GLuint fixups);
void mglBufferFinishReads(GLMContext ctx, Buffer *ptr);

// Finishes deferred reads, then waits for the GPU only if a pending GPU write
// overlaps [lo, hi). Never call it while the renderer is encoding a draw.
void mglBufferCPUReadRange(GLMContext ctx, Buffer *ptr, size_t lo, size_t hi);
bool mglBufferGPUWritePending(GLMContext ctx, Buffer *ptr, size_t lo, size_t hi);

bool mglBufferCPUReadWouldWait(GLMContext ctx, Buffer *ptr, size_t lo, size_t hi);

// Ordered after recorded GPU work. The range must lie inside the storage.
void mglBufferWriteBytes(GLMContext ctx, Buffer *ptr, size_t offset, size_t size, const void *data);

// No recorded GPU work still uses [lo, hi) once this returns. It may move the
// storage: take buffer_data again afterwards.
void mglBufferPrepareCPUWrite(GLMContext ctx, Buffer *ptr, size_t lo, size_t hi);

// After a CPU write in place, so caches keyed on contents (converted
// attributes, restart scans, RGB32 texture copies, inline slots) see it.
void mglBufferCPUWrote(GLMContext ctx, Buffer *ptr);

// An RGB32 buffer texture reads a CPU-made four-channel copy taken at bind.
// Call this after anything changes such a buffer's bytes; every context in the
// share group rebinds its textures before its next draw.
void mglBufferContentsChanged(GLMContext ctx, Buffer *ptr);

// The same for every RGB32 copy, after a texel-fetch or client-mapped barrier.
void mglCopiedTexturesStale(GLMContext ctx);

// Waits for a capture into a buffer an RGB32 buffer texture copies from.
void mglCapturedIntoCopiedBuffers(GLMContext ctx);

// Makes current the bytes the renderer reads on the CPU while encoding a draw.
// type == 0 means no index range. One branch unless cpu_lag_epoch says a GPU
// write may be pending.
void mglSyncCPUReadsForDrawLagging(GLMContext ctx, GLenum mode, GLenum type, const void *indices, GLsizei count);

static inline void mglSyncCPUReadsForDraw(GLMContext ctx, GLenum mode, GLenum type, const void *indices,
                                          GLsizei count)
{
    if (__atomic_load_n(&ctx->cpu_lag_epoch, __ATOMIC_RELAXED) > __atomic_load_n(&ctx->idle_epoch, __ATOMIC_ACQUIRE))
        mglSyncCPUReadsForDrawLagging(ctx, mode, type, indices, count);
}

// what glReadPixels does to the pixels after they are converted (rendering.c)
#define MGL_READ_ALPHA_ONE  1u
#define MGL_READ_CLAMP      2u
#define MGL_READ_SWAP       4u
void mglReadPixelsFixups(void *pixels, GLuint pitch, GLenum format, GLenum type, GLsizei width, GLsizei height,
                         GLuint pixel_size, GLuint fixups);

typedef struct MGLDrawUse_t {
    GLenum      mode;
    GLenum      index_type;         // 0 for array draws
    GLint       first;              // array draws
    GLsizei     count;              // vertices or indices
    uintptr_t   indices;            // element draws: byte offset into the element buffer
    GLsizei     instancecount;      // 1 when not instanced
    GLuint      baseinstance;
    bool        multi;              // glMultiDraw* with CPU arrays
    bool        indirect;           // the commands come from GL_DRAW_INDIRECT_BUFFER
    uintptr_t   indirect_offset;
    GLsizei     drawcount;
    GLsizei     stride;
    bool        opaque;             // no reasoning possible: every tracked buffer bound anywhere counts whole
} MGLDrawUse;

// call right after the Metal draw or dispatch is recorded
void mglBusyNoteDraw(GLMContext ctx, const MGLDrawUse *u);
void mglBusyNoteDispatch(GLMContext ctx, bool indirect, GLintptr offset);

#endif /* buffers_h */
