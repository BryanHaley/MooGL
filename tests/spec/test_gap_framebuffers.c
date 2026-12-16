/*
 * test_gap_framebuffers.c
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
 * Framebuffer rules from GL 4.6 core chapters 9, 17 and 18 that other tests
 * leave out: every required colour, depth and stencil format as an
 * attachment, completeness of zero-size, mipmapped and cube attachments,
 * drawing into 1D, rectangle, cube-face, cube-array and depth-layer
 * attachments, attachments of different sizes, mixed-type and remapped
 * draw buffers, per-draw-buffer blend state, sRGB and clamping per format,
 * drawing one mip level from another, and blit scaling, filtering, edges,
 * format conversion, integer, depth, stencil and multisample cases.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

#include "mgl_test.h"
#include "harness.h"

#define EXPECT_ERR(call, want)                                                \
    do { call;                                                                \
         GLenum e_ = mgl_drain_errors();                                      \
         CHECK_MSG(e_ == (GLenum)(want), "%s gave 0x%x, want 0x%x", #call,    \
                   e_, (unsigned)(want));                                     \
    } while (0)

static const char *VS =
    "#version 450 core\n"
    "layout(location = 0) in vec2 p;\n"
    "uniform float z;\n"
    "void main() { gl_Position = vec4(p, z, 1.0); }\n";

static const char *FS =
    "#version 450 core\n"
    "uniform vec4 c;\n"
    "layout(location = 0) out vec4 o0;\n"
    "layout(location = 1) out vec4 o1;\n"
    "void main() { o0 = c; o1 = c; }\n";

typedef struct { GLuint prog, vao, vbo; GLint color, z; } Kit;

static int kitInitWith(Kit *k, const char *fs)
{
    char log[512];

    memset(k, 0, sizeof *k);
    k->prog = mgl_build_program(VS, fs, log, sizeof log);
    CHECK_MSG(k->prog != 0, "program: %s", log);
    if (!k->prog) return 0;

    k->vao = mgl_fullscreen_quad(&k->vbo);
    k->color = glGetUniformLocation(k->prog, "c");
    k->z = glGetUniformLocation(k->prog, "z");
    glUseProgram(k->prog);
    return 1;
}

static int kitInit(Kit *k) { return kitInitWith(k, FS); }

static void kitDraw(const Kit *k, float r, float g, float b, float a, float z)
{
    if (k->color >= 0) glUniform4f(k->color, r, g, b, a);
    if (k->z >= 0) glUniform1f(k->z, z);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

static void kitFree(Kit *k)
{
    glUseProgram(0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteVertexArrays(1, &k->vao);
    glDeleteBuffers(1, &k->vbo);
    glDeleteProgram(k->prog);
}

static GLuint makeTex(GLenum fmt, int w, int h)
{
    GLuint tex;

    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, fmt, w, h);
    return tex;
}

static GLuint makeRb(GLenum fmt, int w, int h)
{
    GLuint rb;

    glCreateRenderbuffers(1, &rb);
    glNamedRenderbufferStorage(rb, fmt, w, h);
    return rb;
}

// tex at colour attachment 0, bound to GL_FRAMEBUFFER
static GLuint makeFbo(GLuint tex, int w, int h)
{
    GLuint fbo;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    if (tex) glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0);
    glViewport(0, 0, w, h);
    return fbo;
}

static GLenum status(void)
{
    return glCheckFramebufferStatus(GL_FRAMEBUFFER);
}

static void checkUb(const char *what, int x, int y, int r, int g, int b, int a)
{
    GLubyte px[4] = { 0 };

    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(abs(px[0] - r) <= 3 && abs(px[1] - g) <= 3 && abs(px[2] - b) <= 3 && abs(px[3] - a) <= 3,
              "%s: (%d,%d) is %d,%d,%d,%d, want %d,%d,%d,%d", what, x, y,
              px[0], px[1], px[2], px[3], r, g, b, a);
}

static void checkF(const char *what, int x, int y, const float want[4], float tol)
{
    GLfloat px[4] = { -99, -99, -99, -99 };

    glReadPixels(x, y, 1, 1, GL_RGBA, GL_FLOAT, px);
    CHECK_MSG(fabsf(px[0] - want[0]) <= tol && fabsf(px[1] - want[1]) <= tol &&
              fabsf(px[2] - want[2]) <= tol && fabsf(px[3] - want[3]) <= tol,
              "%s: (%d,%d) is %g,%g,%g,%g, want %g,%g,%g,%g", what, x, y,
              px[0], px[1], px[2], px[3], want[0], want[1], want[2], want[3]);
}

static float srgbEncode(float c)
{
    return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

/* ---------- 9.2.5, 9.4.3 required formats ---------- */

enum { NORM, FLT, UFLT, SINT, UINT };

