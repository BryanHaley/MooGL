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
 * KHR_blend_equation_advanced.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "mgl_test.h"
#include "harness.h"

#ifndef GL_MULTIPLY_KHR
#define GL_MULTIPLY_KHR       0x9294
#define GL_HSL_LUMINOSITY_KHR 0x92B0
#endif

static const char *VS =
    "#version 450\n"
    "layout(location = 0) in vec2 p;\n"
    "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";

static const char *FS_ALL =
    "#version 450\n"
    "#extension GL_KHR_blend_equation_advanced : require\n"
    "layout(blend_support_all_equations) out;\n"
    "layout(location = 0) out vec4 o;\n"
    "uniform vec4 c;\n"
    "void main() { o = c; }\n";

static const char *FS_MULTIPLY_ONLY =
    "#version 450\n"
    "#extension GL_KHR_blend_equation_advanced : require\n"
    "layout(blend_support_multiply) out;\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = vec4(0.5); }\n";

static const GLenum kEq[] = { 0x9294, 0x9295, 0x9296, 0x9297, 0x9298, 0x9299, 0x929A, 0x929B,
                              0x929C, 0x929E, 0x92A0, 0x92AD, 0x92AE, 0x92AF, 0x92B0 };

static float lum(const float *c) { return 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }
static float mn(const float *c) { return fminf(c[0], fminf(c[1], c[2])); }
static float mx(const float *c) { return fmaxf(c[0], fmaxf(c[1], c[2])); }

static void setLum(const float *base, const float *l, float *out)
{
    float d = lum(l) - lum(base), c[3], cl, lo, hi;

    for (int i = 0; i < 3; i++)
        c[i] = base[i] + d;
    cl = lum(c);
    lo = mn(c);
    hi = mx(c);
    for (int i = 0; i < 3; i++)
    {
        if (lo < 0.0f)
            c[i] = cl + (c[i] - cl) * cl / (cl - lo);
        if (hi > 1.0f)
            c[i] = cl + (c[i] - cl) * (1.0f - cl) / (hi - cl);
        out[i] = c[i];
    }
}

static void setLumSat(const float *base, const float *s, const float *l, float *out)
{
    float sb = mx(base) - mn(base), c[3];

    for (int i = 0; i < 3; i++)
        c[i] = sb > 0.0f ? (base[i] - mn(base)) * (mx(s) - mn(s)) / sb : 0.0f;
    setLum(c, l, out);
}

// GL_KHR_blend_equation_advanced's f(Cs, Cd), on unpremultiplied colours
static void blendF(GLenum eq, const float *s, const float *d, float *f)
{
    if (eq >= 0x92AD)
    {
        if (eq == 0x92AD) setLumSat(s, d, d, f);
        else if (eq == 0x92AE) setLumSat(d, s, d, f);
        else if (eq == 0x92AF) setLum(s, d, f);
        else setLum(d, s, f);
        return;
    }
    for (int i = 0; i < 3; i++)
    {
        float a = s[i], b = d[i];

        switch (eq)
        {
            case 0x9294: f[i] = a * b; break;
            case 0x9295: f[i] = a + b - a * b; break;
            case 0x9296: f[i] = b <= 0.5f ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b); break;
            case 0x9297: f[i] = fminf(a, b); break;
            case 0x9298: f[i] = fmaxf(a, b); break;
            case 0x9299: f[i] = b <= 0 ? 0 : a >= 1 ? 1 : fminf(1, b / (1 - a)); break;
            case 0x929A: f[i] = b >= 1 ? 1 : a <= 0 ? 0 : 1 - fminf(1, (1 - b) / a); break;
            case 0x929B: f[i] = a <= 0.5f ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b); break;
            case 0x929C:
                f[i] = a <= 0.5f ? b - (1 - 2 * a) * b * (1 - b)
                     : b <= 0.25f ? b + (2 * a - 1) * b * ((16 * b - 12) * b + 3)
                     : b + (2 * a - 1) * (sqrtf(b) - b);
                break;
            case 0x929E: f[i] = fabsf(b - a); break;
            default:     f[i] = a + b - 2 * a * b; break;
        }
    }
}

