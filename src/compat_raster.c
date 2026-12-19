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
 * compat_raster.c
 * MGL
 *
 * The raster position and what writes at it: glDrawPixels, glBitmap and
 * glCopyPixels. Each puts its pixels in a texture of its own and draws a
 * rectangle over the window area they cover, reading texels by position, so
 * the fragments still meet the depth test, blending and the rest.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "glm_context.h"
#include "compat.h"
#include "mgl_log.h"
#include "pixel_utils.h"
#include "pixel_convert.h"

#ifdef MGL_COMPAT_CONTEXTS

#define C (ctx->compat)

extern Program *findProgram(GLMContext ctx, GLuint program);
void mglSyncTextureBindings(GLMContext ctx);
GLuint mglCreateProgram(GLMContext ctx);
void mglDeleteProgram(GLMContext ctx, GLuint program);
void mglLinkOwnProgram(GLMContext ctx, GLuint program);
void mglAttachShader(GLMContext ctx, GLuint program, GLuint shader);
GLuint mglCreateShader(GLMContext ctx, GLenum type);
void mglDeleteShader(GLMContext ctx, GLuint shader);
void mglShaderSource(GLMContext ctx, GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length);
void mglCompileShader(GLMContext ctx, GLuint shader);
GLint mglGetUniformLocation(GLMContext ctx, GLuint program, const GLchar *name);
void mglProgramUniform1i(GLMContext ctx, GLuint program, GLint location, GLint v0);
void mglProgramUniform1f(GLMContext ctx, GLuint program, GLint location, GLfloat v0);
void mglProgramUniform4fv(GLMContext ctx, GLuint program, GLint location, GLsizei count, const GLfloat *value);
void mglGenTextures(GLMContext ctx, GLsizei n, GLuint *textures);
void mglDeleteTextures(GLMContext ctx, GLsizei n, const GLuint *textures);
void mglBindTexture(GLMContext ctx, GLenum target, GLuint texture);
void mglTexImage2D(GLMContext ctx, GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height,
                   GLint border, GLenum format, GLenum type, const void *pixels);
void mglTexParameteri(GLMContext ctx, GLenum target, GLenum pname, GLint param);
void mglGetTexImage(GLMContext ctx, GLenum target, GLint level, GLenum format, GLenum type, void *pixels);
void mglCopyTexImage2D(GLMContext ctx, GLenum target, GLint level, GLenum internalformat, GLint x, GLint y,
                       GLsizei width, GLsizei height, GLint border);
void mglCompatDrawFull(GLMContext ctx, GLenum mode, GLint first, GLsizei count, GLenum type,
                       const void *indices, GLsizei instances, GLint basevertex, GLuint baseinstance);
const void *mglBufferCPUData(GLMContext ctx, Buffer *ptr);

// --- the raster position ------------------------------------------------------------

