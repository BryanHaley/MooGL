/*
 * test_spec_core_framebuffers.c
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
 * Rules from chapters 9, 17 and 18 of the GL 4.6 core spec that other tests
 * do not already check: framebuffer and renderbuffer objects, attachment
 * queries and completeness, the depth and stencil tests, blend equations,
 * sRGB and logic ops, draw and read buffer selection, clears, ReadPixels
 * conversion and packing, blits and CopyImageSubData.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "mgl_test.h"
#include "harness.h"

#define NEVER_MADE 50000u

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

static int kitInit(Kit *k)
{
    char log[512];

    memset(k, 0, sizeof *k);
    k->prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(k->prog != 0, "program: %s", log);
    if (!k->prog) return 0;

    k->vao = mgl_fullscreen_quad(&k->vbo);
    k->color = glGetUniformLocation(k->prog, "c");
    k->z = glGetUniformLocation(k->prog, "z");
    glUseProgram(k->prog);
    return 1;
}

static void kitDraw(const Kit *k, float r, float g, float b, float a, float z)
{
    glUniform4f(k->color, r, g, b, a);
    glUniform1f(k->z, z);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

static void kitFree(Kit *k)
{
    glUseProgram(0);
    glBindVertexArray(0);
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

// tex at colour attachment 0, bound to GL_FRAMEBUFFER
static GLuint makeFbo(GLuint tex, int w, int h)
{
    GLuint fbo;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0);
    glViewport(0, 0, w, h);
    return fbo;
}

static void checkUb(const char *what, int x, int y, int r, int g, int b, int a)
{
    GLubyte px[4] = { 0 };

    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(abs(px[0] - r) <= 3 && abs(px[1] - g) <= 3 && abs(px[2] - b) <= 3 && abs(px[3] - a) <= 3,
              "%s: (%d,%d) is %d,%d,%d,%d, want %d,%d,%d,%d", what, x, y,
              px[0], px[1], px[2], px[3], r, g, b, a);
}

static void checkF(const char *what, int x, int y, float r, float g, float b, float a, float tol)
{
    GLfloat px[4] = { 0 };

    glReadPixels(x, y, 1, 1, GL_RGBA, GL_FLOAT, px);
    CHECK_MSG(fabsf(px[0] - r) <= tol && fabsf(px[1] - g) <= tol && fabsf(px[2] - b) <= tol &&
              fabsf(px[3] - a) <= tol,
              "%s: (%d,%d) is %g,%g,%g,%g, want %g,%g,%g,%g", what, x, y,
              px[0], px[1], px[2], px[3], r, g, b, a);
}

static GLint attachParam(GLenum attachment, GLenum pname)
{
    GLint v = -1;

    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, attachment, pname, &v);
    return v;
}

// Deletes what a GL that wrongly accepts NEVER_MADE may have made of it.
static void dropNeverMade(void)
{
    for (GLuint i = 0; i < 16; i++)
    {
        GLuint name = NEVER_MADE + i;

        glDeleteFramebuffers(1, &name);
        glDeleteRenderbuffers(1, &name);
    }
    mgl_drain_errors();
}

static float srgbEncode(float c)
{
    return c < 0.0031308f ? 12.92f * c : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

/* ---------- 9.2 framebuffer objects ---------- */

GPU_TEST(spec_core_framebuffers, framebuffer_names_become_objects_when_first_bound)
{
    GLuint fbo[2];
    GLint v = -1;

    glGenFramebuffers(2, fbo);
    CHECK(!glIsFramebuffer(fbo[0]));

    glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
    CHECK(glIsFramebuffer(fbo[0]));
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &v);
    CHECK_EQ_INT(v, fbo[0]);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &v);
    CHECK_EQ_INT(v, fbo[0]);

    // deleting a framebuffer bound only for reading resets only that binding
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[1]);
    glDeleteFramebuffers(1, &fbo[1]);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &v);
    CHECK_EQ_INT(v, fbo[0]);
    CHECK(!glIsFramebuffer(fbo[1]));

    EXPECT_ERR(glBindFramebuffer(GL_FRAMEBUFFER, fbo[1]), GL_INVALID_OPERATION);
    EXPECT_ERR(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, NEVER_MADE + 0), GL_INVALID_OPERATION);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &v);
    CHECK_EQ_INT(v, fbo[0]);
    CHECK(!glIsFramebuffer(0));

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo[0]);
    dropNeverMade();
}

// GL 4.6 core 9.2.1, 9.2.3
GPU_TEST(spec_core_framebuffers, default_framebuffer_has_no_default_size_parameters)
{
    GLuint fbo;
    GLint v = -1, most = 0;
    GLboolean dbl = GL_FALSE;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    EXPECT_ERR(glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, 16), GL_INVALID_OPERATION);
    EXPECT_ERR(glGetFramebufferParameteriv(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, &v), GL_INVALID_OPERATION);
    EXPECT_ERR(glGetNamedFramebufferParameteriv(0, GL_FRAMEBUFFER_DEFAULT_HEIGHT, &v), GL_INVALID_OPERATION);
    EXPECT_ERR(glGetFramebufferParameteriv(GL_FRAMEBUFFER, GL_SAMPLES, &v), GL_NO_ERROR);

    glGetBooleanv(GL_DOUBLEBUFFER, &dbl);
    EXPECT_ERR(glGetNamedFramebufferParameteriv(0, GL_DOUBLEBUFFER, &v), GL_NO_ERROR);
    CHECK_EQ_INT(v != 0, dbl != 0);

    EXPECT_ERR(glNamedFramebufferParameteri(NEVER_MADE + 1, GL_FRAMEBUFFER_DEFAULT_WIDTH, 4), GL_INVALID_OPERATION);
    EXPECT_ERR(glGetNamedFramebufferParameteriv(NEVER_MADE + 1, GL_SAMPLES, &v), GL_INVALID_OPERATION);

    glCreateFramebuffers(1, &fbo);
    glGetNamedFramebufferParameteriv(fbo, GL_FRAMEBUFFER_DEFAULT_WIDTH, &v);
    CHECK_EQ_INT(v, 0);
    glGetNamedFramebufferParameteriv(fbo, GL_FRAMEBUFFER_DEFAULT_FIXED_SAMPLE_LOCATIONS, &v);
    CHECK_EQ_INT(v, 0);
    EXPECT_ERR(glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_WIDTH, -1), GL_INVALID_VALUE);
    glGetIntegerv(GL_MAX_FRAMEBUFFER_LAYERS, &most);
    EXPECT_ERR(glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_LAYERS, most + 1), GL_INVALID_VALUE);
    EXPECT_ERR(glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_FIXED_SAMPLE_LOCATIONS, 1), GL_NO_ERROR);
    glGetNamedFramebufferParameteriv(fbo, GL_FRAMEBUFFER_DEFAULT_FIXED_SAMPLE_LOCATIONS, &v);
    CHECK_EQ_INT(v, 1);
    glDeleteFramebuffers(1, &fbo);
    dropNeverMade();
}

// GL 4.6 core 9.2: with no attachments, rendering is limited to the default size
GPU_TEST(spec_core_framebuffers, framebuffer_without_attachments_draws_only_its_default_size)
{
    Kit k;
    GLuint fbo, q;
    GLuint passed = 0;

    if (!kitInit(&k)) return;

    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_WIDTH, 5);
    glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_HEIGHT, 3);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    glViewport(0, 0, 16, 16);
    glGenQueries(1, &q);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    kitDraw(&k, 1, 1, 1, 1, 0);
    glEndQuery(GL_SAMPLES_PASSED);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &passed);
    CHECK_EQ_UINT(passed, 5 * 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteQueries(1, &q);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    kitFree(&k);
}

/* ---------- 9.2.3 attachment queries ---------- */

GPU_TEST(spec_core_framebuffers, empty_attachment_point_reports_none_and_refuses_other_queries)
{
    GLuint fbo;
    GLint v = -1;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT1, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE), GL_NONE);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT1, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME), 0);
    CHECK_EQ_INT(attachParam(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE), GL_NONE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    EXPECT_ERR(glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1,
                                                     GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL, &v),
               GL_INVALID_OPERATION);
    EXPECT_ERR(glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1,
                                                     GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE, &v),
               GL_INVALID_OPERATION);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
}

