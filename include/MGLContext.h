/*
  MGLContext.h
  mgl

  Created by Michael Larson on 12/17/21.
*/

#ifndef MGLContext_h
#define MGLContext_h

// probably a reason for this... can't remember
#ifndef __GLM_CONTEXT_
#define __GLM_CONTEXT_
typedef struct GLMContextRec_t *GLMContext;
#endif

enum {
    MGL_PIXEL_FORMAT,
    MGL_PIXEL_TYPE,
    MGL_DEPTH_FORMAT,
    MGL_DEPTH_TYPE,
    MGL_STENCIL_FORMAT,
    MGL_STENCIL_TYPE,
    MGL_CONTEXT_FLAGS,
    MGL_SWAP_INTERVAL,

    // running counts of costly driver work, for tests and profiling
    MGL_STAT_PIPELINES_BUILT,       // Metal render pipelines compiled
    MGL_STAT_PIPELINE_LOOKUPS,      // pipeline descriptors built to look one up
    MGL_STAT_GPU_WAITS,             // times the CPU waited for the GPU to finish
    MGL_STAT_RENDER_PASSES,         // render passes started
    MGL_STAT_BUFFER_REBINDS,        // stage buffer lists rebound on the encoder
    MGL_STAT_CPU_EXPANSIONS,        // draws whose indices were expanded on the CPU
    MGL_STAT_PROGRAM_REBUILDS,      // times a program's Metal functions were remade
    MGL_STAT_ATTRIB_CONVERSIONS,    // vertex attributes converted to a format Metal reads
    MGL_STAT_FRAMES_PRESENTED,      // swaps that showed a frame in the window
    MGL_STAT_SAMPLERS_BUILT,        // Metal samplers made
    MGL_STAT_BUFFERS_MADE,          // Metal buffers allocated for GL buffer storage
    MGL_STAT_STAGED_BUFFER_WRITES,  // CPU buffer writes done as a GPU copy because queued GPU work uses the bytes
    MGL_STAT_DIRECT_BUFFER_WRITES,  // CPU buffer writes done in place into storage the GPU is using
    MGL_STAT_COMMITS,               // command buffers committed from the GL thread
    MGL_STAT_CLEAR_PASSES,          // render passes opened to carry out a clear
    MGL_STAT_BUFFER_SETS,           // vertex/fragment buffer slots sent to the encoder (set*Buffer, set*Bytes, set*BufferOffset)
    MGL_STAT_BUFFER_OFFSET_SETS,    // of those, set*BufferOffset: same buffer, new offset
    MGL_STAT_UNIFORM_REMAPS,        // full re-maps of the stages' uniform and storage slots (mapBuffersToMTL)
    MGL_STAT_UNIFORM_CHUNKS,        // uniform arena chunks taken from the scratch pool
    MGL_STAT_TEXTURE_SETS,          // vertex/fragment texture and sampler slots sent to the encoder
    MGL_STAT_PIPELINE_REUSES,       // draws whose pipeline inputs matched the last lookup's (no descriptor built)
    MGL_STAT_ENCODER_STATE_SETS,    // render-state calls sent: pipeline, depth-stencil, viewports, scissors, cull, ...
    MGL_STAT_BACK_BUFFER_RESTORES,  // frames shown copied back into the window's back buffer, which keeps them across a swap
    MGL_STAT_DRAW_BUFFERS_MADE,     // window colour, depth and stencil textures allocated
    MGL_STAT_TEXTURE_REFILLS,       // Metal textures made and filled again from the whole CPU copy
    MGL_STAT_RESTART_INDICES_SCANNED, // indices read on the CPU to find out whether a list holds the restart index
    MGL_STAT_GS_INDEX_LISTS,        // index lists a geometry draw built from its indices on the CPU
    MGL_STAT_RESERVED_0,            // was MGL_STAT_GPU_NS; reads 0. Kept so later values don't move
    MGL_STAT_GPU_UNION_NS,          // GPU time in ns, overlapping command buffers counted once
                                    // (low 32 bits: take differences as GLuint)
    MGL_STAT_FRAMES_UPSCALED,       // frames shown through MetalFX's spatial scaler (MGL_RENDER_SCALE)
    MGL_STAT_UPSCALERS_MADE,        // MetalFX spatial scalers made or tried (MGL_RENDER_SCALE)
    MGL_STAT_INVALIDATED_LOADS,     // render-pass attachments not loaded because glInvalidate*Framebuffer named them
    MGL_STAT_QUEUE_RESETS,          // command queues replaced after Metal stopped taking work from one
    MGL_STAT_IGNORED_QUEUE_COMMITS, // command buffers committed to a queue already reported ignored, or replaced: lost
    MGL_STAT_ATOMIC_ORDERINGS,      // orderings inserted after image atomics (an event wait, or a GPU wait where there is no event)
    MGL_STAT_FN_VARIANT_COMPILES,   // stage functions compiled again with a macro set (functionFor:macros:), failures included
    MGL_STAT_FN_VARIANTS_LIVE,      // of those, the ones alive now, in every context of the process (not a running count)
    MGL_STAT_IMAGE_BUFFER_STAND_INS, // stand-ins for empty imageBuffer units this context keeps for reuse (not a running count)

