/*
 * test_spec_core_textures_b.c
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
 * Rules from GL 4.6 core sections 8.12 to 8.26 that other tests do not check:
 * wrap modes, array layer and mipmap level selection, LOD clamps, mipmap
 * generation, texture completeness and sampler objects, texture view and
 * immutable storage errors, invalidating and clearing, proxy textures, initial
 * texture state, depth comparison, sRGB and shared-exponent decoding, and
 * image unit binding and access rules.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "mgl_test.h"
#include "harness.h"

#define ROW 8

static const char *VS =
    "#version 460 core\n"
    "layout(location = 0) in vec2 p;\n"
    "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";

// Draws fs over an 8x1 RGBA32F target and reads the row back. 0 on failure.
static int drawRow(const char *fs, float px[ROW][4])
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

static GLint texParam(GLuint tex, GLenum pname)
{
    GLint v = -12345;

    glGetTextureParameteriv(tex, pname, &v);
    return v;
}

// ---------------------------------------------------------------------------
// 8.14 minification and 8.15 magnification

// GL 4.6 core 8.14.2, table 8.20
GPU_TEST(spec_core_textures_b, wrap_modes_pick_texels_as_table_8_20_says)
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

    if (drawRow(FS, px))
        for (int i = 0; i < ROW; i++)
            CHECK_MSG(px[i][0] == want[i], "column %d read texel value %g, want %g", i, px[i][0], want[i]);

    for (int i = 0; i < 3; i++) glBindSampler((GLuint)i, 0);
    glDeleteSamplers(3, smp);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.2: layer = clamp(RNE(r), 0, d - 1)
GPU_TEST(spec_core_textures_b, array_layer_is_rounded_then_clamped)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2DArray a;\n"
        "layout(binding = 1) uniform sampler1DArray b;\n"
        "out vec4 o;\n"
        "const float r[8] = float[8](1.4, 0.6, 2.6, 7.0, -2.0, 1.4, -1.0, 2.7);\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    float v = i < 5 ? textureLod(a, vec3(0.5, 0.5, r[i]), 0.0).r\n"
        "                    : textureLod(b, vec2(0.5, r[i]), 0.0).r;\n"
        "    o = vec4(v);\n"
        "}\n";
    static const float layers[3] = { 1.0f, 2.0f, 3.0f };
    static const float want[ROW] = { 2, 2, 3, 3, 1, 2, 1, 3 };
    float px[ROW][4];
    GLuint tex[2];

    mgl_drain_errors();
    glGenTextures(2, tex);
    glBindTexture(GL_TEXTURE_2D_ARRAY, tex[0]);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_R32F, 1, 1, 3, 0, GL_RED, GL_FLOAT, layers);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_1D_ARRAY, tex[1]);
    glTexImage2D(GL_TEXTURE_1D_ARRAY, 0, GL_R32F, 1, 3, 0, GL_RED, GL_FLOAT, layers);
    glTexParameteri(GL_TEXTURE_1D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_1D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTextureUnit(0, tex[0]);
    glBindTextureUnit(1, tex[1]);

    if (drawRow(FS, px))
        for (int i = 0; i < ROW; i++)
            CHECK_MSG(px[i][0] == want[i], "column %d read layer value %g, want %g", i, px[i][0], want[i]);

    glDeleteTextures(2, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.1 (lod_min, lod_max) and 8.14.3 (eq. 8.14 to 8.16)
GPU_TEST(spec_core_textures_b, mipmap_level_follows_lod_and_the_lod_clamps)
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

    if (drawRow(FS, px))
        for (int i = 0; i < ROW; i++)
            CHECK_MSG(fabsf(px[i][0] - want[i]) <= 0.02f, "column %d read %g, want %g", i, px[i][0], want[i]);

    for (GLuint i = 0; i < 4; i++) glBindSampler(i, 0);
    glDeleteSamplers(4, smp);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.3 and 8.15: level_base for magnification, q = min(p, level_max)
GPU_TEST(spec_core_textures_b, base_and_max_level_bound_the_levels_sampled)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D s;\n"
        "out vec4 o;\n"
        "const float lod[4] = float[4](-1.0, 0.0, 0.9, 5.0);\n"
        "void main() {\n"
        "    int i = min(int(gl_FragCoord.x), 3);\n"
        "    o = vec4(textureLod(s, vec2(0.5), lod[i]).r);\n"
        "}\n";
    static const float want[4] = { 2, 2, 3, 3 };
    float px[ROW][4];
    GLuint tex;

    mgl_drain_errors();
    tex = mipChainR32F(4);
    glTextureParameteri(tex, GL_TEXTURE_BASE_LEVEL, 1);
    glTextureParameteri(tex, GL_TEXTURE_MAX_LEVEL, 2);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTextureUnit(0, tex);

    if (drawRow(FS, px))
        for (int i = 0; i < 4; i++)
            CHECK_MSG(px[i][0] == want[i], "lod column %d read level value %g, want %g", i, px[i][0], want[i]);

    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.1: the bias sum is clamped to MAX_TEXTURE_LOD_BIAS
GPU_TEST(spec_core_textures_b, texture_lod_bias_is_clamped_to_the_limit)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D s;\n"
        "out vec4 o;\n"
        "void main() { o = vec4(textureLod(s, vec2(0.5), 0.0).r); }\n";
    float px[ROW][4], maxBias = 0.0f;
    GLuint tex = 0;

    mgl_drain_errors();
    glGetFloatv(GL_MAX_TEXTURE_LOD_BIAS, &maxBias);
    CHECK_MSG(maxBias >= 2.0f, "MAX_TEXTURE_LOD_BIAS is %g, the minimum is 2", maxBias);

    // a 64x64 chain has 7 levels; only a limit below 6 shows the clamp
    if (maxBias < 2.0f || maxBias > 5.5f)
        return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    {
        float *d = calloc(64 * 64, sizeof(float));

        for (int l = 0; l < 7; l++)
        {
            int w = 64 >> l;

            for (int i = 0; i < w * w; i++) d[i] = (float)l;
            glTexImage2D(GL_TEXTURE_2D, l, GL_R32F, w, w, 0, GL_RED, GL_FLOAT, d);
        }
        free(d);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, 1000.0f);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindTextureUnit(0, tex);

    if (drawRow(FS, px))
    {
        float want = ceilf(maxBias + 0.5f) - 1.0f;

        CHECK_MSG(fabsf(px[0][0] - want) <= 1.0f && px[0][0] < 6.0f,
                  "bias 1000 with a limit of %g sampled level %g", maxBias, px[0][0]);
    }

    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.4: levels base+1 to q are replaced, the rest are kept
GPU_TEST(spec_core_textures_b, generate_mipmap_fills_only_levels_from_base_to_max)
{
    GLubyte red[64 * 4], green[16 * 4], blue[4] = { 0, 0, 255, 255 }, got[64 * 4];
    GLuint tex = 0;
    GLint w = 0;

    mgl_drain_errors();
    for (int i = 0; i < 64; i++) memcpy(red + i * 4, (GLubyte[]){ 255, 0, 0, 255 }, 4);
    for (int i = 0; i < 16; i++) memcpy(green + i * 4, (GLubyte[]){ 0, 255, 0, 255 }, 4);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, green);
    glTexImage2D(GL_TEXTURE_2D, 3, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, blue);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 2);
    glGenerateMipmap(GL_TEXTURE_2D);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetTexLevelParameteriv(GL_TEXTURE_2D, 2, GL_TEXTURE_WIDTH, &w);
    CHECK_EQ_INT(w, 2);

    memset(got, 0, sizeof got);
    glGetTexImage(GL_TEXTURE_2D, 2, GL_RGBA, GL_UNSIGNED_BYTE, got);
    CHECK_MSG(got[0] == 0 && got[1] == 255 && got[2] == 0, "generated level 2 is %d,%d,%d, want green",
              got[0], got[1], got[2]);

    memset(got, 0, sizeof got);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, got);
    CHECK_MSG(got[0] == 255 && got[1] == 0 && got[63 * 4] == 255, "level 0 below the base changed: %d,%d,%d",
              got[0], got[1], got[2]);

    memset(got, 0, sizeof got);
    glGetTexImage(GL_TEXTURE_2D, 3, GL_RGBA, GL_UNSIGNED_BYTE, got);
    CHECK_MSG(got[2] == 255 && got[1] == 0, "level 3 above the max level changed: %d,%d,%d",
              got[0], got[1], got[2]);

    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.4 errors, and the no-op cases that are not errors
GPU_TEST(spec_core_textures_b, generate_mipmap_errors_and_no_ops)
{
    static const GLubyte px[4 * 4] = { 0 };
    GLuint rect = 0, cube = 0, empty = 0, zero = 0;
    GLint w = -1;

    mgl_drain_errors();

    glGenerateMipmap(GL_TEXTURE_RECTANGLE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGenerateMipmap(GL_TEXTURE_2D_MULTISAMPLE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glCreateTextures(GL_TEXTURE_RECTANGLE, 1, &rect);
    glTextureStorage2D(rect, 1, GL_RGBA8, 4, 4);
    glGenerateTextureMipmap(rect);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGenerateTextureMipmap(987654u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // only one face given: not cube complete
    glGenTextures(1, &cube);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glGenerateTextureMipmap(cube);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // no base level image, or a zero-sized one: nothing happens, no error
    glGenTextures(1, &empty);
    glBindTexture(GL_TEXTURE_2D, empty);
    glGenerateMipmap(GL_TEXTURE_2D);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 1, GL_TEXTURE_WIDTH, &w);
    CHECK_EQ_INT(w, 0);

    glGenTextures(1, &zero);
    glBindTexture(GL_TEXTURE_2D, zero);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenerateMipmap(GL_TEXTURE_2D);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &rect);
    glDeleteTextures(1, &cube);
    glDeleteTextures(1, &empty);
    glDeleteTextures(1, &zero);
    mgl_drain_errors();
}

// ---------------------------------------------------------------------------
// 8.16 and 8.17 completeness

// GL 4.6 core 8.17: integer and stencil textures need NEAREST filters; 8.16:
// the stencil mode is ignored for colour textures
GPU_TEST(spec_core_textures_b, integer_and_stencil_textures_need_nearest_filters)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform usampler2D uiLinear;\n"
        "layout(binding = 1) uniform usampler2D uiNearest;\n"
        "layout(binding = 2) uniform usampler2D dsLinear;\n"
        "layout(binding = 3) uniform usampler2D dsNearest;\n"
        "layout(binding = 4) uniform usampler2D sLinear;\n"
        "layout(binding = 5) uniform usampler2D sNearest;\n"
        "layout(binding = 6) uniform sampler2D colour;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec2 uv = vec2(0.5);\n"
        "    if (i == 0) o = vec4(texture(uiLinear, uv));\n"
        "    else if (i == 1) o = vec4(texture(uiNearest, uv));\n"
        "    else if (i == 2) o = vec4(texture(dsLinear, uv));\n"
        "    else if (i == 3) o = vec4(texture(dsNearest, uv));\n"
        "    else if (i == 4) o = vec4(texture(sLinear, uv));\n"
        "    else if (i == 5) o = vec4(texture(sNearest, uv));\n"
        "    else o = texture(colour, uv);\n"
        "}\n";
    static const float incomplete[4] = { 0, 0, 0, 1 };
    const GLuint ui = 7u, ds = (0x800000u << 8) | 5u;
    const GLubyte st = 9, rgba[4] = { 51, 102, 153, 204 };
    float px[ROW][4];
    GLuint tex[4], lin;

    mgl_drain_errors();
    glGenTextures(4, tex);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32UI, 1, 1, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, &ui);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, 1, 1, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, &ds);
    glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_STENCIL_INDEX);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glBindTexture(GL_TEXTURE_2D, tex[2]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_STENCIL_INDEX8, 1, 1, 0, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &st);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glBindTexture(GL_TEXTURE_2D, tex[3]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_STENCIL_INDEX);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 4; i++)
    {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, i == 3 ? GL_LINEAR : GL_NEAREST);
    }
    glBindTexture(GL_TEXTURE_2D, 0);

    lin = makeSampler(GL_NEAREST, GL_LINEAR);
    for (GLuint i = 0; i < 6; i++)
    {
        glBindTextureUnit(i, tex[i / 2]);
        if (i % 2 == 0) glBindSampler(i, lin);
    }
    glBindTextureUnit(6, tex[3]);

    if (drawRow(FS, px))
    {
        checkPx(px, 0, incomplete, 0.0f);
        checkPx(px, 1, (const float[4]){ 7, 0, 0, 1 }, 0.0f);
        checkPx(px, 2, incomplete, 0.0f);
        CHECK_MSG(px[3][0] == 5.0f, "stencil mode with nearest read %g, want 5", px[3][0]);
        checkPx(px, 4, incomplete, 0.0f);
        CHECK_MSG(px[5][0] == 9.0f, "stencil index texture with nearest read %g, want 9", px[5][0]);
        checkPx(px, 6, (const float[4]){ 0.2f, 0.4f, 0.6f, 0.8f }, 0.01f);
    }

    for (GLuint i = 0; i < 6; i += 2) glBindSampler(i, 0);
    glDeleteSamplers(1, &lin);
    glDeleteTextures(4, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.17.1: one texture can be complete on one unit and not another
GPU_TEST(spec_core_textures_b, sampler_objects_decide_completeness_per_unit)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D a0;\n"
        "layout(binding = 1) uniform sampler2D a1;\n"
        "layout(binding = 2) uniform sampler2D b0;\n"
        "layout(binding = 3) uniform sampler2D b1;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec2 uv = vec2(0.5);\n"
        "    if (i == 0) o = texture(a0, uv);\n"
        "    else if (i == 1) o = texture(a1, uv);\n"
        "    else if (i == 2) o = texture(b0, uv);\n"
        "    else o = texture(b1, uv);\n"
        "}\n";
    static const float incomplete[4] = { 0, 0, 0, 1 };
    float px[ROW][4];
    GLuint a = 0, b = 0, nearest, mip;

    mgl_drain_errors();
    // 2x2 with only level 0: complete only without a mipmap filter
    glGenTextures(1, &a);
    glBindTexture(GL_TEXTURE_2D, a);
    levelR32F(GL_TEXTURE_2D, 0, 2, 2, 5.0f);
    glGenTextures(1, &b);
    glBindTexture(GL_TEXTURE_2D, b);
    levelR32F(GL_TEXTURE_2D, 0, 2, 2, 7.0f);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);

    nearest = makeSampler(GL_NEAREST, GL_LINEAR);
    mip = makeSampler(GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);
    glBindTextureUnit(0, a);
    glBindTextureUnit(1, a);
    glBindSampler(1, nearest);
    glBindTextureUnit(2, b);
    glBindTextureUnit(3, b);
    glBindSampler(3, mip);

    if (drawRow(FS, px))
    {
        checkPx(px, 0, incomplete, 0.0f);
        checkPx(px, 1, (const float[4]){ 5, 0, 0, 1 }, 0.001f);
        checkPx(px, 2, (const float[4]){ 7, 0, 0, 1 }, 0.001f);
        checkPx(px, 3, incomplete, 0.0f);
    }

    glBindSampler(1, 0);
    glBindSampler(3, 0);
    glDeleteSamplers(1, &nearest);
    glDeleteSamplers(1, &mip);
    glDeleteTextures(1, &a);
    glDeleteTextures(1, &b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.17 (level_base <= level_max) and 8.14.2 (gathers of incomplete textures)
GPU_TEST(spec_core_textures_b, base_level_above_max_level_is_mipmap_incomplete)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D mipmapped;\n"
        "layout(binding = 1) uniform sampler2D plain;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec2 uv = vec2(0.5);\n"
        "    if (i == 0) o = texture(mipmapped, uv);\n"
        "    else if (i == 1) o = textureGather(mipmapped, uv, 3);\n"
        "    else if (i == 2) o = textureGather(mipmapped, uv);\n"
        "    else o = texture(plain, uv);\n"
        "}\n";
    float px[ROW][4];
    GLuint tex = 0, nearest;

    mgl_drain_errors();
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    levelR32F(GL_TEXTURE_2D, 0, 2, 2, 1.0f);
    levelR32F(GL_TEXTURE_2D, 1, 1, 1, 2.0f);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);

    nearest = makeSampler(GL_NEAREST, GL_NEAREST);
    glBindTextureUnit(0, tex);
    glBindTextureUnit(1, tex);
    glBindSampler(1, nearest);

    if (drawRow(FS, px))
    {
        checkPx(px, 0, (const float[4]){ 0, 0, 0, 1 }, 0.0f);
        checkPx(px, 1, (const float[4]){ 1, 1, 1, 1 }, 0.0f);
        checkPx(px, 2, (const float[4]){ 0, 0, 0, 0 }, 0.0f);
        // without a mipmap filter only the base level matters
        checkPx(px, 3, (const float[4]){ 2, 0, 0, 1 }, 0.0f);
    }

    glBindSampler(1, 0);
    glDeleteSamplers(1, &nearest);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.17: cube complete needs equal square faces of one format
GPU_TEST(spec_core_textures_b, cube_with_unequal_faces_is_incomplete)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform samplerCube good;\n"
        "layout(binding = 1) uniform samplerCube sizes;\n"
        "layout(binding = 2) uniform samplerCube formats;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec3 d = vec3(1.0, 0.0, 0.0);\n"
        "    if (i == 0) o = texture(good, d);\n"
        "    else if (i == 1) o = texture(sizes, d);\n"
        "    else o = texture(formats, d);\n"
        "}\n";
    GLubyte texels[4 * 4];
    float px[ROW][4];
    GLuint tex[3];

    mgl_drain_errors();
    for (int i = 0; i < 4; i++) memcpy(texels + i * 4, (GLubyte[]){ 51, 102, 153, 204 }, 4);

    glGenTextures(3, tex);
    for (int c = 0; c < 3; c++)
    {
        glBindTexture(GL_TEXTURE_CUBE_MAP, tex[c]);
        for (int f = 0; f < 6; f++)
        {
            GLenum face = GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f;
            int odd = face == GL_TEXTURE_CUBE_MAP_NEGATIVE_Z;
            GLsizei size = (c == 1 && odd) ? 1 : 2;
            GLenum fmt = (c == 2 && odd) ? GL_RGBA16 : GL_RGBA8;

            glTexImage2D(face, 0, (GLint)fmt, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
        }
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    for (int c = 0; c < 3; c++)
        glBindTextureUnit((GLuint)c, tex[c]);

    if (drawRow(FS, px))
    {
        checkPx(px, 0, (const float[4]){ 0.2f, 0.4f, 0.6f, 0.8f }, 0.01f);
        checkPx(px, 1, (const float[4]){ 0, 0, 0, 1 }, 0.0f);
        checkPx(px, 2, (const float[4]){ 0, 0, 0, 1 }, 0.0f);
    }

    glDeleteTextures(3, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// ---------------------------------------------------------------------------
// 8.18 views and 8.19 immutable storage

// GL 4.6 core 8.18 errors and clamping not checked elsewhere
GPU_TEST(spec_core_textures_b, texture_view_layer_counts_targets_and_formats)
{
    GLuint arr = 0, flat = 0, depth = 0, rect = 0, v[8];

    mgl_drain_errors();
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &arr);
    glTextureStorage3D(arr, 3, GL_RGBA8, 4, 4, 12);
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &flat);
    glTextureStorage3D(flat, 1, GL_RGBA8, 4, 2, 6);
    glCreateTextures(GL_TEXTURE_2D, 1, &depth);
    glTextureStorage2D(depth, 1, GL_DEPTH_COMPONENT32F, 4, 4);
    glCreateTextures(GL_TEXTURE_RECTANGLE, 1, &rect);
    glTextureStorage2D(rect, 1, GL_RGBA8, 4, 4);
    glGenTextures(8, v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glTextureView(v[0], GL_TEXTURE_CUBE_MAP_ARRAY, arr, GL_RGBA8, 0, 1, 0, 7);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTextureView(v[0], GL_TEXTURE_CUBE_MAP, arr, GL_RGBA8, 0, 1, 0, 5);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTextureView(v[0], GL_TEXTURE_CUBE_MAP_ARRAY, arr, GL_RGBA8, 0, 1, 0, 12);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(texParam(v[0], GL_TEXTURE_VIEW_NUM_LAYERS), 12);

    // counts past the end are clamped
    glTextureView(v[1], GL_TEXTURE_2D_ARRAY, arr, GL_RGBA8, 1, 50, 10, 100);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(texParam(v[1], GL_TEXTURE_VIEW_MIN_LEVEL), 1);
    CHECK_EQ_INT(texParam(v[1], GL_TEXTURE_VIEW_NUM_LEVELS), 2);
    CHECK_EQ_INT(texParam(v[1], GL_TEXTURE_VIEW_MIN_LAYER), 10);
    CHECK_EQ_INT(texParam(v[1], GL_TEXTURE_VIEW_NUM_LAYERS), 2);

    glTextureView(v[2], GL_TEXTURE_CUBE_MAP, flat, GL_RGBA8, 0, 1, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // a format outside table 8.22 must match exactly
    glTextureView(v[3], GL_TEXTURE_2D, depth, GL_R32F, 0, 1, 0, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTextureView(v[3], GL_TEXTURE_2D, depth, GL_DEPTH_COMPONENT32F, 0, 1, 0, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glTextureView(v[4], GL_TEXTURE_2D, rect, GL_RGBA8, 0, 1, 0, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTextureView(v[4], GL_TEXTURE_RECTANGLE, rect, GL_RGBA8, 0, 1, 0, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteTextures(8, v);
    glDeleteTextures(1, &arr);
    glDeleteTextures(1, &flat);
    glDeleteTextures(1, &depth);
    glDeleteTextures(1, &rect);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.19.1
GPU_TEST(spec_core_textures_b, immutable_textures_refuse_respecification)
{
    static const GLubyte block[8] = { 0 };
    GLubyte texels[4 * 4 * 4], got[4 * 4 * 4];
    MGLTestTarget t;
    GLuint tex = 0;
    GLint w = 0, fmt = 0;

    mgl_drain_errors();
    if (!mgl_target_create(&t, 4, 4, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "no target");
        return;
    }
    memset(texels, 0x40, sizeof texels);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 4, 4, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RED_RGTC1, 4, 4, 0, sizeof block, block);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // texel values and parameters can still change
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt);
    CHECK_EQ_INT(w, 4);
    CHECK_EQ_INT(fmt, GL_RGBA8);
    memset(got, 0, sizeof got);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, got);
    CHECK_MSG(got[0] == 0x40 && got[63] == 0x40, "sub image did not land: %d %d", got[0], got[63]);

    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &tex);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.19: errors shared by every TexStorage* and TextureStorage*
GPU_TEST(spec_core_textures_b, tex_storage_generic_errors)
{
    GLuint tex = 0, t3d = 0, rect = 0;

    mgl_drain_errors();
    glBindTexture(GL_TEXTURE_2D, 0);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA, 4, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    CHECK_EQ_INT(texParam(tex, GL_TEXTURE_IMMUTABLE_FORMAT), GL_FALSE);

    glTextureStorage2D(987654u, 1, GL_RGBA8, 4, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glCreateTextures(GL_TEXTURE_3D, 1, &t3d);
    glTextureStorage2D(t3d, 1, GL_RGBA8, 4, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGenTextures(1, &rect);
    glBindTexture(GL_TEXTURE_RECTANGLE, rect);
    glTexStorage2D(GL_TEXTURE_RECTANGLE, 1, GL_COMPRESSED_RED_RGTC1, 4, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glBindTexture(GL_TEXTURE_RECTANGLE, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &tex);
    glDeleteTextures(1, &t3d);
    glDeleteTextures(1, &rect);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.19: what a successful storage call sets, by target
GPU_TEST(spec_core_textures_b, storage_sets_levels_and_view_layers_by_target)
{
    static const struct { GLenum target; int dims; GLsizei w, h, d; GLint layers; } cases[] = {
        { GL_TEXTURE_2D,             2, 8, 8, 1,  1 },
        { GL_TEXTURE_CUBE_MAP,       2, 8, 8, 1,  6 },
        { GL_TEXTURE_1D_ARRAY,       2, 8, 5, 1,  5 },
        { GL_TEXTURE_CUBE_MAP_ARRAY, 3, 8, 8, 12, 12 },
        { GL_TEXTURE_3D,             3, 8, 8, 4,  1 },
    };

    mgl_drain_errors();
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
    {
        GLuint tex = 0;

        glCreateTextures(cases[i].target, 1, &tex);
        if (cases[i].dims == 2)
            glTextureStorage2D(tex, 3, GL_RGBA8, cases[i].w, cases[i].h);
        else
            glTextureStorage3D(tex, 3, GL_RGBA8, cases[i].w, cases[i].h, cases[i].d);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

        CHECK_MSG(texParam(tex, GL_TEXTURE_IMMUTABLE_FORMAT) == GL_TRUE, "case %zu not immutable", i);
        CHECK_MSG(texParam(tex, GL_TEXTURE_IMMUTABLE_LEVELS) == 3, "case %zu immutable levels %d", i,
                  texParam(tex, GL_TEXTURE_IMMUTABLE_LEVELS));
        CHECK_MSG(texParam(tex, GL_TEXTURE_VIEW_NUM_LEVELS) == 3, "case %zu view levels %d", i,
                  texParam(tex, GL_TEXTURE_VIEW_NUM_LEVELS));
        CHECK_MSG(texParam(tex, GL_TEXTURE_VIEW_NUM_LAYERS) == cases[i].layers, "case %zu view layers %d, want %d",
                  i, texParam(tex, GL_TEXTURE_VIEW_NUM_LAYERS), cases[i].layers);
        glDeleteTextures(1, &tex);
    }
}

// ---------------------------------------------------------------------------
// 8.20 invalidating, 8.21 clearing, 8.22 state and proxies

// GL 4.6 core 8.20
GPU_TEST(spec_core_textures_b, invalidate_tex_sub_image_errors)
{
    GLuint tex = 0, cube = 0, rect = 0, ms = 0;

    mgl_drain_errors();
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 4, GL_RGBA8, 8, 8);
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);
    glTextureStorage2D(cube, 1, GL_RGBA8, 4, 4);
    glCreateTextures(GL_TEXTURE_RECTANGLE, 1, &rect);
    glTextureStorage2D(rect, 1, GL_RGBA8, 4, 4);
    glCreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &ms);
    glTextureStorage2DMultisample(ms, 4, GL_RGBA8, 4, 4, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glInvalidateTexSubImage(tex, 1, 0, 0, 0, 4, 4, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glInvalidateTexImage(tex, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glInvalidateTexSubImage(tex, -1, 0, 0, 0, 1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glInvalidateTexSubImage(tex, 20, 0, 0, 0, 1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glInvalidateTexSubImage(tex, 0, 0, 0, 0, -1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glInvalidateTexSubImage(tex, 0, 4, 0, 0, 8, 8, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glInvalidateTexSubImage(tex, 0, 0, 0, 1, 1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glInvalidateTexSubImage(0, 0, 0, 0, 0, 1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // a cube is six slices in z
    glInvalidateTexSubImage(cube, 0, 0, 0, 5, 4, 4, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glInvalidateTexSubImage(cube, 0, 0, 0, 5, 4, 4, 2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glInvalidateTexSubImage(rect, 1, 0, 0, 0, 1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glInvalidateTexSubImage(ms, 1, 0, 0, 0, 1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteTextures(1, &tex);
    glDeleteTextures(1, &cube);
    glDeleteTextures(1, &rect);
    glDeleteTextures(1, &ms);
}

// GL 4.6 core 8.21: z picks array layers, y picks 1D array layers
GPU_TEST(spec_core_textures_b, clear_tex_sub_image_picks_layers_and_stays_in_bounds)
{
    static const GLubyte red[4] = { 255, 0, 0, 255 };
    GLubyte got[2 * 2 * 3 * 4];
    GLuint arr = 0, arr1d = 0, rgtc = 0;
    int bad = 0;

    mgl_drain_errors();
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &arr);
    glTextureStorage3D(arr, 1, GL_RGBA8, 2, 2, 3);
    glClearTexImage(arr, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glClearTexSubImage(arr, 0, 0, 0, 1, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, red);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    memset(got, 0x77, sizeof got);
    glGetTextureImage(arr, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof got, got);
    for (int i = 0; i < 12; i++)
    {
        int layer = i / 4;
        GLubyte want = layer == 1 ? 255 : 0;

        if (got[i * 4] != want || got[i * 4 + 1] != 0) bad++;
    }
    CHECK_MSG(bad == 0, "%d texels wrong after clearing layer 1 of 3", bad);

    glClearTexSubImage(arr, 0, 0, 0, 2, 2, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, red);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glCreateTextures(GL_TEXTURE_1D_ARRAY, 1, &arr1d);
    glTextureStorage2D(arr1d, 1, GL_RGBA8, 2, 3);
    glClearTexImage(arr1d, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glClearTexSubImage(arr1d, 0, 0, 2, 0, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, red);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    memset(got, 0x77, sizeof got);
    glGetTextureImage(arr1d, 0, GL_RGBA, GL_UNSIGNED_BYTE, 2 * 3 * 4, got);
    CHECK_MSG(got[0] == 0 && got[8] == 0 && got[16] == 255 && got[20] == 255,
              "1D array layers read %d %d %d %d, want 0 0 255 255", got[0], got[8], got[16], got[20]);

    glCreateTextures(GL_TEXTURE_2D, 1, &rgtc);
    glTextureStorage2D(rgtc, 1, GL_COMPRESSED_RED_RGTC1, 4, 4);
    glClearTexImage(rgtc, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteTextures(1, &arr);
    glDeleteTextures(1, &arr1d);
    glDeleteTextures(1, &rgtc);
}

// GL 4.6 core 8.22
GPU_TEST(spec_core_textures_b, proxy_targets_are_not_textures_and_report_cube_and_3d_fits)
{
    GLint v = -1, max = 0, w = -1, h = -1, d = -1;
    GLubyte buf[16];

    mgl_drain_errors();
    glBindTexture(GL_PROXY_TEXTURE_2D, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetTexParameteriv(GL_PROXY_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetTexImage(GL_PROXY_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glTexImage2D(GL_PROXY_TEXTURE_CUBE_MAP, 0, GL_RGBA8, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_PROXY_TEXTURE_CUBE_MAP, 0, GL_TEXTURE_WIDTH, &w);
    CHECK_EQ_INT(w, 16);

    glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &max);
    glTexImage2D(GL_PROXY_TEXTURE_CUBE_MAP, 0, GL_RGBA8, max + 1, max + 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_PROXY_TEXTURE_CUBE_MAP, 0, GL_TEXTURE_WIDTH, &w);
    CHECK_EQ_INT(w, 0);

    glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &max);
    glTexImage3D(GL_PROXY_TEXTURE_3D, 0, GL_RGBA8, 4, 4, max + 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_PROXY_TEXTURE_3D, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_PROXY_TEXTURE_3D, 0, GL_TEXTURE_HEIGHT, &h);
    glGetTexLevelParameteriv(GL_PROXY_TEXTURE_3D, 0, GL_TEXTURE_DEPTH, &d);
    CHECK_MSG(w == 0 && h == 0 && d == 0, "too-deep 3D proxy reads %dx%dx%d, want zeros", w, h, d);
}

// GL 4.6 core 8.22 initial values not checked elsewhere
GPU_TEST(spec_core_textures_b, initial_texture_and_image_state)
{
    static const struct { GLenum pname; GLint want; } params[] = {
        { GL_TEXTURE_MAX_LEVEL, 1000 },
        { GL_TEXTURE_WRAP_R, GL_REPEAT },
        { GL_DEPTH_STENCIL_TEXTURE_MODE, GL_DEPTH_COMPONENT },
        { GL_TEXTURE_SWIZZLE_R, GL_RED },
        { GL_TEXTURE_SWIZZLE_G, GL_GREEN },
        { GL_TEXTURE_SWIZZLE_B, GL_BLUE },
        { GL_TEXTURE_SWIZZLE_A, GL_ALPHA },
        { GL_TEXTURE_IMMUTABLE_FORMAT, GL_FALSE },
        { GL_TEXTURE_IMMUTABLE_LEVELS, 0 },
        { GL_TEXTURE_VIEW_MIN_LEVEL, 0 },
        { GL_TEXTURE_VIEW_NUM_LEVELS, 0 },
        { GL_TEXTURE_VIEW_MIN_LAYER, 0 },
        { GL_TEXTURE_VIEW_NUM_LAYERS, 0 },
    };
    GLuint tex = 0, rect = 0, tbo = 0;
    GLfloat border[4] = { -1, -1, -1, -1 };
    GLint v = -1;

    mgl_drain_errors();
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    for (size_t i = 0; i < sizeof params / sizeof params[0]; i++)
        CHECK_MSG(texParam(tex, params[i].pname) == params[i].want, "pname 0x%x is 0x%x, want 0x%x",
                  params[i].pname, texParam(tex, params[i].pname), params[i].want);
    glGetTextureParameterfv(tex, GL_TEXTURE_BORDER_COLOR, border);
    CHECK(border[0] == 0 && border[1] == 0 && border[2] == 0 && border[3] == 0);

    glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_WIDTH, &v);
    CHECK_EQ_INT(v, 0);
    glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_INTERNAL_FORMAT, &v);
    CHECK_EQ_INT(v, GL_RGBA);
    glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_RED_TYPE, &v);
    CHECK_EQ_INT(v, GL_NONE);
    glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_COMPRESSED, &v);
    CHECK_EQ_INT(v, GL_FALSE);

    glCreateTextures(GL_TEXTURE_RECTANGLE, 1, &rect);
    CHECK_EQ_INT(texParam(rect, GL_TEXTURE_MIN_FILTER), GL_LINEAR);
    CHECK_EQ_INT(texParam(rect, GL_TEXTURE_WRAP_S), GL_CLAMP_TO_EDGE);
    CHECK_EQ_INT(texParam(rect, GL_TEXTURE_WRAP_T), GL_CLAMP_TO_EDGE);

    glCreateTextures(GL_TEXTURE_BUFFER, 1, &tbo);
    glGetTextureLevelParameteriv(tbo, 0, GL_TEXTURE_INTERNAL_FORMAT, &v);
    CHECK_EQ_INT(v, GL_R8);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDeleteTextures(1, &tex);
    glDeleteTextures(1, &rect);
    glDeleteTextures(1, &tbo);
}

// ---------------------------------------------------------------------------
// 8.23 comparison, 8.24 sRGB, 8.25 shared exponent

// GL 4.6 core 8.23.1, table 8.23. Columns are the functions, rgb the refs.
GPU_TEST(spec_core_textures_b, depth_compare_functions_follow_table_8_23)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2DShadow s0;\n"
        "layout(binding = 1) uniform sampler2DShadow s1;\n"
        "layout(binding = 2) uniform sampler2DShadow s2;\n"
        "layout(binding = 3) uniform sampler2DShadow s3;\n"
        "layout(binding = 4) uniform sampler2DShadow s4;\n"
        "layout(binding = 5) uniform sampler2DShadow s5;\n"
        "layout(binding = 6) uniform sampler2DShadow s6;\n"
        "layout(binding = 7) uniform sampler2DShadow s7;\n"
        "out vec4 o;\n"
        "vec3 probe(sampler2DShadow s) {\n"
        "    return vec3(textureLod(s, vec3(0.5, 0.5, 0.25), 0.0),\n"
        "                textureLod(s, vec3(0.5, 0.5, 0.5), 0.0),\n"
        "                textureLod(s, vec3(0.5, 0.5, 0.75), 0.0));\n"
        "}\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec3 r;\n"
        "    if (i == 0) r = probe(s0); else if (i == 1) r = probe(s1);\n"
        "    else if (i == 2) r = probe(s2); else if (i == 3) r = probe(s3);\n"
        "    else if (i == 4) r = probe(s4); else if (i == 5) r = probe(s5);\n"
        "    else if (i == 6) r = probe(s6); else r = probe(s7);\n"
        "    o = vec4(r, 1.0);\n"
        "}\n";
    static const GLenum funcs[ROW] = { GL_LEQUAL, GL_GEQUAL, GL_LESS, GL_GREATER,
                                       GL_EQUAL, GL_NOTEQUAL, GL_ALWAYS, GL_NEVER };
    // depth 0.5 against refs 0.25, 0.5, 0.75
    static const float want[ROW][4] = {
        { 1, 1, 0, 1 }, { 0, 1, 1, 1 }, { 1, 0, 0, 1 }, { 0, 0, 1, 1 },
        { 0, 1, 0, 1 }, { 1, 0, 1, 1 }, { 1, 1, 1, 1 }, { 0, 0, 0, 1 },
    };
    const float depth = 0.5f;
    float px[ROW][4];
    GLuint tex = 0, smp[ROW];

    mgl_drain_errors();
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, 1, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
    glBindTexture(GL_TEXTURE_2D, 0);

    for (GLuint i = 0; i < ROW; i++)
    {
        smp[i] = makeSampler(GL_NEAREST, GL_NEAREST);
        glSamplerParameteri(smp[i], GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glSamplerParameteri(smp[i], GL_TEXTURE_COMPARE_FUNC, (GLint)funcs[i]);
        glBindTextureUnit(i, tex);
        glBindSampler(i, smp[i]);
    }

    if (drawRow(FS, px))
        for (int i = 0; i < ROW; i++)
            checkPx(px, i, want[i], 0.0f);

    for (GLuint i = 0; i < ROW; i++) glBindSampler(i, 0);
    glDeleteSamplers(ROW, smp);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.23.1: fixed-point depth clamps D_ref to [0, 1], float depth does not
GPU_TEST(spec_core_textures_b, only_fixed_point_depth_clamps_the_reference)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2DShadow fixedLe;\n"
        "layout(binding = 1) uniform sampler2DShadow fixedGe;\n"
        "layout(binding = 2) uniform sampler2DShadow floatLe;\n"
        "layout(binding = 3) uniform sampler2DShadow floatGe;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec3 hi = vec3(0.25, 0.5, 1.5), lo = vec3(0.75, 0.5, -0.5);\n"
        "    float r;\n"
        "    if (i == 0) r = textureLod(fixedLe, hi, 0.0);\n"
        "    else if (i == 1) r = textureLod(fixedGe, lo, 0.0);\n"
        "    else if (i == 2) r = textureLod(floatLe, hi, 0.0);\n"
        "    else r = textureLod(floatGe, lo, 0.0);\n"
        "    o = vec4(r);\n"
        "}\n";
    // texel 0 is depth 1, texel 1 is depth 0
    static const float depths[2] = { 1.0f, 0.0f };
    static const float want[4] = { 1, 1, 0, 0 };
    float px[ROW][4];
    GLuint tex[2], le, ge;

    mgl_drain_errors();
    glGenTextures(2, tex);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 2, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, depths);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, 2, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, depths);
    glBindTexture(GL_TEXTURE_2D, 0);

    le = makeSampler(GL_NEAREST, GL_NEAREST);
    glSamplerParameteri(le, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(le, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    ge = makeSampler(GL_NEAREST, GL_NEAREST);
    glSamplerParameteri(ge, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(ge, GL_TEXTURE_COMPARE_FUNC, GL_GEQUAL);

    for (GLuint i = 0; i < 4; i++)
    {
        glBindTextureUnit(i, tex[i / 2]);
        glBindSampler(i, i % 2 ? ge : le);
    }

    if (drawRow(FS, px))
    {
        static const char *what[4] = { "24-bit, ref 1.5 <= 1", "24-bit, ref -0.5 >= 0",
                                       "32F, ref 1.5 <= 1", "32F, ref -0.5 >= 0" };

        for (int i = 0; i < 4; i++)
            CHECK_MSG(px[i][0] == want[i], "%s gave %g, want %g", what[i], px[i][0], want[i]);
    }

    for (GLuint i = 0; i < 4; i++) glBindSampler(i, 0);
    glDeleteSamplers(1, &le);
    glDeleteSamplers(1, &ge);
    glDeleteTextures(2, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

static float srgbToLinear(GLubyte v)
{
    float c = v / 255.0f;

    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

// GL 4.6 core 8.24, eq. 8.17; alpha is left alone
GPU_TEST(spec_core_textures_b, srgb_texels_are_decoded_to_linear)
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

    if (drawRow(FS, px))
    {
        checkPx(px, 0, (const float[4]){ srgbToLinear(a[0]), srgbToLinear(a[1]), 1.0f, 128 / 255.0f }, 0.003f);
        checkPx(px, 1, (const float[4]){ srgbToLinear(b[0]), srgbToLinear(b[1]), 0.0f, 1.0f }, 0.003f);
    }

    glDeleteTextures(2, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.25: component * 2^(exp - 15 - 9)
GPU_TEST(spec_core_textures_b, shared_exponent_texels_decode_when_sampled)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D s;\n"
        "out vec4 o;\n"
        "void main() { o = texelFetch(s, ivec2(int(gl_FragCoord.x) & 1, 0), 0); }\n";
    // red 256, green 128, blue 511 with exponents 17 and 10
    const GLuint texels[2] = {
        256u | (128u << 9) | (511u << 18) | (17u << 27),
        256u | (128u << 9) | (511u << 18) | (10u << 27),
    };
    float px[ROW][4];
    GLuint tex = 0;

    mgl_drain_errors();
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB9_E5, 2, 1, 0, GL_RGB, GL_UNSIGNED_INT_5_9_9_9_REV, texels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindTextureUnit(0, tex);

    if (drawRow(FS, px))
    {
        checkPx(px, 0, (const float[4]){ 2.0f, 1.0f, 511.0f / 128.0f, 1.0f }, 0.0f);
        checkPx(px, 1, (const float[4]){ 256.0f / 16384.0f, 128.0f / 16384.0f, 511.0f / 16384.0f, 1.0f }, 0.0f);
    }

    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// ---------------------------------------------------------------------------
// 8.26 image units

static void imageUnit(GLuint unit, GLint name[6])
{
    GLboolean layered = 2;

    glGetIntegeri_v(GL_IMAGE_BINDING_NAME, unit, &name[0]);
    glGetIntegeri_v(GL_IMAGE_BINDING_LEVEL, unit, &name[1]);
    glGetBooleani_v(GL_IMAGE_BINDING_LAYERED, unit, &layered);
    name[2] = layered;
    glGetIntegeri_v(GL_IMAGE_BINDING_LAYER, unit, &name[3]);
    glGetIntegeri_v(GL_IMAGE_BINDING_ACCESS, unit, &name[4]);
    glGetIntegeri_v(GL_IMAGE_BINDING_FORMAT, unit, &name[5]);
}

static void checkUnit(GLuint unit, GLint name, GLint level, GLint layered, GLint layer, GLint access, GLint format)
{
    GLint got[6] = { -1, -1, -1, -1, -1, -1 };

    imageUnit(unit, got);
    CHECK_MSG(got[0] == name && got[1] == level && got[2] == layered && got[3] == layer &&
              got[4] == access && got[5] == format,
              "unit %u: name %d level %d layered %d layer %d access 0x%x format 0x%x; "
              "want %d %d %d %d 0x%x 0x%x", unit, got[0], got[1], got[2], got[3], got[4], got[5],
              name, level, layered, layer, access, format);
}

// GL 4.6 core 8.26: what BindImageTextures sets, and what unbinding resets
GPU_TEST(spec_core_textures_b, bind_image_textures_sets_and_resets_unit_state)
{
    GLuint tex[2] = { 0, 0 };

    mgl_drain_errors();
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &tex[0]);
    glTextureStorage3D(tex[0], 2, GL_RGBA16F, 4, 4, 2);
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &tex[1]);
    glTextureStorage2D(tex[1], 1, GL_R32UI, 4, 4);

    glBindImageTexture(1, tex[1], 0, GL_FALSE, 3, GL_WRITE_ONLY, GL_R32F);
    glBindImageTextures(1, 2, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    checkUnit(1, (GLint)tex[0], 0, GL_TRUE, 0, GL_READ_WRITE, GL_RGBA16F);
    checkUnit(2, (GLint)tex[1], 0, GL_TRUE, 0, GL_READ_WRITE, GL_R32UI);

    glBindImageTextures(1, 2, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    checkUnit(1, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R8);
    checkUnit(2, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R8);

    // unbinding with BindImageTexture resets level, layered, layer and format too
    glBindImageTexture(3, tex[0], 1, GL_FALSE, 1, GL_WRITE_ONLY, GL_RGBA16F);
    glBindImageTexture(3, 0, 1, GL_TRUE, 1, GL_WRITE_ONLY, GL_RGBA8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    {
        GLint got[6];

        imageUnit(3, got);
        CHECK_MSG(got[0] == 0 && got[1] == 0 && got[2] == GL_FALSE && got[3] == 0 && got[5] == GL_R8,
                  "unbound unit 3: name %d level %d layered %d layer %d format 0x%x",
                  got[0], got[1], got[2], got[3], got[5]);
    }

    glBindImageTexture(4, tex[0], 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(5, tex[0], 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA16F);
    glDeleteTextures(1, &tex[0]);
    {
        GLint n4 = -1, n5 = -1;

        glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 4, &n4);
        glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 5, &n5);
        CHECK_MSG(n4 == 0 && n5 == 0, "deleted texture still on image units 4 and 5: %d %d", n4, n5);
    }

    glBindImageTextures(0, 6, NULL);
    glDeleteTextures(1, &tex[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.26: errors, checked per binding
GPU_TEST(spec_core_textures_b, bind_image_texture_errors_are_per_binding)
{
    GLuint a = 0, b = 0, c = 0, rgb = 0, empty = 0;
    GLint max = 0, n = -1;

    mgl_drain_errors();
    glGetIntegerv(GL_MAX_IMAGE_UNITS, &max);
    CHECK_MSG(max >= 8, "MAX_IMAGE_UNITS is %d, the minimum is 8", max);

    glCreateTextures(GL_TEXTURE_2D, 1, &a);
    glTextureStorage2D(a, 1, GL_RGBA8, 4, 4);
    glCreateTextures(GL_TEXTURE_2D, 1, &b);
    glTextureStorage2D(b, 1, GL_RGBA8, 4, 4);
    glCreateTextures(GL_TEXTURE_2D, 1, &c);
    glTextureStorage2D(c, 1, GL_RGBA8, 4, 4);
    glCreateTextures(GL_TEXTURE_2D, 1, &rgb);
    glTextureStorage2D(rgb, 1, GL_RGB8, 4, 4);
    glCreateTextures(GL_TEXTURE_2D, 1, &empty);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindImageTexture(0, a, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGB8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindImageTexture(0, a, -1, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindImageTexture(0, a, 0, GL_FALSE, -1, GL_READ_ONLY, GL_RGBA8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glBindImageTextures((GLuint)max - 1, 2, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindImageTextures(0, -1, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    // the bad middle entry fails alone; the others still bind
    glBindImageTexture(1, c, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
    {
        GLuint list[3] = { a, 987654u, b };

        glBindImageTextures(0, 3, list);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    }
    glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 0, &n);
    CHECK_EQ_INT(n, (GLint)a);
    glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 1, &n);
    CHECK_EQ_INT(n, (GLint)c);
    glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 2, &n);
    CHECK_EQ_INT(n, (GLint)b);

    glBindImageTextures(3, 1, &rgb);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindImageTextures(3, 1, &empty);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glBindImageTextures(0, 4, NULL);
    glDeleteTextures(1, &a);
    glDeleteTextures(1, &b);
    glDeleteTextures(1, &c);
    glDeleteTextures(1, &rgb);
    glDeleteTextures(1, &empty);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.26: loads fill missing components with (0, 0, 1); accesses
// outside the image load zero, store nothing and atomics return zero
GPU_TEST(spec_core_textures_b, image_loads_fill_components_and_outside_accesses_are_invalid)
{
    static const char *CS =
        "#version 460 core\n"
        "layout(local_size_x = 1) in;\n"
        "layout(r32f, binding = 0) uniform image2D f;\n"
        "layout(r32ui, binding = 1) uniform uimage2D u;\n"
        "layout(std430, binding = 0) buffer R { vec4 v[3]; uvec4 w[2]; };\n"
        "void main() {\n"
        "    v[0] = imageLoad(f, ivec2(0, 0));\n"
        "    v[1] = imageLoad(f, ivec2(2, 0));\n"
        "    v[2] = imageLoad(f, ivec2(-1, 1));\n"
        "    imageStore(f, ivec2(0, 2), vec4(9.0));\n"
        "    imageStore(f, ivec2(-1, 0), vec4(9.0));\n"
        "    w[0] = imageLoad(u, ivec2(1, 1));\n"
        "    uint outside = imageAtomicAdd(u, ivec2(5, 5), 1u);\n"
        "    uint inside = imageAtomicAdd(u, ivec2(1, 1), 1u);\n"
        "    w[1] = uvec4(outside, inside, 0u, 0u);\n"
        "}\n";
    static const float fv[4] = { 0.75f, 0.5f, 0.25f, 0.125f };
    static const GLuint uv[4] = { 1, 2, 3, 3 };
    struct { float v[3][4]; GLuint w[2][4]; } out;
    float fgot[4] = { 0 };
    GLuint ugot[4] = { 0 };
    GLuint f = 0, u = 0, ssbo = 0, prog;
    char log[4096] = { 0 };

    mgl_drain_errors();
    prog = mgl_build_compute_program(CS, log, sizeof log);
    CHECK_MSG(prog != 0, "kernel did not build: %s", log);
    if (!prog) return;

    glCreateTextures(GL_TEXTURE_2D, 1, &f);
    glTextureStorage2D(f, 1, GL_R32F, 2, 2);
    glTextureSubImage2D(f, 0, 0, 0, 2, 2, GL_RED, GL_FLOAT, fv);
    glCreateTextures(GL_TEXTURE_2D, 1, &u);
    glTextureStorage2D(u, 1, GL_R32UI, 2, 2);
    glTextureSubImage2D(u, 0, 0, 0, 2, 2, GL_RED_INTEGER, GL_UNSIGNED_INT, uv);
    glBindImageTexture(0, f, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F);
    glBindImageTexture(1, u, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32UI);

    memset(&out, 0xFF, sizeof out);
    glCreateBuffers(1, &ssbo);
    glNamedBufferData(ssbo, sizeof out, &out, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, ssbo);

    glUseProgram(prog);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    glUseProgram(0);

    glGetNamedBufferSubData(ssbo, 0, sizeof out, &out);
    glGetTextureImage(f, 0, GL_RED, GL_FLOAT, sizeof fgot, fgot);
    glGetTextureImage(u, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, sizeof ugot, ugot);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_MSG(out.v[0][0] == 0.75f && out.v[0][1] == 0 && out.v[0][2] == 0 && out.v[0][3] == 1,
              "r32f load gave (%g, %g, %g, %g), want (0.75, 0, 0, 1)",
              out.v[0][0], out.v[0][1], out.v[0][2], out.v[0][3]);
    for (int i = 1; i < 3; i++)
        CHECK_MSG(out.v[i][0] == 0 && out.v[i][1] == 0 && out.v[i][2] == 0 && out.v[i][3] == 0,
                  "outside load %d gave (%g, %g, %g, %g), want zeros", i,
                  out.v[i][0], out.v[i][1], out.v[i][2], out.v[i][3]);
    CHECK_MSG(out.w[0][0] == 3 && out.w[0][1] == 0 && out.w[0][2] == 0 && out.w[0][3] == 1,
              "r32ui load gave (%u, %u, %u, %u), want (3, 0, 0, 1)",
              out.w[0][0], out.w[0][1], out.w[0][2], out.w[0][3]);
    CHECK_MSG(out.w[1][0] == 0, "outside atomic returned %u, want 0", out.w[1][0]);
    CHECK_MSG(out.w[1][1] == 3, "inside atomic returned %u, want 3", out.w[1][1]);
    CHECK_MSG(memcmp(fgot, fv, sizeof fv) == 0, "outside stores changed the image: %g %g %g %g",
              fgot[0], fgot[1], fgot[2], fgot[3]);
    CHECK_MSG(ugot[0] == 1 && ugot[1] == 2 && ugot[2] == 3 && ugot[3] == 4,
              "atomics left %u %u %u %u, want 1 2 3 4", ugot[0], ugot[1], ugot[2], ugot[3]);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glBindImageTextures(0, 2, NULL);
    glDeleteBuffers(1, &ssbo);
    glDeleteTextures(1, &f);
    glDeleteTextures(1, &u);
    glDeleteProgram(prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}