static GLuint build(const char *fs)
{
    char log[2048];
    GLuint p = mgl_build_program(VS, fs, log, sizeof log);

    CHECK_MSG(p != 0, "program did not link: %s", log);
    return p;
}

REAL_GPU_TEST(blend_advanced, every_equation_blends_like_the_spec)
{
    // premultiplied: source (0.5, 0.8, 0.1) at 0.6, destination cleared below
    static const float src[4] = { 0.30f, 0.48f, 0.06f, 0.6f };
    MGLTestTarget t;
    GLuint prog = build(FS_ALL), vao, vbo;
    unsigned char *px;

    if (!prog || !mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    glViewport(0, 0, 8, 8);
    glUseProgram(prog);
    glUniform4fv(glGetUniformLocation(prog, "c"), 1, src);
    vao = mgl_fullscreen_quad(&vbo);
    glEnable(GL_BLEND);

    for (unsigned e = 0; e < sizeof kEq / sizeof kEq[0]; e++)
    {
        float d[4], cs[3], cd[3], f[3], want[4], p0, p1, p2;
        unsigned char got[4];

        glClearColor(0.6f, 0.3f, 0.2f, 0.8f);
        glClear(GL_COLOR_BUFFER_BIT);
        px = mgl_read_rgba8(&t);
        if (!px)
            break;
        for (int i = 0; i < 4; i++)
            d[i] = px[i] / 255.0f;
        free(px);

        glBlendEquation(kEq[e]);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        px = mgl_read_rgba8(&t);
        if (!px)
            break;
        memcpy(got, px, 4);
        free(px);

        for (int i = 0; i < 3; i++)
        {
            cs[i] = src[i] / src[3];
            cd[i] = d[i] / d[3];
        }
        blendF(kEq[e], cs, cd, f);
        p0 = src[3] * d[3];
        p1 = src[3] * (1 - d[3]);
        p2 = d[3] * (1 - src[3]);
        for (int i = 0; i < 3; i++)
            want[i] = f[i] * p0 + cs[i] * p1 + cd[i] * p2;
        want[3] = p0 + p1 + p2;

        for (int i = 0; i < 4; i++)
            CHECK_MSG(fabsf(got[i] - want[i] * 255.0f) <= 2.0f, "equation 0x%x channel %d: got %d, want %.1f",
                      kEq[e], i, got[i], want[i] * 255.0f);
    }

    glBlendEquation(GL_FUNC_ADD);
    glDisable(GL_BLEND);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

GPU_TEST(blend_advanced, draws_that_break_the_rules_are_errors)
{
    MGLTestTarget t;
    GLuint prog = build(FS_MULTIPLY_ONLY), vao, vbo, tex, fbo;
    GLenum two[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };

    if (!prog || !mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    glUseProgram(prog);
    vao = mgl_fullscreen_quad(&vbo);
    glEnable(GL_BLEND);

    // the separate forms take only the basic equations
    glBlendEquationSeparate(GL_MULTIPLY_KHR, GL_MULTIPLY_KHR);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glBlendEquation(GL_MULTIPLY_KHR);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // with blending off, or a basic equation, the rules do not apply
    glBlendEquation(GL_HSL_LUMINOSITY_KHR);
    glDisable(GL_BLEND);
    glDrawArrays(GL_TRIANGLES, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glDrawArrays(GL_TRIANGLES, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // the shader does not allow this one
    glBlendEquation(GL_HSL_LUMINOSITY_KHR);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // more than one draw buffer
    glBlendEquation(GL_MULTIPLY_KHR);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, (GLint *)&fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 8, 8);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, tex, 0);
    glDrawBuffers(2, two);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // blending off: the equation does not matter
    glDisable(GL_BLEND);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDrawBuffers(1, two);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
    glDeleteTextures(1, &tex);
    glBlendEquation(GL_FUNC_ADD);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}