// GL 4.6 core 9.2.5, 9.4.3, table 8.12 "Req. rend."
GPU_TEST(gap_framebuffers, every_required_colour_format_attaches_complete_and_clears_to_its_value)
{
    static const struct { GLenum fmt; int kind, comps; } fmts[] = {
        { GL_R8, NORM, 1 }, { GL_R16, NORM, 1 }, { GL_RG8, NORM, 2 }, { GL_RG16, NORM, 2 },
        { GL_RGB10_A2, NORM, 4 }, { GL_RGBA8, NORM, 4 }, { GL_RGBA16, NORM, 4 },
        { GL_SRGB8_ALPHA8, NORM, 4 },
        { GL_R16F, FLT, 1 }, { GL_RG16F, FLT, 2 }, { GL_RGBA16F, FLT, 4 },
        { GL_R32F, FLT, 1 }, { GL_RG32F, FLT, 2 }, { GL_RGBA32F, FLT, 4 },
        { GL_R11F_G11F_B10F, UFLT, 3 },
        { GL_R8I, SINT, 1 }, { GL_R8UI, UINT, 1 }, { GL_R16I, SINT, 1 }, { GL_R16UI, UINT, 1 },
        { GL_R32I, SINT, 1 }, { GL_R32UI, UINT, 1 },
        { GL_RG8I, SINT, 2 }, { GL_RG8UI, UINT, 2 }, { GL_RG16I, SINT, 2 }, { GL_RG16UI, UINT, 2 },
        { GL_RG32I, SINT, 2 }, { GL_RG32UI, UINT, 2 },
        { GL_RGBA8I, SINT, 4 }, { GL_RGBA8UI, UINT, 4 }, { GL_RGBA16I, SINT, 4 },
        { GL_RGBA16UI, UINT, 4 }, { GL_RGBA32I, SINT, 4 }, { GL_RGBA32UI, UINT, 4 },
        { GL_RGB10_A2UI, UINT, 4 },
    };
    static const GLfloat normV[4] = { 0.25f, 0.5f, 0.75f, 1.0f };
    static const GLfloat fltV[4] = { 2.5f, -1.5f, 0.75f, 1.0f };
    static const GLfloat ufltV[4] = { 2.5f, 0.5f, 0.75f, 1.0f };
    static const GLint sintV[4] = { -3, 7, 100, 1 };
    static const GLuint uintV[4] = { 3, 7, 100, 1 };

    for (size_t i = 0; i < sizeof fmts / sizeof fmts[0]; i++)
    {
        for (int asRb = 0; asRb < 2; asRb++)
        {
            GLuint img = asRb ? makeRb(fmts[i].fmt, 4, 4) : makeTex(fmts[i].fmt, 4, 4);
            GLuint fbo;
            GLenum st;
            const char *kind = asRb ? "renderbuffer" : "texture";
            int k = fmts[i].kind, n = fmts[i].comps;

            glCreateFramebuffers(1, &fbo);
            if (asRb)
                glNamedFramebufferRenderbuffer(fbo, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, img);
            else
                glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, img, 0);
            st = glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER);
            CHECK_MSG(st == GL_FRAMEBUFFER_COMPLETE, "format 0x%x as a %s: status 0x%x",
                      fmts[i].fmt, kind, st);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);

            if (st == GL_FRAMEBUFFER_COMPLETE && (k == SINT || k == UINT))
            {
                GLint got[4] = { -99, -99, -99, -99 };
                long long want[4];

                if (k == SINT) glClearBufferiv(GL_COLOR, 0, sintV);
                else glClearBufferuiv(GL_COLOR, 0, uintV);
                glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, k == SINT ? GL_INT : GL_UNSIGNED_INT, got);
                for (int c = 0; c < 4; c++)
                    want[c] = c < n ? (k == SINT ? sintV[c] : (long long)uintV[c]) : (c == 3 ? 1 : 0);
                CHECK_MSG(got[0] == want[0] && got[1] == want[1] && got[2] == want[2] && got[3] == want[3],
                          "format 0x%x as a %s read %d,%d,%d,%d, want %lld,%lld,%lld,%lld", fmts[i].fmt, kind,
                          got[0], got[1], got[2], got[3], want[0], want[1], want[2], want[3]);
            }
            else if (st == GL_FRAMEBUFFER_COMPLETE)
            {
                const GLfloat *v = k == NORM ? normV : k == FLT ? fltV : ufltV;
                GLfloat want[4];
                char what[64];

                glClearBufferfv(GL_COLOR, 0, v);
                for (int c = 0; c < 4; c++)
                    want[c] = c < n ? v[c] : (c == 3 ? 1.0f : 0.0f);
                snprintf(what, sizeof what, "format 0x%x as a %s", fmts[i].fmt, kind);
                checkF(what, 1, 1, want, 0.01f);
            }
            CHECK_MSG(mgl_drain_errors() == GL_NO_ERROR, "format 0x%x as a %s raised an error", fmts[i].fmt, kind);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &fbo);
            if (asRb) glDeleteRenderbuffers(1, &img);
            else glDeleteTextures(1, &img);
        }
    }
}

// GL 4.6 core 9.2.5, 9.4.3, table 8.13
GPU_TEST(gap_framebuffers, every_required_depth_and_stencil_format_attaches_complete_and_clears)
{
    static const struct { GLenum fmt; int depth, stencil; } fmts[] = {
        { GL_DEPTH_COMPONENT16, 1, 0 }, { GL_DEPTH_COMPONENT24, 1, 0 }, { GL_DEPTH_COMPONENT32F, 1, 0 },
        { GL_DEPTH24_STENCIL8, 1, 1 }, { GL_DEPTH32F_STENCIL8, 1, 1 }, { GL_STENCIL_INDEX8, 0, 1 },
    };

    for (size_t i = 0; i < sizeof fmts / sizeof fmts[0]; i++)
    {
        for (int asRb = 0; asRb < 2; asRb++)
        {
            GLuint img = asRb ? makeRb(fmts[i].fmt, 4, 4) : makeTex(fmts[i].fmt, 4, 4);
            GLenum att = fmts[i].depth && fmts[i].stencil ? GL_DEPTH_STENCIL_ATTACHMENT
                       : fmts[i].depth ? GL_DEPTH_ATTACHMENT : GL_STENCIL_ATTACHMENT;
            const char *kind = asRb ? "renderbuffer" : "texture";
            GLuint fbo;
            GLenum st;

            glCreateFramebuffers(1, &fbo);
            if (asRb) glNamedFramebufferRenderbuffer(fbo, att, GL_RENDERBUFFER, img);
            else glNamedFramebufferTexture(fbo, att, img, 0);
            st = glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER);
            CHECK_MSG(st == GL_FRAMEBUFFER_COMPLETE, "format 0x%x as a %s: status 0x%x",
                      fmts[i].fmt, kind, st);

            if (st == GL_FRAMEBUFFER_COMPLETE)
            {
                GLfloat d = -1.0f;
                GLubyte s = 0;
                static const GLfloat quarter = 0.25f;
                static const GLint sval = 0x5A;

                glBindFramebuffer(GL_FRAMEBUFFER, fbo);
                if (fmts[i].depth && fmts[i].stencil) glClearBufferfi(GL_DEPTH_STENCIL, 0, 0.25f, 0x5A);
                else if (fmts[i].depth) glClearBufferfv(GL_DEPTH, 0, &quarter);
                else glClearBufferiv(GL_STENCIL, 0, &sval);

                if (fmts[i].depth)
                {
                    glReadPixels(1, 1, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
                    CHECK_MSG(fabsf(d - 0.25f) < 0.002f, "format 0x%x as a %s: depth %g, want 0.25",
                              fmts[i].fmt, kind, d);
                }
                if (fmts[i].stencil)
                {
                    glReadPixels(1, 1, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
                    CHECK_MSG(s == 0x5A, "format 0x%x as a %s: stencil 0x%x, want 0x5a", fmts[i].fmt, kind, s);
                }
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
            }
            CHECK_MSG(mgl_drain_errors() == GL_NO_ERROR, "format 0x%x as a %s raised an error", fmts[i].fmt, kind);
            glDeleteFramebuffers(1, &fbo);
            if (asRb) glDeleteRenderbuffers(1, &img);
            else glDeleteTextures(1, &img);
        }
    }
}

/* ---------- 9.4.1, 9.4.2 completeness ---------- */

// GL 4.6 core 9.4.1: width and height must be above zero
GPU_TEST(gap_framebuffers, zero_size_images_are_incomplete_attachments_and_refuse_draws)
{
    GLuint rb[2], tex, fbo;
    Kit k;

    if (!mgl_run_in_child("gap_framebuffers.zero_size_images_are_incomplete_attachments_and_refuse_draws", NULL))
        return;
    if (!kitInit(&k)) return;

    glGenRenderbuffers(2, rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[0]);           // never given storage
    glBindRenderbuffer(GL_RENDERBUFFER, rb[1]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 0, 0);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindTexture(GL_TEXTURE_2D, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    fbo = makeFbo(0, 4, 4);
    for (int i = 0; i < 3; i++)
    {
        if (i < 2) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[i]);
        else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        CHECK_MSG(status() == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT, "zero-size image %d: status 0x%x", i, status());
        EXPECT_ERR(glClear(GL_COLOR_BUFFER_BIT), GL_INVALID_FRAMEBUFFER_OPERATION);
        EXPECT_ERR(kitDraw(&k, 1, 0, 0, 1, 0), GL_INVALID_FRAMEBUFFER_OPERATION);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(2, rb);
    glDeleteTextures(1, &tex);
    kitFree(&k);
}

// GL 4.6 core 9.4.1: a mutable texture's level must lie in [base, q]
GPU_TEST(gap_framebuffers, a_mutable_texture_level_outside_base_and_max_is_incomplete)
{
    GLuint tex, fbo;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    for (int l = 0; l < 5; l++)
        glTexImage2D(GL_TEXTURE_2D, l, GL_RGBA8, 16 >> l, 16 >> l, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    fbo = makeFbo(0, 16, 16);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);
    CHECK_MSG(status() == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT, "level 0 under base level 1: status 0x%x", status());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 2);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 1);
    CHECK_MSG(status() == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT, "level 2 over max level 1: status 0x%x", status());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 1000);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// GL 4.6 core 9.4.1: a level above the base needs a mipmap complete texture
