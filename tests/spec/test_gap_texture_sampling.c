/*
 * test_gap_texture_sampling.c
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
 * What shaders read from textures: linear and mipmap filtering on each
 * target, the switch between magnification and minification, cube face
 * selection, shadow lookups on every shadow sampler, texelFetch and size
 * queries counted from the base level, offsets, projective and gradient
 * lookups, lookups outside the fragment shader, integer and snorm values,
 * mipmap completeness, NPOT textures, rectangle textures and sampler binding.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "mgl_test.h"
#include "harness.h"

#define W 16

static const char *VS =
    "#version 460 core\n"
    "layout(location = 0) in vec2 p;\n"
    "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";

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

static GLint texParamOf(GLuint tex, GLenum pname)
{
    GLint v = -12345;

    glGetTextureParameteriv(tex, pname, &v);
    return v;
}

static void unbindUnits(GLuint n)
{
    for (GLuint u = 0; u < n; u++)
    {
        glBindTextureUnit(u, 0);
        glBindSampler(u, 0);
    }
}

// Mutable 2D level filled with v, through the GL_TEXTURE_2D binding.
static void level2D(GLuint tex, GLint level, GLenum ifmt, GLsizei w, GLsizei h, float v)
{
    float d[64];

    for (int i = 0; i < w * h; i++) d[i] = v;
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, level, (GLint)ifmt, w, h, 0, GL_RED, GL_FLOAT, d);
    glBindTexture(GL_TEXTURE_2D, 0);
}

// 8x8 R32F immutable texture whose level i holds i + 1 everywhere
static GLuint mipChain(void)
{
    GLuint tex = newTex(GL_TEXTURE_2D);
    float d[64];

    glTextureStorage2D(tex, 4, GL_R32F, 8, 8);
    for (int l = 0; l < 4; l++)
    {
        for (int i = 0; i < 64; i++) d[i] = (float)(l + 1);
        glTextureSubImage2D(tex, l, 0, 0, 8 >> l, 8 >> l, GL_RED, GL_FLOAT, d);
    }
    setFilter(tex, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
    return tex;
}

static void checkCol(const float px[W][4], int col, float r, float g, float b, float a, float tol)
{
    const float want[4] = { r, g, b, a };
    int ok = 1;

    for (int c = 0; c < 4; c++)
        if (!(fabsf(px[col][c] - want[c]) <= tol)) ok = 0;

    CHECK_MSG(ok, "column %d: got (%g, %g, %g, %g), want (%g, %g, %g, %g)", col,
              px[col][0], px[col][1], px[col][2], px[col][3], r, g, b, a);
}

static void checkRed(const float px[W][4], int col, float want, float tol)
{
    CHECK_MSG(fabsf(px[col][0] - want) <= tol, "column %d read %g, want %g", col, px[col][0], want);
}

// ---------------------------------------------------------------------------

// GL 4.6 core 8.14.2 (LINEAR) and 8.15: weights of the two nearest texels per axis
GPU_TEST(gap_texture_sampling, linear_filtering_weights_the_nearest_texels_on_each_target)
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
GPU_TEST(gap_texture_sampling, min_and_mag_filters_switch_at_lod_zero_and_mipmap_filters_blend_levels)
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

static int cubeFace(const float d[3], float *s, float *t)
{
    float ax = fabsf(d[0]), ay = fabsf(d[1]), az = fabsf(d[2]), sc, tc, ma;
    int face;

    if (ax >= ay && ax >= az)
    {
        ma = ax; face = d[0] > 0 ? 0 : 1;
        sc = d[0] > 0 ? -d[2] : d[2]; tc = -d[1];
    }
    else if (ay >= az)
    {
        ma = ay; face = d[1] > 0 ? 2 : 3;
        sc = d[0]; tc = d[1] > 0 ? d[2] : -d[2];
    }
    else
    {
        ma = az; face = d[2] > 0 ? 4 : 5;
        sc = d[2] > 0 ? d[0] : -d[0]; tc = -d[1];
    }

    *s = 0.5f * (sc / ma + 1.0f);
    *t = 0.5f * (tc / ma + 1.0f);
    return face;
}

// GL 4.6 core 8.13, table 8.19: face and in-face orientation; cube array layer-face = layer * 6 + face
GPU_TEST(gap_texture_sampling, cube_faces_and_their_orientation_follow_table_8_19)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform samplerCube c;\n"
        "layout(binding = 1) uniform samplerCubeArray ca;\n"
        "out vec4 o;\n"
        "const vec3 d[6] = vec3[6](vec3(1.0, 0.5, -0.25), vec3(-1.0, -0.25, 0.5),\n"
        "    vec3(0.25, 1.0, -0.5), vec3(-0.5, -1.0, 0.25), vec3(0.5, -0.25, 1.0),\n"
        "    vec3(-0.25, 0.5, -1.0));\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    float v = 0.0;\n"
        "    if (i < 6) v = textureLod(c, d[i], 0.0).r;\n"
        "    else if (i < 12) v = textureLod(ca, vec4(d[i - 6], 1.0), 0.0).r;\n"
        "    o = vec4(v);\n"
        "}\n";
    static const float dirs[6][3] = { { 1.0f, 0.5f, -0.25f }, { -1.0f, -0.25f, 0.5f },
                                      { 0.25f, 1.0f, -0.5f }, { -0.5f, -1.0f, 0.25f },
                                      { 0.5f, -0.25f, 1.0f }, { -0.25f, 0.5f, -1.0f } };
    float px[W][4], d[4];
    GLuint cube, arr;

    mgl_drain_errors();
    cube = newTex(GL_TEXTURE_CUBE_MAP);
    glTextureStorage2D(cube, 1, GL_R32F, 2, 2);
    arr = newTex(GL_TEXTURE_CUBE_MAP_ARRAY);
    glTextureStorage3D(arr, 1, GL_R32F, 2, 2, 12);

    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    for (int layer = 0; layer < 2; layer++)
        for (int f = 0; f < 6; f++)
        {
            for (int i = 0; i < 4; i++) d[i] = (float)(layer * 100 + f * 10 + i + 1);
            if (layer == 0)
                glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f, 0, 0, 0, 2, 2, GL_RED, GL_FLOAT, d);
            glTextureSubImage3D(arr, 0, 0, 0, layer * 6 + f, 2, 2, 1, GL_RED, GL_FLOAT, d);
        }
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    setFilter(cube, GL_NEAREST, GL_NEAREST);
    setFilter(arr, GL_NEAREST, GL_NEAREST);
    glBindTextureUnit(0, cube);
    glBindTextureUnit(1, arr);

    if (drawRow(FS, px))
        for (int k = 0; k < 12; k++)
        {
            float s, t;
            int f = cubeFace(dirs[k % 6], &s, &t);
            int texel = (int)(t * 2.0f) * 2 + (int)(s * 2.0f);
            float want = (float)((k / 6) * 100 + f * 10 + texel + 1);

            CHECK_MSG(px[k][0] == want, "%s direction %d read %g, want %g (face %d texel %d)",
                      k < 6 ? "cube" : "cube array layer 1", k % 6, px[k][0], want, f, texel);
        }

    unbindUnits(2);
    glDeleteTextures(1, &cube);
    glDeleteTextures(1, &arr);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.23.1 and 11.1.3.5: every shadow sampler compares; swizzle runs on (r, 0, 0, 1)
// and only its first component comes back
GPU_TEST(gap_texture_sampling, shadow_lookups_compare_on_every_shadow_sampler_kind)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler1DShadow s1;\n"
        "layout(binding = 1) uniform sampler2DShadow s2;\n"
        "layout(binding = 2) uniform sampler2DArrayShadow sa;\n"
        "layout(binding = 3) uniform samplerCubeShadow sc;\n"
        "layout(binding = 4) uniform samplerCubeArrayShadow sca;\n"
        "layout(binding = 5) uniform sampler2DRectShadow sr;\n"
        "layout(binding = 6) uniform sampler2DShadow swG;\n"
        "layout(binding = 7) uniform sampler2DShadow swA;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    float ref = (i & 1) == 0 ? 0.25 : 0.75;\n"
        "    float v;\n"
        "    switch (i >> 1) {\n"
        "    case 0: v = texture(s1, vec3(0.5, 0.0, ref)); break;\n"
        "    case 1: v = texture(s2, vec3(0.5, 0.5, ref)); break;\n"
        "    case 2: v = texture(sa, vec4(0.5, 0.5, 1.0, ref)); break;\n"
        "    case 3: v = texture(sc, vec4(1.0, 0.2, 0.3, ref)); break;\n"
        "    case 4: v = texture(sca, vec4(1.0, 0.2, 0.3, 1.0), ref); break;\n"
        "    case 5: v = texture(sr, vec3(1.0, 1.0, ref)); break;\n"
        "    case 6: v = textureProj(s2, vec4(1.0, 1.0, ref * 2.0, 2.0)); break;\n"
        "    default: v = (i & 1) == 0 ? texture(swG, vec3(0.5, 0.5, 0.25))\n"
        "                              : texture(swA, vec3(0.5, 0.5, 0.75)); break;\n"
        "    }\n"
        "    o = vec4(v);\n"
        "}\n";
    static const char *names[8] = { "1D", "2D", "2D array", "cube", "cube array", "rectangle",
                                    "2D projective", "swizzled" };
    float half[24], px[W][4];
    GLuint tex[8];

    mgl_drain_errors();
    for (int i = 0; i < 24; i++) half[i] = 0.5f;

    tex[0] = newTex(GL_TEXTURE_1D);
    glTextureStorage1D(tex[0], 1, GL_DEPTH_COMPONENT32F, 2);
    glTextureSubImage1D(tex[0], 0, 0, 2, GL_DEPTH_COMPONENT, GL_FLOAT, half);
    tex[1] = newTex(GL_TEXTURE_2D);
    tex[6] = newTex(GL_TEXTURE_2D);
    tex[7] = newTex(GL_TEXTURE_2D);
    tex[5] = newTex(GL_TEXTURE_RECTANGLE);
    for (int i = 1; i < 8; i += (i == 1 ? 4 : 1))
    {
        glTextureStorage2D(tex[i], 1, GL_DEPTH_COMPONENT32F, 2, 2);
        glTextureSubImage2D(tex[i], 0, 0, 0, 2, 2, GL_DEPTH_COMPONENT, GL_FLOAT, half);
    }
    tex[2] = newTex(GL_TEXTURE_2D_ARRAY);
    glTextureStorage3D(tex[2], 1, GL_DEPTH_COMPONENT32F, 2, 2, 2);
    glTextureSubImage3D(tex[2], 0, 0, 0, 0, 2, 2, 2, GL_DEPTH_COMPONENT, GL_FLOAT, half);
    tex[3] = newTex(GL_TEXTURE_CUBE_MAP);
    glTextureStorage2D(tex[3], 1, GL_DEPTH_COMPONENT32F, 2, 2);
    glBindTexture(GL_TEXTURE_CUBE_MAP, tex[3]);
    for (GLenum f = 0; f < 6; f++)
        glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, 0, 0, 2, 2, GL_DEPTH_COMPONENT, GL_FLOAT, half);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    tex[4] = newTex(GL_TEXTURE_CUBE_MAP_ARRAY);
    glTextureStorage3D(tex[4], 1, GL_DEPTH_COMPONENT32F, 2, 2, 12);
    glTextureSubImage3D(tex[4], 0, 0, 0, 0, 2, 2, 6, GL_DEPTH_COMPONENT, GL_FLOAT, half);
    glTextureSubImage3D(tex[4], 0, 0, 0, 6, 2, 2, 6, GL_DEPTH_COMPONENT, GL_FLOAT, half);

    for (int i = 0; i < 8; i++)
    {
        setFilter(tex[i], GL_NEAREST, GL_NEAREST);
        glTextureParameteri(tex[i], GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTextureParameteri(tex[i], GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glBindTextureUnit((GLuint)i, tex[i]);
    }
    glTextureParameteri(tex[6], GL_TEXTURE_SWIZZLE_R, GL_GREEN);
    glTextureParameteri(tex[7], GL_TEXTURE_SWIZZLE_R, GL_ALPHA);

    if (drawRow(FS, px))
    {
        for (int i = 0; i < 14; i++)
        {
            float want = (i & 1) == 0 ? 1.0f : 0.0f;
            CHECK_MSG(px[i][0] == want, "%s shadow lookup with ref %s read %g, want %g",
                      names[i >> 1], (i & 1) ? "0.75" : "0.25", px[i][0], want);
        }
        CHECK_MSG(px[14][0] == 0.0f, "swizzle R=GREEN on a passing compare read %g, want 0", px[14][0]);
        CHECK_MSG(px[15][0] == 1.0f, "swizzle R=ALPHA on a failing compare read %g, want 1", px[15][0]);
    }

    unbindUnits(8);
    glDeleteTextures(8, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 11.1.3.2 and 11.1.3.4: texelFetch and textureSize add lod to the base level,
// and texelFetch skips sampler state such as LOD clamps
GPU_TEST(gap_texture_sampling, texel_fetch_counts_from_the_base_level_and_skips_sampler_state)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D s;\n"
        "layout(binding = 1) uniform sampler2DArray sa;\n"
        "layout(binding = 2) uniform sampler3D s3;\n"
        "layout(binding = 3) uniform sampler1D s1;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float r[9] = float[9](\n"
        "        texelFetch(s, ivec2(0), 0).r, texelFetch(s, ivec2(1, 1), 1).r,\n"
        "        textureLod(s, vec2(0.5), 0.0).r,\n"
        "        float(textureSize(s, 0).x), float(textureSize(s, 1).x),\n"
        "        float(textureQueryLevels(s)),\n"
        "        texelFetch(sa, ivec3(0, 0, 1), 1).r, texelFetch(s3, ivec3(1, 1, 1), 0).r,\n"
        "        texelFetch(s1, 3, 0).r);\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    o = vec4(i < 9 ? r[i] : 0.0);\n"
        "}\n";
    static const float arr0[8] = { 1, 1, 1, 1, 2, 2, 2, 2 }, arr1[2] = { 3, 4 };
    static const float vol[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    static const float want[9] = { 2, 3, 4, 4, 2, 3, 4, 7, 3 };
    float px[W][4];
    GLuint tex[4], smp;

    mgl_drain_errors();
    tex[0] = mipChain();
    glTextureParameteri(tex[0], GL_TEXTURE_BASE_LEVEL, 1);
    glTextureParameteri(tex[0], GL_TEXTURE_MAX_LEVEL, 3);
    smp = newSampler(GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST, GL_REPEAT);
    glSamplerParameterf(smp, GL_TEXTURE_MIN_LOD, 3.0f);
    glSamplerParameterf(smp, GL_TEXTURE_MAX_LOD, 3.0f);

    tex[1] = newTex(GL_TEXTURE_2D_ARRAY);
    glTextureStorage3D(tex[1], 2, GL_R32F, 2, 2, 2);
    glTextureSubImage3D(tex[1], 0, 0, 0, 0, 2, 2, 2, GL_RED, GL_FLOAT, arr0);
    glTextureSubImage3D(tex[1], 1, 0, 0, 0, 1, 1, 2, GL_RED, GL_FLOAT, arr1);
    setFilter(tex[1], GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
    tex[2] = newTex(GL_TEXTURE_3D);
    glTextureStorage3D(tex[2], 1, GL_R32F, 2, 2, 2);
    glTextureSubImage3D(tex[2], 0, 0, 0, 0, 2, 2, 2, GL_RED, GL_FLOAT, vol);
    setFilter(tex[2], GL_NEAREST, GL_NEAREST);
    tex[3] = newTex(GL_TEXTURE_1D);
    glTextureStorage1D(tex[3], 1, GL_R32F, 4);
    glTextureSubImage1D(tex[3], 0, 0, 4, GL_RED, GL_FLOAT, vol);
    setFilter(tex[3], GL_NEAREST, GL_NEAREST);

    for (GLuint u = 0; u < 4; u++) glBindTextureUnit(u, tex[u]);
    glBindSampler(0, smp);

    if (drawRow(FS, px))
        for (int i = 0; i < 9; i++)
            checkRed(px, i, want[i], 0.0f);

    unbindUnits(4);
    glDeleteSamplers(1, &smp);
    glDeleteTextures(4, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.3 (level sizes floor(w / 2^i)) and 11.1.3.4 on each target
GPU_TEST(gap_texture_sampling, texture_size_reports_each_target_and_level)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler1D t1;\n"
        "layout(binding = 1) uniform sampler1DArray t1a;\n"
        "layout(binding = 2) uniform sampler2D t2;\n"
        "layout(binding = 3) uniform sampler2DArray t2a;\n"
        "layout(binding = 4) uniform sampler3D t3;\n"
        "layout(binding = 5) uniform samplerCube tc;\n"
        "layout(binding = 6) uniform samplerCubeArray tca;\n"
        "layout(binding = 7) uniform sampler2DRect tr;\n"
        "layout(binding = 8) uniform samplerBuffer tb;\n"
        "layout(binding = 9) uniform sampler2DMS tms;\n"
        "layout(binding = 10) uniform sampler2DMSArray tmsa;\n"
        "layout(binding = 11) uniform sampler2D t2b;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    switch (int(gl_FragCoord.x)) {\n"
        "    case 0: o = vec4(textureSize(t1, 1), 0, 0, 0); break;\n"
        "    case 1: o = vec4(textureSize(t1a, 1), 0, 0); break;\n"
        "    case 2: o = vec4(textureSize(t2, 1), 0, 0); break;\n"
        "    case 3: o = vec4(textureSize(t2, 2), 0, 0); break;\n"
        "    case 4: o = vec4(textureSize(t2a, 1), 0); break;\n"
        "    case 5: o = vec4(textureSize(t3, 1), 0); break;\n"
        "    case 6: o = vec4(textureSize(t3, 2), 0); break;\n"
        "    case 7: o = vec4(textureSize(tc, 1), 0, 0); break;\n"
        "    case 8: o = vec4(textureSize(tca, 1), 0); break;\n"
        "    case 9: o = vec4(textureSize(tr), 0, 0); break;\n"
        "    case 10: o = vec4(textureSize(tb), 0, 0, 0); break;\n"
        "    case 11: o = vec4(textureSize(tms), textureSamples(tms), 0); break;\n"
        "    case 12: o = vec4(textureSize(tmsa), textureSamples(tmsa)); break;\n"
        "    case 13: o = vec4(textureSize(t2b, 0), textureQueryLevels(t2b), textureSize(t2b, 1).x); break;\n"
        "    case 14: o = vec4(textureQueryLevels(t1), textureQueryLevels(t3),\n"
        "                      textureQueryLevels(tc), textureQueryLevels(tca)); break;\n"
        "    default: o = vec4(0.0);\n"
        "    }\n"
        "}\n";
    static const float want[15][4] = {
        { 3, 0, 0, 0 }, { 3, 3, 0, 0 }, { 2, 1, 0, 0 }, { 1, 1, 0, 0 }, { 2, 1, 4, 0 },
        { 2, 1, 3, 0 }, { 1, 1, 1, 0 }, { 2, 2, 0, 0 }, { 2, 2, 2, 0 }, { 5, 3, 0, 0 },
        { 10, 0, 0, 0 }, { 5, 3, 4, 0 }, { 5, 3, 2, 4 }, { 2, 1, 2, 1 }, { 3, 3, 3, 3 } };
    float px[W][4];
    GLuint tex[12], buf = 0;

    mgl_drain_errors();
    tex[0] = newTex(GL_TEXTURE_1D);
    glTextureStorage1D(tex[0], 3, GL_RGBA8, 6);
    tex[1] = newTex(GL_TEXTURE_1D_ARRAY);
    glTextureStorage2D(tex[1], 3, GL_RGBA8, 6, 3);
    tex[2] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[2], 3, GL_RGBA8, 5, 3);
    tex[3] = newTex(GL_TEXTURE_2D_ARRAY);
    glTextureStorage3D(tex[3], 3, GL_RGBA8, 5, 3, 4);
    tex[4] = newTex(GL_TEXTURE_3D);
    glTextureStorage3D(tex[4], 3, GL_RGBA8, 5, 3, 7);
    tex[5] = newTex(GL_TEXTURE_CUBE_MAP);
    glTextureStorage2D(tex[5], 3, GL_RGBA8, 4, 4);
    tex[6] = newTex(GL_TEXTURE_CUBE_MAP_ARRAY);
    glTextureStorage3D(tex[6], 3, GL_RGBA8, 4, 4, 12);
    tex[7] = newTex(GL_TEXTURE_RECTANGLE);
    glTextureStorage2D(tex[7], 1, GL_RGBA8, 5, 3);
    glCreateBuffers(1, &buf);
    glNamedBufferStorage(buf, 40, NULL, 0);
    tex[8] = newTex(GL_TEXTURE_BUFFER);
    glTextureBuffer(tex[8], GL_R32F, buf);
    tex[9] = newTex(GL_TEXTURE_2D_MULTISAMPLE);
    glTextureStorage2DMultisample(tex[9], 4, GL_RGBA8, 5, 3, GL_TRUE);
    tex[10] = newTex(GL_TEXTURE_2D_MULTISAMPLE_ARRAY);
    glTextureStorage3DMultisample(tex[10], 4, GL_RGBA8, 5, 3, 2, GL_TRUE);
    tex[11] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[11], 3, GL_RGBA8, 5, 3);
    glTextureParameteri(tex[11], GL_TEXTURE_BASE_LEVEL, 1);

    for (GLuint u = 0; u < 12; u++) glBindTextureUnit(u, tex[u]);

    if (drawRow(FS, px))
        for (int i = 0; i < 15; i++)
            checkCol(px, i, want[i][0], want[i][1], want[i][2], want[i][3], 0.0f);

    unbindUnits(12);
    glDeleteTextures(12, tex);
    glDeleteBuffers(1, &buf);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.1 (eq. 8.10 adds the offset before wrapping) and table 23.53 offset limits
GPU_TEST(gap_texture_sampling, texel_offsets_move_whole_texels_before_wrapping)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D s;\n"
        "layout(binding = 1) uniform sampler2DArray sa;\n"
        "layout(binding = 2) uniform sampler3D s3;\n"
        "layout(binding = 3) uniform sampler1D s1;\n"
        "layout(binding = 4) uniform sampler2D clamped;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    vec2 c = vec2(0.125);\n"
        "    float r[10] = float[10](\n"
        "        textureOffset(s, c, ivec2(1, 2)).r,\n"
        "        textureOffset(s, vec2(0.875, 0.125), ivec2(1, 0)).r,\n"
        "        textureLodOffset(s, c, 0.0, ivec2(-1, 0)).r,\n"
        "        texelFetchOffset(s, ivec2(1, 1), 0, ivec2(2, 1)).r,\n"
        "        textureProjOffset(s, vec3(0.25, 0.25, 2.0), ivec2(1, 1)).r,\n"
        "        textureGradOffset(s, c, vec2(0.0), vec2(0.0), ivec2(0, 3)).r,\n"
        "        textureOffset(sa, vec3(c, 1.0), ivec2(1, 0)).r,\n"
        "        textureOffset(s3, vec3(0.125), ivec3(1, 1, 1)).r,\n"
        "        textureOffset(s1, 0.125, 2).r,\n"
        "        textureOffset(clamped, vec2(0.875, 0.125), ivec2(2, 0)).r);\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    o = vec4(i < 10 ? r[i] : 0.0);\n"
        "}\n";
    static const float want[10] = { 9, 0, 3, 11, 5, 12, 101, 21, 2, 3 };
    float d[64], px[W][4];
    GLint lo = 0, hi = 0;
    GLuint tex[4], smp;

    mgl_drain_errors();
    glGetIntegerv(GL_MIN_PROGRAM_TEXEL_OFFSET, &lo);
    glGetIntegerv(GL_MAX_PROGRAM_TEXEL_OFFSET, &hi);
    CHECK_MSG(lo <= -8 && hi >= 7, "texel offset range [%d, %d], want at least [-8, 7]", lo, hi);

    for (int i = 0; i < 64; i++) d[i] = (float)i;
    tex[0] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[0], 1, GL_R32F, 4, 4);
    glTextureSubImage2D(tex[0], 0, 0, 0, 4, 4, GL_RED, GL_FLOAT, d);
    tex[1] = newTex(GL_TEXTURE_2D_ARRAY);
    glTextureStorage3D(tex[1], 1, GL_R32F, 4, 4, 2);
    glTextureSubImage3D(tex[1], 0, 0, 0, 0, 4, 4, 1, GL_RED, GL_FLOAT, d);
    for (int i = 0; i < 16; i++) d[i] = (float)(100 + i);
    glTextureSubImage3D(tex[1], 0, 0, 0, 1, 4, 4, 1, GL_RED, GL_FLOAT, d);
    for (int i = 0; i < 64; i++) d[i] = (float)i;
    tex[2] = newTex(GL_TEXTURE_3D);
    glTextureStorage3D(tex[2], 1, GL_R32F, 4, 4, 4);
    glTextureSubImage3D(tex[2], 0, 0, 0, 0, 4, 4, 4, GL_RED, GL_FLOAT, d);
    tex[3] = newTex(GL_TEXTURE_1D);
    glTextureStorage1D(tex[3], 1, GL_R32F, 4);
    glTextureSubImage1D(tex[3], 0, 0, 4, GL_RED, GL_FLOAT, d);

    for (int i = 0; i < 4; i++)
    {
        setFilter(tex[i], GL_NEAREST, GL_NEAREST);
        setWrap(tex[i], GL_REPEAT);
        glBindTextureUnit((GLuint)i, tex[i]);
    }
    smp = newSampler(GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
    glBindTextureUnit(4, tex[0]);
    glBindSampler(4, smp);

    if (drawRow(FS, px))
        for (int i = 0; i < 10; i++)
            checkRed(px, i, want[i], 0.0f);

    unbindUnits(5);
    glDeleteSamplers(1, &smp);
    glDeleteTextures(4, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GLSL 4.60 8.9.2 as used by GL 4.6 core 8.14: projective lookups divide by the last component
GPU_TEST(gap_texture_sampling, projective_lookups_divide_by_the_last_coordinate)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D s;\n"
        "layout(binding = 1) uniform sampler1D s1;\n"
        "layout(binding = 2) uniform sampler3D s3;\n"
        "layout(binding = 3) uniform sampler2DRect sr;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float r[7] = float[7](\n"
        "        textureProj(s, vec3(0.25, 0.75, 2.0)).r,\n"
        "        textureProj(s, vec4(0.25, 0.75, 9.0, 2.0)).r,\n"
        "        textureProjLod(s, vec4(1.25, 0.25, 0.0, 2.0), 0.0).r,\n"
        "        textureProj(s1, vec2(0.75, 2.0)).r,\n"
        "        textureProj(s1, vec4(0.75, 5.0, 5.0, 2.0)).r,\n"
        "        textureProj(s3, vec4(0.25, 0.25, 1.25, 2.0)).r,\n"
        "        textureProj(sr, vec3(5.0, 3.0, 2.0)).r);\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    o = vec4(i < 7 ? r[i] : 0.0);\n"
        "}\n";
    static const float want[7] = { 4, 4, 2, 1, 1, 32, 6 };
    float d[64], px[W][4];
    GLuint tex[4];

    mgl_drain_errors();
    for (int i = 0; i < 64; i++) d[i] = (float)i;
    tex[0] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[0], 1, GL_R32F, 4, 4);
    glTextureSubImage2D(tex[0], 0, 0, 0, 4, 4, GL_RED, GL_FLOAT, d);
    tex[1] = newTex(GL_TEXTURE_1D);
    glTextureStorage1D(tex[1], 1, GL_R32F, 4);
    glTextureSubImage1D(tex[1], 0, 0, 4, GL_RED, GL_FLOAT, d);
    tex[2] = newTex(GL_TEXTURE_3D);
    glTextureStorage3D(tex[2], 1, GL_R32F, 4, 4, 4);
    glTextureSubImage3D(tex[2], 0, 0, 0, 0, 4, 4, 4, GL_RED, GL_FLOAT, d);
    tex[3] = newTex(GL_TEXTURE_RECTANGLE);
    glTextureStorage2D(tex[3], 1, GL_R32F, 4, 4);
    glTextureSubImage2D(tex[3], 0, 0, 0, 4, 4, GL_RED, GL_FLOAT, d);

    for (int i = 0; i < 4; i++)
    {
        setFilter(tex[i], GL_NEAREST, GL_NEAREST);
        glBindTextureUnit((GLuint)i, tex[i]);
    }

    if (drawRow(FS, px))
        for (int i = 0; i < 7; i++)
            checkRed(px, i, want[i], 0.0f);

    unbindUnits(4);
    glDeleteTextures(4, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.1: rho from explicit or screen derivatives, scaled by the base level size,
// plus the shader bias
GPU_TEST(gap_texture_sampling, explicit_and_screen_gradients_choose_the_level)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D s;\n"
        "layout(binding = 1) uniform sampler2D based;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float x = gl_FragCoord.x;\n"
        "    vec2 c = vec2(0.5);\n"
        "    float r[9] = float[9](\n"
        "        textureGrad(s, c, vec2(0.125, 0.0), vec2(0.0, 0.125)).r,\n"
        "        textureGrad(s, c, vec2(0.25, 0.0), vec2(0.0, 0.25)).r,\n"
        "        textureGrad(s, c, vec2(0.5, 0.0), vec2(0.0, 0.5)).r,\n"
        "        textureGrad(s, c, vec2(0.125, 0.0), vec2(0.0, 0.5)).r,\n"
        "        textureGrad(based, c, vec2(0.25, 0.0), vec2(0.0, 0.25)).r,\n"
        "        texture(s, vec2(x * 0.125, 0.5)).r,\n"
        "        texture(s, vec2(x * 0.25, 0.5)).r,\n"
        "        texture(s, vec2(x * 0.25, 0.5), 1.0).r,\n"
        "        texture(s, vec2(x * 0.5, 0.5)).r);\n"
        "    int i = int(x);\n"
        "    o = vec4(i < 9 ? r[i] : 0.0);\n"
        "}\n";
    static const float want[9] = { 1, 2, 3, 3, 2, 1, 2, 3, 3 };
    float px[W][4];
    GLuint tex[2];

    mgl_drain_errors();
    tex[0] = mipChain();
    tex[1] = mipChain();
    glTextureParameteri(tex[1], GL_TEXTURE_BASE_LEVEL, 1);
    glBindTextureUnit(0, tex[0]);
    glBindTextureUnit(1, tex[1]);

    if (drawRow(FS, px))
        for (int i = 0; i < 9; i++)
            checkRed(px, i, want[i], 0.0f);

    unbindUnits(2);
    glDeleteTextures(2, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 11.1.3.5: outside the fragment shader lambda_base is 0, then the texture's
// LOD bias, base level and the sampler's LOD clamps still apply
GPU_TEST(gap_texture_sampling, vertex_and_compute_lookups_use_level_zero_plus_the_bias)
{
    static const char *LOOKUPS =
        "layout(binding = 0) uniform sampler2D a;\n"
        "layout(binding = 1) uniform sampler2D biased;\n"
        "layout(binding = 2) uniform sampler2D based;\n"
        "layout(binding = 3) uniform sampler2D clamped;\n"
        "vec4 lookups() {\n"
        "    vec2 c = vec2(0.5);\n"
        "    return vec4(texture(a, c).r, texture(biased, c).r, texture(based, c).r,\n"
        "                texture(clamped, c).r);\n"
        "}\n";
    char vs[2048], cs[2048], log[4096] = { 0 };
    static const char *FS =
        "#version 460 core\n"
        "flat in vec4 v;\n"
        "out vec4 o;\n"
        "void main() { o = v; }\n";
    float px[W][4], got[4] = { 0 };
    GLuint tex[3], smp, prog, buf = 0;

    snprintf(vs, sizeof vs,
             "#version 460 core\n"
             "layout(location = 0) in vec2 p;\n"
             "flat out vec4 v;\n%s"
             "void main() { v = lookups(); gl_Position = vec4(p, 0.0, 1.0); }\n", LOOKUPS);
    snprintf(cs, sizeof cs,
             "#version 460 core\n"
             "layout(local_size_x = 1) in;\n"
             "layout(std430, binding = 0) buffer B { vec4 r; };\n%s"
             "void main() { r = lookups(); }\n", LOOKUPS);

    mgl_drain_errors();
    tex[0] = mipChain();
    tex[1] = mipChain();
    glTextureParameterf(tex[1], GL_TEXTURE_LOD_BIAS, 2.0f);
    tex[2] = mipChain();
    glTextureParameteri(tex[2], GL_TEXTURE_BASE_LEVEL, 1);
    smp = newSampler(GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST, GL_REPEAT);
    glSamplerParameterf(smp, GL_TEXTURE_MIN_LOD, 1.0f);
    for (GLuint u = 0; u < 3; u++) glBindTextureUnit(u, tex[u]);
    glBindTextureUnit(3, tex[0]);
    glBindSampler(3, smp);

    if (drawRowVS(vs, FS, px))
        checkCol(px, 0, 1, 3, 2, 2, 0.0f);

    prog = mgl_build_compute_program(cs, log, sizeof log);
    CHECK_MSG(prog != 0, "compute program did not build: %s", log);
    if (prog)
    {
        glCreateBuffers(1, &buf);
        glNamedBufferStorage(buf, 16, got, GL_DYNAMIC_STORAGE_BIT);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf);
        glUseProgram(prog);
        glDispatchCompute(1, 1, 1);
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        glGetNamedBufferSubData(buf, 0, 16, got);
        CHECK_MSG(got[0] == 1 && got[1] == 3 && got[2] == 2 && got[3] == 2,
                  "compute lookups read (%g, %g, %g, %g), want (1, 3, 2, 2)", got[0], got[1], got[2], got[3]);
        glUseProgram(0);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
        glDeleteBuffers(1, &buf);
        glDeleteProgram(prog);
    }

    unbindUnits(4);
    glDeleteSamplers(1, &smp);
    glDeleteTextures(3, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.4.4.2 / table 15.1 as reached by 11.1.3.5: snorm ends map to -1 and 1,
// integer texels come back unchanged, missing components fill with 0 and 1
GPU_TEST(gap_texture_sampling, integer_and_snorm_textures_return_exact_values)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D sn8;\n"
        "layout(binding = 1) uniform sampler2D sn16;\n"
        "layout(binding = 2) uniform isampler2D rg32i;\n"
        "layout(binding = 3) uniform usampler2D r16ui;\n"
        "layout(binding = 4) uniform usampler2D a2ui;\n"
        "layout(binding = 5) uniform isampler2D rgba8i;\n"
        "layout(binding = 6) uniform usampler2D r32ui;\n"
        "layout(binding = 7) uniform isampler2D r32i;\n"
        "layout(binding = 8) uniform isampler2D rgb8i;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec4 r[13] = vec4[13](\n"
        "        texelFetch(sn8, ivec2(0, 0), 0), texelFetch(sn8, ivec2(1, 0), 0),\n"
        "        texelFetch(sn8, ivec2(2, 0), 0), texelFetch(sn8, ivec2(3, 0), 0),\n"
        "        texelFetch(sn16, ivec2(0, 0), 0), texelFetch(sn16, ivec2(1, 0), 0),\n"
        "        vec4(texelFetch(rg32i, ivec2(0), 0)), vec4(texelFetch(r16ui, ivec2(0), 0)),\n"
        "        vec4(texelFetch(a2ui, ivec2(0), 0)), vec4(texture(rgba8i, vec2(0.5))),\n"
        "        vec4(texelFetch(r32ui, ivec2(0), 0).r == 0xFFFFFFFFu ? 1.0 : 0.0),\n"
        "        vec4(texelFetch(r32i, ivec2(0), 0).r == int(0x80000000u) ? 1.0 : 0.0),\n"
        "        vec4(texelFetch(rgb8i, ivec2(0), 0)));\n"
        "    o = i < 13 ? r[i] : vec4(0.0);\n"
        "}\n";
    static const GLbyte sn8[4] = { -128, -127, 0, 127 };
    static const GLshort sn16[2] = { -32768, 32767 };
    static const GLint rg32i[2] = { -5, 7 };
    static const GLushort r16ui[1] = { 65535 };
    static const GLuint a2ui[1] = { 1023u | (0u << 10) | (512u << 20) | (3u << 30) };
    static const GLbyte rgba8i[4] = { -128, 127, -1, 0 };
    static const GLuint r32ui[1] = { 0xFFFFFFFFu };
    static const GLint r32i[1] = { (GLint)0x80000000u };
    static const GLbyte rgb8i[4] = { 1, 2, 3, 0 };
    float px[W][4];
    GLuint tex[9];

    mgl_drain_errors();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (int i = 0; i < 9; i++) tex[i] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[0], 1, GL_R8_SNORM, 4, 1);
    glTextureSubImage2D(tex[0], 0, 0, 0, 4, 1, GL_RED, GL_BYTE, sn8);
    glTextureStorage2D(tex[1], 1, GL_R16_SNORM, 2, 1);
    glTextureSubImage2D(tex[1], 0, 0, 0, 2, 1, GL_RED, GL_SHORT, sn16);
    glTextureStorage2D(tex[2], 1, GL_RG32I, 1, 1);
    glTextureSubImage2D(tex[2], 0, 0, 0, 1, 1, GL_RG_INTEGER, GL_INT, rg32i);
    glTextureStorage2D(tex[3], 1, GL_R16UI, 1, 1);
    glTextureSubImage2D(tex[3], 0, 0, 0, 1, 1, GL_RED_INTEGER, GL_UNSIGNED_SHORT, r16ui);
    glTextureStorage2D(tex[4], 1, GL_RGB10_A2UI, 1, 1);
    glTextureSubImage2D(tex[4], 0, 0, 0, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT_2_10_10_10_REV, a2ui);
    glTextureStorage2D(tex[5], 1, GL_RGBA8I, 1, 1);
    glTextureSubImage2D(tex[5], 0, 0, 0, 1, 1, GL_RGBA_INTEGER, GL_BYTE, rgba8i);
    glTextureStorage2D(tex[6], 1, GL_R32UI, 1, 1);
    glTextureSubImage2D(tex[6], 0, 0, 0, 1, 1, GL_RED_INTEGER, GL_UNSIGNED_INT, r32ui);
    glTextureStorage2D(tex[7], 1, GL_R32I, 1, 1);
    glTextureSubImage2D(tex[7], 0, 0, 0, 1, 1, GL_RED_INTEGER, GL_INT, r32i);
    glTextureStorage2D(tex[8], 1, GL_RGB8I, 1, 1);
    glTextureSubImage2D(tex[8], 0, 0, 0, 1, 1, GL_RGB_INTEGER, GL_BYTE, rgb8i);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    for (int i = 0; i < 9; i++)
    {
        setFilter(tex[i], GL_NEAREST, GL_NEAREST);
        glBindTextureUnit((GLuint)i, tex[i]);
    }

    if (drawRow(FS, px))
    {
        checkCol(px, 0, -1, 0, 0, 1, 0.0f);
        checkCol(px, 1, -1, 0, 0, 1, 0.0f);
        checkCol(px, 2, 0, 0, 0, 1, 0.0f);
        checkCol(px, 3, 1, 0, 0, 1, 0.0f);
        checkCol(px, 4, -1, 0, 0, 1, 0.0f);
        checkCol(px, 5, 1, 0, 0, 1, 0.0f);
        checkCol(px, 6, -5, 7, 0, 1, 0.0f);
        checkCol(px, 7, 65535, 0, 0, 1, 0.0f);
        checkCol(px, 8, 1023, 0, 512, 3, 0.0f);
        checkCol(px, 9, -128, 127, -1, 0, 0.0f);
        checkCol(px, 10, 1, 1, 1, 1, 0.0f);
        checkCol(px, 11, 1, 1, 1, 1, 0.0f);
        checkCol(px, 12, 1, 2, 3, 1, 0.0f);
    }

    unbindUnits(9);
    glDeleteTextures(9, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.17 and 11.1.3.5: only levels base..q must exist with the right sizes and
// format; an incomplete texture reads (0, 0, 0, 1) until the chain is fixed
GPU_TEST(gap_texture_sampling, mipmap_completeness_follows_the_levels_from_base_to_q)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D badSize;\n"
        "layout(binding = 1) uniform sampler2D badFormat;\n"
        "layout(binding = 2) uniform sampler2D gap;\n"
        "layout(binding = 3) uniform sampler2D gapMax0;\n"
        "layout(binding = 4) uniform sampler2D base1;\n"
        "layout(binding = 5) uniform sampler2D npot;\n"
        "layout(binding = 6) uniform sampler2D npotCeil;\n"
        "layout(binding = 7) uniform sampler2D badSizeNearest;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    vec2 c = vec2(0.5);\n"
        "    vec4 r[8] = vec4[8](textureLod(badSize, c, 0.0), textureLod(badFormat, c, 0.0),\n"
        "        textureLod(gap, c, 0.0), textureLod(gapMax0, c, 0.0), textureLod(base1, c, 0.0),\n"
        "        textureLod(npot, c, 0.0), textureLod(npotCeil, c, 0.0),\n"
        "        textureLod(badSizeNearest, c, 0.0));\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    o = i < 8 ? r[i] : vec4(0.0);\n"
        "}\n";
    static const char *what[8] = { "level 1 of the wrong size", "level 2 in another format",
                                    "level 1 missing", "level 1 missing but MAX_LEVEL 0",
                                    "base level 1 with level 0 never given", "NPOT 5x3, 2x1, 1x1",
                                    "NPOT 5x3, 3x2, 1x1", "wrong level 1 under a NEAREST sampler" };
    static const int complete[8] = { 0, 0, 0, 1, 1, 1, 0, 1 };
    float px[W][4];
    GLuint tex[7], smp;

    mgl_drain_errors();
    glGenTextures(7, tex);
    level2D(tex[0], 0, GL_R32F, 4, 4, 0.5f);
    level2D(tex[0], 1, GL_R32F, 3, 3, 0.5f);
    level2D(tex[0], 2, GL_R32F, 1, 1, 0.5f);
    level2D(tex[1], 0, GL_R32F, 4, 4, 0.5f);
    level2D(tex[1], 1, GL_R32F, 2, 2, 0.5f);
    level2D(tex[1], 2, GL_R16F, 1, 1, 0.5f);
    CHECK_MSG(mgl_drain_errors() == GL_NO_ERROR, "a level in another format than level 0 was refused");
    level2D(tex[2], 0, GL_R32F, 4, 4, 0.5f);
    level2D(tex[2], 2, GL_R32F, 1, 1, 0.5f);
    level2D(tex[3], 0, GL_R32F, 4, 4, 0.5f);
    level2D(tex[3], 2, GL_R32F, 1, 1, 0.5f);
    level2D(tex[4], 1, GL_R32F, 4, 4, 0.5f);
    level2D(tex[4], 2, GL_R32F, 2, 2, 0.5f);
    level2D(tex[4], 3, GL_R32F, 1, 1, 0.5f);
    level2D(tex[5], 0, GL_R32F, 5, 3, 0.5f);
    level2D(tex[5], 1, GL_R32F, 2, 1, 0.5f);
    level2D(tex[5], 2, GL_R32F, 1, 1, 0.5f);
    level2D(tex[6], 0, GL_R32F, 5, 3, 0.5f);
    level2D(tex[6], 1, GL_R32F, 3, 2, 0.5f);
    level2D(tex[6], 2, GL_R32F, 1, 1, 0.5f);
    glTextureParameteri(tex[3], GL_TEXTURE_MAX_LEVEL, 0);
    glTextureParameteri(tex[4], GL_TEXTURE_BASE_LEVEL, 1);

    for (int i = 0; i < 7; i++)
    {
        setFilter(tex[i], GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
        glBindTextureUnit((GLuint)i, tex[i]);
    }
    smp = newSampler(GL_NEAREST, GL_NEAREST, GL_REPEAT);
    glBindTextureUnit(7, tex[0]);
    glBindSampler(7, smp);

    if (drawRow(FS, px))
        for (int i = 0; i < 8; i++)
        {
            float r = complete[i] ? 0.5f : 0.0f;
            CHECK_MSG(px[i][0] == r && px[i][1] == 0 && px[i][2] == 0 && px[i][3] == 1,
                      "%s read (%g, %g, %g, %g), want (%g, 0, 0, 1)", what[i],
                      px[i][0], px[i][1], px[i][2], px[i][3], r);
        }

    // fix level 1 of the first; give the NPOT one the same level 1 again
    level2D(tex[0], 1, GL_R32F, 2, 2, 0.5f);
    level2D(tex[5], 1, GL_R32F, 2, 1, 0.5f);
    if (drawRow(FS, px))
    {
        CHECK_MSG(px[0][0] == 0.5f && px[0][3] == 1.0f, "after fixing level 1 read (%g, %g, %g, %g), want (0.5, 0, 0, 1)",
                  px[0][0], px[0][1], px[0][2], px[0][3]);
        CHECK_MSG(px[5][0] == 0.5f && px[5][3] == 1.0f,
                  "after giving level 1 again at the same size read (%g, %g, %g, %g), want (0.5, 0, 0, 1)",
                  px[5][0], px[5][1], px[5][2], px[5][3]);
    }

    unbindUnits(8);
    glDeleteSamplers(1, &smp);
    glDeleteTextures(7, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.2 table 8.20 on a 3-wide texture, 8.14.3 NPOT level sizes, 8.14.4
GPU_TEST(gap_texture_sampling, npot_textures_wrap_filter_and_mipmap_like_any_other)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D rep;\n"
        "layout(binding = 1) uniform sampler2D mir;\n"
        "layout(binding = 2) uniform sampler2D nn;\n"
        "layout(binding = 3) uniform sampler2D ln;\n"
        "layout(binding = 4) uniform sampler2D gen;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float r[8] = float[8](\n"
        "        textureLod(rep, vec2(1.2, 0.5), 0.0).r, textureLod(rep, vec2(-0.2, 0.5), 0.0).r,\n"
        "        textureLod(mir, vec2(1.2, 0.5), 0.0).r, textureLod(mir, vec2(1.9, 0.5), 0.0).r,\n"
        "        textureLod(nn, vec2(0.75, 0.5), 1.0).r, textureLod(nn, vec2(0.75, 0.5), 2.0).r,\n"
        "        textureLod(ln, vec2(0.5), 1.0).r, textureLod(gen, vec2(0.5), 2.0).r);\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    o = vec4(i < 8 ? r[i] : 0.0);\n"
        "}\n";
    static const float three[3] = { 1, 2, 3 }, l1[2] = { 10, 20 }, l2[1] = { 40 };
    static const float want[8] = { 1, 3, 3, 1, 20, 40, 15, 0.25f };
    float d[15], px[W][4];
    GLint w1 = 0, h1 = 0, w2 = 0, h2 = 0;
    GLuint tex[3], smp[4];

    mgl_drain_errors();
    tex[0] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[0], 1, GL_R32F, 3, 1);
    glTextureSubImage2D(tex[0], 0, 0, 0, 3, 1, GL_RED, GL_FLOAT, three);

    for (int i = 0; i < 15; i++) d[i] = 1.0f;
    tex[1] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[1], 3, GL_R32F, 5, 3);
    glTextureSubImage2D(tex[1], 0, 0, 0, 5, 3, GL_RED, GL_FLOAT, d);
    glTextureSubImage2D(tex[1], 1, 0, 0, 2, 1, GL_RED, GL_FLOAT, l1);
    glTextureSubImage2D(tex[1], 2, 0, 0, 1, 1, GL_RED, GL_FLOAT, l2);

    glGenTextures(1, &tex[2]);
    level2D(tex[2], 0, GL_R32F, 5, 3, 0.25f);
    glGenerateTextureMipmap(tex[2]);
    setFilter(tex[2], GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
    glGetTextureLevelParameteriv(tex[2], 1, GL_TEXTURE_WIDTH, &w1);
    glGetTextureLevelParameteriv(tex[2], 1, GL_TEXTURE_HEIGHT, &h1);
    glGetTextureLevelParameteriv(tex[2], 2, GL_TEXTURE_WIDTH, &w2);
    glGetTextureLevelParameteriv(tex[2], 2, GL_TEXTURE_HEIGHT, &h2);
    CHECK_MSG(w1 == 2 && h1 == 1 && w2 == 1 && h2 == 1,
              "generated levels of 5x3 are %dx%d and %dx%d, want 2x1 and 1x1", w1, h1, w2, h2);

    smp[0] = newSampler(GL_NEAREST, GL_NEAREST, GL_REPEAT);
    smp[1] = newSampler(GL_NEAREST, GL_NEAREST, GL_MIRRORED_REPEAT);
    smp[2] = newSampler(GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE);
    smp[3] = newSampler(GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, GL_CLAMP_TO_EDGE);
    glBindTextureUnit(0, tex[0]);
    glBindTextureUnit(1, tex[0]);
    glBindTextureUnit(2, tex[1]);
    glBindTextureUnit(3, tex[1]);
    glBindTextureUnit(4, tex[2]);
    for (GLuint u = 0; u < 4; u++) glBindSampler(u, smp[u]);

    if (drawRow(FS, px))
        for (int i = 0; i < 8; i++)
            checkRed(px, i, want[i], 0.001f);

    unbindUnits(5);
    glDeleteSamplers(4, smp);
    glDeleteTextures(3, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.14.1 eq. 8.10 (no scaling for rectangles), 8.14.2, and the rectangle defaults in 8.10
GPU_TEST(gap_texture_sampling, rectangle_textures_take_texel_coordinates)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2DRect r;\n"
        "layout(binding = 1) uniform sampler2DRect lin;\n"
        "layout(binding = 2) uniform sampler2DRect border;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float v[7] = float[7](\n"
        "        texture(r, vec2(2.5, 1.5)).r, texture(r, vec2(9.0, 0.5)).r,\n"
        "        texture(r, vec2(-3.0, 1.5)).r, texture(lin, vec2(2.0, 0.5)).r,\n"
        "        texture(border, vec2(5.5, 0.5)).r, texelFetch(r, ivec2(1, 1)).r,\n"
        "        textureOffset(r, vec2(0.5, 0.5), ivec2(3, 1)).r);\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    o = vec4(i < 7 ? v[i] : 0.0);\n"
        "}\n";
    static const float d[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    static const float nine[4] = { 9, 9, 9, 9 };
    static const float want[7] = { 6, 3, 4, 1.5f, 9, 5, 7 };
    float px[W][4];
    GLuint tex, smp[2];

    mgl_drain_errors();
    tex = newTex(GL_TEXTURE_RECTANGLE);
    CHECK_EQ_INT(texParamOf(tex, GL_TEXTURE_WRAP_S), GL_CLAMP_TO_EDGE);
    CHECK_EQ_INT(texParamOf(tex, GL_TEXTURE_WRAP_T), GL_CLAMP_TO_EDGE);
    CHECK_EQ_INT(texParamOf(tex, GL_TEXTURE_MIN_FILTER), GL_LINEAR);
    glTextureStorage2D(tex, 1, GL_R32F, 4, 2);
    glTextureSubImage2D(tex, 0, 0, 0, 4, 2, GL_RED, GL_FLOAT, d);
    setFilter(tex, GL_NEAREST, GL_NEAREST);

    smp[0] = newSampler(GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
    smp[1] = newSampler(GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_BORDER);
    glSamplerParameterfv(smp[1], GL_TEXTURE_BORDER_COLOR, nine);
    for (GLuint u = 0; u < 3; u++) glBindTextureUnit(u, tex);
    glBindSampler(1, smp[0]);
    glBindSampler(2, smp[1]);

    if (drawRow(FS, px))
        for (int i = 0; i < 7; i++)
            checkRed(px, i, want[i], 0.01f);

    unbindUnits(3);
    glDeleteSamplers(2, smp);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.2: a sampler bound to two units serves both; binding sampler 0 gives the unit
// back the texture's own state
GPU_TEST(gap_texture_sampling, unbinding_a_sampler_gives_the_unit_back_the_texture_state)
{
    static const char *FS =
        "#version 460 core\n"
        "layout(binding = 0) uniform sampler2D a;\n"
        "layout(binding = 1) uniform sampler2D b;\n"
        "layout(binding = 2) uniform sampler3D c;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    o = vec4(textureLod(a, vec2(0.5), 0.0).r, textureLod(b, vec2(0.5), 0.0).r,\n"
        "             textureLod(c, vec3(0.5, 0.5, 1.25), 0.0).r, 1.0);\n"
        "}\n";
    static const float two[2] = { 0, 1 }, vol[2] = { 3, 5 };
    float px[W][4];
    GLuint tex[2], smp;

    mgl_drain_errors();
    tex[0] = newTex(GL_TEXTURE_2D);
    glTextureStorage2D(tex[0], 1, GL_R16F, 2, 1);
    glTextureSubImage2D(tex[0], 0, 0, 0, 2, 1, GL_RED, GL_FLOAT, two);
    setFilter(tex[0], GL_LINEAR, GL_LINEAR);
    setWrap(tex[0], GL_CLAMP_TO_EDGE);
    tex[1] = newTex(GL_TEXTURE_3D);
    glTextureStorage3D(tex[1], 1, GL_R32F, 1, 1, 2);
    glTextureSubImage3D(tex[1], 0, 0, 0, 0, 1, 1, 2, GL_RED, GL_FLOAT, vol);
    setFilter(tex[1], GL_NEAREST, GL_NEAREST);
    setWrap(tex[1], GL_CLAMP_TO_EDGE);

    // r = 1.25 -> texel 2 -> REPEAT gives texel 0, CLAMP_TO_EDGE gives texel 1
    smp = newSampler(GL_NEAREST, GL_NEAREST, GL_REPEAT);
    glBindTextureUnit(0, tex[0]);
    glBindTextureUnit(1, tex[0]);
    glBindTextureUnit(2, tex[1]);
    for (GLuint u = 0; u < 3; u++) glBindSampler(u, smp);

    if (drawRow(FS, px))
        checkCol(px, 0, 1, 1, 3, 1, 0.01f);

    glBindSampler(1, 0);
    glBindSampler(2, 0);
    if (drawRow(FS, px))
        checkCol(px, 0, 1, 0.5f, 5, 1, 0.01f);

    unbindUnits(3);
    glDeleteSamplers(1, &smp);
    glDeleteTextures(2, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}