GPU_TEST(spec_core_framebuffers, attachment_queries_report_bit_sizes_component_type_and_encoding)
{
    static const GLenum fmt[5] = { GL_RGBA8, GL_SRGB8_ALPHA8, GL_RG32F, GL_R16I, GL_RGBA8_SNORM };
    GLuint tex[5], depth, stencil, fbo;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    for (int i = 0; i < 5; i++)
    {
        tex[i] = makeTex(fmt[i], 4, 4);
        glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, tex[i], 0);
    }

    depth = makeTex(GL_DEPTH_COMPONENT32F, 4, 4);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depth, 0);
    glCreateRenderbuffers(1, &stencil);
    glNamedRenderbufferStorage(stencil, GL_STENCIL_INDEX8, 4, 4);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, stencil);

    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE), 8);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_ALPHA_SIZE), 8);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE), 0);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE), GL_UNSIGNED_NORMALIZED);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING), GL_LINEAR);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT1, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING), GL_SRGB);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT2, GL_FRAMEBUFFER_ATTACHMENT_GREEN_SIZE), 32);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT2, GL_FRAMEBUFFER_ATTACHMENT_BLUE_SIZE), 0);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT2, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE), GL_FLOAT);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT3, GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE), 16);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT3, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE), GL_INT);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT4, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE), GL_SIGNED_NORMALIZED);
    CHECK_EQ_INT(attachParam(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE), 32);
    CHECK_EQ_INT(attachParam(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE), 0);
    CHECK_EQ_INT(attachParam(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE), GL_FLOAT);
    CHECK_EQ_INT(attachParam(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING), GL_LINEAR);
    CHECK_EQ_INT(attachParam(GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE), 8);
    CHECK_EQ_INT(attachParam(GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(5, tex);
    glDeleteTextures(1, &depth);
    glDeleteRenderbuffers(1, &stencil);
}

// GL 4.6 core 9.2.3, 9.2.8.1
GPU_TEST(spec_core_framebuffers, texture_attachments_report_their_face_layer_and_layering)
{
    GLuint cube, arr, fbo;

    glGenTextures(1, &cube);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, 1, GL_RGBA8, 4, 4);
    glGenTextures(1, &arr);
    glBindTexture(GL_TEXTURE_2D_ARRAY, arr);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 2, GL_RGBA8, 4, 4, 3);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_Y, cube, 0);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_CUBE_MAP_FACE),
                 GL_TEXTURE_CUBE_MAP_POSITIVE_Y);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_LAYERED), GL_FALSE);

    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, arr, 1, 2);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER), 2);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL), 1);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_LAYERED), GL_FALSE);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_CUBE_MAP_FACE), 0);

    // a whole level is layered and reports layer zero
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, arr, 0);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_LAYERED), GL_TRUE);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER), 0);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL), 0);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, cube, 0);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_LAYERED), GL_TRUE);

    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, 0, 0);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE), GL_NONE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &cube);
    glDeleteTextures(1, &arr);
}

// GL 4.6 core 9.2.7, 9.2.8.1
GPU_TEST(spec_core_framebuffers, depth_stencil_attachment_point_sets_both_depth_and_stencil)
{
    GLuint rb, tex, fbo;

    glCreateRenderbuffers(1, &rb);
    glNamedRenderbufferStorage(rb, GL_DEPTH24_STENCIL8, 4, 4);
    tex = makeTex(GL_DEPTH32F_STENCIL8, 4, 4);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb);
    CHECK_EQ_INT(attachParam(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE), GL_RENDERBUFFER);
    CHECK_EQ_INT(attachParam(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME), rb);
    CHECK_EQ_INT(attachParam(GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME), rb);
    CHECK_EQ_INT(attachParam(GL_DEPTH_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME), rb);

    glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, tex, 0);
    CHECK_EQ_INT(attachParam(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME), tex);
    CHECK_EQ_INT(attachParam(GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE), GL_TEXTURE);
    CHECK_EQ_INT(attachParam(GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME), tex);

    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
    CHECK_EQ_INT(attachParam(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE), GL_NONE);
    CHECK_EQ_INT(attachParam(GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE), GL_NONE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
    glDeleteTextures(1, &tex);
}

/* ---------- 9.2.4 - 9.2.6 renderbuffers ---------- */

GPU_TEST(spec_core_framebuffers, renderbuffer_binding_storage_and_query_rules)
{
    GLuint rb;
    GLint v = -1, most = 0, counts = 0, want = 0;
    GLint samples[16] = { 0 };

    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    EXPECT_ERR(glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &v), GL_INVALID_OPERATION);
    EXPECT_ERR(glBindRenderbuffer(GL_RENDERBUFFER, NEVER_MADE + 2), GL_INVALID_OPERATION);
    EXPECT_ERR(glBindRenderbuffer(GL_TEXTURE_2D, 0), GL_INVALID_ENUM);
    EXPECT_ERR(glGetNamedRenderbufferParameteriv(NEVER_MADE + 2, GL_RENDERBUFFER_WIDTH, &v), GL_INVALID_OPERATION);

    glGenRenderbuffers(1, &rb);
    CHECK(!glIsRenderbuffer(rb));
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    CHECK(glIsRenderbuffer(rb));

    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &most);
    EXPECT_ERR(glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, most + 1, 4), GL_INVALID_VALUE);
    EXPECT_ERR(glRenderbufferStorageMultisample(GL_RENDERBUFFER, -1, GL_RGBA8, 4, 4), GL_INVALID_VALUE);

    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_RED_SIZE, &v);
    CHECK_EQ_INT(v, 8);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_ALPHA_SIZE, &v);
    CHECK_EQ_INT(v, 8);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_DEPTH_SIZE, &v);
    CHECK_EQ_INT(v, 0);

    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 4, 4);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_DEPTH_SIZE, &v);
    CHECK(v >= 24);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_STENCIL_SIZE, &v);
    CHECK_EQ_INT(v, 8);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_RED_SIZE, &v);
    CHECK_EQ_INT(v, 0);

    // asking for 3 samples gives the smallest supported count of at least 3
    glGetInternalformativ(GL_RENDERBUFFER, GL_RGBA8, GL_NUM_SAMPLE_COUNTS, 1, &counts);
    if (counts > 16) counts = 16;
    glGetInternalformativ(GL_RENDERBUFFER, GL_RGBA8, GL_SAMPLES, counts, samples);
    for (int i = 0; i < counts; i++)
        if (samples[i] >= 3 && (!want || samples[i] < want))
            want = samples[i];

    if (want)
    {
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, 3, GL_RGBA8, 4, 4);
        glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_SAMPLES, &v);
        CHECK_EQ_INT(v, want);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glDeleteRenderbuffers(1, &rb);
    dropNeverMade();
}

/* ---------- 9.2.7, 9.2.8 attaching ---------- */

GPU_TEST(spec_core_framebuffers, attaching_errors_leave_the_attachment_unchanged)
{
    GLuint tex, rect, arr, buf, buftex, rb, fbo;
    GLint layers = 0;

    tex = makeTex(GL_RGBA8, 4, 4);
    glCreateTextures(GL_TEXTURE_RECTANGLE, 1, &rect);
    glTextureStorage2D(rect, 1, GL_RGBA8, 4, 4);
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &arr);
    glTextureStorage3D(arr, 1, GL_RGBA8, 4, 4, 2);
    glCreateBuffers(1, &buf);
    glNamedBufferData(buf, 64, NULL, GL_STATIC_DRAW);
    glCreateTextures(GL_TEXTURE_BUFFER, 1, &buftex);
    glTextureBuffer(buftex, GL_RGBA8, buf);
    glCreateRenderbuffers(1, &rb);
    glNamedRenderbufferStorage(rb, GL_RGBA8, 4, 4);

    // nothing attaches to the default framebuffer
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    EXPECT_ERR(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0), GL_INVALID_OPERATION);
    EXPECT_ERR(glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0), GL_INVALID_OPERATION);
    EXPECT_ERR(glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb), GL_INVALID_OPERATION);

    fbo = makeFbo(tex, 4, 4);
    EXPECT_ERR(glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, NEVER_MADE + 3),
               GL_INVALID_OPERATION);
    EXPECT_ERR(glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, buftex, 0), GL_INVALID_OPERATION);
    EXPECT_ERR(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X, tex, 0),
               GL_INVALID_OPERATION);
    EXPECT_ERR(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_3D, tex, 0),
               GL_INVALID_OPERATION);
    // an immutable texture has only the levels it was made with
    EXPECT_ERR(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 1), GL_INVALID_VALUE);
    EXPECT_ERR(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, rect, 1),
               GL_INVALID_VALUE);
    EXPECT_ERR(glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 20), GL_INVALID_VALUE);
    EXPECT_ERR(glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, arr, 0, -1), GL_INVALID_VALUE);
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &layers);
    EXPECT_ERR(glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, arr, 0, layers), GL_INVALID_VALUE);

    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE), GL_TEXTURE);
    CHECK_EQ_INT(attachParam(GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME), tex);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    glDeleteTextures(1, &rect);
    glDeleteTextures(1, &arr);
    glDeleteTextures(1, &buftex);
    glDeleteBuffers(1, &buf);
    glDeleteRenderbuffers(1, &rb);
    dropNeverMade();
}

/* ---------- 9.4 completeness ---------- */

GPU_TEST(spec_core_framebuffers, default_framebuffer_is_complete_and_named_status_checks_its_arguments)
{
    GLuint fbo;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(0, GL_READ_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(NEVER_MADE + 4, GL_FRAMEBUFFER), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glCreateFramebuffers(1, &fbo);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_TEXTURE_2D), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER), GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT);
    glDeleteFramebuffers(1, &fbo);
    dropNeverMade();
}

