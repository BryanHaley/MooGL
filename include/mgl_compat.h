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
 * mgl_compat.h
 * MGL
 *
 */

#ifndef mgl_compat_h
#define mgl_compat_h

/*
 * Bits of the compatibility profile that shipped games still reach for.
 *
 * The alpha test and GL_CLAMP answer in every context. Everything else the
 * core profile removed (glBegin, the matrix stacks, fixed-function lighting
 * and texturing, display lists, selection, the raster position) answers only
 * in a compatibility profile context, so a core context keeps the errors the
 * conformance suite expects. Build with
 * -DMGL_NO_COMPAT_PROFILE for a driver with none of it.
 */

#if !defined(MGL_NO_COMPAT_PROFILE) && !defined(MGL_COMPAT_PROFILE)
#define MGL_COMPAT_PROFILE 1
#endif

#include <stdbool.h>
#include "mgl_legacy_enums.h"

// compatibility profile contexts, which only the desktop library makes
#if defined(MGL_COMPAT_PROFILE) && defined(MGL_GL_CORE)
#define MGL_COMPAT_CONTEXTS 1
#endif

#ifdef MGL_COMPAT_CONTEXTS

// The legacy arrays sit in attribute slots past the generic ones, since GL
// 4.6 compatibility 10.2 has no aliasing between the two. Generic attribute
// zero still gives the vertex.
#define MGL_ATTR_VERTEX     0
#define MGL_ATTR_NORMAL     19
#define MGL_ATTR_COLOR      20
#define MGL_ATTR_SECONDARY  21
#define MGL_ATTR_FOG        22
#define MGL_ATTR_TEXCOORD0  23

#define MGL_COMPAT_UNITS    8
#define MGL_COMPAT_PIXEL_MAP 256
#define MGL_COMPAT_LIGHTS   8
#define MGL_COMPAT_PLANES   8
#define MGL_ARB_PARAMS      256   // local and environment parameters per ARB program target

struct MGLCompat_t;
typedef struct MGLCompat_t MGLCompat;

// Attribute slots past the generic ones, with no GL_MAX_VERTEX_ATTRIBS check
// (vertex_arrays.c)
struct GLMContextRec_t;
void mglSlotAttribPointer(struct GLMContextRec_t *ctx, unsigned index, int size, unsigned type, unsigned char normalized,
                          int stride, const void *pointer);
void mglSlotAttribArray(struct GLMContextRec_t *ctx, unsigned index, bool on);
void mglSlotAttrib4f(struct GLMContextRec_t *ctx, unsigned index, float x, float y, float z, float w);

// --- set up and tear down (compat_state.c) ---
struct GLMContextRec_t;
void mglCompatInit(struct GLMContextRec_t *ctx);
void mglCompatFree(struct GLMContextRec_t *ctx);

void mglCompatFreeListTable(void *table);

// TEXTURE_FILTER_CONTROL bias of a texture unit (GL 4.6 compatibility 8.14.1);
// 0 in a core context
float mglCompatUnitLodBias(struct GLMContextRec_t *ctx, unsigned unit);

// GLSL 1.10 to 1.30, or a compatibility profile shader, as GLSL 4.10 reading
// the driver's own uniforms; NULL when the source needs no change
char *mglCompatRewriteGLSL(const char *src, GLenum type);

// a vertex array that may point into client memory: the default one, or
// immediate mode's own
GLboolean mglCompatClientArraysAllowed(struct GLMContextRec_t *ctx);

// for MGL_DEBUG_FRAMES: fixed-function texture targets on, unit 0 in the low
// byte and unit 1 above it
unsigned mglCompatTexturesOn(struct GLMContextRec_t *ctx);

#endif /* MGL_COMPAT_CONTEXTS */

#endif /* mgl_compat_h */
