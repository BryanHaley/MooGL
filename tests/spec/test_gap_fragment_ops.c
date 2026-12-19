/*
 * test_gap_fragment_ops.c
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
 * Per-fragment and whole-framebuffer rules of GL 4.6 core chapters 14.9 and
 * 17 that other tests leave out: starting state, separate and per draw
 * buffer blending, targets without alpha, float32 and snorm blending, sRGB
 * per attachment, stencil saturation, write masks and back-face state,
 * discard, the order of stencil, depth and blend, coverage without
 * multisampling, and what clears ignore or obey.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);

#define EXPECT_ERR(call, want)                                                \
    do { call;                                                                \
         GLenum e_ = mgl_drain_errors();                                      \
         CHECK_MSG(e_ == (GLenum)(want), "%s gave 0x%x, want 0x%x", #call,    \
                   e_, (unsigned)(want));                                     \
    } while (0)

// box is x0, y0, x1, y1 in clip space; swapping x0 and x1 makes the quad back-facing
static const char *VS =
    "#version 450 core\n"
    "uniform float z;\n"
    "uniform vec4 box;\n"
    "const vec2 P[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1));\n"
    "void main() { gl_Position = vec4(mix(box.xy, box.zw, P[gl_VertexID]), z, 1.0); }\n";

static const char *FS =
    "#version 450 core\n"
    "uniform vec4 c0, c1, c2;\n"
    "layout(location = 0) out vec4 o0;\n"
    "layout(location = 1) out vec4 o1;\n"
    "layout(location = 2) out vec4 o2;\n"
    "void main() { o0 = c0; o1 = c1; o2 = c2; }\n";

static const char *FS_DISCARD =
    "#version 450 core\n"
    "uniform vec4 c0, c1, c2;\n"
    "layout(location = 0) out vec4 o0;\n"
    "void main() {\n"
    "    if (gl_FragCoord.x < 8.0) discard;\n"
    "    gl_FragDepth = 0.25;\n"
    "    o0 = c0;\n"
    "}\n";

typedef struct { GLuint prog, vao; GLint c[3], z, box; } Kit;

static int kitInitWith(Kit *k, const char *fs)
{
    char log[1024];

    memset(k, 0, sizeof *k);
    k->prog = mgl_build_program(VS, fs, log, sizeof log);
    CHECK_MSG(k->prog != 0, "program: %s", log);
    if (!k->prog) return 0;

    glGenVertexArrays(1, &k->vao);
    glBindVertexArray(k->vao);
    glUseProgram(k->prog);
    k->c[0] = glGetUniformLocation(k->prog, "c0");
    k->c[1] = glGetUniformLocation(k->prog, "c1");
    k->c[2] = glGetUniformLocation(k->prog, "c2");
    k->z = glGetUniformLocation(k->prog, "z");
    k->box = glGetUniformLocation(k->prog, "box");
    glUniform4f(k->box, -1, -1, 1, 1);
    return 1;
}

static int kitInit(Kit *k) { return kitInitWith(k, FS); }

// every output gets this colour
static void kitDraw(const Kit *k, float r, float g, float b, float a, float z)
{
    for (int i = 0; i < 3; i++)
        glUniform4f(k->c[i], r, g, b, a);
    glUniform1f(k->z, z);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

static void kitFree(Kit *k)
{
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &k->vao);
    glDeleteProgram(k->prog);
}

static GLuint makeTex(GLenum fmt, int w, int h)
{
    GLuint tex;

    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, fmt, w, h);
    return tex;
}

// n colour textures at attachments 0..n-1, all drawn, optional DEPTH24_STENCIL8
static GLuint makeFbo(int n, const GLuint *tex, GLuint ds, int w, int h)
{
    static const GLenum bufs[4] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1,
                                    GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3 };
    GLuint fbo;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    for (int i = 0; i < n; i++)
        glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, tex[i], 0);
    if (ds)
        glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, ds, 0);
    glDrawBuffers(n, bufs);
    glViewport(0, 0, w, h);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
    return fbo;
}

static void checkUb(const char *what, int att, int x, int y, int r, int g, int b, int a)
{
    GLubyte px[4] = { 0 };

    glReadBuffer(GL_COLOR_ATTACHMENT0 + att);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    CHECK_MSG(abs(px[0] - r) <= 3 && abs(px[1] - g) <= 3 && abs(px[2] - b) <= 3 && abs(px[3] - a) <= 3,
              "%s: attachment %d (%d,%d) is %d,%d,%d,%d, want %d,%d,%d,%d", what, att, x, y,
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

static float readDepth(int x, int y)
{
    GLfloat d = -1;

    glReadPixels(x, y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
    return d;
}

static int readStencil(int x, int y)
{
    GLubyte s = 0x77;

    glReadPixels(x, y, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
    return s;
}

static GLint getInt(GLenum pname)
{
    GLint v = -1;

    glGetIntegerv(pname, &v);
    return v;
}

static GLint getInti(GLenum pname, GLuint i)
{
    GLint v = -1;

    glGetIntegeri_v(pname, i, &v);
    return v;
}

static void defaultStencil(void)
{
    glDisable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0, 0xFFFFFFFFu);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilMask(0xFFFFFFFFu);
}

// GL 4.6 core 17.3, 17.4.2, 17.4.3, table 23.21-23.23
GPU_TEST(gap_fragment_ops, a_new_context_starts_with_the_spec_fragment_and_framebuffer_state)
{
    GLMContext was = MGLgetCurrentContext();
    GLMContext c = createGLMContext(GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_DEPTH_COMPONENT, GL_FLOAT,
                                    GL_STENCIL_INDEX8, GL_UNSIGNED_BYTE);
    static const GLenum stencilOps[6] = { GL_STENCIL_FAIL, GL_STENCIL_PASS_DEPTH_FAIL, GL_STENCIL_PASS_DEPTH_PASS,
                                          GL_STENCIL_BACK_FAIL, GL_STENCIL_BACK_PASS_DEPTH_FAIL,
                                          GL_STENCIL_BACK_PASS_DEPTH_PASS };
    GLfloat f[4] = { -1, -1, -1, -1 };
    GLboolean b[4] = { 0, 0, 0, 0 };
    GLint most = 0;

    CHECK(c != NULL);
    if (!c)
        return;

    MGLsetCurrentContext(c);
    CppCreateMGLRendererHeadless(c);

    CHECK_EQ_INT(glIsEnabled(GL_DITHER), GL_TRUE);
    CHECK_EQ_INT(glIsEnabled(GL_SCISSOR_TEST), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_COLOR_LOGIC_OP), GL_FALSE);
    CHECK_EQ_INT(getInt(GL_LOGIC_OP_MODE), GL_COPY);
    CHECK_EQ_INT(glIsEnabled(GL_FRAMEBUFFER_SRGB), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_SAMPLE_ALPHA_TO_COVERAGE), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_SAMPLE_ALPHA_TO_ONE), GL_FALSE);
    CHECK_EQ_UINT((GLuint)getInti(GL_SAMPLE_MASK_VALUE, 0), 0xFFFFFFFFu);

    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &most);
    CHECK(most >= 8);
    for (GLuint i = 0; i < (GLuint)most; i++)
    {
        GLint fn[4] = { getInti(GL_BLEND_SRC_RGB, i), getInti(GL_BLEND_SRC_ALPHA, i),
                        getInti(GL_BLEND_DST_RGB, i), getInti(GL_BLEND_DST_ALPHA, i) };
        GLint eq[2] = { getInti(GL_BLEND_EQUATION_RGB, i), getInti(GL_BLEND_EQUATION_ALPHA, i) };

        GLenum err;

        mgl_drain_errors();
        memset(b, 0, sizeof b);
        glGetBooleani_v(GL_COLOR_WRITEMASK, i, b);
        err = mgl_drain_errors();
        CHECK_MSG(!glIsEnabledi(GL_BLEND, i), "draw buffer %u starts blending", i);
        CHECK_MSG(fn[0] == GL_ONE && fn[1] == GL_ONE && fn[2] == GL_ZERO && fn[3] == GL_ZERO,
                  "draw buffer %u blend functions start 0x%x 0x%x 0x%x 0x%x", i, fn[0], fn[1], fn[2], fn[3]);
        CHECK_MSG(eq[0] == GL_FUNC_ADD && eq[1] == GL_FUNC_ADD, "draw buffer %u blend equations start 0x%x 0x%x",
                  i, eq[0], eq[1]);
        CHECK_MSG(b[0] && b[1] && b[2] && b[3], "draw buffer %u colour mask starts %d%d%d%d (error 0x%x)", i,
                  b[0], b[1], b[2], b[3], err);
        mgl_drain_errors();
    }
    CHECK_EQ_INT(getInt(GL_BLEND_SRC_RGB), GL_ONE);
    CHECK_EQ_INT(getInt(GL_BLEND_DST_ALPHA), GL_ZERO);
    CHECK_EQ_INT(getInt(GL_BLEND_EQUATION_ALPHA), GL_FUNC_ADD);
    memset(b, 0, sizeof b);
    glGetBooleanv(GL_COLOR_WRITEMASK, b);
    CHECK_MSG(b[0] && b[1] && b[2] && b[3], "colour mask starts %d%d%d%d", b[0], b[1], b[2], b[3]);
    glGetFloatv(GL_BLEND_COLOR, f);
    CHECK_MSG(f[0] == 0 && f[1] == 0 && f[2] == 0 && f[3] == 0, "blend colour %g %g %g %g", f[0], f[1], f[2], f[3]);

    CHECK_EQ_INT(glIsEnabled(GL_DEPTH_TEST), GL_FALSE);
    CHECK_EQ_INT(getInt(GL_DEPTH_FUNC), GL_LESS);
    CHECK_EQ_INT(getInt(GL_DEPTH_WRITEMASK), GL_TRUE);
    CHECK_EQ_INT(glIsEnabled(GL_STENCIL_TEST), GL_FALSE);
    CHECK_EQ_INT(getInt(GL_STENCIL_FUNC), GL_ALWAYS);
    CHECK_EQ_INT(getInt(GL_STENCIL_BACK_FUNC), GL_ALWAYS);
    CHECK_EQ_INT(getInt(GL_STENCIL_REF), 0);
    CHECK_EQ_INT(getInt(GL_STENCIL_BACK_REF), 0);
    CHECK_EQ_UINT((GLuint)getInt(GL_STENCIL_VALUE_MASK) & 0xFF, 0xFF);
    CHECK_EQ_UINT((GLuint)getInt(GL_STENCIL_BACK_VALUE_MASK) & 0xFF, 0xFF);
    CHECK_EQ_UINT((GLuint)getInt(GL_STENCIL_WRITEMASK) & 0xFF, 0xFF);
    CHECK_EQ_UINT((GLuint)getInt(GL_STENCIL_BACK_WRITEMASK) & 0xFF, 0xFF);
    for (int i = 0; i < 6; i++)
        CHECK_MSG(getInt(stencilOps[i]) == GL_KEEP, "stencil op 0x%x starts as 0x%x", stencilOps[i],
                  getInt(stencilOps[i]));

    glGetFloatv(GL_COLOR_CLEAR_VALUE, f);
    CHECK_MSG(f[0] == 0 && f[1] == 0 && f[2] == 0 && f[3] == 0, "clear colour %g %g %g %g", f[0], f[1], f[2], f[3]);
    glGetFloatv(GL_DEPTH_CLEAR_VALUE, f);
    CHECK_EQ_INT(f[0], 1);
    CHECK_EQ_INT(getInt(GL_STENCIL_CLEAR_VALUE), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    MGLsetCurrentContext(was);
    destroyGLMContext(c);
}

// GL 4.6 core 17.3.6.1, 17.3.6.2
GPU_TEST(gap_fragment_ops, separate_rgb_and_alpha_blend_settings_act_on_their_own_channels)
{
    static const GLfloat dst[4] = { 0.6f, 0.4f, 0.2f, 0.8f };
    MGLTestTarget t;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 8, 4, GL_RGBA8, 0)) { kitFree(&k); SKIP("no target"); }
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glClearBufferfv(GL_COLOR, 0, dst);
    glEnable(GL_BLEND);

    // rgb = s * As + d * (1 - As); alpha keeps the destination
    glViewport(0, 0, 4, 4);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    kitDraw(&k, 0.8f, 0.3f, 0.5f, 0.6f, 0);

    // rgb = s * d; alpha = min(s, d) with its factors ignored
    glViewport(4, 0, 4, 4);
    glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_ZERO, GL_ZERO);
    glBlendEquationSeparate(GL_FUNC_ADD, GL_MIN);
    kitDraw(&k, 0.8f, 0.3f, 0.5f, 0.6f, 0);

    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glBlendEquation(GL_FUNC_ADD);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    checkUb("separate functions", 0, 1, 1, 184, 87, 97, 204);
    checkUb("separate equations", 0, 5, 1, 122, 31, 26, 153);

    kitFree(&k);
    mgl_target_destroy(&t);
}

// GL 4.6 core 17.3.6, 17.3.6.1, 17.3.6.2
GPU_TEST(gap_fragment_ops, each_draw_buffer_blends_with_its_own_state_until_a_whole_setter_resets_all)
{
    GLuint tex[3], fbo;
    GLint most = 0;
    Kit k;

    if (!kitInit(&k)) return;
    for (int i = 0; i < 3; i++)
        tex[i] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(3, tex, 0, 4, 4);
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glClearColor(0.25f, 0.5f, 0.5f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnablei(GL_BLEND, 0);
    glBlendFunci(0, GL_ONE, GL_ONE);
    glEnablei(GL_BLEND, 1);
    glBlendFunci(1, GL_ZERO, GL_ZERO);
    glBlendEquationi(1, GL_MIN);
    glBlendFunci(2, GL_ZERO, GL_ONE);
    kitDraw(&k, 0.5f, 0.25f, 0.75f, 0.5f, 0);

    checkUb("added", 0, 1, 1, 191, 191, 255, 255);
    checkUb("min", 1, 1, 1, 64, 64, 128, 128);
    checkUb("not blended", 2, 1, 1, 128, 64, 191, 128);
    CHECK_EQ_INT(getInti(GL_BLEND_EQUATION_RGB, 1), GL_MIN);
    CHECK_EQ_INT(getInti(GL_BLEND_EQUATION_ALPHA, 0), GL_FUNC_ADD);
    CHECK_EQ_INT(getInti(GL_BLEND_DST_ALPHA, 2), GL_ONE);
    CHECK_EQ_INT(getInt(GL_BLEND_DST_RGB), GL_ONE);
    CHECK_EQ_INT(glIsEnabled(GL_BLEND), GL_TRUE);

    // the plain setters change every draw buffer
    glBlendFunc(GL_ZERO, GL_ONE);
    glBlendEquation(GL_FUNC_ADD);
    glEnable(GL_BLEND);
    glClear(GL_COLOR_BUFFER_BIT);
    kitDraw(&k, 0.5f, 0.25f, 0.75f, 0.5f, 0);
    for (int i = 0; i < 3; i++)
    {
        checkUb("after BlendFunc(ZERO, ONE)", i, 1, 1, 64, 128, 128, 255);
        CHECK_EQ_INT(getInti(GL_BLEND_EQUATION_RGB, (GLuint)i), GL_FUNC_ADD);
        CHECK_EQ_INT(getInti(GL_BLEND_SRC_ALPHA, (GLuint)i), GL_ZERO);
    }

    glDisable(GL_BLEND);
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &most);
    for (GLuint i = 0; i < (GLuint)most; i++)
        CHECK_MSG(!glIsEnabledi(GL_BLEND, i), "Disable(BLEND) left draw buffer %u blending", i);

    glBlendFunc(GL_ONE, GL_ZERO);
    glClearColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(3, tex);
    kitFree(&k);
}

// GL 4.6 core 17.3.6, 17.4.1, 17.4.2: index i names DRAW_BUFFERi, not COLOR_ATTACHMENTi
GPU_TEST(gap_fragment_ops, indexed_blend_and_colour_mask_follow_the_draw_buffer_slot_not_the_attachment)
{
    static const GLenum swapped[2] = { GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT0 };
    GLuint tex[2], fbo;
    Kit k;

    if (!kitInit(&k)) return;
    tex[0] = makeTex(GL_RGBA8, 4, 4);
    tex[1] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(2, tex, 0, 4, 4);
    glDrawBuffers(2, swapped);
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glClearColor(0.25f, 0.25f, 0.25f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnablei(GL_BLEND, 0);
    glBlendFunci(0, GL_ONE, GL_ONE);
    glColorMaski(1, GL_TRUE, GL_FALSE, GL_FALSE, GL_FALSE);
    glUniform4f(k.c[0], 0.5f, 0, 0, 1);
    glUniform4f(k.c[1], 0, 0.5f, 0, 1);
    glUniform1f(k.z, 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glDisablei(GL_BLEND, 0);
    glBlendFunc(GL_ONE, GL_ZERO);
    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    checkUb("slot 0: output 0 added", 1, 1, 1, 191, 64, 64, 255);
    checkUb("slot 1: output 1, red only", 0, 1, 1, 0, 64, 64, 255);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    kitFree(&k);
}

// GL 4.6 core 17.3.6.6: a buffer with no alpha blends with Ad = 1
GPU_TEST(gap_fragment_ops, a_target_without_alpha_blends_as_if_its_alpha_were_one)
{
    static const GLenum fmts[2] = { GL_R8, GL_RG16F };
    static const GLfloat half[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
    Kit k;

    if (!kitInit(&k)) return;

    for (int f = 0; f < 2; f++)
    {
        GLuint tex = makeTex(fmts[f], 12, 4);
        GLuint fbo = makeFbo(1, &tex, 0, 12, 4);
        GLfloat px[3][4];

        glUseProgram(k.prog);
        glBindVertexArray(k.vao);
        glClearBufferfv(GL_COLOR, 0, half);
        glEnable(GL_BLEND);

        glViewport(0, 0, 4, 4);
        glBlendFunc(GL_DST_ALPHA, GL_ZERO);
        kitDraw(&k, 0.75f, 0.75f, 0, 0.25f, 0);
        glViewport(4, 0, 4, 4);
        glBlendFunc(GL_SRC_ALPHA_SATURATE, GL_ZERO);
        kitDraw(&k, 0.75f, 0.75f, 0, 0.25f, 0);
        glViewport(8, 0, 4, 4);
        glBlendFunc(GL_ONE_MINUS_DST_ALPHA, GL_ONE);
        kitDraw(&k, 0.75f, 0.75f, 0, 0.25f, 0);

        glDisable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ZERO);
        for (int i = 0; i < 3; i++)
            glReadPixels(i * 4 + 1, 1, 1, 1, GL_RGBA, GL_FLOAT, px[i]);

        CHECK_MSG(fabsf(px[0][0] - 0.75f) < 0.01f, "0x%x DST_ALPHA: %g, want 0.75", fmts[f], px[0][0]);
        CHECK_MSG(fabsf(px[1][0]) < 0.01f, "0x%x SRC_ALPHA_SATURATE: %g, want 0", fmts[f], px[1][0]);
        CHECK_MSG(fabsf(px[2][0] - 0.5f) < 0.01f, "0x%x ONE_MINUS_DST_ALPHA: %g, want 0.5", fmts[f], px[2][0]);

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    kitFree(&k);
}

// GL 4.6 core 17.3.6: float buffers are not clamped, snorm ones clamp to [-1, 1]
GPU_TEST(gap_fragment_ops, float32_and_snorm_targets_blend_without_unorm_clamping)
{
    static const GLfloat c32[4] = { 1.5f, -2.0f, 0.25f, 4.0f };
    static const GLfloat csn[4] = { -0.5f, 0.5f, -0.5f, 0.5f };
    GLuint tex[3], fbo[3];
    Kit k;

    // a format Metal will not blend trips its validation, so run it apart
    if (!mgl_run_in_child("gap_fragment_ops.float32_and_snorm_targets_blend_without_unorm_clamping",
                          mgl_metal_validation_env))
        return;
    if (!kitInit(&k)) return;

    tex[0] = makeTex(GL_RGBA32F, 4, 4);
    tex[1] = makeTex(GL_R32F, 4, 4);
    tex[2] = makeTex(GL_RGBA8_SNORM, 4, 4);
    for (int i = 0; i < 3; i++)
        fbo[i] = makeFbo(1, &tex[i], 0, 4, 4);

    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glClampColor(GL_CLAMP_READ_COLOR, GL_FALSE);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
    glClearBufferfv(GL_COLOR, 0, c32);
    kitDraw(&k, 2.25f, 1.0f, -1.0f, 0.5f, 0);
    checkF("RGBA32F", 1, 1, 3.75f, -1.0f, -0.75f, 4.5f, 0.0001f);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo[1]);
    glClearBufferfv(GL_COLOR, 0, c32);
    kitDraw(&k, 2.25f, 1.0f, -1.0f, 0.5f, 0);
    checkF("R32F", 1, 1, 3.75f, 0, 0, 1, 0.0001f);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo[2]);
    glClearBufferfv(GL_COLOR, 0, csn);
    kitDraw(&k, -0.75f, 0.75f, 0.25f, -0.25f, 0);
    checkF("RGBA8_SNORM", 1, 1, -1.0f, 1.0f, -0.25f, 0.25f, 0.02f);

    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glClampColor(GL_CLAMP_READ_COLOR, GL_FIXED_ONLY);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(3, fbo);
    glDeleteTextures(3, tex);
    kitFree(&k);
}

// GL 4.6 core 17.3.7: conversion follows each attachment's encoding
GPU_TEST(gap_fragment_ops, srgb_conversion_is_decided_per_attachment_in_one_draw)
{
    GLuint tex[2], fbo;
    Kit k;

    if (!kitInit(&k)) return;
    tex[0] = makeTex(GL_SRGB8_ALPHA8, 4, 4);
    tex[1] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(2, tex, 0, 4, 4);
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);

    glEnable(GL_FRAMEBUFFER_SRGB);
    glClearColor(0.25f, 0.25f, 0.25f, 0.25f);
    glClear(GL_COLOR_BUFFER_BIT);
    checkUb("sRGB clear", 0, 1, 1, 137, 137, 137, 64);
    checkUb("linear clear", 1, 1, 1, 64, 64, 64, 64);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    kitDraw(&k, 0.5f, 0.5f, 0.5f, 0.5f, 0);
    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glClearColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    checkUb("sRGB blend", 0, 1, 1, 225, 225, 225, 191);
    checkUb("linear blend", 1, 1, 1, 191, 191, 191, 191);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    kitFree(&k);
}

// GL 4.6 core 17.3.3, 17.4.2: saturating ops and the write mask
GPU_TEST(gap_fragment_ops, stencil_saturates_and_writes_only_the_bits_in_its_write_mask)
{
    static const struct { GLint preset; GLenum op; GLint ref; GLuint mask; int want; const char *what; } col[6] = {
        { 0xFF, GL_INCR, 0, 0xFF, 0xFF, "INCR at the top" },
        { 0x00, GL_DECR, 0, 0xFF, 0x00, "DECR at zero" },
        { 0xAB, GL_ZERO, 0, 0xFF, 0x00, "ZERO" },
        { 0xF0, GL_REPLACE, 0x05, 0x0F, 0xF5, "REPLACE through mask 0x0F" },
        { 0xF0, GL_INVERT, 0, 0x0F, 0xFF, "INVERT through mask 0x0F" },
        { 0x0F, GL_INCR, 0, 0xF0, 0x1F, "INCR through mask 0xF0" },
    };
    MGLTestTarget t;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 12, 2, GL_RGBA8, 1)) { kitFree(&k); SKIP("no target"); }
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glEnable(GL_SCISSOR_TEST);

    for (int i = 0; i < 6; i++)
    {
        glScissor(i * 2, 0, 2, 2);
        glStencilMask(0xFF);
        glClearBufferiv(GL_STENCIL, 0, &col[i].preset);
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_ALWAYS, col[i].ref, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, col[i].op);
        glStencilMask(col[i].mask);
        kitDraw(&k, 1, 1, 1, 1, 0);
        glDisable(GL_STENCIL_TEST);
    }

    glDisable(GL_SCISSOR_TEST);
    defaultStencil();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 6; i++)
    {
        int s = readStencil(i * 2, 0);

        CHECK_MSG(s == col[i].want, "%s: 0x%02x, want 0x%02x", col[i].what, s, col[i].want);
    }

    kitFree(&k);
    mgl_target_destroy(&t);
}

// GL 4.6 core 17.3.3, 17.4.2: back-facing polygons use the back set, even when
// drawn as lines; points and lines use the front set
GPU_TEST(gap_fragment_ops, back_faces_use_the_back_stencil_state_and_points_and_lines_the_front)
{
    static const GLint zero = 0;
    GLubyte s[16 * 16];
    MGLTestTarget t;
    int lit = 0, wrong = 0;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 1)) { kitFree(&k); SKIP("no target"); }
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glClearBufferiv(GL_STENCIL, 0, &zero);

    glEnable(GL_STENCIL_TEST);
    glStencilFuncSeparate(GL_FRONT, GL_ALWAYS, 1, 0xFF);
    glStencilFuncSeparate(GL_BACK, GL_ALWAYS, 0xF2, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glStencilMaskSeparate(GL_BACK, 0x0F);

    // a mirrored quad is back-facing
    glUniform4f(k.box, 1, -1, -1, 1);
    kitDraw(&k, 1, 1, 1, 1, 0);
    CHECK_MSG(readStencil(3, 12) == 0x02, "back-facing quad wrote 0x%02x, want 0x02", readStencil(3, 12));

    // a point at the centre and a line along row 8
    glClearBufferiv(GL_STENCIL, 0, &zero);
    glPointSize(4);
    glUniform4f(k.box, 0, 0, 0, 0);
    glDrawArrays(GL_POINTS, 0, 1);
    glUniform4f(k.box, -1, 0.0625f, 1, 0.0625f);
    glDrawArrays(GL_LINES, 0, 2);
    glPointSize(1);
    CHECK_MSG(readStencil(7, 7) == 1, "point wrote 0x%02x, want front 1", readStencil(7, 7));
    CHECK_MSG(readStencil(2, 8) == 1, "line wrote 0x%02x, want front 1", readStencil(2, 8));
    CHECK_MSG(readStencil(2, 2) == 0, "outside the point and line is 0x%02x", readStencil(2, 2));

    // a back-facing triangle in line mode is still a back-facing polygon
    glClearBufferiv(GL_STENCIL, 0, &zero);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glUniform4f(k.box, 0.5f, -0.5f, -0.5f, 0.5f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 16, 16, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, s);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    for (int i = 0; i < 16 * 16; i++)
    {
        lit += s[i] != 0;
        wrong += s[i] != 0 && s[i] != 0x02;
    }
    CHECK_MSG(lit > 0, "the outlined triangle wrote no stencil");
    CHECK_MSG(wrong == 0, "%d outline pixels did not get the back value 0x02", wrong);

    glUniform4f(k.box, -1, -1, 1, 1);
    defaultStencil();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    kitFree(&k);
    mgl_target_destroy(&t);
}

// GL 4.6 core 15.2, 17.3.5: a discarded fragment reaches no later operation
GPU_TEST(gap_fragment_ops, a_discarded_fragment_writes_no_colour_depth_or_stencil_and_is_not_counted)
{
    MGLTestTarget t;
    GLuint q, passed = 0;
    Kit k;

    if (!kitInitWith(&k, FS_DISCARD)) return;
    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 1)) { kitFree(&k); SKIP("no target"); }
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glClearColor(0, 0, 0, 1);
    glClearDepth(1.0);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 5, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);

    glGenQueries(1, &q);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    kitDraw(&k, 0, 1, 0, 1, 0.5f);
    glEndQuery(GL_SAMPLES_PASSED);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &passed);
    glDeleteQueries(1, &q);

    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    defaultStencil();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    checkUb("discarded", 0, 3, 3, 0, 0, 0, 255);
    CHECK_NEAR(readDepth(3, 3), 1.0, 0.001);
    CHECK_EQ_INT(readStencil(3, 3), 0);
    checkUb("kept", 0, 12, 3, 0, 255, 0, 255);
    CHECK_NEAR(readDepth(12, 3), 0.25, 0.001);
    CHECK_EQ_INT(readStencil(12, 3), 5);
    CHECK_EQ_UINT(passed, 8 * 16);

    kitFree(&k);
    mgl_target_destroy(&t);
}

// GL 4.6 core 17.3.3, 17.3.4, 17.3.6, 17.4.2: stencil, then depth, then blend
GPU_TEST(gap_fragment_ops, stencil_depth_and_blend_apply_in_order_in_one_draw)
{
    static const GLfloat nearDepth = 0.25f;
    static const GLint one = 1;
    MGLTestTarget t;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 1)) { kitFree(&k); SKIP("no target"); }
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glClearColor(0.25f, 0, 0, 1);
    glClearDepth(1.0);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    // left half near, top half stencil 1
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 4, 8);
    glClearBufferfv(GL_DEPTH, 0, &nearDepth);
    glScissor(0, 4, 8, 4);
    glClearBufferiv(GL_STENCIL, 0, &one);
    glDisable(GL_SCISSOR_TEST);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_EQUAL, 0, 0xFF);
    glStencilOp(GL_INCR, GL_INVERT, GL_INCR_WRAP);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    kitDraw(&k, 0.5f, 0.5f, 0, 0, 0);
    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    defaultStencil();

    // depth writes off: the test still runs but nothing is stored
    glDepthMask(GL_FALSE);
    glDepthFunc(GL_ALWAYS);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    kitDraw(&k, 1, 1, 1, 1, -1);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    checkUb("depth fail", 0, 2, 2, 64, 0, 0, 255);
    CHECK_EQ_INT(readStencil(2, 2), 0xFF);
    CHECK_NEAR(readDepth(2, 2), 0.25, 0.001);

    checkUb("all pass", 0, 6, 2, 191, 128, 0, 255);
    CHECK_EQ_INT(readStencil(6, 2), 1);
    CHECK_NEAR(readDepth(6, 2), 0.5, 0.001);

    checkUb("stencil fail over near depth", 0, 2, 6, 64, 0, 0, 255);
    CHECK_EQ_INT(readStencil(2, 6), 2);
    CHECK_NEAR(readDepth(2, 6), 0.25, 0.001);

    checkUb("stencil fail over far depth", 0, 6, 6, 64, 0, 0, 255);
    CHECK_EQ_INT(readStencil(6, 6), 2);
    CHECK_NEAR(readDepth(6, 6), 1.0, 0.001);

    kitFree(&k);
    mgl_target_destroy(&t);
}

static GLuint msFbo(GLuint *rbo, int w, int h)
{
    GLuint fbo;

    glGenRenderbuffers(1, rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, *rbo);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, *rbo);
    glViewport(0, 0, w, h);
    return fbo;
}

static void resolveInto(GLuint from, const MGLTestTarget *to)
{
    glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to->fbo);
    glBlitFramebuffer(0, 0, to->width, to->height, 0, 0, to->width, to->height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, to->fbo);
}

// GL 4.6 core 14.9.3: the inverted mask is the complement of the plain one
GPU_TEST(gap_fragment_ops, inverted_sample_coverage_covers_exactly_the_other_samples)
{
    MGLTestTarget res;
    GLuint rbo, fbo;
    unsigned char *px;
    int bad = 0, first = -1;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&res, 8, 8, GL_RGBA8, 0)) { kitFree(&k); SKIP("no target"); }
    fbo = msFbo(&rbo, 8, 8);
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_SAMPLE_COVERAGE);
    glSampleCoverage(0.5f, GL_FALSE);
    kitDraw(&k, 1, 0, 0, 1, 0);
    glSampleCoverage(0.5f, GL_TRUE);
    kitDraw(&k, 0, 1, 0, 1, 0);
    glDisable(GL_SAMPLE_COVERAGE);
    glSampleCoverage(1.0f, GL_FALSE);

    resolveInto(fbo, &res);
    px = mgl_read_rgba8(&res);
    for (int i = 0; px && i < 8 * 8; i++)
        if (abs(px[i * 4] + px[i * 4 + 1] - 255) > 3 || px[i * 4 + 2] != 0)
        {
            bad++;
            if (first < 0) first = i;
        }
    CHECK(px != NULL);
    CHECK_MSG(bad == 0, "%d pixels are not split between the two masks; first %d,%d,%d", bad,
              first >= 0 ? px[first * 4] : 0, first >= 0 ? px[first * 4 + 1] : 0, first >= 0 ? px[first * 4 + 2] : 0);
    free(px);

    glClearColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rbo);
    kitFree(&k);
    mgl_target_destroy(&res);
}

static void allCoverageOff(void)
{
    glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glEnable(GL_SAMPLE_COVERAGE);
    glSampleCoverage(0.0f, GL_FALSE);
    glEnable(GL_SAMPLE_MASK);
    glSampleMaski(0, 0);
}

static void allCoverageRestored(void)
{
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glDisable(GL_SAMPLE_COVERAGE);
    glSampleCoverage(1.0f, GL_FALSE);
    glDisable(GL_SAMPLE_MASK);
    glSampleMaski(0, 0xFFFFFFFFu);
}

static void coverageOff(int which)
{
    if (which == 0) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    if (which == 1) { glEnable(GL_SAMPLE_COVERAGE); glSampleCoverage(0.0f, GL_FALSE); }
    if (which == 2) { glEnable(GL_SAMPLE_MASK); glSampleMaski(0, 0); }
}

// GL 4.6 core 14.9.3, 17.3.1: skipped without a multisample buffer or with MULTISAMPLE off
GPU_TEST(gap_fragment_ops, alpha_to_coverage_sample_coverage_and_mask_need_multisampling)
{
    static const char *what[3] = { "alpha to coverage", "sample coverage 0", "sample mask 0" };
    MGLTestTarget single;
    GLuint rbo, fbo;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&single, 12, 4, GL_RGBA8, 0)) { kitFree(&k); SKIP("no target"); }
    fbo = msFbo(&rbo, 12, 4);
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glClearColor(1, 0, 0, 1);

    for (int ms = 0; ms < 2; ms++)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, ms ? fbo : single.fbo);
        glClear(GL_COLOR_BUFFER_BIT);
        if (ms) glDisable(GL_MULTISAMPLE);
        for (int i = 0; i < 3; i++)
        {
            glViewport(i * 4, 0, 4, 4);
            coverageOff(i);
            kitDraw(&k, 0, 1, 0, 0, 0);
            allCoverageRestored();
        }
        glEnable(GL_MULTISAMPLE);
        if (ms) resolveInto(fbo, &single);
        for (int i = 0; i < 3; i++)
        {
            GLubyte px[4] = { 0 };

            glReadPixels(i * 4 + 1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
            CHECK_MSG(px[0] == 0 && px[1] == 255 && px[3] == 0, "%s, %s: %d,%d,%d,%d, want 0,255,0,0", what[i],
                      ms ? "4 samples with MULTISAMPLE off" : "single-sample target", px[0], px[1], px[2], px[3]);
        }
    }

    glViewport(0, 0, 12, 4);
    glClearColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rbo);
    kitFree(&k);
    mgl_target_destroy(&single);
}

// GL 4.6 core 17.4.3: Clear uses only scissor, sRGB, dither and the masks
GPU_TEST(gap_fragment_ops, clears_ignore_blending_depth_stencil_and_coverage_state)
{
    static const GLfloat blue[4] = { 0, 0, 1, 1 }, far = 0.75f;
    MGLTestTarget t;

    if (!mgl_target_create(&t, 4, 4, GL_RGBA8, 1)) SKIP("no target");
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_ONE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_NEVER);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_NEVER, 0, 0xFF);
    glStencilOp(GL_ZERO, GL_ZERO, GL_ZERO);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT_AND_BACK);
    allCoverageOff();

    glClearColor(0, 1, 0, 1);
    glClearDepth(0.25);
    glClearStencil(7);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    checkUb("Clear", 0, 1, 1, 0, 255, 0, 255);
    CHECK_NEAR(readDepth(1, 1), 0.25, 0.001);
    CHECK_EQ_INT(readStencil(1, 1), 7);

    glClearBufferfv(GL_COLOR, 0, blue);
    glClearBufferfv(GL_DEPTH, 0, &far);
    checkUb("ClearBufferfv", 0, 1, 1, 0, 0, 255, 255);
    CHECK_NEAR(readDepth(1, 1), 0.75, 0.001);

    allCoverageRestored();
    glDisable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    defaultStencil();
    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glClearColor(0, 0, 0, 0);
    glClearDepth(1.0);
    glClearStencil(0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    mgl_target_destroy(&t);
}

// GL 4.6 core 17.4.2, 17.4.3: Clear writes each draw buffer through its own mask and skips NONE
GPU_TEST(gap_fragment_ops, clear_masks_each_draw_buffer_and_skips_none_slots)
{
    static const GLenum all[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };
    static const GLenum gap[3] = { GL_COLOR_ATTACHMENT0, GL_NONE, GL_COLOR_ATTACHMENT2 };
    static const GLfloat blue[4] = { 0, 0, 1, 0 };
    GLuint tex[3], fbo;

    for (int i = 0; i < 3; i++)
        tex[i] = makeTex(GL_RGBA8, 4, 4);
    fbo = makeFbo(3, tex, 0, 4, 4);
    glDrawBuffers(3, all);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glDrawBuffers(3, gap);
    glColorMaski(2, GL_FALSE, GL_TRUE, GL_FALSE, GL_FALSE);
    glClearColor(0, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    checkUb("unmasked", 0, 1, 1, 0, 255, 255, 255);
    checkUb("slot set to NONE", 1, 1, 1, 255, 0, 0, 255);
    checkUb("green only", 2, 1, 1, 255, 255, 0, 255);

    glClearBufferfv(GL_COLOR, 2, blue);
    checkUb("ClearBufferfv green only", 2, 1, 1, 255, 0, 0, 255);

    glColorMaski(2, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(3, tex);
}

// GL 4.6 core 17.4.2, 17.4.3, 17.4.3.1
GPU_TEST(gap_fragment_ops, depth_and_stencil_clears_obey_masks_scissor_and_fixed_point_clamping)
{
    static const GLfloat quarter = 0.25f, over = 1.5f, under = -0.5f, half = 0.5f;
    static const GLint f0 = 0xF0;
    MGLTestTarget t;
    Kit k;

    if (!kitInit(&k)) return;
    if (!mgl_target_create(&t, 4, 4, GL_RGBA8, 1)) { kitFree(&k); SKIP("no target"); }
    glClearBufferfi(GL_DEPTH_STENCIL, 0, 1.0f, 0);
    glClearBufferiv(GL_STENCIL, 0, &f0);

    glDepthMask(GL_FALSE);
    glClearBufferfv(GL_DEPTH, 0, &quarter);
    CHECK_NEAR(readDepth(1, 1), 1.0, 0.001);

    glStencilMask(0x0F);
    glClearBufferfi(GL_DEPTH_STENCIL, 0, 0.25f, 0x0F);
    CHECK_NEAR(readDepth(1, 1), 1.0, 0.001);
    CHECK_EQ_INT(readStencil(1, 1), 0xFF);

    glDepthMask(GL_TRUE);
    glStencilMask(0xFF);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 2, 4);
    glClearBufferfi(GL_DEPTH_STENCIL, 0, 0.5f, 3);
    glDisable(GL_SCISSOR_TEST);
    CHECK_NEAR(readDepth(0, 1), 0.5, 0.001);
    CHECK_EQ_INT(readStencil(0, 1), 3);
    CHECK_NEAR(readDepth(3, 1), 1.0, 0.001);
    CHECK_EQ_INT(readStencil(3, 1), 0xFF);

    // DEPTH24_STENCIL8 is fixed-point: the value is clamped to [0, 1]
    glClearBufferfv(GL_DEPTH, 0, &under);
    CHECK_NEAR(readDepth(1, 1), 0.0, 0.001);
    glClearBufferfv(GL_DEPTH, 0, &half);
    glClearBufferfv(GL_DEPTH, 0, &over);
    CHECK_NEAR(readDepth(1, 1), 1.0, 0.001);

    // a fragment at depth 1 fails LESS against a clamped 1
    glUseProgram(k.prog);
    glBindVertexArray(k.vao);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    kitDraw(&k, 1, 1, 1, 1, 1.0f);
    glDisable(GL_DEPTH_TEST);
    checkUb("depth 1 against a clear of 1.5", 0, 1, 1, 0, 0, 0, 255);

    glClearColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    kitFree(&k);
    mgl_target_destroy(&t);
}

// GL 4.6 core 17.3.3, 17.3.4, 17.3.6, 17.3.9, 22.1
GPU_TEST(gap_fragment_ops, fragment_op_setters_refuse_wrong_enums_and_indices_and_keep_their_state)
{
    GLint most = 0;
    GLboolean b;

    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &most);

    EXPECT_ERR(glDepthFunc(GL_KEEP), GL_INVALID_ENUM);
    CHECK_EQ_INT(getInt(GL_DEPTH_FUNC), GL_LESS);
    EXPECT_ERR(glStencilFunc(GL_KEEP, 1, 0xFF), GL_INVALID_ENUM);
    CHECK_EQ_INT(getInt(GL_STENCIL_FUNC), GL_ALWAYS);
    CHECK_EQ_INT(getInt(GL_STENCIL_REF), 0);
    EXPECT_ERR(glStencilOp(GL_KEEP, GL_ALWAYS, GL_REPLACE), GL_INVALID_ENUM);
    CHECK_EQ_INT(getInt(GL_STENCIL_PASS_DEPTH_PASS), GL_KEEP);
    EXPECT_ERR(glStencilOpSeparate(GL_FRONT, GL_KEEP, GL_KEEP, GL_INCR + 100), GL_INVALID_ENUM);
    EXPECT_ERR(glBlendEquation(GL_LESS), GL_INVALID_ENUM);
    CHECK_EQ_INT(getInt(GL_BLEND_EQUATION_RGB), GL_FUNC_ADD);
    EXPECT_ERR(glBlendFunc(GL_FUNC_ADD, GL_ONE), GL_INVALID_ENUM);
    EXPECT_ERR(glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_LESS), GL_INVALID_ENUM);
    CHECK_EQ_INT(getInt(GL_BLEND_DST_ALPHA), GL_ZERO);
    EXPECT_ERR(glLogicOp(GL_ZERO), GL_INVALID_VALUE);
    EXPECT_ERR(glLogicOp(GL_FUNC_ADD), GL_INVALID_VALUE);
    CHECK_EQ_INT(getInt(GL_LOGIC_OP_MODE), GL_COPY);

    EXPECT_ERR(b = glIsEnabledi(GL_BLEND, (GLuint)most), GL_INVALID_VALUE);
    (void)b;
    EXPECT_ERR(glEnablei(GL_BLEND, (GLuint)most), GL_INVALID_VALUE);
    EXPECT_ERR(glBlendFunci((GLuint)most, GL_ONE, GL_ONE), GL_INVALID_VALUE);
    EXPECT_ERR(glBlendEquationSeparatei((GLuint)most, GL_MIN, GL_MIN), GL_INVALID_VALUE);
    for (GLuint i = 0; i < (GLuint)most; i++)
        CHECK_MSG(!glIsEnabledi(GL_BLEND, i), "draw buffer %u blending after a refused Enablei", i);
    CHECK_EQ_INT(getInt(GL_BLEND_SRC_RGB), GL_ONE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}