GPU_TEST(gap_framebuffers, a_mutable_level_above_the_base_needs_a_mipmap_complete_texture)
{
    GLuint tex, fbo;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    fbo = makeFbo(0, 4, 4);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 1);
    CHECK_MSG(status() == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT, "levels 2 and 3 missing: status 0x%x", status());

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 1);
    CHECK_MSG(status() == GL_FRAMEBUFFER_COMPLETE, "max level 1: status 0x%x", status());

    // level 1 of the wrong size breaks the chain again
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 3, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_MSG(status() == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT, "level 1 of 3x3: status 0x%x", status());

    // the base level needs no chain
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    CHECK_MSG(status() == GL_FRAMEBUFFER_COMPLETE, "base level of a broken chain: status 0x%x", status());
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// GL 4.6 core 9.4.1: a layered cube map attachment must be cube complete
GPU_TEST(gap_framebuffers, a_layered_cube_map_attachment_needs_every_face)
{
    GLuint cube, fbo;

    glGenTextures(1, &cube);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    fbo = makeFbo(0, 4, 4);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, cube, 0);
    CHECK_MSG(status() == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT, "layered cube with one face: status 0x%x", status());

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X, cube, 0);
    CHECK_MSG(status() == GL_FRAMEBUFFER_COMPLETE, "the one face alone: status 0x%x", status());

    for (int f = 1; f < 6; f++)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA8, f == 5 ? 2 : 4, f == 5 ? 2 : 4, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, cube, 0);
    CHECK_MSG(status() == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT, "layered cube with a smaller face: status 0x%x",
              status());

    glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_MSG(status() == GL_FRAMEBUFFER_COMPLETE, "layered cube with every face: status 0x%x", status());
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &cube);
}

// GL 4.6 core 9.4.2: new storage for an attached image changes completeness
GPU_TEST(gap_framebuffers, status_follows_new_storage_for_an_attached_image)
{
    GLuint rb, tex, fbo;

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    fbo = makeFbo(0, 4, 4);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, tex, 0);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);

    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 4, 4);
    CHECK_MSG(status() == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT, "renderbuffer made depth: status 0x%x", status());
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 4, 4, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
    CHECK_MSG(status() == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT, "texture made depth: status 0x%x", status());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
    glDeleteTextures(1, &tex);
}

/* ---------- 9.2.8 attachment kinds ---------- */

// GL 4.6 core 9.2.8
GPU_TEST(gap_framebuffers, draws_reach_1d_1d_array_layer_and_rectangle_attachments)
{
    GLuint t1d, arr, rect, fbo;
    GLubyte px[16 * 3 * 4];
    static const GLubyte zero[4] = { 0, 0, 0, 0 };
    int bad = 0;
    Kit k;

    if (!kitInit(&k)) return;
    glCreateTextures(GL_TEXTURE_1D, 1, &t1d);
    glTextureStorage1D(t1d, 1, GL_RGBA8, 16);
    glCreateTextures(GL_TEXTURE_1D_ARRAY, 1, &arr);
    glTextureStorage2D(arr, 1, GL_RGBA8, 16, 3);
    glClearTexImage(arr, 0, GL_RGBA, GL_UNSIGNED_BYTE, zero);
    glCreateTextures(GL_TEXTURE_RECTANGLE, 1, &rect);
    glTextureStorage2D(rect, 1, GL_RGBA8, 8, 4);

    fbo = makeFbo(0, 16, 1);
    glFramebufferTexture1D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_1D, t1d, 0);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    kitDraw(&k, 0, 1, 0, 1, 0);
    glGetTextureImage(t1d, 0, GL_RGBA, GL_UNSIGNED_BYTE, 16 * 4, px);
    for (int i = 0; i < 16; i++)
        bad += px[i * 4] != 0 || px[i * 4 + 1] != 255;
    CHECK_MSG(bad == 0, "1D texture: %d of 16 texels not green", bad);

    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, arr, 0, 1);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    kitDraw(&k, 0, 0, 1, 1, 0);
    glGetTextureImage(arr, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof px, px);
    bad = 0;
    for (int l = 0; l < 3; l++)
        for (int i = 0; i < 16; i++)
            bad += px[(l * 16 + i) * 4 + 2] != (l == 1 ? 255 : 0);
    CHECK_MSG(bad == 0, "1D array layer 1: %d of 48 texels wrong", bad);

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, rect, 0);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, 8, 4);
    kitDraw(&k, 1, 0, 0, 1, 0);
    checkUb("rectangle texture corner", 7, 3, 255, 0, 0, 255);
    checkUb("rectangle texture origin", 0, 0, 255, 0, 0, 255);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &t1d);
    glDeleteTextures(1, &arr);
    glDeleteTextures(1, &rect);
    kitFree(&k);
}

// GL 4.6 core 9.2.8, table 9.3: a layer of a cube map is a face, of a cube array 6 * cube + face
GPU_TEST(gap_framebuffers, texture_layer_of_a_cube_map_picks_a_face_and_of_a_cube_array_a_layer_face)
{
    static const GLubyte zero[4] = { 0, 0, 0, 0 };
    GLuint cube, ca, fbo;
    GLubyte px[4];
    Kit k;

    if (!kitInit(&k)) return;
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);
    glTextureStorage2D(cube, 1, GL_RGBA8, 4, 4);
    glClearTexImage(cube, 0, GL_RGBA, GL_UNSIGNED_BYTE, zero);
    glCreateTextures(GL_TEXTURE_CUBE_MAP_ARRAY, 1, &ca);
    glTextureStorage3D(ca, 1, GL_RGBA8, 4, 4, 12);
    glClearTexImage(ca, 0, GL_RGBA, GL_UNSIGNED_BYTE, zero);

    fbo = makeFbo(0, 4, 4);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, cube, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    kitDraw(&k, 0, 1, 0, 1, 0);
    for (int f = 0; f < 6; f++)
    {
        memset(px, 7, sizeof px);
        glGetTextureSubImage(cube, 0, 1, 1, f, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof px, px);
        CHECK_MSG(px[1] == (f == 3 ? 255 : 0), "cube face %d green is %d after drawing to layer 3", f, px[1]);
    }

    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, ca, 0, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    kitDraw(&k, 0, 0, 1, 1, 0);
    for (int lf = 0; lf < 12; lf++)
    {
        memset(px, 7, sizeof px);
        glGetTextureSubImage(ca, 0, 1, 1, lf, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof px, px);
        CHECK_MSG(px[2] == (lf == 8 ? 255 : 0), "cube array layer-face %d blue is %d after drawing to 8", lf, px[2]);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &cube);
    glDeleteTextures(1, &ca);
    kitFree(&k);
}