    // context options, for MGLset and MGLget. Fixed values, never renumbered:
    // give a new option the next value explicitly
    MGL_SWAP_UNDEFINED = 0x10000,   // nonzero: the back buffer is undefined after a swap (initially the MGL_SWAP_UNDEFINED environment variable)
    MGL_ACCUM_BITS = 0x10001,       // bits per channel of the window's accumulation buffer, 0 for none (initially 16 in a compatibility context)
    MGL_SINGLE_BUFFER = 0x10002,    // nonzero: the window has a front buffer only, shown at glFlush and glFinish
    MGL_WINDOW_SAMPLES = 0x10003    // samples per pixel of the window's framebuffer, 0 or 1 for one; set before the first draw
};

#ifdef __cplusplus
static_assert(MGL_STAT_GS_INDEX_LISTS == 34 && MGL_STAT_RESERVED_0 == 35 && MGL_STAT_GPU_UNION_NS == 36,
              "the MGL_STAT_* values are published: add new ones at the end");
#else
_Static_assert(MGL_STAT_GS_INDEX_LISTS == 34 && MGL_STAT_RESERVED_0 == 35 && MGL_STAT_GPU_UNION_NS == 36,
               "the MGL_STAT_* values are published: add new ones at the end");
#endif


#ifdef __cplusplus
extern "C" {
#endif

GLMContext createGLMContext(GLenum format, GLenum type,
                            GLenum depth_format, GLenum depth_type,
                            GLenum stencil_format, GLenum stencil_type);

// A context with the buffers, textures, renderbuffers, samplers, shaders,
// programs and syncs of share, or its own when share is NULL. Each context
// keeps its own vertex arrays, framebuffers, transform feedback objects,
// program pipelines and queries. Contexts in a group can be current on
// different threads at once.
GLMContext createGLMContextShared(GLenum format, GLenum type,
                                  GLenum depth_format, GLenum depth_type,
                                  GLenum stencil_format, GLenum stencil_type,
                                  GLMContext share);

// an OpenGL ES 3.1 context, as GLX and WGL name it; only a libmoogl built
// with OGL_ES=1 makes one, and others return NULL
#define MGL_CONTEXT_ES_PROFILE_BIT 0x00000004

// As createGLMContextShared, with the profile: GL_CONTEXT_CORE_PROFILE_BIT,
// GL_CONTEXT_COMPATIBILITY_PROFILE_BIT for a context that also takes what
// the core profile removed, from glBegin and the matrix stacks to fixed-
// function lighting, display lists and selection, or MGL_CONTEXT_ES_PROFILE_BIT
// for OpenGL ES 3.1. Share only with a context of the same API.
GLMContext createGLMContextProfile(GLenum format, GLenum type,
                                   GLenum depth_format, GLenum depth_type,
                                   GLenum stencil_format, GLenum stencil_type,
                                   GLMContext share, GLbitfield profile);

GLuint sizeForFormatType(GLenum format, GLenum type);
GLuint bicountForFormatType(GLenum format, GLenum type, GLenum component);

// frees the context, every object in it, and its hold on the renderer
void destroyGLMContext(GLMContext ctx);

GLMContext MGLgetCurrentContext(void);
void MGLsetCurrentContext(GLMContext ctx);

// MGLswapBuffers can take NULL for the ctx, in this case it will use the current ctx
void MGLswapBuffers(GLMContext ctx);

// 0 turns vsync off, anything else on. NULL ctx means the current one.
void MGLsetSwapInterval(GLMContext ctx, int interval);

// Moves the context's window to another NSView, as NSOpenGLContext's setView
// does. Call on the main thread. NULL ctx means the current one.
void MGLsetContextView(GLMContext ctx, void *view);

// GL_CONTEXT_FLAGS for the context, such as GL_CONTEXT_FLAG_NO_ERROR_BIT,
// which stops it recording errors. NULL ctx means the current one.
void MGLsetContextFlags(GLMContext ctx, GLuint flags);

// Driver-level render scale. With MGL_RENDER_SCALE=<f> (0.5 <= f < 1) set,
// the window's default framebuffer is f times the window size and each frame
// is upscaled with MetalFX's spatial scaler (bilinear where MetalFX is
// missing, or with MGL_RENDER_SCALE_FILTER=linear). Only a windowing layer
// that reports the framebuffer size through MGLscaleFramebufferSize should
// call this, before the context is bound to its view. f needs a decimal point
// (0.67, not 0,67). Returns the factor in effect, 1 if unset or invalid.
// NULL ctx means the current context.
float MGLenableRenderScale(GLMContext ctx);

// Scales a window size in pixels to ctx's default framebuffer size. Changes
// it only if MGLenableRenderScale turned scaling on; NULL ctx leaves it as is.
void MGLscaleFramebufferSize(GLMContext ctx, int *width, int *height);

// MGLget can take NULL for the ctx, in this case it will use the current ctx
void MGLget(GLMContext ctx, GLenum param, GLuint *data);
// Sets a context option or test switch. NULL ctx means the current one.
void MGLset(GLMContext ctx, GLenum param, GLuint value);

// Metal interop. NULL ctx means the current one.
// The id<MTLTexture> behind a GL texture, up to date with the GL work so far,
// or NULL. It can be remade later, so look it up each time.
void *MGLgetMetalTexture(GLMContext ctx, GLuint texture);
// The id<MTLCommandBuffer> GL is recording into, with no encoder open. Work
// encoded on it runs after earlier GL commands and before later ones.
void *MGLgetMetalCommandBuffer(GLMContext ctx);

#ifdef __cplusplus
};
#endif

#endif