// GL 4.6 core 9.4.1, 9.2.8.1
GPU_TEST(spec_core_framebuffers, attachments_of_the_wrong_kind_of_format_are_incomplete)
{
    GLuint color, rgtc, d24, s8, fbo;

    color = makeTex(GL_RGBA8, 4, 4);
    rgtc = makeTex(GL_COMPRESSED_RED_RGTC1, 4, 4);
    d24 = makeTex(GL_DEPTH_COMPONENT24, 4, 4);
    glCreateRenderbuffers(1, &s8);
    glNamedRenderbufferStorage(s8, GL_STENCIL_INDEX8, 4, 4);
    glCreateFramebuffers(1, &fbo);

    glNamedFramebufferTexture(fbo, GL_STENCIL_ATTACHMENT, color, 0);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER), GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT);
    glNamedFramebufferTexture(fbo, GL_STENCIL_ATTACHMENT, 0, 0);

    glNamedFramebufferRenderbuffer(fbo, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s8);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER), GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT);
    glNamedFramebufferRenderbuffer(fbo, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);

    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, rgtc, 0);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER), GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, color, 0);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    // a depth-only image in the depth-stencil point leaves the stencil half incomplete
    glNamedFramebufferTexture(fbo, GL_DEPTH_STENCIL_ATTACHMENT, d24, 0);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER), GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &color);
    glDeleteTextures(1, &rgtc);
    glDeleteTextures(1, &d24);
    glDeleteRenderbuffers(1, &s8);
}

// GL 4.6 core 9.4.4
GPU_TEST(spec_core_framebuffers, incomplete_framebuffer_refuses_draws_reads_copies_and_blits)
{
    Kit k;
    GLuint arr, fbo, dst, dstFbo, copy;
    GLubyte px[4];

    if (!kitInit(&k)) return;

    dst = makeTex(GL_RGBA8, 4, 4);
    dstFbo = makeFbo(dst, 4, 4);
    copy = makeTex(GL_RGBA8, 4, 4);

    // a layer past the end of the array is an incomplete attachment
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &arr);
    glTextureStorage3D(arr, 1, GL_RGBA8, 4, 4, 2);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, arr, 0, 3);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT);

    glEnable(GL_RASTERIZER_DISCARD);
    kitDraw(&k, 1, 1, 1, 1, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_FRAMEBUFFER_OPERATION);
    glDisable(GL_RASTERIZER_DISCARD);

    EXPECT_ERR(glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px), GL_INVALID_FRAMEBUFFER_OPERATION);
    glBindTexture(GL_TEXTURE_2D, copy);
    EXPECT_ERR(glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 1, 1), GL_INVALID_FRAMEBUFFER_OPERATION);
    glBindTexture(GL_TEXTURE_2D, 0);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFbo);
    EXPECT_ERR(glBlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST),
               GL_INVALID_FRAMEBUFFER_OPERATION);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteFramebuffers(1, &dstFbo);
    glDeleteTextures(1, &arr);
    glDeleteTextures(1, &dst);
    glDeleteTextures(1, &copy);
    kitFree(&k);
}

/* ---------- 9.8 layered framebuffers ---------- */

// GL 4.6 core 9.8, 18.3.1
GPU_TEST(spec_core_framebuffers, reads_and_blits_from_a_layered_framebuffer_use_layer_zero)
{
    static GLubyte layers[2][4 * 4 * 4];
    GLuint arr, fbo, dst, dstFbo;

    for (int i = 0; i < 16; i++)
    {
        layers[0][i * 4 + 0] = 255; layers[0][i * 4 + 1] = 0;   layers[0][i * 4 + 2] = 0; layers[0][i * 4 + 3] = 255;
        layers[1][i * 4 + 0] = 0;   layers[1][i * 4 + 1] = 255; layers[1][i * 4 + 2] = 0; layers[1][i * 4 + 3] = 255;
    }

    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &arr);
    glTextureStorage3D(arr, 1, GL_RGBA8, 4, 4, 2);
    glTextureSubImage3D(arr, 0, 0, 0, 0, 4, 4, 2, GL_RGBA, GL_UNSIGNED_BYTE, layers);

    dst = makeTex(GL_RGBA8, 4, 4);
    dstFbo = makeFbo(dst, 4, 4);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, arr, 0);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    checkUb("read from the layered framebuffer", 1, 1, 255, 0, 0, 255);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFbo);
    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFbo);
    checkUb("blit out of the layered framebuffer", 2, 2, 255, 0, 0, 255);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteFramebuffers(1, &dstFbo);
    glDeleteTextures(1, &arr);
    glDeleteTextures(1, &dst);
}

/* ---------- 17.3.3, 17.3.4 stencil and depth tests ---------- */

GPU_TEST(spec_core_framebuffers, stencil_mask_applies_to_both_reference_and_stored_value)
{
    MGLTestTarget t;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 1)) { kitFree(&k); SKIP("no target"); }

    glClearColor(0, 0, 0, 1);
    glClearStencil(0x35);
    glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glEnable(GL_STENCIL_TEST);

    // 0x05 == 0x35 only in the low four bits
    glStencilFunc(GL_EQUAL, 0x05, 0x0F);
    kitDraw(&k, 0, 1, 0, 1, 0);
    glStencilFunc(GL_EQUAL, 0x05, 0xFF);
    kitDraw(&k, 1, 0, 0, 1, 0);
    checkUb("masked EQUAL", 4, 4, 0, 255, 0, 255);

    // 0x16 > 0x35 only once both are masked down to 6 > 5
    glStencilFunc(GL_GREATER, 0x16, 0x0F);
    kitDraw(&k, 0, 0, 1, 1, 0);
    checkUb("masked GREATER", 4, 4, 0, 0, 255, 255);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0, 0xFFFFFFFFu);
    glClearStencil(0);
    glClearColor(0, 0, 0, 0);
    mgl_target_destroy(&t);
    kitFree(&k);
}

// GL 4.6 core 17.3.4: with the depth test off the stencil op is the depth-pass one
GPU_TEST(spec_core_framebuffers, disabled_depth_test_counts_as_passed_for_stencil_and_writes_no_depth)
{
    MGLTestTarget t;
    Kit k;
    GLubyte s = 0;
    GLfloat d = 0;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 1)) { kitFree(&k); SKIP("no target"); }

    glClearDepth(0.75);
    glClearStencil(3);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 7, 0xFF);
    glStencilOp(GL_KEEP, GL_ZERO, GL_REPLACE);
    kitDraw(&k, 1, 1, 1, 1, -0.5f);

    glReadPixels(4, 4, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
    CHECK_EQ_INT(s, 7);
    glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
    CHECK_NEAR(d, 0.75, 0.001);

    // a failed depth test takes the dpfail op
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_NEVER);
    glStencilOp(GL_KEEP, GL_INCR, GL_ZERO);
    kitDraw(&k, 1, 1, 1, 1, -0.5f);
    glReadPixels(4, 4, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
    CHECK_EQ_INT(s, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0, 0xFFFFFFFFu);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glClearDepth(1.0);
    glClearStencil(0);
    mgl_target_destroy(&t);
    kitFree(&k);
}

// an RGBA8 target with a 32-bit float depth texture, bound
static GLuint depthTarget(int w, int h, GLuint *color, GLuint *depth)
{
    GLuint fbo;

    *color = makeTex(GL_RGBA8, w, h);
    *depth = makeTex(GL_DEPTH_COMPONENT32F, w, h);
    fbo = makeFbo(*color, w, h);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, *depth, 0);
    return fbo;
}

GPU_TEST(spec_core_framebuffers, each_depth_function_compares_incoming_to_stored_depth)
{
    static const GLenum funcs[8] = { GL_NEVER, GL_LESS, GL_EQUAL, GL_LEQUAL,
                                     GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS };
    // incoming 0.5 against stored 0.5, then incoming 0.25
    static const int passEqual[8] = { 0, 0, 1, 1, 0, 0, 1, 1 };
    static const int passLess[8]  = { 0, 1, 0, 1, 0, 1, 0, 1 };
    Kit k;
    GLuint color, depth, fbo;

    if (!kitInit(&k)) return;
    fbo = depthTarget(16, 4, &color, &depth);

    glClearColor(0, 0, 0, 1);
    glClearDepth(0.5);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_SCISSOR_TEST);

    for (int f = 0; f < 8; f++)
    {
        glDepthFunc(funcs[f]);
        glScissor(f * 2, 0, 2, 2);
        kitDraw(&k, 1, 1, 1, 1, 0.0f);
        glScissor(f * 2, 2, 2, 2);
        kitDraw(&k, 1, 1, 1, 1, -0.5f);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int f = 0; f < 8; f++)
    {
        GLubyte a[4], b[4];

        glReadPixels(f * 2, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, a);
        glReadPixels(f * 2, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, b);
        CHECK_MSG((a[0] == 255) == passEqual[f], "depth func 0x%x with equal depth: drew %d", funcs[f], a[0]);
        CHECK_MSG((b[0] == 255) == passLess[f], "depth func 0x%x with nearer depth: drew %d", funcs[f], b[0]);
    }

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glClearDepth(1.0);
    glClearColor(0, 0, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &color);
    glDeleteTextures(1, &depth);
    kitFree(&k);
}