// GL 4.6 core 9.2.8: depth into one cube face or one array layer, as for shadow maps
GPU_TEST(gap_framebuffers, depth_draws_reach_one_cube_face_or_one_array_layer_of_a_depth_texture)
{
    static const GLfloat one = 1.0f;
    GLuint cube, arr, fbo;
    GLfloat d;
    Kit k;

    if (!kitInit(&k)) return;
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);
    glTextureStorage2D(cube, 1, GL_DEPTH_COMPONENT32F, 4, 4);
    glClearTexImage(cube, 0, GL_DEPTH_COMPONENT, GL_FLOAT, &one);
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &arr);
    glTextureStorage3D(arr, 1, GL_DEPTH_COMPONENT32F, 4, 4, 3);
    glClearTexImage(arr, 0, GL_DEPTH_COMPONENT, GL_FLOAT, &one);

    fbo = makeFbo(0, 4, 4);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, cube, 0);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    kitDraw(&k, 0, 0, 0, 1, 0.0f);
    for (int f = 0; f < 6; f++)
    {
        d = -1.0f;
        glGetTextureSubImage(cube, 0, 1, 1, f, 1, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, sizeof d, &d);
        CHECK_MSG(fabsf(d - (f == 5 ? 0.5f : 1.0f)) < 1e-3f, "depth cube face %d is %g", f, d);
    }

    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, arr, 0, 2);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    kitDraw(&k, 0, 0, 0, 1, -0.5f);
    d = -1.0f;
    glReadPixels(1, 1, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
    CHECK_MSG(fabsf(d - 0.25f) < 1e-3f, "depth read from array layer 2 is %g, want 0.25", d);
    for (int l = 0; l < 3; l++)
    {
        d = -1.0f;
        glGetTextureSubImage(arr, 0, 1, 1, l, 1, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, sizeof d, &d);
        CHECK_MSG(fabsf(d - (l == 2 ? 0.25f : 1.0f)) < 1e-3f, "depth array layer %d is %g", l, d);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &cube);
    glDeleteTextures(1, &arr);
    kitFree(&k);
}

// GL 4.6 core 9.2: unequal attachments are complete; drawing covers their common area
GPU_TEST(gap_framebuffers, attachments_of_different_sizes_draw_their_common_area)
{
    static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    GLuint big, small, ds, fbo;
    GLubyte px[16 * 16 * 4];
    int bad = 0;
    Kit k;

    if (!mgl_run_in_child("gap_framebuffers.attachments_of_different_sizes_draw_their_common_area",
                          mgl_metal_validation_env))
        return;
    if (!kitInit(&k)) return;

    big = makeTex(GL_RGBA8, 32, 32);
    small = makeTex(GL_RGBA8, 16, 16);
    ds = makeRb(GL_DEPTH24_STENCIL8, 24, 24);
    fbo = makeFbo(big, 32, 32);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, small, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ds);
    glDrawBuffers(2, bufs);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);

    glEnable(GL_DEPTH_TEST);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    kitDraw(&k, 0, 1, 0, 1, 0);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0, 0, 0, 0);

    for (int b = 0; b < 2; b++)
    {
        glReadBuffer(bufs[b]);
        glReadPixels(0, 0, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, px);
        bad = 0;
        for (int i = 0; i < 16 * 16; i++)
            bad += px[i * 4] != 0 || px[i * 4 + 1] != 255;
        CHECK_MSG(bad == 0, "attachment %d: %d of the 256 common pixels not green", b, bad);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &big);
    glDeleteTextures(1, &small);
    glDeleteRenderbuffers(1, &ds);
    kitFree(&k);
}

/* ---------- 17.4.1 draw buffers ---------- */

// GL 4.6 core 17.4.1: output i goes to the attachment named by draw buffer i
GPU_TEST(gap_framebuffers, outputs_of_mixed_types_reach_the_attachments_their_draw_buffers_name)
{
    static const char *fs =
        "#version 450 core\n"
        "layout(location = 0) out vec4 o0;\n"
        "layout(location = 1) out float o1;\n"
        "layout(location = 2) out ivec4 o2;\n"
        "layout(location = 3) out uvec4 o3;\n"
        "void main() {\n"
        "    o0 = vec4(0.2, 0.4, 0.6, 0.8);\n"
        "    o1 = -3.5;\n"
        "    o2 = ivec4(-7, 100000, -2147483647, 5);\n"
        "    o3 = uvec4(65535u, 1u, 300u, 0u);\n"
        "}\n";
    static const GLenum bufs[4] = { GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT0,
                                    GL_COLOR_ATTACHMENT3, GL_COLOR_ATTACHMENT2 };
    static const GLenum fmts[4] = { GL_R32F, GL_RGBA8, GL_RGBA16UI, GL_RGBA32I };
    GLuint tex[4], fbo;
    GLubyte ub[4];
    GLfloat f = 0;
    GLint iv[4];
    GLuint uv[4];
    Kit k;

    if (!kitInitWith(&k, fs)) return;
    fbo = makeFbo(0, 4, 4);
    for (int i = 0; i < 4; i++)
    {
        tex[i] = makeTex(fmts[i], 4, 4);
        glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, tex[i], 0);
    }
    glDrawBuffers(4, bufs);
    CHECK_EQ_UINT(status(), GL_FRAMEBUFFER_COMPLETE);
    kitDraw(&k, 0, 0, 0, 0, 0);

    glReadBuffer(GL_COLOR_ATTACHMENT1);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, ub);
    CHECK_MSG(abs(ub[0] - 51) <= 1 && abs(ub[1] - 102) <= 1 && abs(ub[2] - 153) <= 1 && abs(ub[3] - 204) <= 1,
              "RGBA8 attachment 1 from output 0: %d,%d,%d,%d", ub[0], ub[1], ub[2], ub[3]);

    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(1, 1, 1, 1, GL_RED, GL_FLOAT, &f);
    CHECK_MSG(f == -3.5f, "R32F attachment 0 from output 1: %g, want -3.5", f);

    glReadBuffer(GL_COLOR_ATTACHMENT3);
    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_INT, iv);
    CHECK_MSG(iv[0] == -7 && iv[1] == 100000 && iv[2] == -2147483647 && iv[3] == 5,
              "RGBA32I attachment 3 from output 2: %d,%d,%d,%d", iv[0], iv[1], iv[2], iv[3]);

    glReadBuffer(GL_COLOR_ATTACHMENT2);
    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, uv);
    CHECK_MSG(uv[0] == 65535 && uv[1] == 1 && uv[2] == 300 && uv[3] == 0,
              "RGBA16UI attachment 2 from output 3: %u,%u,%u,%u", uv[0], uv[1], uv[2], uv[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(4, tex);
    kitFree(&k);
}

// GL 4.6 core 17.3.6, 17.4.2: indexed blend and mask state follows the draw buffer index
GPU_TEST(gap_framebuffers, indexed_blend_and_colour_mask_follow_the_draw_buffer_not_the_attachment)
{
    static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT0 };
    static const GLfloat half[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
    GLuint tex[2], fbo;
    Kit k;

    if (!kitInit(&k)) return;
    tex[0] = makeTex(GL_RGBA8, 4, 4);
    tex[1] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(tex[0], 4, 4);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, tex[1], 0);
    glDrawBuffers(2, bufs);
    glClearBufferfv(GL_COLOR, 0, half);
    glClearBufferfv(GL_COLOR, 1, half);

    // draw buffer 0 (attachment 1): dst - src; draw buffer 1 (attachment 0): unblended, green masked
    glEnablei(GL_BLEND, 0);
    glBlendFunci(0, GL_ONE, GL_ONE);
    glBlendEquationi(0, GL_FUNC_REVERSE_SUBTRACT);
    glBlendFunci(1, GL_ZERO, GL_ZERO);
    glBlendEquationi(1, GL_FUNC_ADD);
    glColorMaski(1, GL_TRUE, GL_FALSE, GL_TRUE, GL_TRUE);
    kitDraw(&k, 0.25f, 0.25f, 0.25f, 0.25f, 0);

    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glBlendEquation(GL_FUNC_ADD);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glReadBuffer(GL_COLOR_ATTACHMENT1);
    checkUb("attachment 1 (draw buffer 0, reverse subtract)", 1, 1, 64, 64, 64, 64);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    checkUb("attachment 0 (draw buffer 1, no blend, green masked)", 1, 1, 64, 128, 64, 64);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    kitFree(&k);
}

