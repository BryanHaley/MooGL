/*
 * test_core_coverage.c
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
 * Core profile sampling, raster, blending and conditional render checks.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"

#define ROW 8

static const char *VS =
    "#version 460 core\n"
    "layout(location = 0) in vec2 p;\n"
    "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";

// Draws fs over an 8x1 RGBA32F target and reads the row back. 0 on failure.
static int drawRow8(const char *fs, float px[ROW][4])
{
    static const float neg[4] = { -9.0f, -9.0f, -9.0f, -9.0f };
    MGLTestTarget t;
    char log[4096] = { 0 };
    GLuint prog, vao, vbo = 0;
    int ok;

    prog = mgl_build_program(VS, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not build: %s", log);
    if (!prog) return 0;

    // the target binds its colour texture on the active unit
    glActiveTexture(GL_TEXTURE31);
    ok = mgl_target_create(&t, ROW, 1, GL_RGBA32F, 0);
    glActiveTexture(GL_TEXTURE0);
    CHECK_MSG(ok, "no RGBA32F target");
    if (!ok)
    {
        glDeleteProgram(prog);
        return 0;
    }

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glClearBufferfv(GL_COLOR, 0, neg);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    memset(px, 0, sizeof(float) * ROW * 4);
    glReadPixels(0, 0, ROW, 1, GL_RGBA, GL_FLOAT, px);

    glUseProgram(0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
    glDeleteProgram(prog);

    return 1;
}

static GLuint makeSampler(GLenum min, GLenum mag)
{
    GLuint s = 0;

    glGenSamplers(1, &s);
    glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, (GLint)min);
    glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, (GLint)mag);
    return s;
}

static void levelR32F(GLenum target, GLint level, GLsizei w, GLsizei h, float v)
{
    float d[64];

    for (int i = 0; i < w * h; i++) d[i] = v;
    glTexImage2D(target, level, GL_R32F, w, h, 0, GL_RED, GL_FLOAT, d);
}

// 8x8 R32F texture whose level i holds i + 1 everywhere
static GLuint mipChainR32F(int levels)
{
    GLuint tex = 0;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    for (int i = 0; i < levels; i++)
        levelR32F(GL_TEXTURE_2D, i, 8 >> i, 8 >> i, (float)(i + 1));
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

static void checkPx(const float px[ROW][4], int col, const float want[4], float tol)
{
    int ok = 1;

    for (int c = 0; c < 4; c++)
        if (!(fabsf(px[col][c] - want[c]) <= tol)) ok = 0;

    CHECK_MSG(ok, "column %d: got (%g, %g, %g, %g), want (%g, %g, %g, %g)", col,
              px[col][0], px[col][1], px[col][2], px[col][3],
              want[0], want[1], want[2], want[3]);
}

static float srgbToLinear(GLubyte v)
{
    float c = v / 255.0f;

    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

// GL 4.6 core 8.14.2, table 8.20
GPU_TEST(core_coverage, wrap_modes_pick_texels_as_table_8_20_says)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D rep;\n"
        "layout(binding = 1) uniform sampler2D mir;\n"
        "layout(binding = 2) uniform sampler2D mce;\n"
        "out vec4 o;\n"
        "const float s[8] = float[8](-0.125, 1.125, 1.875, -0.125, -0.375, 1.5, -1.6, 2.375);\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec2 uv = vec2(s[i], 0.5);\n"
        "    float v;\n"
        "    if (i == 0 || i == 7) v = textureLod(rep, uv, 0.0).r;\n"
        "    else if (i <= 3) v = textureLod(mir, uv, 0.0).r;\n"
        "    else v = textureLod(mce, uv, 0.0).r;\n"
        "    o = vec4(v);\n"
        "}\n";
    static const float texels[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    static const float want[ROW] = { 4, 4, 1, 1, 2, 4, 4, 2 };
    static const GLenum wrap[3] = { GL_REPEAT, GL_MIRRORED_REPEAT, GL_MIRROR_CLAMP_TO_EDGE };
    float px[ROW][4];
    GLuint tex = 0, smp[3];

    mgl_drain_errors();
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, 4, 1, 0, GL_RED, GL_FLOAT, texels);

    for (int i = 0; i < 3; i++)
    {
        smp[i] = makeSampler(GL_NEAREST, GL_NEAREST);
        glSamplerParameteri(smp[i], GL_TEXTURE_WRAP_S, (GLint)wrap[i]);
        glBindTextureUnit((GLuint)i, tex);
        glBindSampler((GLuint)i, smp[i]);
    }

    if (drawRow8(FS, px))
        for (int i = 0; i < ROW; i++)
            CHECK_MSG(px[i][0] == want[i], "column %d read texel value %g, want %g", i, px[i][0], want[i]);

    for (int i = 0; i < 3; i++) glBindSampler((GLuint)i, 0);
    glDeleteSamplers(3, smp);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.1 (lod_min, lod_max) and 8.14.3 (eq. 8.14 to 8.16)
REAL_GPU_TEST(core_coverage, mipmap_level_follows_lod_and_the_lod_clamps)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D nn;\n"
        "layout(binding = 1) uniform sampler2D nl;\n"
        "layout(binding = 2) uniform sampler2D maxlod1;\n"
        "layout(binding = 3) uniform sampler2D minlod2;\n"
        "out vec4 o;\n"
        "const float lod[8] = float[8](1.4, 1.6, 9.0, 1.25, 2.5, 7.0, 3.0, 0.0);\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec2 uv = vec2(0.5);\n"
        "    float v;\n"
        "    if (i < 3) v = textureLod(nn, uv, lod[i]).r;\n"
        "    else if (i < 6) v = textureLod(nl, uv, lod[i]).r;\n"
        "    else if (i == 6) v = textureLod(maxlod1, uv, lod[i]).r;\n"
        "    else v = textureLod(minlod2, uv, lod[i]).r;\n"
        "    o = vec4(v);\n"
        "}\n";
    static const float want[ROW] = { 2, 3, 4, 2.25f, 3.5f, 4, 2, 3 };
    float px[ROW][4];
    GLuint tex, smp[4];

    mgl_drain_errors();
    tex = mipChainR32F(4);
    smp[0] = makeSampler(GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
    smp[1] = makeSampler(GL_NEAREST_MIPMAP_LINEAR, GL_NEAREST);
    smp[2] = makeSampler(GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
    glSamplerParameterf(smp[2], GL_TEXTURE_MAX_LOD, 1.0f);
    smp[3] = makeSampler(GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
    glSamplerParameterf(smp[3], GL_TEXTURE_MIN_LOD, 2.0f);

    for (GLuint i = 0; i < 4; i++)
    {
        glBindTextureUnit(i, tex);
        glBindSampler(i, smp[i]);
    }

    if (drawRow8(FS, px))
        for (int i = 0; i < ROW; i++)
            CHECK_MSG(fabsf(px[i][0] - want[i]) <= 0.02f, "column %d read %g, want %g", i, px[i][0], want[i]);

    for (GLuint i = 0; i < 4; i++) glBindSampler(i, 0);
    glDeleteSamplers(4, smp);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.24, eq. 8.17; alpha is left alone
REAL_GPU_TEST(core_coverage, srgb_texels_are_decoded_to_linear)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D rgba;\n"
        "layout(binding = 1) uniform sampler2D rgb;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    o = int(gl_FragCoord.x) == 0 ? texture(rgba, vec2(0.5)) : texture(rgb, vec2(0.5));\n"
        "}\n";
    static const GLubyte a[4] = { 128, 64, 255, 128 }, b[4] = { 5, 188, 0, 0 };
    float px[ROW][4];
    GLuint tex[2];

    mgl_drain_errors();
    glGenTextures(2, tex);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, a);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, b);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindTextureUnit(0, tex[0]);
    glBindTextureUnit(1, tex[1]);

    if (drawRow8(FS, px))
    {
        checkPx(px, 0, (const float[4]){ srgbToLinear(a[0]), srgbToLinear(a[1]), 1.0f, 128 / 255.0f }, 0.003f);
        checkPx(px, 1, (const float[4]){ srgbToLinear(b[0]), srgbToLinear(b[1]), 0.0f, 1.0f }, 0.003f);
    }

    glDeleteTextures(2, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// EXT_texture_sRGB_decode: GL_SKIP_DECODE_EXT reads the stored bytes as they
// are, and a bound sampler's setting wins over the texture's
GPU_TEST(core_coverage, skip_decode_reads_srgb_texels_as_stored)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D a;\n"
        "layout(binding = 1) uniform sampler2D b;\n"
        "out vec4 o;\n"
        "void main() { o = int(gl_FragCoord.x) == 0 ? texture(a, vec2(0.5)) : texture(b, vec2(0.5)); }\n";
    static const GLubyte texel[4] = { 128, 64, 255, 255 };
    float px[ROW][4];
    GLuint tex, sampler;
    GLint got = 0;

    mgl_drain_errors();
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SRGB_DECODE_EXT, &got);
    CHECK_EQ_INT(got, GL_DECODE_EXT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SRGB_DECODE_EXT, GL_SKIP_DECODE_EXT);
    glBindTexture(GL_TEXTURE_2D, 0);

    // unit 1 has the same texture with a sampler that decodes
    glGenSamplers(1, &sampler);
    glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glSamplerParameteri(sampler, GL_TEXTURE_SRGB_DECODE_EXT, GL_DECODE_EXT);
    glBindTextureUnit(0, tex);
    glBindTextureUnit(1, tex);
    glBindSampler(1, sampler);

    if (drawRow8(FS, px))
    {
        checkPx(px, 0, (const float[4]){ 128 / 255.0f, 64 / 255.0f, 1.0f, 1.0f }, 0.003f);
        checkPx(px, 1, (const float[4]){ srgbToLinear(texel[0]), srgbToLinear(texel[1]), 1.0f, 1.0f }, 0.003f);
    }

    glBindSampler(1, 0);
    glDeleteSamplers(1, &sampler);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// EXT_texture_sRGB_decode: texelFetch decodes whatever the decode setting
GPU_TEST(core_coverage, texel_fetch_decodes_srgb_even_when_decoding_is_skipped)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D a;\n"
        "out vec4 o;\n"
        "void main() { o = texelFetch(a, ivec2(0), 0); }\n";
    static const GLubyte texel[4] = { 128, 64, 255, 255 };
    float px[ROW][4];
    GLuint tex;

    mgl_drain_errors();
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SRGB_DECODE_EXT, GL_SKIP_DECODE_EXT);
    glBindTextureUnit(0, tex);

    if (drawRow8(FS, px))
        checkPx(px, 0, (const float[4]){ srgbToLinear(texel[0]), srgbToLinear(texel[1]), 1.0f, 1.0f }, 0.003f);

    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// EXT_texture_format_BGRA8888: GL_BGRA names an unsized four-channel format
GPU_TEST(core_coverage, bgra_is_an_internal_format)
{
    static const GLubyte bgra[4] = { 10, 20, 30, 40 };
    GLubyte rgba[4] = { 0 };
    GLuint tex;

    mgl_drain_errors();
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_BGRA, 1, 1, 0, GL_BGRA, GL_UNSIGNED_BYTE, bgra);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    CHECK_MSG(rgba[0] == 30 && rgba[1] == 20 && rgba[2] == 10 && rgba[3] == 40, "read %d,%d,%d,%d",
              rgba[0], rgba[1], rgba[2], rgba[3]);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

#define W 16

// Draws fs over a 16x1 RGBA32F target and reads the row back. 0 on failure.
static int drawRowVS(const char *vs, const char *fs, float px[W][4])
{
    static const float neg[4] = { -9.0f, -9.0f, -9.0f, -9.0f };
    MGLTestTarget t;
    char log[4096] = { 0 };
    GLuint prog, vao, vbo = 0;
    int ok;

    prog = mgl_build_program(vs, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not build: %s", log);
    if (!prog) return 0;

    // the target binds its colour texture on the active unit
    glActiveTexture(GL_TEXTURE31);
    ok = mgl_target_create(&t, W, 1, GL_RGBA32F, 0);
    glActiveTexture(GL_TEXTURE0);
    CHECK_MSG(ok, "no RGBA32F target");
    if (!ok)
    {
        glDeleteProgram(prog);
        return 0;
    }

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glClearBufferfv(GL_COLOR, 0, neg);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    memset(px, 0, sizeof(float) * W * 4);
    glReadPixels(0, 0, W, 1, GL_RGBA, GL_FLOAT, px);

    glUseProgram(0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
    glDeleteProgram(prog);

    return 1;
}

static int drawRow(const char *fs, float px[W][4])
{
    return drawRowVS(VS, fs, px);
}

static GLuint newTex(GLenum target)
{
    GLuint t = 0;

    glCreateTextures(target, 1, &t);
    return t;
}

static void setFilter(GLuint tex, GLenum min, GLenum mag)
{
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, (GLint)min);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, (GLint)mag);
}

static void setWrap(GLuint tex, GLenum wrap)
{
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, (GLint)wrap);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, (GLint)wrap);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_R, (GLint)wrap);
}

static GLuint newSampler(GLenum min, GLenum mag, GLenum wrap)
{
    GLuint s = 0;

    glCreateSamplers(1, &s);
    glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, (GLint)min);
    glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, (GLint)mag);
    glSamplerParameteri(s, GL_TEXTURE_WRAP_S, (GLint)wrap);
    glSamplerParameteri(s, GL_TEXTURE_WRAP_T, (GLint)wrap);
    glSamplerParameteri(s, GL_TEXTURE_WRAP_R, (GLint)wrap);
    return s;
}

static void unbindUnits(GLuint n)
{
    for (GLuint u = 0; u < n; u++)
    {
        glBindTextureUnit(u, 0);
        glBindSampler(u, 0);
    }
}

static void checkRed(const float px[W][4], int col, float want, float tol)
{
    CHECK_MSG(fabsf(px[col][0] - want) <= tol, "column %d read %g, want %g", col, px[col][0], want);
}

// GL 4.6 core 8.14.2 (LINEAR) and 8.15: weights of the two nearest texels per axis
GPU_TEST(core_coverage, linear_filtering_weights_the_nearest_texels_on_each_target)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler1D c1;\n"
        "layout(binding = 1) uniform sampler1D r1;\n"
        "layout(binding = 2) uniform sampler2D t2;\n"
        "layout(binding = 3) uniform sampler1DArray a1;\n"
        "layout(binding = 4) uniform sampler2DArray a2;\n"
        "layout(binding = 5) uniform sampler3D t3;\n"
        "layout(binding = 6) uniform sampler2D f32;\n"
        "layout(binding = 7) uniform sampler2D d32;\n"
        "layout(binding = 8) uniform sampler2D d16;\n"
        "layout(binding = 9) uniform sampler2D u8;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float r[12] = float[12](\n"
        "        textureLod(c1, 0.3125, 0.0).r, textureLod(c1, 0.0, 0.0).r,\n"
        "        textureLod(r1, 0.0, 0.0).r,\n"
        "        textureLod(t2, vec2(0.5), 0.0).r, textureLod(t2, vec2(0.375, 0.625), 0.0).r,\n"
        "        textureLod(a1, vec2(0.5, 0.6), 0.0).r, textureLod(a2, vec3(0.5, 0.5, 1.4), 0.0).r,\n"
        "        textureLod(t3, vec3(0.5, 0.5, 0.3125), 0.0).r,\n"
        "        textureLod(f32, vec2(0.3125, 0.5), 0.0).r,\n"
        "        textureLod(d32, vec2(0.5), 0.0).r, textureLod(d16, vec2(0.5), 0.0).r,\n"
        "        textureLod(u8, vec2(0.5), 0.0).r);\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    o = vec4(i < 12 ? r[i] : 0.0);\n"
        "}\n";
    static const float ramp[4] = { 0, 1, 2, 3 };
    static const float arr[4] = { 0, 0, 10, 20 };
    static const float dep[2] = { 0.25f, 0.75f };
    static const GLubyte unorm[8] = { 0, 0, 0, 255, 255, 0, 0, 255 };
    static const float want[12] = { 0.75f, 0, 1.5f, 1.5f, 1.75f, 15, 15, 0.75f, 0.75f, 0.5f, 0.5f, 0.5f };
    float px[W][4];
    GLuint tex[9], smp[2];

    mgl_drain_errors();
    tex[0] = newTex(GL_TEXTURE_1D);
    glTextureStorage1D(tex[0], 1, GL_R16F, 4);
    glTextureSubImage1D(tex[0], 0, 0, 4, GL_RED, GL_FLOAT, ramp);
    tex[1] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[1], 1, GL_R16F, 2, 2);
    glTextureSubImage2D(tex[1], 0, 0, 0, 2, 2, GL_RED, GL_FLOAT, ramp);
    tex[2] = newTex(GL_TEXTURE_1D_ARRAY);
    glTextureStorage2D(tex[2], 1, GL_R16F, 2, 2);
    glTextureSubImage2D(tex[2], 0, 0, 0, 2, 2, GL_RED, GL_FLOAT, arr);
    tex[3] = newTex(GL_TEXTURE_2D_ARRAY);
    glTextureStorage3D(tex[3], 1, GL_R16F, 2, 1, 2);
    glTextureSubImage3D(tex[3], 0, 0, 0, 0, 2, 1, 2, GL_RED, GL_FLOAT, arr);
    tex[4] = newTex(GL_TEXTURE_3D);
    glTextureStorage3D(tex[4], 1, GL_R16F, 1, 1, 4);
    glTextureSubImage3D(tex[4], 0, 0, 0, 0, 1, 1, 4, GL_RED, GL_FLOAT, ramp);
    tex[5] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[5], 1, GL_R32F, 4, 1);
    glTextureSubImage2D(tex[5], 0, 0, 0, 4, 1, GL_RED, GL_FLOAT, ramp);
    tex[6] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[6], 1, GL_DEPTH_COMPONENT32F, 2, 1);
    glTextureSubImage2D(tex[6], 0, 0, 0, 2, 1, GL_DEPTH_COMPONENT, GL_FLOAT, dep);
    tex[7] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[7], 1, GL_DEPTH_COMPONENT16, 2, 1);
    glTextureSubImage2D(tex[7], 0, 0, 0, 2, 1, GL_DEPTH_COMPONENT, GL_FLOAT, dep);
    tex[8] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[8], 1, GL_RGBA8, 2, 1);
    glTextureSubImage2D(tex[8], 0, 0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, unorm);

    for (int i = 0; i < 9; i++)
    {
        setFilter(tex[i], GL_LINEAR, GL_LINEAR);
        setWrap(tex[i], GL_CLAMP_TO_EDGE);
    }

    smp[0] = newSampler(GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
    smp[1] = newSampler(GL_LINEAR, GL_LINEAR, GL_REPEAT);
    glBindTextureUnit(0, tex[0]);
    glBindSampler(0, smp[0]);
    glBindTextureUnit(1, tex[0]);
    glBindSampler(1, smp[1]);
    for (GLuint u = 2; u < 10; u++) glBindTextureUnit(u, tex[u - 1]);

    if (drawRow(FS, px))
        for (int i = 0; i < 12; i++)
            checkRed(px, i, want[i], 0.01f);

    unbindUnits(10);
    glDeleteSamplers(2, smp);
    glDeleteTextures(9, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.1 (magnified when lambda <= 0), 8.14.3 and 8.15
GPU_TEST(core_coverage, min_and_mag_filters_switch_at_lod_zero_and_mipmap_filters_blend_levels)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D magLinMinNear;\n"
        "layout(binding = 1) uniform sampler2D magNearMinLin;\n"
        "layout(binding = 2) uniform sampler2D linMipNear;\n"
        "layout(binding = 3) uniform sampler2D linMipLin;\n"
        "layout(binding = 4) uniform sampler2D own;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    vec2 c = vec2(0.5);\n"
        "    float r[11] = float[11](\n"
        "        textureLod(magLinMinNear, c, -1.0).r, textureLod(magLinMinNear, c, 1.0).r,\n"
        "        textureLod(magNearMinLin, c, -1.0).r, textureLod(magNearMinLin, c, 1.0).r,\n"
        "        textureLod(linMipNear, c, 1.4).r, textureLod(linMipNear, c, 0.4).r,\n"
        "        textureLod(linMipLin, c, 0.5).r, textureLod(linMipLin, c, 1.75).r,\n"
        "        textureLod(linMipLin, c, 5.0).r,\n"
        "        textureLod(own, c, 0.0).r, textureLod(own, c, 1.25).r);\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    o = vec4(i < 11 ? r[i] : 0.0);\n"
        "}\n";
    static const float l0[4] = { 0, 1, 2, 3 }, l1[2] = { 10, 20 }, l2[1] = { 40 };
    static const float want[11] = { 1.5f, 2, 2, 1.5f, 15, 1.5f, 8.25f, 33.75f, 40, 2, 25 };
    float px[W][4];
    GLuint tex, smp[4];

    mgl_drain_errors();
    tex = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex, 3, GL_R16F, 4, 1);
    glTextureSubImage2D(tex, 0, 0, 0, 4, 1, GL_RED, GL_FLOAT, l0);
    glTextureSubImage2D(tex, 1, 0, 0, 2, 1, GL_RED, GL_FLOAT, l1);
    glTextureSubImage2D(tex, 2, 0, 0, 1, 1, GL_RED, GL_FLOAT, l2);
    setWrap(tex, GL_CLAMP_TO_EDGE);
    setFilter(tex, GL_NEAREST_MIPMAP_LINEAR, GL_NEAREST);

    smp[0] = newSampler(GL_NEAREST, GL_LINEAR, GL_CLAMP_TO_EDGE);
    smp[1] = newSampler(GL_LINEAR, GL_NEAREST, GL_CLAMP_TO_EDGE);
    smp[2] = newSampler(GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, GL_CLAMP_TO_EDGE);
    smp[3] = newSampler(GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
    for (GLuint u = 0; u < 5; u++)
    {
        glBindTextureUnit(u, tex);
        if (u < 4) glBindSampler(u, smp[u]);
    }

    if (drawRow(FS, px))
        for (int i = 0; i < 11; i++)
            checkRed(px, i, want[i], 0.02f + want[i] * 0.005f);

    unbindUnits(5);
    glDeleteSamplers(4, smp);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

static const char *QUAD_VS =
    "#version 460 core\n"
    "uniform float z;\n"
    "const vec2 P[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));\n"
    "void main() { gl_Position = vec4(P[gl_VertexID], z, 1.0); }\n";

static const char *GREEN_FS =
    "#version 460 core\n"
    "out vec4 o;\n"
    "void main() { o = vec4(0, 1, 0, 1); }\n";

static GLuint compileStage(GLenum type, const char *src, char *log, int log_size)
{
    GLuint sh = glCreateShader(type);
    GLint ok = 0;

    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);

    if (!ok)
    {
        glGetShaderInfoLog(sh, log_size, NULL, log);
        glDeleteShader(sh);
        return 0;
    }

    return sh;
}

// gs and varying may be NULL; 0 if a stage fails
static GLuint linkWith(const char *vs, const char *gs, const char *fs, const char *varying)
{
    const char *src[3] = { vs, gs, fs };
    static const GLenum type[3] = { GL_VERTEX_SHADER, GL_GEOMETRY_SHADER, GL_FRAGMENT_SHADER };
    GLuint prog = glCreateProgram();
    char log[2048] = "";
    GLint ok = 0;

    for (int i = 0; i < 3; i++)
    {
        GLuint sh;

        if (!src[i])
            continue;

        sh = compileStage(type[i], src[i], log, sizeof log);
        if (!sh)
        {
            CHECK_MSG(0, "compile: %s", log);
            glDeleteProgram(prog);
            return 0;
        }

        glAttachShader(prog, sh);
        glDeleteShader(sh);
    }

    if (varying)
        glTransformFeedbackVaryings(prog, 1, &varying, GL_INTERLEAVED_ATTRIBS);

    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);

    if (!ok)
    {
        glGetProgramInfoLog(prog, sizeof log, NULL, log);
        CHECK_MSG(0, "link: %s", log);
        glDeleteProgram(prog);
        return 0;
    }

    return prog;
}

static GLuint buildProg(const char *vs, const char *fs)
{
    return linkWith(vs, NULL, fs, NULL);
}

static GLuint emptyVao(void)
{
    GLuint vao;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    return vao;
}

static GLuint queryResult(GLuint q)
{
    GLuint v = 0xDEAD;

    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &v);
    return v;
}

static const char *XFB_VS =
    "#version 460 core\n"
    "out float v;\n"
    "void main() { v = float(gl_VertexID); gl_Position = vec4(0, 0, 0, 1); gl_PointSize = 1.0; }\n";

static GLuint floatBuffer(GLenum target, int count, float fill)
{
    float data[16];
    GLuint b;

    for (int i = 0; i < count; i++)
        data[i] = fill;

    glGenBuffers(1, &b);
    glBindBuffer(target, b);
    glBufferData(target, count * (GLsizeiptr)sizeof(float), data, GL_DYNAMIC_COPY);
    return b;
}

typedef struct { GLuint generated, written, overflow, stream_overflow; float data[8]; } XfbRun;

static void recordTriangles(GLuint prog, int buffer_floats, int vertices, XfbRun *r)
{
    GLuint xfb, buf, vao, q[4];

    glGenTransformFeedbacks(1, &xfb);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, xfb);
    buf = floatBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, buffer_floats, -1.0f);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
    vao = emptyVao();
    glGenQueries(4, q);
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);

    glBeginQuery(GL_PRIMITIVES_GENERATED, q[0]);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q[1]);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_OVERFLOW, q[2]);
    glBeginQueryIndexed(GL_TRANSFORM_FEEDBACK_STREAM_OVERFLOW, 0, q[3]);
    glBeginTransformFeedback(GL_TRIANGLES);
    glDrawArrays(GL_TRIANGLES, 0, vertices);
    glEndTransformFeedback();
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
    glEndQuery(GL_TRANSFORM_FEEDBACK_OVERFLOW);
    glEndQueryIndexed(GL_TRANSFORM_FEEDBACK_STREAM_OVERFLOW, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    r->generated = queryResult(q[0]);
    r->written = queryResult(q[1]);
    r->overflow = queryResult(q[2]);
    r->stream_overflow = queryResult(q[3]);
    memset(r->data, 0, sizeof r->data);
    glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buffer_floats * (GLsizeiptr)sizeof(float), r->data);

    glDisable(GL_RASTERIZER_DISCARD);
    glUseProgram(0);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 0);
    glDeleteQueries(4, q);
    glDeleteTransformFeedbacks(1, &xfb);
    glDeleteBuffers(1, &buf);
    glDeleteVertexArrays(1, &vao);
}

static int countLit(const MGLTestTarget *t, int channel)
{
    unsigned char *px = mgl_read_rgba8(t);
    int n = 0;

    for (int i = 0; px && i < t->width * t->height; i++)
        n += px[i * 4 + channel] > 127;

    free(px);
    return n;
}

// GL 4.6 core 13.3.2, 13.4, 13.5
GPU_TEST(core_coverage, a_triangle_that_does_not_fit_is_not_recorded_and_overflows)
{
    GLuint prog = linkWith(XFB_VS, NULL, GREEN_FS, "v");
    XfbRun r;

    if (!prog)
        return;

    // room for 4 vertices: the first triangle fits, the second does not
    recordTriangles(prog, 4, 6, &r);
    CHECK_EQ_UINT(r.generated, 2);
    CHECK_EQ_UINT(r.written, 1);
    CHECK_EQ_UINT(r.overflow, GL_TRUE);
    CHECK_EQ_UINT(r.stream_overflow, GL_TRUE);
    CHECK_MSG(r.data[0] == 0.0f && r.data[1] == 1.0f && r.data[2] == 2.0f && r.data[3] == -1.0f,
              "buffer holds %g %g %g %g", r.data[0], r.data[1], r.data[2], r.data[3]);

    // 5 vertices make one whole triangle; the two left over are not recorded
    recordTriangles(prog, 8, 5, &r);
    CHECK_EQ_UINT(r.generated, 1);
    CHECK_EQ_UINT(r.written, 1);
    CHECK_EQ_UINT(r.overflow, GL_FALSE);
    CHECK_EQ_UINT(r.stream_overflow, GL_FALSE);
    CHECK_MSG(r.data[2] == 2.0f && r.data[3] == -1.0f && r.data[4] == -1.0f,
              "buffer holds %g %g %g past the triangle", r.data[2], r.data[3], r.data[4]);

    glDeleteProgram(prog);
}

// GL 4.6 core 14.9.4: with early tests a hidden fragment never runs the shader
REAL_GPU_TEST(core_coverage, early_fragment_tests_skip_the_shader_for_hidden_fragments)
{
    static const char *fs =
        "#version 460 core\n"
        "layout(early_fragment_tests) in;\n"
        "layout(std430, binding = 3) buffer Count { uint n; };\n"
        "out vec4 o;\n"
        "void main() { atomicAdd(n, 1u); o = vec4(0, 1, 0, 1); }\n";
    GLuint prog = buildProg(QUAD_VS, fs), vao, ssbo, zero = 0, n = 0;
    MGLTestTarget t;
    GLint z;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 1))
        return;

    glGenBuffers(1, &ssbo);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, ssbo);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 4, &zero, GL_DYNAMIC_COPY);

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    z = glGetUniformLocation(prog, "z");
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glClearColor(0, 0, 0, 1);
    glClearDepth(0.2);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glUniform1f(z, 0.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 4, &n);
    CHECK_MSG(n == 0, "hidden fragments ran the shader %u times", n);
    CHECK_EQ_INT(countLit(&t, 1), 0);

    glUniform1f(z, -0.9f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 4, &n);
    CHECK_MSG(n == 256, "visible fragments ran the shader %u times, want 256", n);

    glClearDepth(1.0);
    glUseProgram(0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glDeleteBuffers(1, &ssbo);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

static const char *SMOOTH_VS =
    "#version 460 core\n"
    "layout(location = 0) in vec4 pos;\n"
    "layout(location = 1) in vec4 col;\n"
    "out vec4 c;\n"
    "void main() { gl_Position = pos; c = col; }\n";

static GLuint build(const char *vs, const char *fs)
{
    char log[2048] = "";
    GLuint p = mgl_build_program(vs, fs, log, sizeof log);

    CHECK_MSG(p != 0, "build: %s", log);
    return p;
}

// x y z w r g b a per vertex
typedef struct { float v[256 * 8]; int n; } Verts;

static void put(Verts *s, float x, float y, float z, float w, float r, float g, float b, float a)
{
    float *p = &s->v[s->n++ * 8];

    p[0] = x; p[1] = y; p[2] = z; p[3] = w;
    p[4] = r; p[5] = g; p[6] = b; p[7] = a;
}

typedef struct { GLuint vao, vbo; } Mesh;

static void meshCreate(Mesh *m, const Verts *s)
{
    glGenVertexArrays(1, &m->vao);
    glBindVertexArray(m->vao);
    glGenBuffers(1, &m->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
    glBufferData(GL_ARRAY_BUFFER, s->n * 8 * (GLsizeiptr)sizeof(float), s->v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, (void *)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, (void *)16);
    glEnableVertexAttribArray(1);
}

static void meshDestroy(Mesh *m)
{
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteVertexArrays(1, &m->vao);
    glDeleteBuffers(1, &m->vbo);
}

static void fullQuad(Verts *s, float z, float w, float r, float g, float b, float a)
{
    static const float P[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };

    for (int i = 0; i < 6; i++)
        put(s, P[i][0] * w, P[i][1] * w, z * w, w, r, g, b, a);
}

static void readFloat4(int x, int y, float out[4])
{
    out[0] = out[1] = out[2] = out[3] = -999.0f;
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_FLOAT, out);
}

static const char *MATH_FS =
    "#version 460 core\n"
    "uniform int fn;\n"
    "uniform float a[16];\n"
    "uniform float b[16];\n"
    "out vec4 o;\n"
    "void main() {\n"
    "    int i = int(gl_FragCoord.x);\n"
    "    float x = a[i], y = b[i], r = 0.0;\n"
    "    switch (fn) {\n"
    "    case 0: r = pow(x, y); break;\n"
    "    case 1: r = exp(x); break;\n"
    "    case 2: r = exp2(x); break;\n"
    "    case 3: r = log(x); break;\n"
    "    case 4: r = log2(x); break;\n"
    "    case 5: r = sqrt(x); break;\n"
    "    case 6: r = inversesqrt(x); break;\n"
    "    case 7: r = x / y; break;\n"
    "    case 8: r = length(normalize(vec3(x, y, 1.0))); break;\n"
    "    case 9: r = mod(x, y); break;\n"
    "    case 10: r = fract(x); break;\n"
    "    case 11: r = atan(x, y); break;\n"
    "    case 12: r = sin(x); break;\n"
    "    case 13: r = cos(x); break;\n"
    "    case 14: r = floor(x); break;\n"
    "    case 15: r = roundEven(x); break;\n"
    "    case 16: r = trunc(x); break;\n"
    "    case 17: r = step(x, y); break;\n"
    "    case 18: r = sign(x); break;\n"
    "    case 19: r = atan(x); break;\n"
    "    case 20: r = clamp(x, 0.0, y); break;\n"
    "    }\n"
    "    o = vec4(r, 0.0, 0.0, 1.0);\n"
    "}\n";

typedef struct { GLuint prog; Mesh m; MGLTestTarget t; } MathRig;

static int mathRigCreate(MathRig *r)
{
    Verts s = { .n = 0 };

    r->prog = build(SMOOTH_VS, MATH_FS);
    if (!r->prog || !mgl_target_create(&r->t, 16, 1, GL_RGBA32F, 0))
        return 0;

    fullQuad(&s, 0, 1, 0, 0, 0, 1);
    meshCreate(&r->m, &s);
    mgl_target_bind(&r->t);
    glUseProgram(r->prog);
    return 1;
}

static void mathRigDestroy(MathRig *r)
{
    glUseProgram(0);
    meshDestroy(&r->m);
    glDeleteProgram(r->prog);
    mgl_target_destroy(&r->t);
}

static void mathRun(MathRig *r, int fn, const float *a, const float *b, int n, float *out)
{
    float A[16] = { 0 }, B[16] = { 0 }, px[16 * 4];

    memcpy(A, a, n * sizeof(float));
    if (b) memcpy(B, b, n * sizeof(float));
    glUniform1i(glGetUniformLocation(r->prog, "fn"), fn);
    glUniform1fv(glGetUniformLocation(r->prog, "a"), 16, A);
    glUniform1fv(glGetUniformLocation(r->prog, "b"), 16, B);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glReadPixels(0, 0, 16, 1, GL_RGBA, GL_FLOAT, px);

    for (int i = 0; i < n; i++)
        out[i] = px[i * 4];
}

static double ulpOf(double v)
{
    int e;

    if (v == 0.0) return ldexp(1.0, -149);
    frexp(v, &e);
    return ldexp(1.0, e - 24);
}

static double log2Err(double x)
{
    return (x >= 0.5 && x <= 2.0) ? ldexp(1.0, -21) : 3.0 * ulpOf(log2(x));
}

// GLSL 4.60 8.14: derivatives are rates of change along window x and y
GPU_TEST(core_coverage, derivatives_follow_window_x_and_y)
{
    static const char *fsCoord =
        "#version 460 core\n"
        "uniform float k;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float v = (gl_FragCoord.x * 3.0 + gl_FragCoord.y * 5.0) * k;\n"
        "    o = vec4(dFdx(v), dFdy(v), fwidth(v), dFdyFine(gl_FragCoord.y) + 10.0 * dFdxCoarse(gl_FragCoord.x));\n"
        "}\n";
    static const char *fsInput =
        "#version 460 core\n"
        "in vec4 c;\n"
        "out vec4 o;\n"
        "void main() { o = vec4(dFdx(c.x), dFdy(c.y), dFdyCoarse(c.x), dFdxFine(c.y)); }\n";
    static const float want[2][4] = { { 3, 5, 8, 11 }, { 1, -1, 0, 0 } };
    GLuint prog[2] = { build(SMOOTH_VS, fsCoord), build(SMOOTH_VS, fsInput) };
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    static const float P[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };

    if (!prog[0] || !prog[1] || !mgl_target_create(&t, 16, 16, GL_RGBA32F, 0))
        return;

    // c.x rises 1 per pixel to the right, c.y falls 1 per pixel upward
    for (int i = 0; i < 6; i++)
        put(&s, P[i][0], P[i][1], 0, 1, P[i][0] * 8.0f, -P[i][1] * 8.0f, 0, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);

    for (int p = 0; p < 2; p++)
    {
        int bad = 0;
        float got[4] = { 0 };

        glUseProgram(prog[p]);
        if (p == 0)
            glUniform1f(glGetUniformLocation(prog[0], "k"), 1.0f);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        for (int y = 1; y < 16; y += 3)
            for (int x = 1; x < 16; x += 3)
            {
                float f[4];

                readFloat4(x, y, f);
                for (int i = 0; i < 4; i++)
                    if (fabsf(f[i] - want[p][i]) > 1e-3f)
                    {
                        if (!bad) memcpy(got, f, sizeof got);
                        bad++;
                        break;
                    }
            }

        CHECK_MSG(bad == 0, "%s: %d pixels wrong, one read %g %g %g %g, want %g %g %g %g",
                  p ? "smooth input" : "gl_FragCoord", bad, got[0], got[1], got[2], got[3], want[p][0],
                  want[p][1], want[p][2], want[p][3]);
    }

    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog[0]);
    glDeleteProgram(prog[1]);
    mgl_target_destroy(&t);
}

// GLSL 4.60 4.7.1: precision of the built-ins the table lists
GPU_TEST(core_coverage, float_built_ins_stay_within_the_glsl_precision_table)
{
    static const float ex[10] = { -8, -2.5f, -1, 0, 0.5f, 1, 2.2f, 5, 9, 15 };
    static const float lg[10] = { 1e-4f, 0.1f, 0.5f, 0.7f, 1.0f, 1.3f, 1.99f, 3, 1000, 1e6f };
    static const float sq[10] = { 1e-6f, 0.01f, 0.5f, 1, 2, 3, 10, 123.456f, 1e4f, 1e7f };
    static const float dx[9] = { 1, 2, 10, 1e5f, -5, 0.1f, 123.456f, 1, 3e6f };
    static const float dy[9] = { 3, 7, 3, 7, 9, 0.3f, -7.89f, 1e-3f, 1.7f };
    static const float px[8] = { 2, 0.5f, 3, 10, 7.5f, 1.5f, 100, 0.1f };
    static const float py[8] = { 10, 3, 0.5f, -2, 2.2f, -1.3f, 0.25f, 1.7f };
    static const float nx[5] = { 3, 0.1f, 100, 1e-3f, -7 };
    static const float ny[5] = { 4, 0.2f, -50, 1e-3f, 2 };
    MathRig r;
    float out[16];

    if (!mathRigCreate(&r))
        return;

    mathRun(&r, 2, ex, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = exp2((double)ex[i]), tol = (3.0 + 2.0 * fabs(ex[i])) * ulpOf(e);
        CHECK_MSG(fabs(out[i] - e) <= tol, "exp2(%g) = %.9g, want %.9g (%.1f ulp)", ex[i], out[i], e,
                  fabs(out[i] - e) / ulpOf(e));
    }

    mathRun(&r, 1, ex, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = exp((double)ex[i]), tol = (3.0 + 2.0 * fabs(ex[i])) * ulpOf(e);
        CHECK_MSG(fabs(out[i] - e) <= tol, "exp(%g) = %.9g, want %.9g (%.1f ulp)", ex[i], out[i], e,
                  fabs(out[i] - e) / ulpOf(e));
    }

    mathRun(&r, 4, lg, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = log2((double)lg[i]);
        CHECK_MSG(fabs(out[i] - e) <= log2Err(lg[i]), "log2(%g) = %.9g, want %.9g", lg[i], out[i], e);
    }

    mathRun(&r, 3, lg, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = log((double)lg[i]);
        double tol = (lg[i] >= 0.5f && lg[i] <= 2.0f) ? ldexp(1.0, -21) : 3.0 * ulpOf(e);
        CHECK_MSG(fabs(out[i] - e) <= tol, "log(%g) = %.9g, want %.9g", lg[i], out[i], e);
    }

    mathRun(&r, 6, sq, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = 1.0 / sqrt((double)sq[i]);
        CHECK_MSG(fabs(out[i] - e) <= 2.0 * ulpOf(e), "inversesqrt(%g) = %.9g, want %.9g (%.1f ulp)", sq[i],
                  out[i], e, fabs(out[i] - e) / ulpOf(e));
    }

    // inherited from 1 / inversesqrt: 2 + 2.5 ulp
    mathRun(&r, 5, sq, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = sqrt((double)sq[i]);
        CHECK_MSG(fabs(out[i] - e) <= 5.0 * ulpOf(e), "sqrt(%g) = %.9g, want %.9g (%.1f ulp)", sq[i], out[i], e,
                  fabs(out[i] - e) / ulpOf(e));
    }

    mathRun(&r, 7, dx, dy, 9, out);
    for (int i = 0; i < 9; i++)
    {
        double e = (double)dx[i] / dy[i];
        CHECK_MSG(fabs(out[i] - e) <= 2.5 * ulpOf(e) + ulpOf(e) * 0.5, "%g / %g = %.9g, want %.9g (%.1f ulp)",
                  dx[i], dy[i], out[i], e, fabs(out[i] - e) / ulpOf(e));
    }

    // inherited from exp2(y * log2(x))
    mathRun(&r, 0, px, py, 8, out);
    for (int i = 0; i < 8; i++)
    {
        double l = log2((double)px[i]), t = py[i] * l, e = pow((double)px[i], (double)py[i]);
        double terr = fabs(py[i]) * log2Err(px[i]) + ulpOf(t);
        double tol = e * terr * log(2.0) + (3.0 + 2.0 * fabs(t)) * ulpOf(e) + ulpOf(e);
        CHECK_MSG(fabs(out[i] - e) <= tol, "pow(%g, %g) = %.9g, want %.9g (tol %g)", px[i], py[i], out[i], e, tol);
    }

    mathRun(&r, 8, nx, ny, 5, out);
    for (int i = 0; i < 5; i++)
        CHECK_MSG(fabs(out[i] - 1.0) <= 1e-5, "length(normalize(%g, %g, 1)) = %.9g", nx[i], ny[i], out[i]);

    mathRigDestroy(&r);
}

static const char *KIT_VS =
    "#version 450 core\n"
    "layout(location = 0) in vec2 p;\n"
    "uniform float z;\n"
    "void main() { gl_Position = vec4(p, z, 1.0); }\n";

static const char *KIT_FS =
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
    k->prog = mgl_build_program(KIT_VS, KIT_FS, log, sizeof log);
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

static void checkUb(const char *what, int x, int y, int r, int g, int b, int a)
{
    GLubyte px[4] = { 0 };

    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(abs(px[0] - r) <= 3 && abs(px[1] - g) <= 3 && abs(px[2] - b) <= 3 && abs(px[3] - a) <= 3,
              "%s: (%d,%d) is %d,%d,%d,%d, want %d,%d,%d,%d", what, x, y,
              px[0], px[1], px[2], px[3], r, g, b, a);
}

// GL 4.6 core 17.3.6
GPU_TEST(core_coverage, blend_equations_subtract_reverse_min_and_max)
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

static const char *VS_POS =
    "#version 450 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";

static const char *FS_GREEN =
    "#version 450 core\n"
    "out vec4 o;\n"
    "void main() { o = vec4(0.0, 1.0, 0.0, 1.0); }\n";

static GLuint compileShader(GLenum type, const char *src, char *log, int log_size)
{
    GLuint sh = glCreateShader(type);
    GLint ok = 0;

    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);

    if (!ok)
    {
        if (log && log_size)
            glGetShaderInfoLog(sh, log_size, NULL, log);

        glDeleteShader(sh);
        return 0;
    }

    return sh;
}

// Any source may be NULL; 0 means a stage failed to compile or link.
static GLuint linkStages(const char *vs, const char *tcs, const char *tes, const char *gs,
                         const char *fs, char *log, int log_size)
{
    const char *src[5] = { vs, tcs, tes, gs, fs };
    static const GLenum type[5] = { GL_VERTEX_SHADER, GL_TESS_CONTROL_SHADER,
                                    GL_TESS_EVALUATION_SHADER, GL_GEOMETRY_SHADER,
                                    GL_FRAGMENT_SHADER };
    GLuint prog = glCreateProgram(), sh[5] = { 0 };
    GLint ok = 0;

    if (log && log_size)
        log[0] = 0;

    for (int i = 0; i < 5; i++)
    {
        if (!src[i])
            continue;

        sh[i] = compileShader(type[i], src[i], log, log_size);

        if (!sh[i])
        {
            for (int j = 0; j < i; j++)
                if (sh[j]) glDeleteShader(sh[j]);

            glDeleteProgram(prog);
            return 0;
        }

        glAttachShader(prog, sh[i]);
    }

    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);

    if (!ok && log && log_size)
        glGetProgramInfoLog(prog, log_size, NULL, log);

    for (int i = 0; i < 5; i++)
        if (sh[i]) glDeleteShader(sh[i]);

    if (!ok)
    {
        glDeleteProgram(prog);
        return 0;
    }

    return prog;
}

static void freeVao(GLuint vao, GLuint vbo)
{
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
}

static void pixelAt(const MGLTestTarget *t, int x, int y, unsigned char out[4])
{
    unsigned char *px = mgl_read_rgba8(t);

    mgl_pixel_at(px, t, x, y, out);
    free(px);
}

static int isGreen(const unsigned char p[4])
{
    return p[0] < 20 && p[1] > 235 && p[2] < 20;
}

// GL 4.6 core 10.9: by-region modes discard on zero, and an any-samples query drives them too
REAL_GPU_TEST(core_coverage, conditional_render_by_region_and_any_samples)
{
    static const struct { int which; GLenum mode; int drawn; } cases[] = {
        { 0, GL_QUERY_BY_REGION_WAIT, 0 },
        { 1, GL_QUERY_BY_REGION_WAIT, 1 },
        { 1, GL_QUERY_WAIT, 1 },
        { 1, GL_QUERY_BY_REGION_WAIT_INVERTED, 0 },
        { 0, GL_QUERY_BY_REGION_WAIT_INVERTED, 1 },
    };
    MGLTestTarget t;
    char log[1024];
    unsigned char p[4];
    GLuint q[2], vbo, vao, prog = linkStages(VS_POS, NULL, NULL, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0)) { glDeleteProgram(prog); return; }

    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glGenQueries(2, q);

    // q[0] passes nothing, q[1] passes the whole quad
    glBeginQuery(GL_SAMPLES_PASSED, q[0]);
    glEndQuery(GL_SAMPLES_PASSED);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, q[1]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_ANY_SAMPLES_PASSED);

    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++)
    {
        glClear(GL_COLOR_BUFFER_BIT);
        glBeginConditionalRender(q[cases[c].which], cases[c].mode);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glEndConditionalRender();
        pixelAt(&t, 8, 8, p);
        CHECK_MSG(isGreen(p) == cases[c].drawn, "case %d (mode 0x%x): drawn %d, want %d",
                  (int)c, cases[c].mode, isGreen(p), cases[c].drawn);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    freeVao(vao, vbo);
    glDeleteQueries(2, q);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}