// GL 4.6 core 17.3.4, 13.7
GPU_TEST(spec_core_framebuffers, depth_clamp_clamps_fragment_depth_to_the_depth_range)
{
    Kit k;
    GLuint color, depth, fbo;
    GLfloat d = 0;

    if (!kitInit(&k)) return;
    fbo = depthTarget(8, 8, &color, &depth);

    glDepthRange(0.25, 0.75);
    glClearColor(0, 0, 0, 1);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);

    kitDraw(&k, 1, 0, 0, 1, 1.5f);
    checkUb("past the far plane without clamping", 4, 4, 0, 0, 0, 255);

    glEnable(GL_DEPTH_CLAMP);
    kitDraw(&k, 0, 1, 0, 1, 1.5f);
    checkUb("past the far plane with clamping", 4, 4, 0, 255, 0, 255);
    glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
    CHECK_NEAR(d, 0.75, 0.0001);

    kitDraw(&k, 0, 0, 1, 1, -3.0f);
    glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
    CHECK_NEAR(d, 0.25, 0.0001);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_DEPTH_CLAMP);
    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthRange(0.0, 1.0);
    glClearColor(0, 0, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &color);
    glDeleteTextures(1, &depth);
    kitFree(&k);
}

// GL 4.6 core 17.3.3, 17.3.4
GPU_TEST(spec_core_framebuffers, depth_and_stencil_tests_pass_without_depth_or_stencil_buffers)
{
    MGLTestTarget t;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 0)) { kitFree(&k); SKIP("no target"); }

    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_NEVER);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_NEVER, 0, 0xFF);
    kitDraw(&k, 0, 1, 0, 1, 0);
    checkUb("colour-only target", 4, 4, 0, 255, 0, 255);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0, 0xFFFFFFFFu);
    glClearColor(0, 0, 0, 0);
    mgl_target_destroy(&t);
    kitFree(&k);
}

/* ---------- 17.3.6 blending ---------- */

GPU_TEST(spec_core_framebuffers, blend_equations_subtract_reverse_min_and_max)
{
    static const GLfloat dst[4] = { 0.2f, 0.1f, 0.6f, 0.2f };
    static const GLenum rgb[5]   = { GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN, GL_MAX, GL_MIN };
    static const GLenum alpha[5] = { GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN, GL_MAX, GL_MAX };
    // source (0.8, 0.6, 0.1, 0.5), factors ONE and SRC_ALPHA; MIN and MAX ignore the factors
    static const float want[5][4] = {
        { 0.7f, 0.55f, 0.0f, 0.4f },
        { 0.0f, 0.0f,  0.2f, 0.0f },
        { 0.2f, 0.1f,  0.1f, 0.2f },
        { 0.8f, 0.6f,  0.6f, 0.5f },
        { 0.2f, 0.1f,  0.1f, 0.5f },
    };
    MGLTestTarget t;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 10, 2, GL_RGBA8, 0)) { kitFree(&k); SKIP("no target"); }

    glClearBufferfv(GL_COLOR, 0, dst);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_SRC_ALPHA);
    glEnable(GL_SCISSOR_TEST);

    for (int i = 0; i < 5; i++)
    {
        glBlendEquationSeparate(rgb[i], alpha[i]);
        glScissor(i * 2, 0, 2, 2);
        kitDraw(&k, 0.8f, 0.6f, 0.1f, 0.5f, 0);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 5; i++)
    {
        char what[64];

        snprintf(what, sizeof what, "equation 0x%x/0x%x", rgb[i], alpha[i]);
        checkUb(what, i * 2, 0, (int)lrintf(want[i][0] * 255), (int)lrintf(want[i][1] * 255),
                (int)lrintf(want[i][2] * 255), (int)lrintf(want[i][3] * 255));
    }

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ZERO);
    mgl_target_destroy(&t);
    kitFree(&k);
}

GPU_TEST(spec_core_framebuffers, unorm_blending_clamps_the_source_and_float_blending_does_not)
{
    static const GLfloat half[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
    MGLTestTarget u, f;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&u, 4, 4, GL_RGBA8, 0)) { kitFree(&k); SKIP("no target"); }
    if (!mgl_target_create(&f, 4, 4, GL_RGBA16F, 0)) { mgl_target_destroy(&u); kitFree(&k); SKIP("no target"); }

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glBlendEquation(GL_FUNC_SUBTRACT);

    mgl_target_bind(&u);
    glClearBufferfv(GL_COLOR, 0, half);
    kitDraw(&k, 2.0f, -1.0f, 0.75f, 1.0f, 0);
    checkUb("RGBA8", 1, 1, 128, 0, 64, 128);

    mgl_target_bind(&f);
    glClearBufferfv(GL_COLOR, 0, half);
    kitDraw(&k, 2.0f, -1.0f, 0.75f, 1.0f, 0);
    checkF("RGBA16F", 1, 1, 1.5f, -1.5f, 0.25f, 0.5f, 0.01f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ZERO);
    mgl_target_destroy(&u);
    mgl_target_destroy(&f);
    kitFree(&k);
}

// GL 4.6 core 17.3.6.5
GPU_TEST(spec_core_framebuffers, blend_color_is_clamped_only_when_the_target_is_unorm)
{
    MGLTestTarget u, f;
    Kit k;
    GLfloat c[4] = { 0 };

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&u, 4, 4, GL_RGBA8, 0)) { kitFree(&k); SKIP("no target"); }
    if (!mgl_target_create(&f, 4, 4, GL_RGBA16F, 0)) { mgl_target_destroy(&u); kitFree(&k); SKIP("no target"); }

    glBlendColor(2.0f, 0.25f, -1.0f, 0.5f);
    glGetFloatv(GL_BLEND_COLOR, c);
    CHECK_MSG(c[0] == 2.0f && c[2] == -1.0f, "BLEND_COLOR is %g,%g,%g,%g", c[0], c[1], c[2], c[3]);

    glEnable(GL_BLEND);
    glBlendFunc(GL_CONSTANT_COLOR, GL_ZERO);

    mgl_target_bind(&u);
    kitDraw(&k, 0.4f, 0.4f, 0.4f, 0.4f, 0);
    checkUb("RGBA8", 1, 1, 102, 26, 0, 51);

    mgl_target_bind(&f);
    kitDraw(&k, 0.4f, 0.4f, 0.4f, 0.4f, 0);
    checkF("RGBA16F", 1, 1, 0.8f, 0.1f, -0.4f, 0.2f, 0.01f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glBlendColor(0, 0, 0, 0);
    mgl_target_destroy(&u);
    mgl_target_destroy(&f);
    kitFree(&k);
}

// GL 4.6 core 17.3.6.1, 17.3.7
GPU_TEST(spec_core_framebuffers, srgb_blending_linearizes_the_destination_and_encodes_the_result)
{
    static const GLfloat clear[4] = { 0.2f, 0.2f, 0.2f, 1.0f };
    MGLTestTarget t;
    Kit k;
    int enc = (int)lrintf(srgbEncode(0.5f) * 255.0f);

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 4, 4, GL_SRGB8_ALPHA8, 0)) { kitFree(&k); SKIP("no target"); }

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    glEnable(GL_FRAMEBUFFER_SRGB);
    glClearBufferfv(GL_COLOR, 0, clear);
    kitDraw(&k, 0.3f, 0.3f, 0.3f, 0.0f, 0);
    checkUb("FRAMEBUFFER_SRGB on", 1, 1, enc, enc, enc, 255);

    glDisable(GL_FRAMEBUFFER_SRGB);
    glClearBufferfv(GL_COLOR, 0, clear);
    kitDraw(&k, 0.3f, 0.3f, 0.3f, 0.0f, 0);
    checkUb("FRAMEBUFFER_SRGB off", 1, 1, 128, 128, 128, 255);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    mgl_target_destroy(&t);
    kitFree(&k);
}

/* ---------- 17.3.9 logical operation ---------- */

GPU_TEST(spec_core_framebuffers, logic_op_replaces_blending_on_unorm_targets)
{
    static const GLenum ops[3] = { GL_XOR, GL_INVERT, GL_AND_REVERSE };
    static const int want[3][4] = {
        { 0xF0, 0x0F, 0xFF, 0xFF },     // s ^ d
        { 0xF0, 0x0F, 0x55, 0x00 },     // ~d
        { 0xF0, 0x0F, 0x55, 0x00 },     // s & ~d
    };
    static const GLfloat dst[4] = { 0x0F / 255.0f, 0xF0 / 255.0f, 0xAA / 255.0f, 1.0f };
    MGLTestTarget t;
    Kit k;
    GLint mode = 0;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 6, 2, GL_RGBA8, 0)) { kitFree(&k); SKIP("no target"); }

    glClearBufferfv(GL_COLOR, 0, dst);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_COLOR_LOGIC_OP);
    glEnable(GL_SCISSOR_TEST);

    for (int i = 0; i < 3; i++)
    {
        glLogicOp(ops[i]);
        glScissor(i * 2, 0, 2, 2);
        kitDraw(&k, 1.0f, 1.0f, 0x55 / 255.0f, 0.0f, 0);
    }
    glGetIntegerv(GL_LOGIC_OP_MODE, &mode);
    CHECK_EQ_INT(mode, GL_AND_REVERSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 3; i++)
    {
        char what[32];

        snprintf(what, sizeof what, "logic op 0x%x", ops[i]);
        checkUb(what, i * 2, 0, want[i][0], want[i][1], want[i][2], want[i][3]);
    }

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_COPY);
    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    mgl_target_destroy(&t);
    kitFree(&k);
}