/* ---------- 17.3.7 sRGB, 17.3.x clamping ---------- */

// GL 4.6 core 17.3.7: FRAMEBUFFER_SRGB encodes only attachments whose encoding is sRGB
GPU_TEST(gap_framebuffers, framebuffer_srgb_encodes_only_the_srgb_attachment_of_several)
{
    static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    GLuint tex[2], fbo;
    int enc = (int)lrintf(srgbEncode(0.5f) * 255.0f);
    Kit k;

    if (!kitInit(&k)) return;
    tex[0] = makeTex(GL_SRGB8_ALPHA8, 4, 4);
    tex[1] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(tex[0], 4, 4);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, tex[1], 0);
    glDrawBuffers(2, bufs);

    glEnable(GL_FRAMEBUFFER_SRGB);
    kitDraw(&k, 0.5f, 0.5f, 0.5f, 0.5f, 0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    checkUb("sRGB attachment after a draw", 1, 1, enc, enc, enc, 128);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    checkUb("linear attachment after a draw", 1, 1, 128, 128, 128, 128);

    glClearColor(0.5f, 0.5f, 0.5f, 0.5f);
    glClear(GL_COLOR_BUFFER_BIT);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    checkUb("sRGB attachment after a clear", 1, 1, enc, enc, enc, 128);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    checkUb("linear attachment after a clear", 1, 1, 128, 128, 128, 128);

    glDisable(GL_FRAMEBUFFER_SRGB);
    kitDraw(&k, 0.5f, 0.5f, 0.5f, 0.5f, 0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    checkUb("sRGB attachment with FRAMEBUFFER_SRGB off", 1, 1, 128, 128, 128, 128);
    glClearColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    kitFree(&k);
}

// GL 4.6 core 17.3: fixed-point buffers clamp shader colours, float buffers keep them
GPU_TEST(gap_framebuffers, shader_colours_are_clamped_by_each_buffers_format)
{
    static const struct { GLenum fmt; float want[4]; int skipG; int optional; } cases[] = {
        { GL_RGBA16F, { 2.5f, -1.5f, 0.5f, -0.25f }, 0, 0 },
        { GL_RGBA32F, { 2.5f, -1.5f, 0.5f, -0.25f }, 0, 0 },
        { GL_R11F_G11F_B10F, { 2.5f, 0.0f, 0.5f, 1.0f }, 1, 0 },
        { GL_RGBA16, { 1.0f, 0.0f, 0.5f, 0.0f }, 0, 0 },
        { GL_RGB10_A2, { 1.0f, 0.0f, 0.5f, 0.0f }, 0, 0 },
        { GL_RGBA8_SNORM, { 1.0f, -1.0f, 0.5f, -0.25f }, 0, 1 },
        { GL_RGBA16_SNORM, { 1.0f, -1.0f, 0.5f, -0.25f }, 0, 1 },
    };
    Kit k;

    if (!kitInit(&k)) return;
    glClampColor(GL_CLAMP_READ_COLOR, GL_FALSE);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
    {
        GLuint tex = makeTex(cases[i].fmt, 4, 4);
        GLuint fbo = makeFbo(tex, 4, 4);
        GLenum st = status();
        GLfloat px[4] = { -99, -99, -99, -99 };
        const float *w = cases[i].want;

        if (st == GL_FRAMEBUFFER_UNSUPPORTED && cases[i].optional)
            goto next;
        CHECK_MSG(st == GL_FRAMEBUFFER_COMPLETE, "format 0x%x: status 0x%x", cases[i].fmt, st);

        kitDraw(&k, 2.5f, -1.5f, 0.5f, -0.25f, 0);
        glReadPixels(1, 1, 1, 1, GL_RGBA, GL_FLOAT, px);
        CHECK_MSG(fabsf(px[0] - w[0]) < 0.01f && (cases[i].skipG || fabsf(px[1] - w[1]) < 0.01f) &&
                  fabsf(px[2] - w[2]) < 0.01f && fabsf(px[3] - w[3]) < 0.01f,
                  "format 0x%x stored %g,%g,%g,%g, want %g,%g,%g,%g", cases[i].fmt,
                  px[0], px[1], px[2], px[3], w[0], w[1], w[2], w[3]);
    next:
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);
    }
    glClampColor(GL_CLAMP_READ_COLOR, GL_FIXED_ONLY);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    kitFree(&k);
}

/* ---------- 9.3.1 feedback loops ---------- */