static GLfloat dot3(const GLfloat *a, const GLfloat *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void normalize3(GLfloat *v)
{
    GLfloat l = sqrtf(dot3(v, v));
    if (l > 0.0f)
        for (int i = 0; i < 3; i++)
            v[i] /= l;
}

// GL 4.6 compatibility 12.2.1 on the CPU, front face, for the raster
// position and feedback
void mglCompatLight(GLMContext ctx, const GLfloat *eye, const GLfloat *obj_normal, GLfloat *color, GLfloat *secondary)
{
    const MGLMaterial *m = &C->material[0];
    GLfloat inv[16], n[3], v[3], col[4], spec[3] = { 0, 0, 0 };

    if (!mglMatInvert(mglCompatModelview(ctx), inv))
        mglMatIdentity(inv);
    // the inverse transpose
    for (int i = 0; i < 3; i++)
        n[i] = obj_normal[0] * inv[i * 4 + 0] + obj_normal[1] * inv[i * 4 + 1] + obj_normal[2] * inv[i * 4 + 2];
    if (C->normalize || C->rescale_normal)
        normalize3(n);

    if (C->local_viewer)
    {
        for (int i = 0; i < 3; i++)
            v[i] = -eye[i];
        normalize3(v);
    }
    else
    {
        v[0] = 0; v[1] = 0; v[2] = 1;
    }

    for (int i = 0; i < 3; i++)
        col[i] = m->emission[i] + m->ambient[i] * C->model_ambient[i];
    col[3] = m->diffuse[3];

    for (int l = 0; l < MGL_COMPAT_LIGHTS; l++)
    {
        const MGLLight *L = &C->lights[l];
        GLfloat d[3], att = 1.0f, spot = 1.0f, ndl, h[3];

        if (!((C->lights_on >> l) & 1))
            continue;

        if (L->position[3] != 0.0f)
        {
            GLfloat dist;
            for (int i = 0; i < 3; i++)
                d[i] = L->position[i] / L->position[3] - eye[i] / (eye[3] != 0.0f ? eye[3] : 1.0f);
            dist = sqrtf(dot3(d, d));
            normalize3(d);
            att = 1.0f / (L->attenuation[0] + L->attenuation[1] * dist + L->attenuation[2] * dist * dist);
        }
        else
        {
            memcpy(d, L->position, sizeof(d));
            normalize3(d);
        }

        if (L->spot_cutoff != 180.0f)
        {
            GLfloat sd[3] = { L->spot_direction[0], L->spot_direction[1], L->spot_direction[2] }, c;
            normalize3(sd);
            c = -dot3(d, sd);
            spot = c >= cosf(L->spot_cutoff * (GLfloat)M_PI / 180.0f) ? powf(fmaxf(c, 0.0f), L->spot_exponent) : 0.0f;
        }

        ndl = fmaxf(dot3(n, d), 0.0f);
        for (int i = 0; i < 3; i++)
            h[i] = d[i] + v[i];
        normalize3(h);

        for (int i = 0; i < 3; i++)
        {
            GLfloat s = ndl > 0.0f ? powf(fmaxf(dot3(n, h), 0.0f), m->shininess) * m->specular[i] * L->specular[i] : 0.0f;
            col[i] += att * spot * (m->ambient[i] * L->ambient[i] + ndl * m->diffuse[i] * L->diffuse[i]);
            spec[i] += att * spot * s;
        }
    }

    if (C->color_control == GL_SEPARATE_SPECULAR_COLOR)
    {
        for (int i = 0; i < 3; i++)
            secondary[i] = fminf(fmaxf(spec[i], 0.0f), 1.0f);
        secondary[3] = 0.0f;
    }
    else
    {
        for (int i = 0; i < 3; i++)
            col[i] += spec[i];
        memset(secondary, 0, 4 * sizeof(GLfloat));
    }
    for (int i = 0; i < 4; i++)
        color[i] = fminf(fmaxf(col[i], 0.0f), 1.0f);
}

void mglCompatRasterPos(GLMContext ctx, GLboolean window, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    const GLfloat *cur = mglCompatCurrent(ctx, MGL_ATTR_COLOR);
    const GLfloat *sec = mglCompatCurrent(ctx, MGL_ATTR_SECONDARY);
    const GLfloat *tc = mglCompatCurrent(ctx, MGL_ATTR_TEXCOORD0);
    GLdouble n = STATE(depth_range[0].znear), f = STATE(depth_range[0].zfar);

    if (mglCompatRecording(ctx))
    {
        mglCompatRecordRasterPos(ctx, window, x, y, z, w);
        if (!mglCompatExecuting(ctx))
            return;
    }

    ERROR_CHECK_RETURN(!C->in_begin, GL_INVALID_OPERATION);

    memcpy(C->raster_color, cur, sizeof(C->raster_color));
    memcpy(C->raster_secondary, sec, sizeof(C->raster_secondary));

    if (window)
    {
        // no texture matrix and no lighting for WindowPos
        memcpy(C->raster_tex, tc, sizeof(C->raster_tex));
        C->raster_pos[0] = x;
        C->raster_pos[1] = y;
        C->raster_pos[2] = (GLfloat)(n + fmin(fmax(z, 0.0), 1.0) * (f - n));
        C->raster_pos[3] = 1.0f;
        C->raster_distance = C->fog_coord_src == GL_FOG_COORD ? mglCompatCurrent(ctx, MGL_ATTR_FOG)[0] : 0.0f;
        C->raster_valid = GL_TRUE;
    }
    else
    {
        GLfloat obj[4] = { x, y, z, w }, eye[4], clip[4];
        ViewportRect *vp = &STATE(viewport[0]);

        mglMatTransform(mglCompatTextureMatrix(ctx, 0), tc, C->raster_tex);
        mglMatTransform(mglCompatModelview(ctx), obj, eye);
        mglMatTransform(mglCompatProjection(ctx), eye, clip);
        if (C->lighting)
            mglCompatLight(ctx, eye, mglCompatCurrent(ctx, MGL_ATTR_NORMAL), C->raster_color, C->raster_secondary);

        C->raster_valid = fabsf(clip[0]) <= clip[3] && fabsf(clip[1]) <= clip[3] && fabsf(clip[2]) <= clip[3] &&
                          clip[3] > 0.0f;

        for (int i = 0; C->raster_valid && i < MGL_COMPAT_PLANES; i++)
            if (STATE(caps.clip_distances[i]))
                C->raster_valid = eye[0] * C->clip_planes[i][0] + eye[1] * C->clip_planes[i][1] +
                                  eye[2] * C->clip_planes[i][2] + eye[3] * C->clip_planes[i][3] >= 0.0f;

        if (C->raster_valid)
        {
            C->raster_pos[0] = vp->x + (clip[0] / clip[3] + 1.0f) * vp->w * 0.5f;
            C->raster_pos[1] = vp->y + (clip[1] / clip[3] + 1.0f) * vp->h * 0.5f;
            C->raster_pos[2] = (GLfloat)(n + (clip[2] / clip[3] + 1.0) * (f - n) * 0.5);
            C->raster_pos[3] = clip[3];
            C->raster_distance = C->fog_coord_src == GL_FOG_COORD ? mglCompatCurrent(ctx, MGL_ATTR_FOG)[0]
                                                                  : fabsf(eye[2]);
        }
    }

    if (C->render_mode == GL_SELECT && C->raster_valid)
        mglCompatSelectRaster(ctx);
}

#define RASTER_FAMILY(n, T)                                                                                  \
static void cRasterPos2##n(GLMContext ctx, T x, T y) { mglCompatRasterPos(ctx, 0, (GLfloat)x, (GLfloat)y, 0, 1); } \
static void cRasterPos2##n##v(GLMContext ctx, const T *v) { mglCompatRasterPos(ctx, 0, (GLfloat)v[0], (GLfloat)v[1], 0, 1); } \
static void cRasterPos3##n(GLMContext ctx, T x, T y, T z)                                                    \
{ mglCompatRasterPos(ctx, 0, (GLfloat)x, (GLfloat)y, (GLfloat)z, 1); }                                       \
static void cRasterPos3##n##v(GLMContext ctx, const T *v)                                                    \
{ mglCompatRasterPos(ctx, 0, (GLfloat)v[0], (GLfloat)v[1], (GLfloat)v[2], 1); }                              \
static void cRasterPos4##n(GLMContext ctx, T x, T y, T z, T w)                                               \
{ mglCompatRasterPos(ctx, 0, (GLfloat)x, (GLfloat)y, (GLfloat)z, (GLfloat)w); }                              \
static void cRasterPos4##n##v(GLMContext ctx, const T *v)                                                    \
{ mglCompatRasterPos(ctx, 0, (GLfloat)v[0], (GLfloat)v[1], (GLfloat)v[2], (GLfloat)v[3]); }                  \
static void cWindowPos2##n(GLMContext ctx, T x, T y) { mglCompatRasterPos(ctx, 1, (GLfloat)x, (GLfloat)y, 0, 1); } \
static void cWindowPos2##n##v(GLMContext ctx, const T *v) { mglCompatRasterPos(ctx, 1, (GLfloat)v[0], (GLfloat)v[1], 0, 1); } \
static void cWindowPos3##n(GLMContext ctx, T x, T y, T z)                                                    \
{ mglCompatRasterPos(ctx, 1, (GLfloat)x, (GLfloat)y, (GLfloat)z, 1); }                                       \
static void cWindowPos3##n##v(GLMContext ctx, const T *v)                                                    \
{ mglCompatRasterPos(ctx, 1, (GLfloat)v[0], (GLfloat)v[1], (GLfloat)v[2], 1); }

RASTER_FAMILY(s, GLshort)
RASTER_FAMILY(i, GLint)
RASTER_FAMILY(f, GLfloat)
RASTER_FAMILY(d, GLdouble)

// --- drawing a rectangle of pixels at the raster position ----------------------

static const char *raster_vs =
    "#version 410 core\n"
    "layout(location = 0) in vec4 p;\n"
    "void main() { gl_Position = p; }\n";

// texels by window position; zoom may be negative, which mirrors
static const char *pixels_fs =
    "#version 410 core\n"
    "uniform sampler2D t;\n"
    "uniform vec4 rect;\n"
    "uniform vec4 scale;\n"
    "uniform vec4 bias;\n"
    "uniform float depth;\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() {\n"
    "    ivec2 size = textureSize(t, 0);\n"
    "    ivec2 c = clamp(ivec2(floor((gl_FragCoord.xy - rect.xy) / rect.zw)), ivec2(0), size - 1);\n"
    "    o = texelFetch(t, c, 0) * scale + bias;\n"
    "    gl_FragDepth = depth;\n"
    "}\n";

static const char *bitmap_fs =
    "#version 410 core\n"
    "uniform sampler2D t;\n"
    "uniform vec4 rect;\n"
    "uniform vec4 color;\n"
    "uniform float depth;\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() {\n"
    "    ivec2 size = textureSize(t, 0);\n"
    "    ivec2 c = clamp(ivec2(floor(gl_FragCoord.xy - rect.xy)), ivec2(0), size - 1);\n"
    "    if (texelFetch(t, c, 0).r < 0.5) discard;\n"
    "    o = color;\n"
    "    gl_FragDepth = depth;\n"
    "}\n";

static GLuint buildProgram(GLMContext ctx, const char *fs)
{
    GLuint v = mglCreateShader(ctx, GL_VERTEX_SHADER), f = mglCreateShader(ctx, GL_FRAGMENT_SHADER), p;
    GLenum err = STATE(error);
    Program *prog;

    ctx->error_suppress++;
    mglShaderSource(ctx, v, 1, &raster_vs, NULL);
    mglCompileShader(ctx, v);
    mglShaderSource(ctx, f, 1, &fs, NULL);
    mglCompileShader(ctx, f);
    p = mglCreateProgram(ctx);
    mglAttachShader(ctx, p, v);
    mglAttachShader(ctx, p, f);
    mglLinkOwnProgram(ctx, p);
    mglDeleteShader(ctx, v);
    mglDeleteShader(ctx, f);
    ctx->error_suppress--;
    STATE(error) = err;

    prog = findProgram(ctx, p);
    if (prog == NULL || !prog->executable)
    {
        MGL_ERR("MGL Error: the raster program did not build\n");
        mglDeleteProgram(ctx, p);
        return 0;
    }

    return p;
}

static GLint location(GLMContext ctx, GLuint prog, const char *name)
{
    GLint loc;
    loc = mglGetUniformLocation(ctx, prog, name);
    return loc;
}

static bool programs(GLMContext ctx)
{
    if (C->raster_prog == 0)
    {
        C->raster_prog = buildProgram(ctx, pixels_fs);
        C->bitmap_prog = buildProgram(ctx, bitmap_fs);

        if (C->raster_prog == 0 || C->bitmap_prog == 0)
            return false;

        mglProgramUniform1i(ctx, C->raster_prog, location(ctx, C->raster_prog, "t"), 0);
        mglProgramUniform1i(ctx, C->bitmap_prog, location(ctx, C->bitmap_prog, "t"), 0);
    }

    if (C->raster_tex_name == 0)
        mglGenTextures(ctx, 1, &C->raster_tex_name);

    return C->raster_prog && C->bitmap_prog && C->raster_tex_name;
}

typedef struct {
    GLuint active;
    Texture *unit0;
    Texture *active0;
    GLuint mask0;
    Sampler *sampler0;
    Buffer *unpack;
    PixelStore store;
} TexSave;

// the scratch texture goes on unit 0 for as long as it is needed
static void takeUnit(GLMContext ctx, TexSave *s, bool plain_unpack)
{
    s->active = STATE(active_texture);
    s->unit0 = STATE(texture_units[0].textures[_TEXTURE_2D]);
    s->active0 = STATE(active_textures[0]);
    s->mask0 = STATE(active_texture_mask[0]) & 1u;
    s->sampler0 = STATE(texture_samplers[0]);
    s->unpack = STATE(buffers[_PIXEL_UNPACK_BUFFER]);
    s->store = STATE(unpack);

    STATE(active_texture) = 0;
    STATE(texture_samplers[0]) = NULL;

    if (plain_unpack)
    {
        STATE(buffers[_PIXEL_UNPACK_BUFFER]) = NULL;
        memset(&STATE(unpack), 0, sizeof(PixelStore));
        STATE(unpack.alignment) = 1;
    }

    mglBindTexture(ctx, GL_TEXTURE_2D, C->raster_tex_name);

    // one level and no mipmaps, or the texture is incomplete and reads black
    mglTexParameteri(ctx, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    mglTexParameteri(ctx, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

static void giveUnit(GLMContext ctx, TexSave *s)
{
    STATE(texture_units[0].textures[_TEXTURE_2D]) = s->unit0;
    STATE(active_textures[0]) = s->active0;
    STATE(active_texture_mask[0]) = (STATE(active_texture_mask[0]) & ~1u) | s->mask0;
    STATE(texture_samplers[0]) = s->sampler0;
    STATE(active_texture) = s->active;
    STATE(buffers[_PIXEL_UNPACK_BUFFER]) = s->unpack;
    STATE(unpack) = s->store;
    STATE(dirty_bits) |= DIRTY_TEX_BINDING | DIRTY_TEX | DIRTY_SAMPLER;

    // the binding queries follow the active unit, which the scratch bind
    // pointed at unit 0
    mglSyncTextureBindings(ctx);
}

// draws the window rectangle [x0, x1] x [y0, y1] with prog
static void drawRect(GLMContext ctx, GLuint prog_name, GLfloat x0, GLfloat y0, GLfloat x1, GLfloat y1)
{
    ViewportRect *vp = &STATE(viewport[0]);
    Program *prog = findProgram(ctx, prog_name), *was_prog = STATE(program);
    VertexArray *was_vao = STATE(vao);
    GLenum modes[2] = { C->polygon_mode[0], C->polygon_mode[1] };
    GLuint core_mode = STATE_VAR(polygon_mode);
    GLboolean cull = STATE(caps.cull_face);
    GLfloat q[4][4];

    if (prog == NULL || vp->w == 0 || vp->h == 0)
        return;

    // window to normalised device coordinates, through the current viewport
    GLfloat ax = (x0 - vp->x) / vp->w * 2.0f - 1.0f, bx = (x1 - vp->x) / vp->w * 2.0f - 1.0f;
    GLfloat ay = (y0 - vp->y) / vp->h * 2.0f - 1.0f, by = (y1 - vp->y) / vp->h * 2.0f - 1.0f;

    GLfloat corners[4][2] = { { ax, ay }, { bx, ay }, { bx, by }, { ax, by } };

    for (int i = 0; i < 4; i++)
    {
        q[i][0] = corners[i][0];
        q[i][1] = corners[i][1];
        q[i][2] = 0.0f;
        q[i][3] = 1.0f;
    }

    C->polygon_mode[0] = C->polygon_mode[1] = GL_FILL;
    STATE_VAR(polygon_mode) = GL_FILL;
    STATE(caps.cull_face) = GL_FALSE;

    // set up directly: glVertexAttribPointer would take the application's
    // array buffer, if it has one bound
    VertexArray *vao = C->raster_vao;

    vao->attrib[0].size = 4;
    vao->attrib[0].type = GL_FLOAT;
    vao->attrib[0].normalized = GL_FALSE;
    vao->attrib[0].is_integer = GL_FALSE;
    vao->attrib[0].is_long = GL_FALSE;
    vao->attrib[0].relativeoffset = 0;
    vao->attrib[0].buffer_bindingindex = 0;
    vao->attrib[0].pointer = (GLintptr)q;
    vao->bindings[0].buffer = NULL;
    vao->bindings[0].offset = (GLintptr)q;
    vao->bindings[0].stride = 4 * sizeof(GLfloat);
    vao->bindings[0].divisor = 0;
    vao->enabled_attribs = 1;
    vao->element_array.buffer = NULL;
    vao->dirty_bits |= DIRTY_VAO | DIRTY_VAO_BUFFER_BASE;

    STATE(program) = prog;
    STATE(vao) = vao;
    STATE(dirty_bits) |= DIRTY_PROGRAM | DIRTY_VAO | DIRTY_RENDER_STATE;

    C->no_record++;
    mglCompatDrawFull(ctx, GL_TRIANGLE_FAN, 0, 4, 0, NULL, 1, 0, 0);
    C->no_record--;

    STATE(program) = was_prog;
    STATE(vao) = was_vao;
    C->polygon_mode[0] = modes[0];
    C->polygon_mode[1] = modes[1];
    STATE_VAR(polygon_mode) = core_mode;
    STATE(caps.cull_face) = cull;
    STATE(dirty_bits) |= DIRTY_PROGRAM | DIRTY_VAO | DIRTY_RENDER_STATE;
}

// What the scratch texture holds a format as, so the old formats read back
// the way they should.
static GLenum scratchFormat(GLenum format, GLenum type)
{
    bool wide = type == GL_FLOAT || type == GL_HALF_FLOAT || type == GL_INT || type == GL_UNSIGNED_INT;

    switch (format)
    {
        case GL_LUMINANCE: return wide ? GL_LUMINANCE32F_ARB : GL_LUMINANCE8;
        case GL_LUMINANCE_ALPHA: return wide ? GL_LUMINANCE_ALPHA32F_ARB : GL_LUMINANCE8_ALPHA8;
        case GL_ALPHA: return wide ? GL_ALPHA32F_ARB : GL_ALPHA8;
    }

    return wide ? GL_RGBA32F : GL_RGBA8;
}

static bool colorFormat(GLenum format)
{
    switch (format)
    {
        case GL_RGBA: case GL_RGB: case GL_BGRA: case GL_BGR: case GL_RED: case GL_RG:
        case GL_LUMINANCE: case GL_LUMINANCE_ALPHA: case GL_ALPHA:
            return true;
    }

    return false;
}

// --- pixel transfer ------------------------------------------------------------------

void mglReadPixels(GLMContext ctx, GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type,
                   void *pixels);
void mglBufferSubData(GLMContext ctx, GLenum target, GLintptr offset, GLsizeiptr size, const void *data);

static GLuint *mapSize(GLMContext ctx, GLenum map)
{
    switch (map)
    {
        case GL_PIXEL_MAP_I_TO_I: return &STATE(var.pixel_map_i_to_i_size);
        case GL_PIXEL_MAP_S_TO_S: return &STATE(var.pixel_map_s_to_s_size);
        case GL_PIXEL_MAP_I_TO_R: return &STATE(var.pixel_map_i_to_r_size);
        case GL_PIXEL_MAP_I_TO_G: return &STATE(var.pixel_map_i_to_g_size);
        case GL_PIXEL_MAP_I_TO_B: return &STATE(var.pixel_map_i_to_b_size);
        case GL_PIXEL_MAP_I_TO_A: return &STATE(var.pixel_map_i_to_a_size);
        case GL_PIXEL_MAP_R_TO_R: return &STATE(var.pixel_map_r_to_r_size);
        case GL_PIXEL_MAP_G_TO_G: return &STATE(var.pixel_map_g_to_g_size);
        case GL_PIXEL_MAP_B_TO_B: return &STATE(var.pixel_map_b_to_b_size);
        case GL_PIXEL_MAP_A_TO_A: return &STATE(var.pixel_map_a_to_a_size);
    }

    return NULL;
}

// GL 4.6 compatibility 8.4.4: kind 0 floats, 1 uints, 2 ushorts. Index maps
// keep integers; colour maps scale the integers to 0..1.
static void pixelMap(GLMContext ctx, GLenum map, GLsizei size, const void *values, int kind)
{
    GLuint *n = mapSize(ctx, map);
    bool index = map == GL_PIXEL_MAP_I_TO_I || map == GL_PIXEL_MAP_S_TO_S;
    bool from_index = map <= GL_PIXEL_MAP_I_TO_A;
    GLfloat *t;
    const GLubyte *src = (const GLubyte *)values;
    Buffer *pub = STATE(buffers[_PIXEL_UNPACK_BUFFER]);

    ERROR_CHECK_RETURN(n != NULL, GL_INVALID_ENUM);
    ERROR_CHECK_RETURN(size >= 1 && size <= MGL_COMPAT_PIXEL_MAP, GL_INVALID_VALUE);
    ERROR_CHECK_RETURN(!from_index || (size & (size - 1)) == 0, GL_INVALID_VALUE);

    if (pub)
    {
        src = (const GLubyte *)mglBufferCPUData(ctx, pub);
        ERROR_CHECK_RETURN(src != NULL, GL_INVALID_OPERATION);
        src += (uintptr_t)values;
    }

    if (src == NULL)
        return;

    t = C->pixel_map[map - GL_PIXEL_MAP_I_TO_I];
    for (GLsizei i = 0; i < size; i++)
    {
        if (kind == 0)
            t[i] = ((const GLfloat *)src)[i];
        else if (kind == 1)
            t[i] = index ? (GLfloat)((const GLuint *)src)[i] : (GLfloat)((const GLuint *)src)[i] / 4294967295.0f;
        else
            t[i] = index ? (GLfloat)((const GLushort *)src)[i] : (GLfloat)((const GLushort *)src)[i] / 65535.0f;
        if (!index)
            t[i] = fminf(fmaxf(t[i], 0.0f), 1.0f);
    }
    *n = (GLuint)size;
}

static void cPixelMapfv(GLMContext ctx, GLenum map, GLsizei size, const GLfloat *v) { pixelMap(ctx, map, size, v, 0); }
static void cPixelMapuiv(GLMContext ctx, GLenum map, GLsizei size, const GLuint *v) { pixelMap(ctx, map, size, v, 1); }
static void cPixelMapusv(GLMContext ctx, GLenum map, GLsizei size, const GLushort *v) { pixelMap(ctx, map, size, v, 2); }

static void getPixelMap(GLMContext ctx, GLenum map, GLsizei buf_size, void *values, int kind)
{
    GLuint *n = mapSize(ctx, map);
    bool index = map == GL_PIXEL_MAP_I_TO_I || map == GL_PIXEL_MAP_S_TO_S;
    size_t elem = kind == 2 ? 2 : 4;
    GLubyte *dst = (GLubyte *)values;
    Buffer *pb = STATE(buffers[_PIXEL_PACK_BUFFER]);
    GLfloat *t;
    GLubyte tmp[MGL_COMPAT_PIXEL_MAP * 4];

    ERROR_CHECK_RETURN(n != NULL, GL_INVALID_ENUM);
    ERROR_CHECK_RETURN(buf_size < 0 || (size_t)buf_size >= *n * elem, GL_INVALID_OPERATION);

    t = C->pixel_map[map - GL_PIXEL_MAP_I_TO_I];
    for (GLuint i = 0; i < *n; i++)
    {
        GLfloat v = t[i];

        if (kind == 0)
            ((GLfloat *)tmp)[i] = v;
        else if (kind == 1)
            ((GLuint *)tmp)[i] = index ? (GLuint)v : (GLuint)(fminf(fmaxf(v, 0.0f), 1.0f) * 4294967295.0);
        else
            ((GLushort *)tmp)[i] = index ? (GLushort)v : (GLushort)lrintf(fminf(fmaxf(v, 0.0f), 1.0f) * 65535.0f);
    }

    if (pb)
        mglBufferSubData(ctx, GL_PIXEL_PACK_BUFFER, (GLintptr)values, (GLsizeiptr)(*n * elem), tmp);
    else if (dst)
        memcpy(dst, tmp, *n * elem);
}

static void cGetPixelMapfv(GLMContext ctx, GLenum map, GLfloat *v) { getPixelMap(ctx, map, -1, v, 0); }
static void cGetPixelMapuiv(GLMContext ctx, GLenum map, GLuint *v) { getPixelMap(ctx, map, -1, v, 1); }
static void cGetPixelMapusv(GLMContext ctx, GLenum map, GLushort *v) { getPixelMap(ctx, map, -1, v, 2); }
static void cGetnPixelMapfv(GLMContext ctx, GLenum map, GLsizei n, GLfloat *v) { getPixelMap(ctx, map, n, v, 0); }
static void cGetnPixelMapuiv(GLMContext ctx, GLenum map, GLsizei n, GLuint *v) { getPixelMap(ctx, map, n, v, 1); }
static void cGetnPixelMapusv(GLMContext ctx, GLenum map, GLsizei n, GLushort *v) { getPixelMap(ctx, map, n, v, 2); }

static bool transferIsPlain(GLMContext ctx)
{
    for (int i = 0; i < 4; i++)
        if (C->pixel_scale[i] != 1.0f || C->pixel_bias[i] != 0.0f)
            return false;

    return !C->map_color;
}

// scale and bias, then the colour maps (GL 4.6 compatibility 8.4.4)
static void transferPixels(GLMContext ctx, GLfloat *p, size_t count)
{
    for (size_t i = 0; i < count; i++, p += 4)
        for (int c = 0; c < 4; c++)
        {
            GLfloat v = fminf(fmaxf(p[c] * C->pixel_scale[c] + C->pixel_bias[c], 0.0f), 1.0f);

            if (C->map_color)
            {
                GLuint n = *mapSize(ctx, GL_PIXEL_MAP_R_TO_R + c);

                v = C->pixel_map[GL_PIXEL_MAP_R_TO_R - GL_PIXEL_MAP_I_TO_I + c][lrintf(v * (GLfloat)(n - 1))];
            }
            p[c] = v;
        }
}

// The colour maps on the scratch texture's w x h pixels, done here as they
// are rare; the draw then takes no scale or bias.
static bool mapScratch(GLMContext ctx, GLsizei w, GLsizei h)
{
    size_t count = (size_t)w * (size_t)h;
    GLfloat *p = (GLfloat *)malloc(count * 4 * sizeof(GLfloat));
    PixelStore pack = STATE(pack), unpack = STATE(unpack);
    Buffer *pb = STATE(buffers[_PIXEL_PACK_BUFFER]), *ub = STATE(buffers[_PIXEL_UNPACK_BUFFER]);

    if (p == NULL)
        return false;

    memset(&STATE(pack), 0, sizeof(PixelStore));
    memset(&STATE(unpack), 0, sizeof(PixelStore));
    STATE(pack.alignment) = STATE(unpack.alignment) = 1;
    STATE(buffers[_PIXEL_PACK_BUFFER]) = STATE(buffers[_PIXEL_UNPACK_BUFFER]) = NULL;

    mglGetTexImage(ctx, GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, p);
    transferPixels(ctx, p, count);
    mglTexImage2D(ctx, GL_TEXTURE_2D, 0, GL_RGBA32F, w, h, 0, GL_RGBA, GL_FLOAT, p);

    STATE(pack) = pack;
    STATE(unpack) = unpack;
    STATE(buffers[_PIXEL_PACK_BUFFER]) = pb;
    STATE(buffers[_PIXEL_UNPACK_BUFFER]) = ub;
    free(p);
    return true;
}

// the uniforms for a pixel draw: the scale and bias, or none once mapScratch did them
static void setTransfer(GLMContext ctx, bool mapped)
{
    static const GLfloat one[4] = { 1, 1, 1, 1 }, zero[4] = { 0, 0, 0, 0 };

    mglProgramUniform4fv(ctx, C->raster_prog, location(ctx, C->raster_prog, "scale"), 1,
                         mapped ? one : C->pixel_scale);
    mglProgramUniform4fv(ctx, C->raster_prog, location(ctx, C->raster_prog, "bias"), 1,
                         mapped ? zero : C->pixel_bias);
}

static bool unsignedNormType(GLenum type)
{
    switch (type)
    {
        case GL_BYTE: case GL_SHORT: case GL_INT: case GL_FLOAT: case GL_HALF_FLOAT:
        case GL_UNSIGNED_INT_10F_11F_11F_REV: case GL_UNSIGNED_INT_5_9_9_9_REV: case GL_BITMAP:
            return false;
    }

    return true;
}

// GL 4.6 compatibility 18.2.8: a colour read goes through the transfer, and a
// luminance read sums red, green and blue
static void cReadPixels(GLMContext ctx, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type,
                        void *pixels)
{
    bool lum = format == GL_LUMINANCE || format == GL_LUMINANCE_ALPHA;
    bool color = lum || format == GL_RED || format == GL_GREEN || format == GL_BLUE || format == GL_ALPHA ||
                 format == GL_RG || format == GL_RGB || format == GL_BGR || format == GL_RGBA || format == GL_BGRA;
    PixelStore pack = STATE(pack);
    Buffer *pb = STATE(buffers[_PIXEL_PACK_BUFFER]);
    size_t count = (size_t)(w > 0 ? w : 0) * (size_t)(h > 0 ? h : 0);
    GLfloat *p;

    if (!color || (!lum && transferIsPlain(ctx)) || count == 0 || !unsignedNormType(type) ||
        C->render_mode != GL_RENDER || mglPackedPixelSize(format, type) == 0)
    {
        C->next.read_pixels(ctx, x, y, w, h, format, type, pixels);
        return;
    }

    p = (GLfloat *)malloc(count * 4 * sizeof(GLfloat));
    if (p == NULL)
    {
        C->next.read_pixels(ctx, x, y, w, h, format, type, pixels);
        return;
    }

    memset(&STATE(pack), 0, sizeof(PixelStore));
    STATE(pack.alignment) = 1;
    STATE(buffers[_PIXEL_PACK_BUFFER]) = NULL;
    C->next.read_pixels(ctx, x, y, w, h, GL_RGBA, GL_FLOAT, p);
    STATE(pack) = pack;
    STATE(buffers[_PIXEL_PACK_BUFFER]) = pb;

    if (STATE(error) == GL_NO_ERROR)
    {
        GLuint bpp = mglPackedPixelSize(format, type);
        size_t pitch = mglPixelStoreRowPitch(&pack, w, bpp);
        size_t skip = mglPixelStoreSkipBytes2D(&pack, bpp, pitch);
        GLubyte *row = (GLubyte *)malloc(pitch);

        transferPixels(ctx, p, count);
        if (lum)
            for (size_t i = 0; i < count; i++)
            {
                p[i * 4] = fminf(p[i * 4] + p[i * 4 + 1] + p[i * 4 + 2], 1.0f);
                p[i * 4 + 1] = p[i * 4 + 2] = 0.0f;
            }

        for (GLsizei r = 0; row && r < h; r++)
        {
            GLubyte *out = pb ? row : (GLubyte *)pixels + skip + (size_t)r * pitch;

            mglConvertPixels(p + (size_t)r * (size_t)w * 4, (size_t)w * 4 * sizeof(GLfloat), MGL_NF_RGBA32_FLOAT,
                             out, pitch, format, type, w, 1, GL_FALSE);
            if (pb)
                mglBufferSubData(ctx, GL_PIXEL_PACK_BUFFER, (GLintptr)pixels + (GLintptr)(skip + (size_t)r * pitch),
                                 (GLsizeiptr)((size_t)w * bpp), row);
        }
        free(row);
    }

    free(p);
}

static void drawPixels(GLMContext ctx, GLsizei w, GLsizei h, GLenum format, GLenum type, const void *pixels, bool packed)
{
    TexSave save;
    GLfloat rect[4];

    if (!programs(ctx))
        return;

    takeUnit(ctx, &save, packed);
    mglTexImage2D(ctx, GL_TEXTURE_2D, 0, (GLint)scratchFormat(format, type), w, h, 0, format, type, pixels);

    // a list keeps the pixels as unpacked now, as floats
    if (mglCompatRecording(ctx))
    {
        size_t bytes = (size_t)w * (size_t)h * 4 * sizeof(GLfloat);
        GLfloat *copy = (GLfloat *)malloc(bytes ? bytes : 1);

        if (copy)
        {
            PixelStore pack = STATE(pack);
            Buffer *pb = STATE(buffers[_PIXEL_PACK_BUFFER]);

            memset(&STATE(pack), 0, sizeof(PixelStore));
            STATE(pack.alignment) = 1;
            STATE(buffers[_PIXEL_PACK_BUFFER]) = NULL;
            mglGetTexImage(ctx, GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, copy);
            STATE(pack) = pack;
            STATE(buffers[_PIXEL_PACK_BUFFER]) = pb;

            mglCompatRecordDrawPixels(ctx, w, h, GL_RGBA, GL_FLOAT, copy, bytes);
            free(copy);
        }

        if (!mglCompatExecuting(ctx))
        {
            giveUnit(ctx, &save);
            return;
        }
    }

    rect[0] = C->raster_pos[0];
    rect[1] = C->raster_pos[1];
    rect[2] = C->zoom_x;
    rect[3] = C->zoom_y;

    mglProgramUniform4fv(ctx, C->raster_prog, location(ctx, C->raster_prog, "rect"), 1, rect);
    setTransfer(ctx, C->map_color && mapScratch(ctx, w, h));
    mglProgramUniform1f(ctx, C->raster_prog, location(ctx, C->raster_prog, "depth"), C->raster_pos[2]);

    drawRect(ctx, C->raster_prog, rect[0], rect[1], rect[0] + w * C->zoom_x, rect[1] + h * C->zoom_y);

    giveUnit(ctx, &save);
}

static void cDrawPixels(GLMContext ctx, GLsizei w, GLsizei h, GLenum format, GLenum type, const void *pixels)
{
    ERROR_CHECK_RETURN(w >= 0 && h >= 0, GL_INVALID_VALUE);
    ERROR_CHECK_RETURN(!C->in_begin, GL_INVALID_OPERATION);
    ERROR_CHECK_RETURN(format != GL_RED_INTEGER && format != GL_GREEN_INTEGER && format != GL_BLUE_INTEGER &&
                       format != 0x8D97 && format != GL_RG_INTEGER && format != GL_RGB_INTEGER &&
                       format != GL_RGBA_INTEGER && format != GL_BGR_INTEGER && format != GL_BGRA_INTEGER,
                       GL_INVALID_OPERATION);

    if (!mglCompatRecording(ctx))
    {
        if (C->render_mode != GL_RENDER)
        {
            if (C->raster_valid)
                mglCompatRasterPrimitive(ctx, GL_DRAW_PIXEL_TOKEN);
            return;
        }

        if (!C->raster_valid || w == 0 || h == 0)
            return;
    }

    // depth and stencil pixels are accepted and not written
    if (!colorFormat(format))
    {
        ERROR_CHECK_RETURN(format == GL_DEPTH_COMPONENT || format == GL_STENCIL_INDEX ||
                           format == GL_DEPTH_STENCIL || format == GL_COLOR_INDEX, GL_INVALID_ENUM);
        return;
    }

    drawPixels(ctx, w, h, format, type, pixels, false);
}

void mglCompatDrawPixelsPacked(GLMContext ctx, GLsizei w, GLsizei h, GLenum format, GLenum type, const void *pixels)
{
    if (C->render_mode != GL_RENDER)
    {
        if (C->raster_valid)
            mglCompatRasterPrimitive(ctx, GL_DRAW_PIXEL_TOKEN);
        return;
    }

    if (!C->raster_valid || w <= 0 || h <= 0 || pixels == NULL)
        return;

    drawPixels(ctx, w, h, format, type, pixels, true);
}

// --- bitmaps -------------------------------------------------------------------------

// Unpacks a bitmap the way glBitmap reads one, into rows of (w + 7) / 8
// bytes with the first pixel in the top bit.
static GLubyte *unpackBitmap(GLMContext ctx, GLsizei w, GLsizei h, const GLubyte *src)
{
    PixelStore *ps = &STATE(unpack);
    GLint row_pixels = ps->row_length > 0 ? ps->row_length : w;
    GLint align = ps->alignment > 0 ? ps->alignment : 1;
    size_t row_bytes = (size_t)((row_pixels + 7) / 8);
    size_t out_row = (size_t)((w + 7) / 8);
    GLubyte *out;
    Buffer *pub = STATE(buffers[_PIXEL_UNPACK_BUFFER]);

    row_bytes = (row_bytes + (size_t)align - 1) / (size_t)align * (size_t)align;

    // with an unpack buffer bound the pointer is an offset into it
    if (pub)
    {
        const GLubyte *base = (const GLubyte *)mglBufferCPUData(ctx, pub);

        if (base == NULL)
            return NULL;

        src = base + (uintptr_t)src;
    }

    out = (GLubyte *)calloc(out_row * (size_t)h + 1, 1);
    if (out == NULL || src == NULL)
        return out;

    for (GLsizei y = 0; y < h; y++)
    {
        const GLubyte *row = src + (size_t)(y + ps->skip_rows) * row_bytes;

        for (GLsizei x = 0; x < w; x++)
        {
            GLint bit = x + ps->skip_pixels;
            GLubyte byte = row[bit / 8];
            GLint on = ps->lsb_first ? (byte >> (bit % 8)) & 1 : (byte >> (7 - bit % 8)) & 1;

            if (on)
                out[(size_t)y * out_row + (size_t)x / 8] |= (GLubyte)(0x80 >> (x % 8));
        }
    }

    return out;
}

void mglCompatBitmapPacked(GLMContext ctx, GLsizei w, GLsizei h, GLfloat xo, GLfloat yo, GLfloat xm, GLfloat ym,
                           const GLubyte *bits)
{
    if (mglCompatRecording(ctx))
    {
        mglCompatRecordBitmap(ctx, w, h, xo, yo, xm, ym, bits);
        if (!mglCompatExecuting(ctx))
            return;
    }

    if (!C->raster_valid)
        return;

    if (C->render_mode != GL_RENDER)
    {
        mglCompatRasterPrimitive(ctx, GL_BITMAP_TOKEN);
    }
    else if (w > 0 && h > 0 && bits && C->render_mode == GL_RENDER && programs(ctx))
    {
        size_t row = (size_t)((w + 7) / 8);
        GLubyte *texels = (GLubyte *)malloc((size_t)w * (size_t)h);
        TexSave save;
        GLfloat rect[4];

        if (texels)
        {
            for (GLsizei y = 0; y < h; y++)
                for (GLsizei x = 0; x < w; x++)
                    texels[(size_t)y * (size_t)w + (size_t)x] =
                        (bits[(size_t)y * row + (size_t)x / 8] & (0x80 >> (x % 8))) ? 255 : 0;

            takeUnit(ctx, &save, true);
            C->no_record++;
            mglTexImage2D(ctx, GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, texels);
            C->no_record--;

            // the bitmap's origin sits at the raster position, and it is not zoomed
            rect[0] = floorf(C->raster_pos[0] - xo);
            rect[1] = floorf(C->raster_pos[1] - yo);
            rect[2] = rect[3] = 1.0f;

            mglProgramUniform4fv(ctx, C->bitmap_prog, location(ctx, C->bitmap_prog, "rect"), 1, rect);
            mglProgramUniform4fv(ctx, C->bitmap_prog, location(ctx, C->bitmap_prog, "color"), 1, C->raster_color);
            mglProgramUniform1f(ctx, C->bitmap_prog, location(ctx, C->bitmap_prog, "depth"), C->raster_pos[2]);

            drawRect(ctx, C->bitmap_prog, rect[0], rect[1], rect[0] + w, rect[1] + h);
            giveUnit(ctx, &save);
            free(texels);
        }
    }

    C->raster_pos[0] += xm;
    C->raster_pos[1] += ym;
}

static void cBitmap(GLMContext ctx, GLsizei w, GLsizei h, GLfloat xo, GLfloat yo, GLfloat xm, GLfloat ym,
                    const GLubyte *bitmap)
{
    GLubyte *bits = NULL;

    ERROR_CHECK_RETURN(w >= 0 && h >= 0, GL_INVALID_VALUE);
    ERROR_CHECK_RETURN(!C->in_begin, GL_INVALID_OPERATION);

    if (w > 0 && h > 0 && (bitmap || STATE(buffers[_PIXEL_UNPACK_BUFFER])))
        bits = unpackBitmap(ctx, w, h, bitmap);

    mglCompatBitmapPacked(ctx, w, h, xo, yo, xm, ym, bits);
    free(bits);
}

// --- copying pixels ------------------------------------------------------------------

static void cCopyPixels(GLMContext ctx, GLint x, GLint y, GLsizei w, GLsizei h, GLenum type)
{
    TexSave save;
    GLfloat rect[4];

    ERROR_CHECK_RETURN(w >= 0 && h >= 0, GL_INVALID_VALUE);
    ERROR_CHECK_RETURN(type == GL_COLOR || type == GL_DEPTH || type == GL_STENCIL || type == GL_DEPTH_STENCIL,
                       GL_INVALID_ENUM);
    ERROR_CHECK_RETURN(!C->in_begin, GL_INVALID_OPERATION);

    if (C->render_mode != GL_RENDER)
    {
        if (C->raster_valid)
            mglCompatRasterPrimitive(ctx, GL_COPY_PIXEL_TOKEN);
        return;
    }

    // depth and stencil copies are accepted and not done
    if (!C->raster_valid || w == 0 || h == 0 || type != GL_COLOR || !programs(ctx))
        return;

    takeUnit(ctx, &save, true);
    mglCopyTexImage2D(ctx, GL_TEXTURE_2D, 0, GL_RGBA8, x, y, w, h, 0);

    rect[0] = C->raster_pos[0];
    rect[1] = C->raster_pos[1];
    rect[2] = C->zoom_x;
    rect[3] = C->zoom_y;

    mglProgramUniform4fv(ctx, C->raster_prog, location(ctx, C->raster_prog, "rect"), 1, rect);
    setTransfer(ctx, C->map_color && mapScratch(ctx, w, h));
    mglProgramUniform1f(ctx, C->raster_prog, location(ctx, C->raster_prog, "depth"), C->raster_pos[2]);

    drawRect(ctx, C->raster_prog, rect[0], rect[1], rect[0] + w * C->zoom_x, rect[1] + h * C->zoom_y);
    giveUnit(ctx, &save);
}

// --- the accumulation buffer ----------------------------------------------------------

void mglGenFramebuffers(GLMContext ctx, GLsizei n, GLuint *framebuffers);
void mglDeleteFramebuffers(GLMContext ctx, GLsizei n, const GLuint *framebuffers);
void mglProgramUniform2fv(GLMContext ctx, GLuint program, GLint location, GLsizei count, const GLfloat *value);
void mglBindFramebuffer(GLMContext ctx, GLenum target, GLuint framebuffer);
void mglFramebufferTexture2D(GLMContext ctx, GLenum target, GLenum attachment, GLenum textarget, GLuint texture,
                             GLint level);
void mglEnable(GLMContext ctx, GLenum cap);
void mglDisable(GLMContext ctx, GLenum cap);
void mglBlendFunc(GLMContext ctx, GLenum sfactor, GLenum dfactor);
void mglBlendEquation(GLMContext ctx, GLenum mode);
void mglColorMask(GLMContext ctx, GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha);
void mglViewport(GLMContext ctx, GLint x, GLint y, GLsizei width, GLsizei height);

// GL_LOAD and GL_ACCUM read the colour copied from the read buffer
static const char *accum_load_fs =
    "#version 410 core\n"
    "uniform sampler2D t;\n"
    "uniform vec2 origin;\n"
    "uniform float value;\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = texelFetch(t, ivec2(gl_FragCoord.xy - origin), 0) * value; }\n";

static const char *accum_value_fs =
    "#version 410 core\n"
    "uniform vec4 value;\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = value; }\n";

static const char *accum_return_fs =
    "#version 410 core\n"
    "uniform sampler2D t;\n"
    "uniform float value;\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = texelFetch(t, ivec2(gl_FragCoord.xy), 0) * value; }\n";

typedef struct {
    GLMCaps caps;
    GLMParams *var;
    ViewportRect viewport;
    GLuint draw, read;
    TexSave unit;
} AccumSave;

// The passes draw window rectangles with their own state: nothing but the
// scissor, and the colour mask for GL_RETURN, applies (GL 4.6 compatibility 17.4.5).
static bool accumEnter(GLMContext ctx, AccumSave *a, GLsizei *w, GLsizei *h)
{
    GLsizei fw = 0, fh = 0;

    if (!programs(ctx))
        return false;

    if (C->accum_load_prog == 0)
    {
        C->accum_load_prog = buildProgram(ctx, accum_load_fs);
        C->accum_value_prog = buildProgram(ctx, accum_value_fs);
        C->accum_return_prog = buildProgram(ctx, accum_return_fs);
        if (C->accum_load_prog == 0 || C->accum_value_prog == 0 || C->accum_return_prog == 0)
            return false;
        mglProgramUniform1i(ctx, C->accum_load_prog, location(ctx, C->accum_load_prog, "t"), 0);
        mglProgramUniform1i(ctx, C->accum_return_prog, location(ctx, C->accum_return_prog, "t"), 0);
    }

    if (ctx->mtl_funcs.mtlDefaultFramebufferSize)
        ctx->mtl_funcs.mtlDefaultFramebufferSize(ctx, &fw, &fh);
    if (fw <= 0 || fh <= 0 || (a->var = (GLMParams *)malloc(sizeof(GLMParams))) == NULL)
        return false;

    a->caps = STATE(caps);
    memcpy(a->var, &STATE(var), sizeof(GLMParams));
    a->viewport = STATE(viewport[0]);
    a->draw = STATE(framebuffer) ? STATE(framebuffer)->name : 0;
    a->read = STATE(readbuffer) ? STATE(readbuffer)->name : 0;
    takeUnit(ctx, &a->unit, true);

    // made at its first use, and again when the window changes size
    if (C->accum_tex == 0)
        mglGenTextures(ctx, 1, &C->accum_tex);
    if (C->accum_fbo == 0)
        mglGenFramebuffers(ctx, 1, &C->accum_fbo);

    if (C->accum_width != fw || C->accum_height != fh)
    {
        mglBindTexture(ctx, GL_TEXTURE_2D, C->accum_tex);
        mglTexImage2D(ctx, GL_TEXTURE_2D, 0, GL_RGBA16F, fw, fh, 0, GL_RGBA, GL_FLOAT, NULL);
        mglTexParameteri(ctx, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        mglTexParameteri(ctx, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        mglBindFramebuffer(ctx, GL_DRAW_FRAMEBUFFER, C->accum_fbo);
        mglFramebufferTexture2D(ctx, GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, C->accum_tex, 0);
        mglBindFramebuffer(ctx, GL_DRAW_FRAMEBUFFER, a->draw);
        C->accum_width = fw;
        C->accum_height = fh;
    }

    mglViewport(ctx, 0, 0, fw, fh);
    mglDisable(ctx, GL_BLEND);
    mglDisable(ctx, GL_DEPTH_TEST);
    mglDisable(ctx, GL_STENCIL_TEST);
    mglDisable(ctx, GL_ALPHA_TEST);
    mglDisable(ctx, GL_COLOR_LOGIC_OP);
    mglDisable(ctx, GL_SAMPLE_ALPHA_TO_COVERAGE);
    mglDisable(ctx, GL_SAMPLE_COVERAGE);
    mglDisable(ctx, GL_RASTERIZER_DISCARD);
    mglBlendEquation(ctx, GL_FUNC_ADD);
    *w = fw;
    *h = fh;
    return true;
}

static void accumLeave(GLMContext ctx, AccumSave *a)
{
    mglBindFramebuffer(ctx, GL_DRAW_FRAMEBUFFER, a->draw);
    mglBindFramebuffer(ctx, GL_READ_FRAMEBUFFER, a->read);
    giveUnit(ctx, &a->unit);
    STATE(caps) = a->caps;
    memcpy(&STATE(var), a->var, sizeof(GLMParams));
    STATE(viewport[0]) = a->viewport;
    STATE(dirty_bits) |= DIRTY_ALL;
    free(a->var);
}

// the scissor box, or the whole window
static void accumRegion(GLMContext ctx, GLsizei w, GLsizei h, GLint r[4])
{
    r[0] = 0;
    r[1] = 0;
    r[2] = w;
    r[3] = h;

    if (STATE(caps.scissor_test))
    {
        GLint b[4] = { STATE(scissor[0].x), STATE(scissor[0].y), STATE(scissor[0].width),
                       STATE(scissor[0].height) };

        r[0] = b[0] > 0 ? b[0] : 0;
        r[1] = b[1] > 0 ? b[1] : 0;
        r[2] = b[0] + b[2] < w ? b[0] + b[2] : w;
        r[3] = b[1] + b[3] < h ? b[1] + b[3] : h;
    }
}

// a pass into the accumulation buffer, each channel kept whole
static void accumDraw(GLMContext ctx, GLuint prog, const GLint r[4])
{
    mglBindFramebuffer(ctx, GL_DRAW_FRAMEBUFFER, C->accum_fbo);
    mglColorMask(ctx, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    drawRect(ctx, prog, (GLfloat)r[0], (GLfloat)r[1], (GLfloat)r[2], (GLfloat)r[3]);
}

static void cAccum(GLMContext ctx, GLenum op, GLfloat value)
{
    AccumSave a;
    GLsizei w, h;
    GLint r[4];

    ERROR_CHECK_RETURN(op == GL_ACCUM || op == GL_LOAD || op == GL_RETURN || op == GL_MULT || op == GL_ADD,
                       GL_INVALID_ENUM);
    ERROR_CHECK_RETURN(!C->in_begin, GL_INVALID_OPERATION);
    ERROR_CHECK_RETURN(ctx->accum_bits && STATE(framebuffer) == NULL, GL_INVALID_OPERATION);
    ERROR_CHECK_RETURN((op != GL_LOAD && op != GL_ACCUM) || STATE(readbuffer) == NULL, GL_INVALID_OPERATION);

    if (C->render_mode != GL_RENDER || !accumEnter(ctx, &a, &w, &h))
        return;

    accumRegion(ctx, w, h, r);
    if (r[2] > r[0] && r[3] > r[1])
    {
        GLfloat v4[4] = { value, value, value, value };

        switch (op)
        {
            case GL_LOAD:
            case GL_ACCUM:
            {
                GLfloat origin[2] = { (GLfloat)r[0], (GLfloat)r[1] };

                mglBindTexture(ctx, GL_TEXTURE_2D, C->raster_tex_name);
                mglCopyTexImage2D(ctx, GL_TEXTURE_2D, 0, GL_RGBA8, r[0], r[1], r[2] - r[0], r[3] - r[1], 0);
                mglProgramUniform2fv(ctx, C->accum_load_prog, location(ctx, C->accum_load_prog, "origin"), 1, origin);
                mglProgramUniform1f(ctx, C->accum_load_prog, location(ctx, C->accum_load_prog, "value"), value);
                if (op == GL_ACCUM)
                {
                    mglEnable(ctx, GL_BLEND);
                    mglBlendFunc(ctx, GL_ONE, GL_ONE);
                }
                accumDraw(ctx, C->accum_load_prog, r);
                break;
            }

            case GL_ADD:
            case GL_MULT:
                mglProgramUniform4fv(ctx, C->accum_value_prog, location(ctx, C->accum_value_prog, "value"), 1, v4);
                mglEnable(ctx, GL_BLEND);
                if (op == GL_ADD)
                    mglBlendFunc(ctx, GL_ONE, GL_ONE);
                else
                    mglBlendFunc(ctx, GL_ZERO, GL_SRC_COLOR);
                accumDraw(ctx, C->accum_value_prog, r);
                break;

            case GL_RETURN:
                mglBindTexture(ctx, GL_TEXTURE_2D, C->accum_tex);
                mglProgramUniform1f(ctx, C->accum_return_prog, location(ctx, C->accum_return_prog, "value"), value);
                drawRect(ctx, C->accum_return_prog, (GLfloat)r[0], (GLfloat)r[1], (GLfloat)r[2], (GLfloat)r[3]);
                break;
        }
    }

    accumLeave(ctx, &a);
}

// glClear's GL_ACCUM_BUFFER_BIT, on the window
void mglCompatClearAccum(GLMContext ctx)
{
    AccumSave a;
    GLsizei w, h;
    GLint r[4];
    GLfloat v[4];

    if (!ctx->accum_bits || !accumEnter(ctx, &a, &w, &h))
        return;

    for (int i = 0; i < 4; i++)
        v[i] = fminf(fmaxf(C->accum_clear[i], -1.0f), 1.0f);

    accumRegion(ctx, w, h, r);
    if (r[2] > r[0] && r[3] > r[1])
    {
        mglProgramUniform4fv(ctx, C->accum_value_prog, location(ctx, C->accum_value_prog, "value"), 1, v);
        accumDraw(ctx, C->accum_value_prog, r);
    }

    accumLeave(ctx, &a);
}

#define SET(field, fn) ctx->dispatch.field = fn

void mglCompatInstallRaster(GLMContext ctx)
{
#define RASTER_SET(n) \
    SET(raster_pos2##n, cRasterPos2##n); SET(raster_pos2##n##v, cRasterPos2##n##v); \
    SET(raster_pos3##n, cRasterPos3##n); SET(raster_pos3##n##v, cRasterPos3##n##v); \
    SET(raster_pos4##n, cRasterPos4##n); SET(raster_pos4##n##v, cRasterPos4##n##v); \
    SET(window_pos2##n, cWindowPos2##n); SET(window_pos2##n##v, cWindowPos2##n##v); \
    SET(window_pos3##n, cWindowPos3##n); SET(window_pos3##n##v, cWindowPos3##n##v)

    RASTER_SET(s); RASTER_SET(i); RASTER_SET(f); RASTER_SET(d);

    SET(draw_pixels, cDrawPixels);
    SET(bitmap, cBitmap);
    SET(copy_pixels, cCopyPixels);
    SET(read_pixels, cReadPixels);
    SET(accum, cAccum);
    SET(pixel_mapfv, cPixelMapfv);
    SET(pixel_mapuiv, cPixelMapuiv);
    SET(pixel_mapusv, cPixelMapusv);
    SET(get_pixel_mapfv, cGetPixelMapfv);
    SET(get_pixel_mapuiv, cGetPixelMapuiv);
    SET(get_pixel_mapusv, cGetPixelMapusv);
    SET(getn_pixel_mapfv, cGetnPixelMapfv);
    SET(getn_pixel_mapuiv, cGetnPixelMapuiv);
    SET(getn_pixel_mapusv, cGetnPixelMapusv);
}

void mglCompatFreeRaster(GLMContext ctx)
{
    if (C->raster_prog)
        mglDeleteProgram(ctx, C->raster_prog);
    if (C->bitmap_prog)
        mglDeleteProgram(ctx, C->bitmap_prog);
    if (C->raster_tex_name)
        mglDeleteTextures(ctx, 1, &C->raster_tex_name);
    if (C->accum_tex)
        mglDeleteTextures(ctx, 1, &C->accum_tex);
    if (C->accum_fbo)
        mglDeleteFramebuffers(ctx, 1, &C->accum_fbo);
    if (C->accum_load_prog)
    {
        mglDeleteProgram(ctx, C->accum_load_prog);
        mglDeleteProgram(ctx, C->accum_value_prog);
        mglDeleteProgram(ctx, C->accum_return_prog);
    }

    C->raster_prog = C->bitmap_prog = C->raster_tex_name = 0;
    C->accum_tex = C->accum_fbo = C->accum_load_prog = C->accum_value_prog = C->accum_return_prog = 0;
    C->accum_width = C->accum_height = 0;
}

#endif /* MGL_COMPAT_CONTEXTS */