// GL 4.6 core 17.3.9: no logic op on float or sRGB-encoded targets, and no blending either
GPU_TEST(spec_core_framebuffers, logic_op_skips_float_and_srgb_targets_but_still_disables_blending)
{
    static const GLfloat quarter[4] = { 0.25f, 0.25f, 0.25f, 0.25f };
    MGLTestTarget f, s;
    Kit k;
    int enc = (int)lrintf(srgbEncode(0.5f) * 255.0f);

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&f, 4, 4, GL_RGBA16F, 0)) { kitFree(&k); SKIP("no target"); }
    if (!mgl_target_create(&s, 4, 4, GL_SRGB8_ALPHA8, 0)) { mgl_target_destroy(&f); kitFree(&k); SKIP("no target"); }

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_XOR);

    mgl_target_bind(&f);
    glClearBufferfv(GL_COLOR, 0, quarter);
    kitDraw(&k, 0.5f, 0.5f, 0.5f, 0.5f, 0);
    checkF("RGBA16F", 1, 1, 0.5f, 0.5f, 0.5f, 0.5f, 0.001f);

    glEnable(GL_FRAMEBUFFER_SRGB);
    mgl_target_bind(&s);
    glClearBufferfv(GL_COLOR, 0, quarter);
    kitDraw(&k, 0.5f, 0.5f, 0.5f, 0.5f, 0);
    checkUb("SRGB8_ALPHA8", 1, 1, enc, enc, enc, 128);
    glDisable(GL_FRAMEBUFFER_SRGB);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_COPY);
    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    mgl_target_destroy(&f);
    mgl_target_destroy(&s);
    kitFree(&k);
}

/* ---------- 17.4.1, 17.4.2 draw buffers and masks ---------- */

// GL 4.6 core 17.3.6.3
GPU_TEST(spec_core_framebuffers, dual_source_blending_past_its_draw_buffer_limit_is_invalid_operation)
{
    GLuint tex[8], fbo;
    GLenum bufs[8];
    GLint dual = 0, most = 0;
    Kit k;

    glGetIntegerv(GL_MAX_DUAL_SOURCE_DRAW_BUFFERS, &dual);
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &most);
    if (dual < 1 || dual >= most || dual >= 8) SKIP("dual-source limit covers every draw buffer");

    // a draw that is not refused trips Metal validation, so run it apart
    if (!mgl_run_in_child("spec_core_framebuffers.dual_source_blending_past_its_draw_buffer_limit_is_invalid_operation",
                          NULL))
        return;
    if (!kitInit(&k)) return;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    for (int i = 0; i <= dual; i++)
    {
        tex[i] = makeTex(GL_RGBA8, 4, 4);
        glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, tex[i], 0);
        bufs[i] = GL_COLOR_ATTACHMENT0 + i;
    }
    glDrawBuffers(dual + 1, bufs);
    glViewport(0, 0, 4, 4);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC1_COLOR, GL_ZERO);
    kitDraw(&k, 1, 1, 1, 1, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    bufs[dual] = GL_NONE;
    glDrawBuffers(dual + 1, bufs);
    glBlendFunc(GL_ONE, GL_ZERO);
    kitDraw(&k, 1, 1, 1, 1, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(dual + 1, tex);
    kitFree(&k);
}

GPU_TEST(spec_core_framebuffers, draw_buffer_selection_errors_and_state)
{
    GLenum bufs[40];
    GLuint tex[2], fbo;
    GLint most = 0, atts = 0, v = -1;
    GLboolean mask[4];

    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &most);
    glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &atts);
    if (most > 39) most = 39;
    for (int i = 0; i < 40; i++)
        bufs[i] = GL_NONE;

    tex[0] = makeTex(GL_RGBA8, 4, 4);
    tex[1] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(tex[0], 4, 4);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, tex[1], 0);

    EXPECT_ERR(glDrawBuffers(most + 1, bufs), GL_INVALID_VALUE);
    EXPECT_ERR(glDrawBuffers(-1, bufs), GL_INVALID_VALUE);
    bufs[0] = bufs[1] = GL_COLOR_ATTACHMENT0;
    EXPECT_ERR(glDrawBuffers(2, bufs), GL_INVALID_OPERATION);
    bufs[0] = GL_FRONT_AND_BACK;
    bufs[1] = GL_NONE;
    EXPECT_ERR(glDrawBuffers(1, bufs), GL_INVALID_ENUM);
    bufs[0] = GL_BACK_LEFT;
    EXPECT_ERR(glDrawBuffers(1, bufs), GL_INVALID_OPERATION);
    EXPECT_ERR(glDrawBuffer(GL_BACK), GL_INVALID_OPERATION);
    EXPECT_ERR(glDrawBuffer(GL_COLOR_ATTACHMENT0 + atts), GL_INVALID_OPERATION);
    EXPECT_ERR(glNamedFramebufferDrawBuffers(NEVER_MADE + 5, 1, bufs), GL_INVALID_OPERATION);

    // DrawBuffer sets every other draw buffer to NONE
    bufs[0] = GL_NONE;
    bufs[1] = GL_COLOR_ATTACHMENT1;
    glDrawBuffers(2, bufs);
    glGetIntegerv(GL_DRAW_BUFFER1, &v);
    CHECK_EQ_INT(v, GL_COLOR_ATTACHMENT1);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glGetIntegerv(GL_DRAW_BUFFER0, &v);
    CHECK_EQ_INT(v, GL_COLOR_ATTACHMENT0);
    glGetIntegerv(GL_DRAW_BUFFER1, &v);
    CHECK_EQ_INT(v, GL_NONE);

    EXPECT_ERR(glColorMaski((GLuint)most, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE), GL_INVALID_VALUE);
    EXPECT_ERR(glGetBooleani_v(GL_COLOR_WRITEMASK, (GLuint)most, mask), GL_INVALID_VALUE);

    // BACK in a list of more than one on the window
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    bufs[0] = GL_BACK;
    bufs[1] = GL_NONE;
    EXPECT_ERR(glDrawBuffers(2, bufs), GL_INVALID_OPERATION);

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    dropNeverMade();
}