// GL 4.6 core 9.3.1: reading one level while drawing into another is no feedback loop
GPU_TEST(gap_framebuffers, a_draw_into_one_mip_level_can_read_another_level_of_the_same_texture)
{
    static const char *vs =
        "#version 450 core\nlayout(location = 0) in vec2 p;\nvoid main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *fs =
        "#version 450 core\n"
        "uniform sampler2D s;\n"
        "out vec4 o;\n"
        "void main() { o = texelFetch(s, ivec2(gl_FragCoord.xy) * 2, 0); }\n";
    static const GLubyte green[4] = { 0, 255, 0, 255 };
    GLubyte up[8 * 8 * 4], px[4 * 4 * 4];
    GLuint prog, vao, vbo, tex, fbo;
    char log[512];
    int bad = 0;

    prog = mgl_build_program(vs, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program: %s", log);
    if (!prog) return;
    vao = mgl_fullscreen_quad(&vbo);

    for (int i = 0; i < 64; i++)
    {
        int left = (i % 8) < 4;
        up[i * 4 + 0] = left ? 255 : 0;
        up[i * 4 + 1] = 0;
        up[i * 4 + 2] = left ? 0 : 255;
        up[i * 4 + 3] = 255;
    }
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 2, GL_RGBA8, 8, 8);
    glTextureSubImage2D(tex, 0, 0, 0, 8, 8, GL_RGBA, GL_UNSIGNED_BYTE, up);
    glClearTexImage(tex, 1, GL_RGBA, GL_UNSIGNED_BYTE, green);
    glTextureParameteri(tex, GL_TEXTURE_MAX_LEVEL, 0);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTextureUnit(0, tex);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 1);
    glViewport(0, 0, 4, 4);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "s"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glGetTextureImage(tex, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof px, px);
    for (int i = 0; i < 16; i++)
    {
        int left = (i % 4) < 2;
        bad += px[i * 4] != (left ? 255 : 0) || px[i * 4 + 1] != 0 || px[i * 4 + 2] != (left ? 0 : 255);
    }
    CHECK_MSG(bad == 0, "level 1: %d of 16 texels not copied from level 0 (first %d,%d,%d)", bad,
              px[0], px[1], px[2]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glBindTextureUnit(0, 0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

/* ---------- 18.3.1 blits ---------- */

// a w x h RGBA8 framebuffer filled from rgba (or left as is)
static GLuint blitSrc(GLuint *tex, GLenum fmt, int w, int h, const void *data, GLenum format, GLenum type)
{
    *tex = makeTex(fmt, w, h);
    if (data) glTextureSubImage2D(*tex, 0, 0, 0, w, h, format, type, data);
    return makeFbo(*tex, w, h);
}

// GL 4.6 core 18.3.1: NEAREST takes the source pixel under each destination pixel centre
GPU_TEST(gap_framebuffers, nearest_blits_take_the_source_pixel_under_each_destination_centre)
{
    GLubyte src[6 * 4], px[6 * 4];
    GLuint st, dt, sf, df;

    for (int i = 0; i < 6; i++)
    {
        src[i * 4] = (GLubyte)(10 * (i + 1));
        src[i * 4 + 1] = src[i * 4 + 2] = 0;
        src[i * 4 + 3] = 255;
    }
    sf = blitSrc(&st, GL_RGBA8, 6, 1, src, GL_RGBA, GL_UNSIGNED_BYTE);
    df = blitSrc(&dt, GL_RGBA8, 6, 1, NULL, 0, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sf);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, df);

    // 6 to 2: centres 0.5, 1.5 land on source 1.5, 4.5
    glBlitFramebuffer(0, 0, 6, 1, 0, 0, 2, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, df);
    glReadPixels(0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 20 && px[4] == 50, "6 to 2: %d,%d, want 20,50", px[0], px[4]);

    // mirrored 6 to 2
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sf);
    glBlitFramebuffer(6, 0, 0, 1, 0, 0, 2, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, df);
    glReadPixels(0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 50 && px[4] == 20, "mirrored 6 to 2: %d,%d, want 50,20", px[0], px[4]);

    // 2 to 6: each source pixel fills three
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sf);
    glBlitFramebuffer(0, 0, 2, 1, 0, 0, 6, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, df);
    glReadPixels(0, 0, 6, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 10 && px[4] == 10 && px[8] == 10 && px[12] == 20 && px[16] == 20 && px[20] == 20,
              "2 to 6: %d,%d,%d,%d,%d,%d", px[0], px[4], px[8], px[12], px[16], px[20]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &sf);
    glDeleteFramebuffers(1, &df);
    glDeleteTextures(1, &st);
    glDeleteTextures(1, &dt);
}

// GL 4.6 core 18.3.1: LINEAR interpolates and clamps to the edge of the source buffer
GPU_TEST(gap_framebuffers, linear_blits_interpolate_and_clamp_to_the_source_edge)
{
    static const GLubyte src[2 * 4] = { 0, 0, 0, 255, 255, 0, 0, 255 };
    static const int want[8] = { 0, 0, 32, 96, 159, 223, 255, 255 };
    GLubyte px[8 * 4];
    GLuint st, dt, sf, df;
    int bad = 0;

    sf = blitSrc(&st, GL_RGBA8, 2, 1, src, GL_RGBA, GL_UNSIGNED_BYTE);
    df = blitSrc(&dt, GL_RGBA8, 8, 1, NULL, 0, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sf);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, df);
    glBlitFramebuffer(0, 0, 2, 1, 0, 0, 8, 1, GL_COLOR_BUFFER_BIT, GL_LINEAR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, df);
    glReadPixels(0, 0, 8, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    for (int i = 0; i < 8; i++)
        bad += abs(px[i * 4] - want[i]) > 4;
    CHECK_MSG(bad == 0, "red ramp %d,%d,%d,%d,%d,%d,%d,%d, want 0,0,32,96,159,223,255,255",
              px[0], px[4], px[8], px[12], px[16], px[20], px[24], px[28]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &sf);
    glDeleteFramebuffers(1, &df);
    glDeleteTextures(1, &st);
    glDeleteTextures(1, &dt);
}

// GL 4.6 core 18.3.1: only pixels with a source inside the read buffer are written
GPU_TEST(gap_framebuffers, blits_reaching_past_either_framebuffer_write_only_pixels_with_a_source)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 }, blue[4] = { 0, 0, 1, 1 };
    GLuint st, dt, sf, df;

    if (!mgl_run_in_child("gap_framebuffers.blits_reaching_past_either_framebuffer_write_only_pixels_with_a_source",
                          mgl_metal_validation_env))
        return;

    sf = blitSrc(&st, GL_RGBA8, 4, 4, NULL, 0, 0);
    glClearBufferfv(GL_COLOR, 0, red);
    df = blitSrc(&dt, GL_RGBA8, 8, 8, NULL, 0, 0);
    glClearBufferfv(GL_COLOR, 0, blue);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sf);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, df);

    glBlitFramebuffer(-4, 0, 4, 4, 0, 0, 8, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);    // left half has no source
    glBlitFramebuffer(0, 2, 4, 6, 0, 4, 4, 8, GL_COLOR_BUFFER_BIT, GL_NEAREST);     // top half has no source
    glBlitFramebuffer(0, 0, 4, 4, 6, 6, 10, 10, GL_COLOR_BUFFER_BIT, GL_NEAREST);   // runs off the destination
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, df);
    checkUb("left of the source", 1, 1, 0, 0, 255, 255);
    checkUb("inside the source", 5, 1, 255, 0, 0, 255);
    checkUb("below the source top", 1, 5, 255, 0, 0, 255);
    checkUb("above the source top", 1, 7, 0, 0, 255, 255);
    checkUb("blit off the destination edge", 7, 7, 255, 0, 0, 255);
    checkUb("beside the blit off the edge", 5, 6, 0, 0, 255, 255);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &sf);
    glDeleteFramebuffers(1, &df);
    glDeleteTextures(1, &st);
    glDeleteTextures(1, &dt);
}