// GL 4.6 core 17.4.1
GPU_TEST(spec_core_framebuffers, draw_buffer_naming_an_empty_attachment_is_skipped)
{
    static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    GLuint tex, fbo;
    Kit k;

    if (!kitInit(&k)) return;
    tex = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(tex, 4, 4);
    glDrawBuffers(2, bufs);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    kitDraw(&k, 0, 1, 0, 1, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    checkUb("attachment 0", 2, 2, 0, 255, 0, 255);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    kitFree(&k);
}

/* ---------- 17.4.3 clears ---------- */

// GL 4.6 core 17.4.2, 17.4.3
GPU_TEST(spec_core_framebuffers, stencil_clears_use_the_front_write_mask_and_the_stencil_bits)
{
    static const GLint big = 0x1C3;
    MGLTestTarget t;
    GLubyte s = 0;

    if (!mgl_target_create(&t, 4, 4, GL_RGBA8, 1)) SKIP("no target");

    glClearStencil(0);
    glClear(GL_STENCIL_BUFFER_BIT);
    glStencilMaskSeparate(GL_FRONT, 0x0F);
    glStencilMaskSeparate(GL_BACK, 0xF0);
    glClearStencil(0xFF);
    glClear(GL_STENCIL_BUFFER_BIT);
    glReadPixels(1, 1, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
    CHECK_EQ_INT(s, 0x0F);

    glStencilMask(0xFF);
    glClearStencil(0x1AB);
    glClear(GL_STENCIL_BUFFER_BIT);
    glReadPixels(1, 1, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
    CHECK_EQ_INT(s, 0xAB);

    glClearBufferiv(GL_STENCIL, 0, &big);
    glReadPixels(1, 1, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
    CHECK_EQ_INT(s, 0xC3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glStencilMask(0xFFFFFFFFu);
    glClearStencil(0);
    mgl_target_destroy(&t);
}

GPU_TEST(spec_core_framebuffers, clear_values_are_clamped_for_normalized_buffers_only)
{
    MGLTestTarget u, sn, f;
    GLfloat c[4] = { 0 }, d = -1;

    if (!mgl_target_create(&u, 4, 4, GL_RGBA8, 0)) SKIP("no target");
    if (!mgl_target_create(&sn, 4, 4, GL_RGBA8_SNORM, 0)) { mgl_target_destroy(&u); SKIP("no target"); }
    if (!mgl_target_create(&f, 4, 4, GL_RGBA16F, 0))
    {
        mgl_target_destroy(&u);
        mgl_target_destroy(&sn);
        SKIP("no target");
    }

    glClearColor(2.0f, -1.0f, 0.5f, 1.0f);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, c);
    CHECK_MSG(c[0] == 2.0f && c[1] == -1.0f, "COLOR_CLEAR_VALUE is %g,%g,%g,%g", c[0], c[1], c[2], c[3]);
    glClampColor(GL_CLAMP_READ_COLOR, GL_FALSE);

    mgl_target_bind(&u);
    glClear(GL_COLOR_BUFFER_BIT);
    checkUb("RGBA8", 1, 1, 255, 0, 128, 255);

    mgl_target_bind(&sn);
    glClear(GL_COLOR_BUFFER_BIT);
    checkF("RGBA8_SNORM", 1, 1, 1.0f, -1.0f, 0.5f, 1.0f, 0.01f);

    mgl_target_bind(&f);
    glClear(GL_COLOR_BUFFER_BIT);
    checkF("RGBA16F", 1, 1, 2.0f, -1.0f, 0.5f, 1.0f, 0.001f);

    // unknown bits are an error and clear nothing
    glClearColor(0, 0, 0, 0);
    EXPECT_ERR(glClear(GL_COLOR_BUFFER_BIT | 0x200), GL_INVALID_VALUE);
    checkF("after a bad Clear", 1, 1, 2.0f, -1.0f, 0.5f, 1.0f, 0.001f);
    EXPECT_ERR(glClear(0), GL_NO_ERROR);

    glClearDepth(2.0);
    glGetFloatv(GL_DEPTH_CLEAR_VALUE, &d);
    CHECK_NEAR(d, 1.0, 0.0);
    glClearDepth(-1.0);
    glGetFloatv(GL_DEPTH_CLEAR_VALUE, &d);
    CHECK_NEAR(d, 0.0, 0.0);

    glClearDepth(1.0);
    glClampColor(GL_CLAMP_READ_COLOR, GL_FIXED_ONLY);
    mgl_target_destroy(&u);
    mgl_target_destroy(&sn);
    mgl_target_destroy(&f);
}

// GL 4.6 core 17.4.3.1
GPU_TEST(spec_core_framebuffers, clear_buffer_argument_errors_and_none_draw_buffers)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 }, black[4] = { 0, 0, 0, 1 };
    static const GLint iv[4] = { 0 };
    static const GLuint uv[4] = { 0 };
    static const GLenum both[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    static const GLenum first[2] = { GL_COLOR_ATTACHMENT0, GL_NONE };
    GLuint tex[2], fbo;

    tex[0] = makeTex(GL_RGBA8, 4, 4);
    tex[1] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(tex[0], 4, 4);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, tex[1], 0);

    EXPECT_ERR(glClearBufferfi(GL_COLOR, 0, 1.0f, 0), GL_INVALID_ENUM);
    EXPECT_ERR(glClearBufferfi(GL_DEPTH_STENCIL, 1, 1.0f, 0), GL_INVALID_VALUE);
    EXPECT_ERR(glClearBufferiv(GL_STENCIL, 1, iv), GL_INVALID_VALUE);
    EXPECT_ERR(glClearBufferiv(GL_DEPTH_STENCIL, 0, iv), GL_INVALID_ENUM);
    EXPECT_ERR(glClearBufferuiv(GL_DEPTH, 0, uv), GL_INVALID_ENUM);
    EXPECT_ERR(glClearBufferfv(GL_DEPTH_STENCIL, 0, red), GL_INVALID_ENUM);
    EXPECT_ERR(glClearBufferfv(GL_COLOR, -1, red), GL_INVALID_VALUE);
    EXPECT_ERR(glClearNamedFramebufferfv(NEVER_MADE + 6, GL_COLOR, 0, red), GL_INVALID_OPERATION);

    // a draw buffer of NONE makes the clear do nothing
    glDrawBuffers(2, both);
    glClearBufferfv(GL_COLOR, 1, black);
    glDrawBuffers(2, first);
    EXPECT_ERR(glClearBufferfv(GL_COLOR, 1, red), GL_NO_ERROR);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    checkUb("attachment 1", 1, 1, 0, 0, 0, 255);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    dropNeverMade();
}

/* ---------- 18.2 reading pixels ---------- */

GPU_TEST(spec_core_framebuffers, read_buffer_selection_errors)
{
    GLuint tex[2], fbo;
    GLint atts = 0, v = -1;

    glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &atts);
    tex[0] = makeTex(GL_RGBA8, 4, 4);
    tex[1] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(tex[0], 4, 4);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, tex[1], 0);

    EXPECT_ERR(glReadBuffer(GL_BACK), GL_INVALID_OPERATION);
    EXPECT_ERR(glReadBuffer(GL_COLOR_ATTACHMENT0 + atts), GL_INVALID_OPERATION);
    EXPECT_ERR(glReadBuffer(GL_TEXTURE_2D), GL_INVALID_ENUM);
    EXPECT_ERR(glNamedFramebufferReadBuffer(NEVER_MADE + 7, GL_COLOR_ATTACHMENT0), GL_INVALID_OPERATION);

    // READ_BUFFER follows the read framebuffer, not the draw one
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glGetIntegerv(GL_READ_BUFFER, &v);
    CHECK_EQ_INT(v, GL_COLOR_ATTACHMENT1);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    EXPECT_ERR(glReadBuffer(GL_COLOR_ATTACHMENT0), GL_INVALID_OPERATION);

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    dropNeverMade();
}

// GL 4.6 core 18.2.2, 18.2.3
GPU_TEST(spec_core_framebuffers, read_pixels_needs_an_attached_read_buffer)
{
    GLuint tex, fbo;
    GLint fmt = 0, type = 0;
    GLubyte px[64];
    GLfloat d;

    tex = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(tex, 4, 4);

    glReadBuffer(GL_NONE);
    EXPECT_ERR(glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px), GL_INVALID_OPERATION);
    EXPECT_ERR(glGetIntegerv(GL_IMPLEMENTATION_COLOR_READ_FORMAT, &fmt), GL_INVALID_OPERATION);

    glReadBuffer(GL_COLOR_ATTACHMENT1);
    EXPECT_ERR(glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px), GL_INVALID_OPERATION);
    EXPECT_ERR(glGetIntegerv(GL_IMPLEMENTATION_COLOR_READ_TYPE, &type), GL_INVALID_OPERATION);

    glReadBuffer(GL_COLOR_ATTACHMENT0);
    EXPECT_ERR(glReadPixels(0, 0, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d), GL_INVALID_OPERATION);
    EXPECT_ERR(glReadPixels(0, 0, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, px), GL_INVALID_OPERATION);

    // the preferred pair works
    glGetIntegerv(GL_IMPLEMENTATION_COLOR_READ_FORMAT, &fmt);
    glGetIntegerv(GL_IMPLEMENTATION_COLOR_READ_TYPE, &type);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    EXPECT_ERR(glReadPixels(0, 0, 1, 1, (GLenum)fmt, (GLenum)type, px), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// GL 4.6 core 18.2.3, 18.2.9
GPU_TEST(spec_core_framebuffers, read_pixels_fills_missing_components_and_writes_only_the_asked_ones)
{
    static const GLfloat c[4] = { 0.2f, 0.4f, 0.6f, 0.8f };
    GLuint r8, rgba, fbo;
    GLubyte px[4];

    r8 = makeTex(GL_R8, 4, 4);
    rgba = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(r8, 4, 4);

    glClearBufferfv(GL_COLOR, 0, c);
    checkUb("R8", 1, 1, 51, 0, 0, 255);

    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, rgba, 0);
    glClearBufferfv(GL_COLOR, 0, c);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);

    memset(px, 0xEE, sizeof px);
    glReadPixels(1, 1, 1, 1, GL_GREEN, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 102 && px[1] == 0xEE && px[2] == 0xEE && px[3] == 0xEE,
              "GREEN wrote %d,%d,%d,%d", px[0], px[1], px[2], px[3]);

    memset(px, 0xEE, sizeof px);
    glReadPixels(1, 1, 1, 1, GL_RG, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 51 && px[1] == 102 && px[2] == 0xEE && px[3] == 0xEE,
              "RG wrote %d,%d,%d,%d", px[0], px[1], px[2], px[3]);

    glReadPixels(1, 1, 1, 1, GL_BGRA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 153 && px[1] == 102 && px[2] == 51 && px[3] == 204,
              "BGRA wrote %d,%d,%d,%d", px[0], px[1], px[2], px[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &r8);
    glDeleteTextures(1, &rgba);
}