// GL 4.6 core 18.3.1: colour is converted to the destination format
GPU_TEST(gap_framebuffers, blits_convert_colour_to_the_destination_format)
{
    static const GLubyte rgba[4] = { 51, 102, 153, 204 };
    static const GLubyte r8 = 128;
    static const GLfloat over[4] = { 2.0f, -1.0f, 0.5f, 1.0f };
    static const float want32[4] = { 0.2f, 0.4f, 0.6f, 0.8f };
    GLuint t8, t32f, tR8, tOut, f8, f32f, fR8, fOut;

    f8 = blitSrc(&t8, GL_RGBA8, 4, 4, NULL, 0, 0);
    glClearTexImage(t8, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    fR8 = blitSrc(&tR8, GL_R8, 4, 4, NULL, 0, 0);
    glClearTexImage(tR8, 0, GL_RED, GL_UNSIGNED_BYTE, &r8);
    f32f = blitSrc(&t32f, GL_RGBA32F, 4, 4, NULL, 0, 0);
    fOut = blitSrc(&tOut, GL_RGBA8, 4, 4, NULL, 0, 0);

    glBlitNamedFramebuffer(f8, f32f, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, f32f);
    checkF("RGBA8 into RGBA32F", 1, 1, want32, 0.002f);

    glBlitNamedFramebuffer(fR8, fOut, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fOut);
    checkUb("R8 into RGBA8", 1, 1, 128, 0, 0, 255);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, f32f);
    glClearBufferfv(GL_COLOR, 0, over);
    glBlitNamedFramebuffer(f32f, fOut, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fOut);
    checkUb("RGBA32F outside 0..1 into RGBA8", 1, 1, 255, 0, 128, 255);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    {
        GLuint f[4] = { f8, f32f, fR8, fOut }, t[4] = { t8, t32f, tR8, tOut };
        glDeleteFramebuffers(4, f);
        glDeleteTextures(4, t);
    }
}

// GL 4.6 core 18.3.1: integer blits copy every bit, scaled or not
GPU_TEST(gap_framebuffers, integer_blits_keep_every_bit_when_scaled)
{
    static const GLuint us[2 * 4] = { 0xFFFFFFFFu, 0x80000001u, 16777217u, 0u, 1u, 2u, 3u, 0xFFFFFFFEu };
    static const GLint is[2 * 4] = { INT32_MIN, INT32_MAX, -16777217, 5, -1, 0, 1, 2 };
    static const GLubyte u8[2 * 4] = { 200, 1, 2, 255, 7, 8, 9, 10 };
    GLuint tU, tI, t8, dU, dI, fU, fI, f8, fdU, fdI;
    GLuint gotU[4 * 2 * 4];
    GLint gotI[4 * 2 * 4];
    int bad = 0;

    fU = blitSrc(&tU, GL_RGBA32UI, 2, 1, us, GL_RGBA_INTEGER, GL_UNSIGNED_INT);
    fI = blitSrc(&tI, GL_RGBA32I, 2, 1, is, GL_RGBA_INTEGER, GL_INT);
    f8 = blitSrc(&t8, GL_RGBA8UI, 2, 1, u8, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE);
    fdU = blitSrc(&dU, GL_RGBA32UI, 4, 2, NULL, 0, 0);
    fdI = blitSrc(&dI, GL_RGBA32I, 4, 2, NULL, 0, 0);

    glBlitNamedFramebuffer(fU, fdU, 0, 0, 2, 1, 0, 0, 4, 2, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fdU);
    glReadPixels(0, 0, 4, 2, GL_RGBA_INTEGER, GL_UNSIGNED_INT, gotU);
    for (int p = 0; p < 8; p++)
        for (int c = 0; c < 4; c++)
            bad += gotU[p * 4 + c] != us[((p % 4) / 2) * 4 + c];
    CHECK_MSG(bad == 0, "RGBA32UI 2x1 to 4x2: %d of 32 values wrong (first pixel %u,%u,%u,%u)", bad,
              gotU[0], gotU[1], gotU[2], gotU[3]);

    glBlitNamedFramebuffer(fI, fdI, 0, 0, 2, 1, 0, 0, 4, 2, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fdI);
    glReadPixels(0, 0, 4, 2, GL_RGBA_INTEGER, GL_INT, gotI);
    bad = 0;
    for (int p = 0; p < 8; p++)
        for (int c = 0; c < 4; c++)
            bad += gotI[p * 4 + c] != is[((p % 4) / 2) * 4 + c];
    CHECK_MSG(bad == 0, "RGBA32I 2x1 to 4x2: %d of 32 values wrong (first pixel %d,%d,%d,%d)", bad,
              gotI[0], gotI[1], gotI[2], gotI[3]);

    glBlitNamedFramebuffer(f8, fdU, 0, 0, 2, 1, 0, 0, 2, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fdU);
    glReadPixels(0, 0, 2, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, gotU);
    bad = 0;
    for (int i = 0; i < 8; i++)
        bad += gotU[i] != u8[i];
    CHECK_MSG(bad == 0, "RGBA8UI into RGBA32UI: %u,%u,%u,%u, want 200,1,2,255", gotU[0], gotU[1], gotU[2], gotU[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    {
        GLuint f[5] = { fU, fI, f8, fdU, fdI }, t[5] = { tU, tI, t8, dU, dI };
        glDeleteFramebuffers(5, f);
        glDeleteTextures(5, t);
    }
}

static GLuint depthFbo(GLuint tex, GLenum att)
{
    GLuint fbo;

    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, att, tex, 0);
    return fbo;
}

// GL 4.6 core 18.3.1: depth and stencil blits scale with NEAREST; formats must match
GPU_TEST(gap_framebuffers, depth_and_stencil_blits_scale_and_need_matching_formats)
{
    static const GLfloat depths[2] = { 0.25f, 0.75f };
    static const GLuint ds[2] = { (0x400000u << 8) | 3u, (0xC00000u << 8) | 9u };
    GLuint sD, dD, sS, dS, d24, ds32;
    GLuint fsD, fdD, fsS, fdS, fd24, fds32;
    GLfloat gotD[8];
    GLubyte gotS[8];
    int bad = 0;

    sD = makeTex(GL_DEPTH_COMPONENT32F, 2, 1);
    glTextureSubImage2D(sD, 0, 0, 0, 2, 1, GL_DEPTH_COMPONENT, GL_FLOAT, depths);
    dD = makeTex(GL_DEPTH_COMPONENT32F, 4, 2);
    sS = makeTex(GL_DEPTH24_STENCIL8, 2, 1);
    glTextureSubImage2D(sS, 0, 0, 0, 2, 1, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, ds);
    dS = makeTex(GL_DEPTH24_STENCIL8, 4, 2);
    d24 = makeTex(GL_DEPTH_COMPONENT24, 4, 2);
    ds32 = makeTex(GL_DEPTH32F_STENCIL8, 4, 2);

    fsD = depthFbo(sD, GL_DEPTH_ATTACHMENT);
    fdD = depthFbo(dD, GL_DEPTH_ATTACHMENT);
    fsS = depthFbo(sS, GL_DEPTH_STENCIL_ATTACHMENT);
    fdS = depthFbo(dS, GL_DEPTH_STENCIL_ATTACHMENT);
    fd24 = depthFbo(d24, GL_DEPTH_ATTACHMENT);
    fds32 = depthFbo(ds32, GL_DEPTH_STENCIL_ATTACHMENT);

    glBindFramebuffer(GL_FRAMEBUFFER, fdS);
    glClearBufferfi(GL_DEPTH_STENCIL, 0, 1.0f, 0);

    glBlitNamedFramebuffer(fsD, fdD, 0, 0, 2, 1, 0, 0, 4, 2, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBlitNamedFramebuffer(fsS, fdS, 0, 0, 2, 1, 0, 0, 4, 2, GL_STENCIL_BUFFER_BIT, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fdD);
    glReadPixels(0, 0, 4, 2, GL_DEPTH_COMPONENT, GL_FLOAT, gotD);
    for (int p = 0; p < 8; p++)
        bad += fabsf(gotD[p] - depths[(p % 4) / 2]) > 1e-6f;
    CHECK_MSG(bad == 0, "depth 2x1 to 4x2: row %g,%g,%g,%g", gotD[0], gotD[1], gotD[2], gotD[3]);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fdS);
    glReadPixels(0, 0, 4, 2, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, gotS);
    bad = 0;
    for (int p = 0; p < 8; p++)
        bad += gotS[p] != ((p % 4) < 2 ? 3 : 9);
    CHECK_MSG(bad == 0, "stencil 2x1 to 4x2: row %d,%d,%d,%d", gotS[0], gotS[1], gotS[2], gotS[3]);
    glReadPixels(0, 0, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, gotD);
    CHECK_MSG(gotD[0] == 1.0f, "a stencil-only blit changed depth to %g", gotD[0]);

    EXPECT_ERR(glBlitNamedFramebuffer(fsD, fd24, 0, 0, 2, 1, 0, 0, 2, 1, GL_DEPTH_BUFFER_BIT, GL_NEAREST),
               GL_INVALID_OPERATION);
    EXPECT_ERR(glBlitNamedFramebuffer(fsS, fds32, 0, 0, 2, 1, 0, 0, 2, 1, GL_STENCIL_BUFFER_BIT, GL_NEAREST),
               GL_INVALID_OPERATION);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    {
        GLuint f[6] = { fsD, fdD, fsS, fdS, fd24, fds32 }, t[6] = { sD, dD, sS, dS, d24, ds32 };
        glDeleteFramebuffers(6, f);
        glDeleteTextures(6, t);
    }
}

// GL 4.6 core 18.3.1: a single-sampled source is copied into every destination sample
GPU_TEST(gap_framebuffers, a_blit_into_a_multisampled_buffer_fills_every_sample)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 }, green[4] = { 0, 1, 0, 1 };
    GLuint st, dt, ms, sf, df, mf;

    sf = blitSrc(&st, GL_RGBA8, 4, 4, NULL, 0, 0);
    glClearBufferfv(GL_COLOR, 0, green);
    df = blitSrc(&dt, GL_RGBA8, 4, 4, NULL, 0, 0);
    glCreateRenderbuffers(1, &ms);
    glNamedRenderbufferStorageMultisample(ms, 4, GL_RGBA8, 4, 4);
    glCreateFramebuffers(1, &mf);
    glNamedFramebufferRenderbuffer(mf, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, ms);
    glClearNamedFramebufferfv(mf, GL_COLOR, 0, red);

    glBlitNamedFramebuffer(sf, mf, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBlitNamedFramebuffer(mf, df, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, df);
    checkUb("resolved after a blit into every sample", 1, 1, 0, 255, 0, 255);
    checkUb("resolved after a blit into every sample", 3, 3, 0, 255, 0, 255);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &sf);
    glDeleteFramebuffers(1, &df);
    glDeleteFramebuffers(1, &mf);
    glDeleteTextures(1, &st);
    glDeleteTextures(1, &dt);
    glDeleteRenderbuffers(1, &ms);
}

// GL 4.6 core 18.3.1: read and draw framebuffers may be one object with different buffers
GPU_TEST(gap_framebuffers, a_blit_copies_between_two_attachments_of_one_framebuffer)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 }, blue[4] = { 0, 0, 1, 1 };
    static const GLenum both[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    GLuint tex[2], fbo;

    tex[0] = makeTex(GL_RGBA8, 4, 4);
    tex[1] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(tex[0], 4, 4);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, tex[1], 0);
    glDrawBuffers(2, both);
    glClearBufferfv(GL_COLOR, 0, red);
    glClearBufferfv(GL_COLOR, 1, blue);

    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glDrawBuffer(GL_COLOR_ATTACHMENT1);
    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glReadBuffer(GL_COLOR_ATTACHMENT1);
    checkUb("attachment 1 after the blit", 2, 2, 255, 0, 0, 255);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    checkUb("attachment 0 after the blit", 2, 2, 255, 0, 0, 255);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
}

// GL 4.6 core 18.3.1: only pixel ownership, scissor and sRGB affect a blit
GPU_TEST(gap_framebuffers, blits_ignore_blending_logic_ops_and_depth_and_stencil_tests)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 }, green[4] = { 0, 1, 0, 1 };
    GLuint st, dt, ds, sf, df;

    sf = blitSrc(&st, GL_RGBA8, 4, 4, NULL, 0, 0);
    glClearBufferfv(GL_COLOR, 0, green);
    df = blitSrc(&dt, GL_RGBA8, 4, 4, NULL, 0, 0);
    ds = makeRb(GL_DEPTH24_STENCIL8, 4, 4);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ds);
    glClearBufferfv(GL_COLOR, 0, red);
    glClearBufferfi(GL_DEPTH_STENCIL, 0, 0.0f, 0);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_XOR);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_NEVER);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_NEVER, 0, 0xFF);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, sf);
    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glDisable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_COPY);
    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0, 0xFFFFFFFF);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, df);
    checkUb("blit with blending, logic op and failing tests on", 1, 1, 0, 255, 0, 255);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &sf);
    glDeleteFramebuffers(1, &df);
    glDeleteTextures(1, &st);
    glDeleteTextures(1, &dt);
    glDeleteRenderbuffers(1, &ds);
}