// GL 4.6 core 18.2.9, 8.4.4.1
GPU_TEST(spec_core_framebuffers, pack_row_length_skips_and_alignment_place_the_pixels)
{
    GLubyte src[4 * 4 * 4], out[96];
    GLuint tex, fbo;
    int stray = 0;

    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
        {
            GLubyte *p = src + (y * 4 + x) * 4;
            p[0] = (GLubyte)(x * 16 + 1); p[1] = (GLubyte)(y * 16 + 2); p[2] = 7; p[3] = 255;
        }

    tex = makeTex(GL_RGBA8, 4, 4);
    glTextureSubImage2D(tex, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, src);
    fbo = makeFbo(tex, 4, 4);

    // a 2x2 block from (1,1) into rows of 5 pixels, 2 pixels and 1 row in
    memset(out, 0xEE, sizeof out);
    glPixelStorei(GL_PACK_ROW_LENGTH, 5);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 2);
    glPixelStorei(GL_PACK_SKIP_ROWS, 1);
    glReadPixels(1, 1, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, out);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);

    for (int i = 0; i < (int)sizeof out; i++)
    {
        int pix = i / 4, row = pix / 5 - 1, col = pix % 5 - 2;

        if (row >= 0 && row < 2 && col >= 0 && col < 2)
        {
            const GLubyte *want = src + ((1 + row) * 4 + 1 + col) * 4;
            CHECK_MSG(out[i] == want[i % 4], "byte %d is %d, want %d", i, out[i], want[i % 4]);
        }
        else if (out[i] != 0xEE)
            stray++;
    }
    CHECK_MSG(stray == 0, "%d bytes written outside the block", stray);

    // 3 RGB pixels make a 9-byte row, padded to 16 at alignment 8
    memset(out, 0xEE, sizeof out);
    glPixelStorei(GL_PACK_ALIGNMENT, 8);
    glReadPixels(0, 0, 3, 2, GL_RGB, GL_UNSIGNED_BYTE, out);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    CHECK_MSG(out[9] == 0xEE && out[15] == 0xEE, "padding bytes are %d and %d", out[9], out[15]);
    CHECK_MSG(out[16] == 1 && out[17] == 18, "second row starts %d,%d", out[16], out[17]);
    CHECK_MSG(out[25] == 0xEE, "byte after the last row is %d", out[25]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// GL 4.6 core 18.2.8
GPU_TEST(spec_core_framebuffers, float_reads_clamp_only_with_read_clamping_on)
{
    static const GLfloat c[4] = { 2.0f, -0.5f, 0.25f, 1.0f };
    MGLTestTarget t;
    GLubyte px[4];

    if (!mgl_target_create(&t, 4, 4, GL_RGBA32F, 0)) SKIP("no target");
    glClearBufferfv(GL_COLOR, 0, c);

    checkF("FIXED_ONLY", 1, 1, 2.0f, -0.5f, 0.25f, 1.0f, 0.0f);
    glClampColor(GL_CLAMP_READ_COLOR, GL_TRUE);
    checkF("TRUE", 1, 1, 1.0f, 0.0f, 0.25f, 1.0f, 0.0f);

    // unsigned byte reads clamp whatever the setting
    glClampColor(GL_CLAMP_READ_COLOR, GL_FALSE);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 255 && px[1] == 0 && abs(px[2] - 64) <= 1, "UNSIGNED_BYTE read %d,%d,%d,%d",
              px[0], px[1], px[2], px[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glClampColor(GL_CLAMP_READ_COLOR, GL_FIXED_ONLY);
    mgl_target_destroy(&t);
}

// GL 4.6 core 18.2.8: signed types keep negative snorm values
GPU_TEST(spec_core_framebuffers, snorm_reads_into_signed_types_keep_negative_values)
{
    static const GLfloat c[4] = { -1.0f, 0.5f, -0.5f, 1.0f };
    MGLTestTarget t;
    GLbyte b[4];
    GLubyte u[4];

    if (!mgl_target_create(&t, 4, 4, GL_RGBA8_SNORM, 0)) SKIP("no target");
    glClearBufferfv(GL_COLOR, 0, c);

    glClampColor(GL_CLAMP_READ_COLOR, GL_FALSE);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_BYTE, b);
    CHECK_MSG(b[0] == -127 && abs(b[1] - 64) <= 1 && abs(b[2] + 64) <= 1 && b[3] == 127,
              "BYTE read %d,%d,%d,%d", b[0], b[1], b[2], b[3]);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, u);
    CHECK_MSG(u[0] == 0 && abs(u[1] - 128) <= 1 && u[2] == 0 && u[3] == 255,
              "UNSIGNED_BYTE read %d,%d,%d,%d", u[0], u[1], u[2], u[3]);

    glClampColor(GL_CLAMP_READ_COLOR, GL_FIXED_ONLY);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_BYTE, b);
    CHECK_MSG(b[0] == 0 && abs(b[1] - 64) <= 1 && b[2] == 0 && b[3] == 127,
              "clamped BYTE read %d,%d,%d,%d", b[0], b[1], b[2], b[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    mgl_target_destroy(&t);
}

// GL 4.6 core 18.2.9
GPU_TEST(spec_core_framebuffers, read_pixels_into_a_pack_buffer_checks_room_and_offset_alignment)
{
    static const GLfloat c[4] = { 0.2f, 0.4f, 0.6f, 0.8f };
    MGLTestTarget t;
    GLuint pbo;
    GLfloat got[4] = { 0 };

    if (!mgl_target_create(&t, 2, 2, GL_RGBA8, 0)) SKIP("no target");
    glClearBufferfv(GL_COLOR, 0, c);

    glGenBuffers(1, &pbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    glBufferData(GL_PIXEL_PACK_BUFFER, 32, NULL, GL_STREAM_READ);

    EXPECT_ERR(glReadPixels(0, 0, 2, 2, GL_RGBA, GL_FLOAT, (void *)0), GL_INVALID_OPERATION);
    EXPECT_ERR(glReadPixels(0, 0, 1, 1, GL_RGBA, GL_FLOAT, (void *)2), GL_INVALID_OPERATION);
    EXPECT_ERR(glReadPixels(0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, (void *)16), GL_NO_ERROR);
    EXPECT_ERR(glReadPixels(0, 0, 1, 1, GL_RGBA, GL_FLOAT, (void *)16), GL_NO_ERROR);

    glGetBufferSubData(GL_PIXEL_PACK_BUFFER, 16, sizeof got, got);
    CHECK_MSG(fabsf(got[0] - 0.2f) < 0.01f && fabsf(got[3] - 0.8f) < 0.01f,
              "pack buffer holds %g,%g,%g,%g", got[0], got[1], got[2], got[3]);

    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glDeleteBuffers(1, &pbo);
    mgl_target_destroy(&t);
}

/* ---------- 18.3.1 blits ---------- */

GPU_TEST(spec_core_framebuffers, blit_argument_errors)
{
    GLuint src, dst, ui, si, ms4, ms2, ds[2];
    GLuint fSrc, fDst, fUi, fSi, fMs4, fMs2;
    GLint got2 = 0;

    src = makeTex(GL_RGBA8, 4, 4);
    dst = makeTex(GL_RGBA8, 4, 4);
    ui = makeTex(GL_RGBA32UI, 4, 4);
    si = makeTex(GL_RGBA32I, 4, 4);
    glCreateRenderbuffers(2, ds);
    glNamedRenderbufferStorage(ds[0], GL_DEPTH24_STENCIL8, 4, 4);
    glNamedRenderbufferStorage(ds[1], GL_DEPTH24_STENCIL8, 4, 4);
    glCreateRenderbuffers(1, &ms4);
    glNamedRenderbufferStorageMultisample(ms4, 4, GL_RGBA8, 4, 4);
    glCreateRenderbuffers(1, &ms2);
    glNamedRenderbufferStorageMultisample(ms2, 2, GL_RGBA8, 4, 4);
    glGetNamedRenderbufferParameteriv(ms2, GL_RENDERBUFFER_SAMPLES, &got2);

    fSrc = makeFbo(src, 4, 4);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ds[0]);
    fDst = makeFbo(dst, 4, 4);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ds[1]);
    fUi = makeFbo(ui, 4, 4);
    fSi = makeFbo(si, 4, 4);
    glCreateFramebuffers(1, &fMs4);
    glNamedFramebufferRenderbuffer(fMs4, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, ms4);
    glCreateFramebuffers(1, &fMs2);
    glNamedFramebufferRenderbuffer(fMs2, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, ms2);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fSrc);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fDst);
    EXPECT_ERR(glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT | 0x1, GL_NEAREST), GL_INVALID_VALUE);
    EXPECT_ERR(glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_LINEAR_MIPMAP_NEAREST),
               GL_INVALID_ENUM);
    EXPECT_ERR(glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_STENCIL_BUFFER_BIT, GL_LINEAR), GL_INVALID_OPERATION);
    EXPECT_ERR(glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, 0, GL_NEAREST), GL_NO_ERROR);
    EXPECT_ERR(glBlitNamedFramebuffer(NEVER_MADE + 8, fDst, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST),
               GL_INVALID_OPERATION);

    // unsigned and signed integer colour do not mix
    EXPECT_ERR(glBlitNamedFramebuffer(fUi, fSi, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST),
               GL_INVALID_OPERATION);

    // a multisampled side needs equal rectangles, and two need equal sample counts
    EXPECT_ERR(glBlitNamedFramebuffer(fMs4, fDst, 0, 0, 4, 4, 0, 0, 2, 2, GL_COLOR_BUFFER_BIT, GL_NEAREST),
               GL_INVALID_OPERATION);
    EXPECT_ERR(glBlitNamedFramebuffer(fMs4, fDst, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST),
               GL_NO_ERROR);
    if (got2 != 4)
        EXPECT_ERR(glBlitNamedFramebuffer(fMs4, fMs2, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST),
                   GL_INVALID_OPERATION);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    {
        GLuint fbos[6] = { fSrc, fDst, fUi, fSi, fMs4, fMs2 };
        GLuint texs[4] = { src, dst, ui, si };
        GLuint rbs[4] = { ds[0], ds[1], ms4, ms2 };

        glDeleteFramebuffers(6, fbos);
        glDeleteTextures(4, texs);
        glDeleteRenderbuffers(4, rbs);
    }
    dropNeverMade();
}

// GL 4.6 core 18.3.1: reversed on both sides is not mirrored; masks are ignored; every draw buffer is written
GPU_TEST(spec_core_framebuffers, blit_reversed_on_both_sides_ignores_masks_and_fills_every_draw_buffer)
{
    static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    static const GLfloat blue[4] = { 0, 0, 1, 1 };
    GLubyte px[4 * 4 * 4];
    GLuint src, dst[2], fSrc, fDst;

    for (int i = 0; i < 16; i++)
    {
        px[i * 4 + 0] = i % 4 == 0 ? 255 : 0;
        px[i * 4 + 1] = px[i * 4 + 2] = 0;
        px[i * 4 + 3] = 255;
    }

    src = makeTex(GL_RGBA8, 4, 4);
    glTextureSubImage2D(src, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
    fSrc = makeFbo(src, 4, 4);
    dst[0] = makeTex(GL_RGBA8, 4, 4);
    dst[1] = makeTex(GL_RGBA8, 4, 4);
    fDst = makeFbo(dst[0], 4, 4);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, dst[1], 0);
    glDrawBuffers(2, bufs);
    glClearBufferfv(GL_COLOR, 0, blue);
    glClearBufferfv(GL_COLOR, 1, blue);

    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fSrc);
    glBlitFramebuffer(4, 0, 0, 4, 4, 0, 0, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fDst);
    for (int b = 0; b < 2; b++)
    {
        char what[48];

        glReadBuffer(bufs[b]);
        snprintf(what, sizeof what, "draw buffer %d left column", b);
        checkUb(what, 0, 2, 255, 0, 0, 255);
        snprintf(what, sizeof what, "draw buffer %d right column", b);
        checkUb(what, 3, 2, 0, 0, 0, 255);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fSrc);
    glDeleteFramebuffers(1, &fDst);
    glDeleteTextures(1, &src);
    glDeleteTextures(2, dst);
}

// GL 4.6 core 18.3.1: only fixed-point destinations clamp
GPU_TEST(spec_core_framebuffers, blit_between_float_buffers_keeps_values_outside_zero_one)
{
    static const GLfloat c[4] = { 2.0f, -1.0f, 0.5f, 1.0f };
    GLuint src, dst, fSrc, fDst;

    src = makeTex(GL_RGBA32F, 4, 4);
    dst = makeTex(GL_RGBA32F, 4, 4);
    fDst = makeFbo(dst, 4, 4);
    fSrc = makeFbo(src, 4, 4);
    glClearBufferfv(GL_COLOR, 0, c);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fDst);
    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fDst);
    checkF("RGBA32F destination", 2, 2, 2.0f, -1.0f, 0.5f, 1.0f, 0.0f);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fSrc);
    glDeleteFramebuffers(1, &fDst);
    glDeleteTextures(1, &src);
    glDeleteTextures(1, &dst);
}

// GL 4.6 core 18.3.1, 17.3.7
GPU_TEST(spec_core_framebuffers, blit_decodes_and_encodes_srgb_only_with_framebuffer_srgb_on)
{
    static const GLfloat half[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
    GLubyte raw[4 * 4 * 4];
    GLuint s8, f16, fS8, fF16;
    int enc = (int)lrintf(srgbEncode(0.5f) * 255.0f);
    float dec = (float)enc / 255.0f;

    for (int i = 0; i < 16; i++)
    {
        raw[i * 4 + 0] = raw[i * 4 + 1] = raw[i * 4 + 2] = (GLubyte)enc;
        raw[i * 4 + 3] = 255;
    }

    s8 = makeTex(GL_SRGB8_ALPHA8, 4, 4);
    glTextureSubImage2D(s8, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, raw);
    f16 = makeTex(GL_RGBA16F, 4, 4);
    fS8 = makeFbo(s8, 4, 4);
    fF16 = makeFbo(f16, 4, 4);

    // sRGB source into a float destination
    glBlitNamedFramebuffer(fS8, fF16, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fF16);
    checkF("decode off", 1, 1, dec, dec, dec, 1.0f, 0.01f);

    glEnable(GL_FRAMEBUFFER_SRGB);
    glBlitNamedFramebuffer(fS8, fF16, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    checkF("decode on", 1, 1, 0.5f, 0.5f, 0.5f, 1.0f, 0.01f);

    // float source into an sRGB destination
    glClearNamedFramebufferfv(fF16, GL_COLOR, 0, half);
    glBlitNamedFramebuffer(fF16, fS8, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fS8);
    checkUb("encode on", 1, 1, enc, enc, enc, 255);

    glDisable(GL_FRAMEBUFFER_SRGB);
    glBlitNamedFramebuffer(fF16, fS8, 0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    checkUb("encode off", 1, 1, 128, 128, 128, 255);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fS8);
    glDeleteFramebuffers(1, &fF16);
    glDeleteTextures(1, &s8);
    glDeleteTextures(1, &f16);
}

/* ---------- 18.3.2 CopyImageSubData ---------- */

GPU_TEST(spec_core_framebuffers, copy_image_sub_data_argument_errors)
{
    GLuint a, b, cube, rb, ms;

    a = makeTex(GL_RGBA8, 4, 4);
    b = makeTex(GL_RGBA8, 4, 4);
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);
    glTextureStorage2D(cube, 1, GL_RGBA8, 4, 4);
    glCreateRenderbuffers(1, &rb);
    glNamedRenderbufferStorage(rb, GL_RGBA8, 4, 4);
    glCreateRenderbuffers(1, &ms);
    glNamedRenderbufferStorageMultisample(ms, 4, GL_RGBA8, 4, 4);

    EXPECT_ERR(glCopyImageSubData(a, GL_TEXTURE_2D, 0, 0, 0, 0, b, GL_TEXTURE_2D, 0, 0, 0, 0, -1, 4, 1),
               GL_INVALID_VALUE);
    EXPECT_ERR(glCopyImageSubData(rb, GL_RENDERBUFFER, 1, 0, 0, 0, b, GL_TEXTURE_2D, 0, 0, 0, 0, 1, 1, 1),
               GL_INVALID_VALUE);
    EXPECT_ERR(glCopyImageSubData(cube, GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, 0, 0, 0, b, GL_TEXTURE_2D, 0, 0, 0, 0, 4, 4, 1),
               GL_INVALID_ENUM);
    EXPECT_ERR(glCopyImageSubData(ms, GL_RENDERBUFFER, 0, 0, 0, 0, b, GL_TEXTURE_2D, 0, 0, 0, 0, 4, 4, 1),
               GL_INVALID_OPERATION);
    EXPECT_ERR(glCopyImageSubData(rb, GL_RENDERBUFFER, 0, 0, 0, 0, b, GL_TEXTURE_2D, 0, 0, 0, 0, 4, 4, 1),
               GL_NO_ERROR);

    glDeleteTextures(1, &a);
    glDeleteTextures(1, &b);
    glDeleteTextures(1, &cube);
    glDeleteRenderbuffers(1, &rb);
    glDeleteRenderbuffers(1, &ms);
}

// GL 4.6 core 18.3.2: cube faces are slices picked by z and depth
GPU_TEST(spec_core_framebuffers, copy_image_sub_data_copies_cube_faces_as_slices)
{
    GLubyte face[2 * 2 * 4], out[3 * 2 * 2 * 4];
    GLuint cube, arr;

    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);
    glTextureStorage2D(cube, 1, GL_RGBA8, 2, 2);
    for (int f = 0; f < 6; f++)
    {
        for (int i = 0; i < 4; i++)
        {
            face[i * 4 + 0] = (GLubyte)(f * 40);
            face[i * 4 + 1] = (GLubyte)(f + 1);
            face[i * 4 + 2] = 0;
            face[i * 4 + 3] = 255;
        }
        glTextureSubImage3D(cube, 0, 0, 0, f, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, face);
    }

    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &arr);
    glTextureStorage3D(arr, 1, GL_RGBA8, 2, 2, 3);
    glCopyImageSubData(cube, GL_TEXTURE_CUBE_MAP, 0, 0, 0, 2, arr, GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, 2, 2, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    memset(out, 0, sizeof out);
    glGetTextureImage(arr, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof out, out);
    for (int layer = 0; layer < 3; layer++)
    {
        const GLubyte *p = out + layer * 16 + 12;
        CHECK_MSG(p[0] == (2 + layer) * 40 && p[1] == 3 + layer,
                  "layer %d holds %d,%d, want face %d", layer, p[0], p[1], 2 + layer);
    }

    glDeleteTextures(1, &cube);
    glDeleteTextures(1, &arr);
}
