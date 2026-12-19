/*
 * test_spec_core_textures_a.c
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
 * Rules from GL 4.6 core sections 8.1 to 8.11 that other tests do not
 * already check: texture and sampler object names and bindings, sampler
 * state, pixel unpacking, texture image specification and its errors,
 * special internal formats, sub-image and copy commands, compressed images,
 * multisample and buffer textures, texture parameters and texture queries.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>

#include "mgl_test.h"
#include "harness.h"

// never generated; each test that makes one exist deletes it again
#define JUNK_NAME 60001u

static GLuint newTex(GLenum target)
{
    GLuint t = 0;

    glGenTextures(1, &t);
    glBindTexture(target, t);
    return t;
}

static void dropTex(GLenum target, GLuint t)
{
    glBindTexture(target, 0);
    glDeleteTextures(1, &t);
}

static int ilog2(int v)
{
    int n = 0;

    while (v > 1) { v >>= 1; n++; }
    return n;
}

/* ---------- 8.1 texture objects ---------- */

GPU_TEST(spec_core_textures_a, negative_texture_counts_are_invalid_value)
{
    GLuint t = 0;

    glGenTextures(-1, &t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glDeleteTextures(-1, &t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

GPU_TEST(spec_core_textures_a, a_generated_name_becomes_a_texture_when_first_bound)
{
    GLuint t = 0;

    glGenTextures(1, &t);
    CHECK(!glIsTexture(t));
    CHECK(!glIsTexture(0));

    glBindTexture(GL_TEXTURE_2D, t);
    CHECK(glIsTexture(t));

    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &t);
    CHECK(!glIsTexture(t));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.1
GPU_TEST(spec_core_textures_a, bind_texture_checks_target_and_name)
{
    GLuint t = 0;

    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_CUBE_MAP_POSITIVE_X, t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    // undo the bind in case GL wrongly took it
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glDeleteTextures(1, &t);
    glGenTextures(1, &t);
    mgl_drain_errors();

    glBindTexture(GL_TEXTURE_2D, JUNK_NAME);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &(GLuint){ JUNK_NAME });

    glBindTexture(GL_TEXTURE_2D, t);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindTexture(GL_TEXTURE_2D, 0);
}

GPU_TEST(spec_core_textures_a, deleting_a_texture_unbinds_it_on_every_unit)
{
    GLuint t = 0;
    GLint v = -1;

    glGenTextures(1, &t);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, t);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, t);
    glActiveTexture(GL_TEXTURE0);

    glDeleteTextures(1, &t);

    glGetIntegerv(GL_TEXTURE_BINDING_2D, &v);
    CHECK_EQ_INT(v, 0);
    v = -1;
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 2, &v);
    CHECK_EQ_INT(v, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(spec_core_textures_a, the_default_texture_holds_an_image)
{
    static const GLubyte px[4] = { 11, 22, 33, 44 };
    GLubyte back[4] = { 0 };
    GLint w = 0;

    glBindTexture(GL_TEXTURE_2D, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(w, 1);
    CHECK(memcmp(back, px, 4) == 0);

    // leave the default texture empty again
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    mgl_drain_errors();
}

GPU_TEST(spec_core_textures_a, bind_textures_skips_a_bad_entry_and_keeps_the_active_unit)
{
    GLuint t[2] = { 0 }, cube = 0, names[3], zero = 0;
    GLint v = -1;

    glCreateTextures(GL_TEXTURE_2D, 2, t);
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);
    glActiveTexture(GL_TEXTURE5);

    names[0] = t[0];
    names[1] = JUNK_NAME;
    names[2] = t[1];
    glBindTextures(0, 3, names);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 0, &v);
    CHECK_EQ_INT(v, (GLint)t[0]);
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 1, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 2, &v);
    CHECK_EQ_INT(v, (GLint)t[1]);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &v);
    CHECK_EQ_INT(v, GL_TEXTURE5);

    // a zero entry clears every target of its unit
    glBindTextures(2, 1, &cube);
    glGetIntegeri_v(GL_TEXTURE_BINDING_CUBE_MAP, 2, &v);
    CHECK_EQ_INT(v, (GLint)cube);
    glBindTextures(2, 1, &zero);
    glGetIntegeri_v(GL_TEXTURE_BINDING_CUBE_MAP, 2, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 2, &v);
    CHECK_EQ_INT(v, 0);

    glBindTextures(0, -1, names);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glBindTextures(0, 3, NULL);
    glActiveTexture(GL_TEXTURE0);
    glDeleteTextures(1, &names[1]);
    glDeleteTextures(2, t);
    glDeleteTextures(1, &cube);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(spec_core_textures_a, bind_texture_unit_checks_the_name_and_zero_clears_every_target)
{
    GLuint t2d = 0, cube = 0;
    GLint v = -1;

    glCreateTextures(GL_TEXTURE_2D, 1, &t2d);
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);

    glBindTextureUnit(1, JUNK_NAME);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindTextureUnit(1, 0);
    glDeleteTextures(1, &(GLuint){ JUNK_NAME });

    glBindTextureUnit(1, t2d);
    glBindTextureUnit(1, cube);
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 1, &v);
    CHECK_EQ_INT(v, (GLint)t2d);
    glGetIntegeri_v(GL_TEXTURE_BINDING_CUBE_MAP, 1, &v);
    CHECK_EQ_INT(v, (GLint)cube);

    glBindTextureUnit(1, 0);
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 1, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_TEXTURE_BINDING_CUBE_MAP, 1, &v);
    CHECK_EQ_INT(v, 0);

    glDeleteTextures(1, &t2d);
    glDeleteTextures(1, &cube);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.1, 8.11.2
GPU_TEST(spec_core_textures_a, a_created_texture_exists_and_reports_its_target)
{
    GLuint t = 0, g = 0;
    GLint v = 0;

    glCreateTextures(GL_TEXTURE_3D, 1, &t);
    CHECK(glIsTexture(t));
    glGetTextureParameteriv(t, GL_TEXTURE_TARGET, &v);
    CHECK_EQ_INT(v, GL_TEXTURE_3D);

    g = newTex(GL_TEXTURE_2D_ARRAY);
    v = 0;
    glGetTextureParameteriv(g, GL_TEXTURE_TARGET, &v);
    CHECK_EQ_INT(v, GL_TEXTURE_2D_ARRAY);
    v = 0;
    glGetTexParameteriv(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_TARGET, &v);
    CHECK_EQ_INT(v, GL_TEXTURE_2D_ARRAY);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_2D_ARRAY, g);
    glDeleteTextures(1, &t);
}

/* ---------- 8.2, 8.3 sampler objects ---------- */

GPU_TEST(spec_core_textures_a, sampler_names_counts_and_binding_checks)
{
    GLuint s = 0;
    GLint max_units = 0;

    glGenSamplers(-1, &s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glDeleteSamplers(-1, &s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    // a name from GenSamplers is a sampler even before it is bound
    glGenSamplers(1, &s);
    CHECK(glIsSampler(s));
    CHECK(!glIsSampler(0));

    glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &max_units);
    glBindSampler((GLuint)max_units, s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteSamplers(1, &s);
    CHECK(!glIsSampler(s));
    glBindSampler(0, s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
}

GPU_TEST(spec_core_textures_a, deleting_a_bound_sampler_unbinds_it_and_binding_follows_the_active_unit)
{
    GLuint s = 0;
    GLint v = -1;

    glGenSamplers(1, &s);
    glBindSampler(0, s);
    glBindSampler(3, s);

    glActiveTexture(GL_TEXTURE3);
    glGetIntegerv(GL_SAMPLER_BINDING, &v);
    CHECK_EQ_INT(v, (GLint)s);
    glActiveTexture(GL_TEXTURE0);

    glDeleteSamplers(1, &s);
    glGetIntegeri_v(GL_SAMPLER_BINDING, 0, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_SAMPLER_BINDING, 3, &v);
    CHECK_EQ_INT(v, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(spec_core_textures_a, bind_samplers_skips_a_bad_entry)
{
    GLuint s[2] = { 0 }, names[3];
    GLint v = -1;

    glCreateSamplers(2, s);
    names[0] = s[0];
    names[1] = JUNK_NAME;
    names[2] = s[1];
    glBindSamplers(0, 3, names);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGetIntegeri_v(GL_SAMPLER_BINDING, 0, &v);
    CHECK_EQ_INT(v, (GLint)s[0]);
    glGetIntegeri_v(GL_SAMPLER_BINDING, 1, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_SAMPLER_BINDING, 2, &v);
    CHECK_EQ_INT(v, (GLint)s[1]);

    glBindSamplers(0, 3, NULL);
    glDeleteSamplers(2, s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 8.2: initial state is fixed, not dependent on a texture type
GPU_TEST(spec_core_textures_a, a_new_sampler_has_the_table_defaults)
{
    GLuint s = 0;
    GLint v = 0;
    GLfloat f = 0.0f, border[4] = { 9, 9, 9, 9 };

    glCreateSamplers(1, &s);

    glGetSamplerParameteriv(s, GL_TEXTURE_MIN_FILTER, &v);
    CHECK_EQ_INT(v, GL_NEAREST_MIPMAP_LINEAR);
    glGetSamplerParameteriv(s, GL_TEXTURE_MAG_FILTER, &v);
    CHECK_EQ_INT(v, GL_LINEAR);
    glGetSamplerParameteriv(s, GL_TEXTURE_WRAP_S, &v);
    CHECK_EQ_INT(v, GL_REPEAT);
    glGetSamplerParameteriv(s, GL_TEXTURE_WRAP_T, &v);
    CHECK_EQ_INT(v, GL_REPEAT);
    glGetSamplerParameteriv(s, GL_TEXTURE_WRAP_R, &v);
    CHECK_EQ_INT(v, GL_REPEAT);
    glGetSamplerParameteriv(s, GL_TEXTURE_COMPARE_MODE, &v);
    CHECK_EQ_INT(v, GL_NONE);
    glGetSamplerParameteriv(s, GL_TEXTURE_COMPARE_FUNC, &v);
    CHECK_EQ_INT(v, GL_LEQUAL);
    glGetSamplerParameterfv(s, GL_TEXTURE_MIN_LOD, &f);
    CHECK_NEAR(f, -1000.0, 0.0);
    glGetSamplerParameterfv(s, GL_TEXTURE_MAX_LOD, &f);
    CHECK_NEAR(f, 1000.0, 0.0);
    glGetSamplerParameterfv(s, GL_TEXTURE_LOD_BIAS, &f);
    CHECK_NEAR(f, 0.0, 0.0);
    glGetSamplerParameterfv(s, GL_TEXTURE_MAX_ANISOTROPY, &f);
    CHECK_NEAR(f, 1.0, 0.0);
    glGetSamplerParameterfv(s, GL_TEXTURE_BORDER_COLOR, border);
    CHECK(border[0] == 0 && border[1] == 0 && border[2] == 0 && border[3] == 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteSamplers(1, &s);
}

GPU_TEST(spec_core_textures_a, sampler_parameter_errors)
{
    GLuint s = 0;
    GLint v = 0;

    glCreateSamplers(1, &s);

    glSamplerParameteri(s, GL_TEXTURE_BORDER_COLOR, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glSamplerParameterf(s, GL_TEXTURE_BORDER_COLOR, 0.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    // texture-only state is not sampler state
    glSamplerParameteri(s, GL_TEXTURE_BASE_LEVEL, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, GL_RED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glSamplerParameteri(s, GL_TEXTURE_WRAP_S, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glSamplerParameterf(s, GL_TEXTURE_MAX_ANISOTROPY, 0.5f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glSamplerParameteri(JUNK_NAME, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetSamplerParameteriv(JUNK_NAME, GL_TEXTURE_MIN_FILTER, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetSamplerParameteriv(s, GL_TEXTURE_BASE_LEVEL, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glDeleteSamplers(1, &s);
}

// GL 4.6 core 8.2, 8.10: the iv forms normalize border colours (equation 2.2)
GPU_TEST(spec_core_textures_a, border_colour_set_with_iv_is_normalized)
{
    static const GLint ib[4] = { INT_MAX, 0, -INT_MAX, INT_MAX };
    GLfloat f[4] = { 0 };
    GLuint s = 0, t;

    glCreateSamplers(1, &s);
    glSamplerParameteriv(s, GL_TEXTURE_BORDER_COLOR, ib);
    glGetSamplerParameterfv(s, GL_TEXTURE_BORDER_COLOR, f);
    CHECK_NEAR(f[0], 1.0, 1e-4);
    CHECK_NEAR(f[1], 0.0, 1e-4);
    CHECK_NEAR(f[2], -1.0, 1e-4);
    CHECK_NEAR(f[3], 1.0, 1e-4);

    t = newTex(GL_TEXTURE_2D);
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, ib);
    memset(f, 0, sizeof f);
    glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, f);
    CHECK_NEAR(f[0], 1.0, 1e-4);
    CHECK_NEAR(f[2], -1.0, 1e-4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_2D, t);
    glDeleteSamplers(1, &s);
}

// GL 4.6 core 2.2.2: an iv query gives the colour back through table 18.2
GPU_TEST(spec_core_textures_a, border_colour_read_with_iv_comes_back_as_set)
{
    static const GLint ib[4] = { 0, 1, 2, 4 };
    GLint got[4] = { 0 };
    GLuint s = 0, t;

    glCreateSamplers(1, &s);
    glSamplerParameteriv(s, GL_TEXTURE_BORDER_COLOR, ib);
    glGetSamplerParameteriv(s, GL_TEXTURE_BORDER_COLOR, got);
    CHECK_MSG(!memcmp(got, ib, sizeof ib), "sampler gave %d %d %d %d", got[0], got[1], got[2], got[3]);

    t = newTex(GL_TEXTURE_3D);
    glTexParameteriv(GL_TEXTURE_3D, GL_TEXTURE_BORDER_COLOR, ib);
    memset(got, 0, sizeof got);
    glGetTexParameteriv(GL_TEXTURE_3D, GL_TEXTURE_BORDER_COLOR, got);
    CHECK_MSG(!memcmp(got, ib, sizeof ib), "texture gave %d %d %d %d", got[0], got[1], got[2], got[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_3D, t);
    glDeleteSamplers(1, &s);
}

// GL 4.6 core 8.11.4: a level past the largest a texture can have is INVALID_VALUE
GPU_TEST(spec_core_textures_a, get_texture_image_refuses_a_level_no_texture_can_have)
{
    GLuint t = 0;
    GLint max_size = 0;
    GLubyte px[16];

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size);
    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    glTextureStorage2D(t, 1, GL_RGBA8, 2, 2);
    mgl_drain_errors();

    glGetTextureImage(t, max_size, GL_RGBA, GL_UNSIGNED_BYTE, sizeof px, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetTextureImage(t, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof px, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteTextures(1, &t);
}

GPU_TEST(spec_core_textures_a, tex_parameter_leaves_the_bound_sampler_alone)
{
    GLuint s = 0, t;
    GLint v = 0;

    glCreateSamplers(1, &s);
    glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glBindSampler(0, s);
    t = newTex(GL_TEXTURE_2D);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGetSamplerParameteriv(s, GL_TEXTURE_MIN_FILTER, &v);
    CHECK_EQ_INT(v, GL_LINEAR);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &v);
    CHECK_EQ_INT(v, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindSampler(0, 0);
    dropTex(GL_TEXTURE_2D, t);
    glDeleteSamplers(1, &s);
}

// GL 4.6 core 8.2: sampler state a rectangle texture would reject makes it incomplete
GPU_TEST(spec_core_textures_a, a_repeat_sampler_makes_a_rectangle_texture_incomplete)
{
    static const char *vs =
        "#version 410 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *fs =
        "#version 410 core\n"
        "uniform sampler2DRect s;\n"
        "out vec4 c;\n"
        "void main() { c = texture(s, vec2(0.5)); }\n";
    static const GLubyte red[4] = { 255, 0, 0, 255 };
    MGLTestTarget tgt;
    GLuint prog, vao, vbo, t, smp;
    unsigned char *px, c[4];
    char log[512];

    if (!mgl_target_create(&tgt, 16, 16, GL_RGBA8, 0)) SKIP("no target");
    prog = mgl_build_program(vs, fs, log, sizeof log);
    if (!prog) { mgl_target_destroy(&tgt); CHECK_MSG(0, "%s", log); return; }
    vao = mgl_fullscreen_quad(&vbo);

    t = newTex(GL_TEXTURE_RECTANGLE);
    glTexImage2D(GL_TEXTURE_RECTANGLE, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glCreateSamplers(1, &smp);
    glSamplerParameteri(smp, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glSamplerParameteri(smp, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glSamplerParameteri(smp, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(smp, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // wrap R does not matter for a rectangle texture
    glSamplerParameteri(smp, GL_TEXTURE_WRAP_R, GL_REPEAT);
    glBindSampler(0, smp);

    mgl_target_bind(&tgt);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "s"), 0);
    glBindVertexArray(vao);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    px = mgl_read_rgba8(&tgt);
    if (px)
    {
        mgl_pixel_at(px, &tgt, 8, 8, c);
        CHECK_MSG(c[0] > 240 && c[1] < 16 && c[2] < 16, "clamped sampler gave %d,%d,%d, want red",
                  c[0], c[1], c[2]);
        free(px);
    }

    glSamplerParameteri(smp, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    px = mgl_read_rgba8(&tgt);
    if (px)
    {
        mgl_pixel_at(px, &tgt, 8, 8, c);
        CHECK_MSG(c[0] < 16 && c[1] < 16 && c[2] < 16 && c[3] > 240,
                  "repeat sampler gave %d,%d,%d,%d, want incomplete 0,0,0,1", c[0], c[1], c[2], c[3]);
        free(px);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glBindSampler(0, 0);
    glDeleteSamplers(1, &smp);
    dropTex(GL_TEXTURE_RECTANGLE, t);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glUseProgram(0);
    glDeleteProgram(prog);
    mgl_target_destroy(&tgt);
}

/* ---------- 8.4 pixel rectangles ---------- */

GPU_TEST(spec_core_textures_a, unpack_pixel_store_defaults_and_ranges)
{
    static const struct { GLenum p; GLint want; } d[] = {
        { GL_UNPACK_SWAP_BYTES, 0 }, { GL_UNPACK_LSB_FIRST, 0 },
        { GL_UNPACK_ROW_LENGTH, 0 }, { GL_UNPACK_SKIP_ROWS, 0 },
        { GL_UNPACK_SKIP_PIXELS, 0 }, { GL_UNPACK_ALIGNMENT, 4 },
        { GL_UNPACK_IMAGE_HEIGHT, 0 }, { GL_UNPACK_SKIP_IMAGES, 0 },
        { GL_UNPACK_COMPRESSED_BLOCK_WIDTH, 0 }, { GL_UNPACK_COMPRESSED_BLOCK_HEIGHT, 0 },
        { GL_UNPACK_COMPRESSED_BLOCK_DEPTH, 0 }, { GL_UNPACK_COMPRESSED_BLOCK_SIZE, 0 },
    };
    GLint v = 0;

    for (unsigned i = 0; i < sizeof d / sizeof d[0]; i++)
    {
        v = -1;
        glGetIntegerv(d[i].p, &v);
        CHECK_MSG(v == d[i].want, "pixel store 0x%x is %d, want %d", d[i].p, v, d[i].want);
    }

    glPixelStorei(GL_UNPACK_ALIGNMENT, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glPixelStorei(GL_UNPACK_COMPRESSED_BLOCK_SIZE, -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glPixelStorei(GL_TEXTURE_2D, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glGetIntegerv(GL_UNPACK_ALIGNMENT, &v);
    CHECK_EQ_INT(v, 4);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &v);
    CHECK_EQ_INT(v, 0);
}

// GL 4.6 core 8.4.4.1, figure 8.2
GPU_TEST(spec_core_textures_a, unpack_row_length_and_skips_select_a_sub_rectangle)
{
    GLubyte src[4 * 3 * 4], back[2 * 2 * 4] = { 0 };
    GLuint t;

    for (int i = 0; i < (int)sizeof src; i++)
        src[i] = (GLubyte)i;

    t = newTex(GL_TEXTURE_2D);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 4);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);

    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    // texel (0,0) is source group (1,1); texel (1,1) is source group (2,2)
    CHECK_EQ_INT(back[0], (1 * 4 + 1) * 4);
    CHECK_EQ_INT(back[4], (1 * 4 + 2) * 4);
    CHECK_EQ_INT(back[8], (2 * 4 + 1) * 4);
    CHECK_EQ_INT(back[12], (2 * 4 + 2) * 4);

    dropTex(GL_TEXTURE_2D, t);
}

GPU_TEST(spec_core_textures_a, unpack_alignment_pads_each_row)
{
    static const GLubyte padded[8] = { 10, 20, 30, 99, 40, 50, 60, 99 };
    static const GLubyte tight[6] = { 10, 20, 30, 40, 50, 60 };
    GLubyte back[8] = { 0 };
    GLuint t = newTex(GL_TEXTURE_2D);

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 1, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, padded);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_INT(back[3], 40);
    CHECK_EQ_INT(back[5], 60);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 1, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, tight);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    memset(back, 0, sizeof back);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_INT(back[3], 40);
    CHECK_EQ_INT(back[5], 60);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_2D, t);
}

GPU_TEST(spec_core_textures_a, unpack_swap_bytes_swaps_shorts)
{
    static const GLushort src[2] = { 0x1234, 0xABCD };
    GLushort back[2] = { 0 };
    GLuint t = newTex(GL_TEXTURE_2D);

    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_TRUE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16, 2, 1, 0, GL_RED, GL_UNSIGNED_SHORT, src);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);

    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_UNSIGNED_SHORT, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_UINT(back[0], 0x3412);
    CHECK_EQ_UINT(back[1], 0xCDAB);

    dropTex(GL_TEXTURE_2D, t);
}

// GL 4.6 core 8.5: image height and skip images pick 3D slices; 2D ignores skip images
GPU_TEST(spec_core_textures_a, unpack_image_height_and_skip_images_pick_slices)
{
    GLubyte src[3 * 2 * 4], back[8] = { 0 };
    GLuint t;

    for (int i = 0; i < (int)sizeof src; i++)
        src[i] = (GLubyte)(i + 1);

    t = newTex(GL_TEXTURE_3D);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 2);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, 1);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 1, 1, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    glGetTexImage(GL_TEXTURE_3D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_INT(back[0], src[8]);
    CHECK_EQ_INT(back[4], src[16]);
    dropTex(GL_TEXTURE_3D, t);

    t = newTex(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_INT(back[0], src[0]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    dropTex(GL_TEXTURE_2D, t);
}

GPU_TEST(spec_core_textures_a, format_and_type_must_agree_on_upload)
{
    static const GLubyte data[64] = { 0 };
    GLuint t = newTex(GL_TEXTURE_2D);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32I, 1, 1, 0, GL_RED_INTEGER, GL_FLOAT, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_SHORT_5_6_5, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 1, 1, 0, GL_RGB, GL_UNSIGNED_SHORT_4_4_4_4, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_INT_10F_11F_11F_REV, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    dropTex(GL_TEXTURE_2D, t);
}

// GL 4.6 core 8.4.4.1: an unpack buffer offset must be a multiple of the type size
GPU_TEST(spec_core_textures_a, unpack_buffer_offset_must_be_aligned_to_the_type)
{
    GLuint buf = 0, t;

    glGenBuffers(1, &buf);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buf);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, 64, NULL, GL_STATIC_DRAW);
    t = newTex(GL_TEXTURE_2D);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16, 2, 1, 0, GL_RED, GL_UNSIGNED_SHORT, (const void *)1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, 1, 1, 0, GL_RED, GL_FLOAT, (const void *)6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16, 2, 1, 0, GL_RED, GL_UNSIGNED_SHORT, (const void *)2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glDeleteBuffers(1, &buf);
    dropTex(GL_TEXTURE_2D, t);
}

// GL 4.6 core 8.4.4.4
GPU_TEST(spec_core_textures_a, missing_components_expand_to_zero_and_one)
{
    static const GLubyte rg[2] = { 10, 20 }, blue[1] = { 30 };
    static const GLuint irg[2] = { 7, 9 };
    GLubyte back[4] = { 0 };
    GLuint iback[4] = { 0 };
    GLuint t = newTex(GL_TEXTURE_2D);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RG, GL_UNSIGNED_BYTE, rg);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK(back[0] == 10 && back[1] == 20 && back[2] == 0 && back[3] == 255);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_BLUE, GL_UNSIGNED_BYTE, blue);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_MSG(back[0] == 0 && back[1] == 0 && back[2] == 30 && back[3] == 255,
              "GL_BLUE upload gave %d,%d,%d,%d", back[0], back[1], back[2], back[3]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32UI, 1, 1, 0, GL_RG_INTEGER, GL_UNSIGNED_INT, irg);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA_INTEGER, GL_UNSIGNED_INT, iback);
    CHECK(iback[0] == 7 && iback[1] == 9 && iback[2] == 0 && iback[3] == 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_2D, t);
}

/* ---------- 8.5 texture image specification ---------- */

GPU_TEST(spec_core_textures_a, tex_image_size_and_shape_errors)
{
    GLint max = 0;
    GLuint t2 = newTex(GL_TEXTURE_2D), cube, arr, rect;

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, -1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, max + 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexImage2D(GL_TEXTURE_2D, 0, 0x1234, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    dropTex(GL_TEXTURE_2D, t2);

    cube = newTex(GL_TEXTURE_CUBE_MAP);
    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_Z, 0, GL_RGBA8, 4, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    dropTex(GL_TEXTURE_CUBE_MAP, cube);

    arr = newTex(GL_TEXTURE_CUBE_MAP_ARRAY);
    glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, GL_RGBA8, 4, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, GL_RGBA8, 4, 8, 6, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, GL_RGBA8, 4, 4, 12, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    dropTex(GL_TEXTURE_CUBE_MAP_ARRAY, arr);

    rect = newTex(GL_TEXTURE_RECTANGLE);
    glTexImage2D(GL_TEXTURE_RECTANGLE, 1, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    dropTex(GL_TEXTURE_RECTANGLE, rect);
}

GPU_TEST(spec_core_textures_a, tex_image_format_class_must_match_the_internal_format)
{
    static const GLubyte data[64] = { 0 };
    GLuint t = newTex(GL_TEXTURE_2D), t3;

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_STENCIL_INDEX8, 1, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    // depth data may go into a depth-stencil texture
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, 1, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    dropTex(GL_TEXTURE_2D, t);

    t3 = newTex(GL_TEXTURE_3D);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_DEPTH_COMPONENT24, 1, 1, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    dropTex(GL_TEXTURE_3D, t3);
}

// GL 4.6 core 8.5: values are clamped to what the internal format can hold
GPU_TEST(spec_core_textures_a, uploaded_values_are_clamped_to_the_internal_format)
{
    static const GLfloat f[4] = { -0.5f, 1.5f, 0.5f, 1.0f };
    static const GLfloat sf[4] = { -1.5f, 1.5f, 0.5f, 0.0f };
    static const GLint iv[2] = { 300, -300 };
    GLubyte ub[4] = { 0 };
    GLbyte sb[4] = { 0 };
    GLint ib[2] = { 0 };
    GLuint t = newTex(GL_TEXTURE_2D);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_FLOAT, f);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, ub);
    CHECK_MSG(ub[0] == 0 && ub[1] == 255 && abs(ub[2] - 128) <= 1 && ub[3] == 255,
              "RGBA8 from floats gave %d,%d,%d,%d", ub[0], ub[1], ub[2], ub[3]);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8_SNORM, 1, 1, 0, GL_RGBA, GL_FLOAT, sf);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_BYTE, sb);
    CHECK_MSG(sb[0] == -127 && sb[1] == 127 && abs(sb[2] - 64) <= 1 && sb[3] == 0,
              "RGBA8_SNORM from floats gave %d,%d,%d,%d", sb[0], sb[1], sb[2], sb[3]);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8I, 2, 1, 0, GL_RED_INTEGER, GL_INT, iv);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_INT, ib);
    CHECK_EQ_INT(ib[0], 127);
    CHECK_EQ_INT(ib[1], -128);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_2D, t);
}

// GL 4.6 core 8.5: generic compressed formats are never kept as the internal format
GPU_TEST(spec_core_textures_a, a_generic_compressed_format_is_replaced)
{
    GLint fmt = 0, compressed = -1;
    GLuint t = newTex(GL_TEXTURE_2D);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RG, 8, 8, 0, GL_RG, GL_UNSIGNED_BYTE, NULL);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &compressed);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(fmt != GL_COMPRESSED_RG, "internal format stayed generic GL_COMPRESSED_RG");
    if (!compressed)
        CHECK_MSG(fmt == GL_RG, "uncompressed stand-in is 0x%x, want base format GL_RG", fmt);

    dropTex(GL_TEXTURE_2D, t);
}

// GL 4.6 core 8.5.2
GPU_TEST(spec_core_textures_a, special_float_formats_clamp_what_they_cannot_hold)
{
    const GLfloat nan = (GLfloat)NAN;
    const GLfloat in9[3] = { -2.0f, 1.0e10f, nan };
    static const GLfloat in11[3] = { -2.0f, 0.5f, -1.0f };
    GLfloat back[3] = { 9, 9, 9 };
    GLuint t = newTex(GL_TEXTURE_2D);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB9_E5, 1, 1, 0, GL_RGB, GL_FLOAT, in9);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, back);
    CHECK_MSG(back[0] == 0.0f, "RGB9_E5 negative stored %g, want 0", back[0]);
    CHECK_MSG(back[1] == 65408.0f, "RGB9_E5 huge stored %g, want 65408", back[1]);
    CHECK_MSG(back[2] == 0.0f, "RGB9_E5 NaN stored %g, want 0", back[2]);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F, 1, 1, 0, GL_RGB, GL_FLOAT, in11);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, back);
    CHECK_MSG(back[0] == 0.0f && back[1] == 0.5f && back[2] == 0.0f,
              "R11F_G11F_B10F stored %g,%g,%g, want 0,0.5,0", back[0], back[1], back[2]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_2D, t);
}

/* ---------- 8.6 alternate specification commands ---------- */

GPU_TEST(spec_core_textures_a, sub_image_commands_check_target_and_region)
{
    static const GLubyte px[64] = { 0 };
    GLuint t3 = newTex(GL_TEXTURE_3D), cube = 0, rect;

    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 2, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexSubImage2D(GL_TEXTURE_3D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTextureSubImage2D(t3, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTextureSubImage2D(JUNK_NAME, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 1, 1, 1, 2, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexSubImage3D(GL_TEXTURE_3D, 0, -1, 0, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, 1, -1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    dropTex(GL_TEXTURE_3D, t3);

    // a cube map with one face is not cube complete
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTextureSubImage3D(cube, 0, 0, 0, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    dropTex(GL_TEXTURE_CUBE_MAP, cube);

    rect = newTex(GL_TEXTURE_RECTANGLE);
    glTexImage2D(GL_TEXTURE_RECTANGLE, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexSubImage2D(GL_TEXTURE_RECTANGLE, 1, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    dropTex(GL_TEXTURE_RECTANGLE, rect);
}

static GLuint colourFbo(GLenum ifmt, GLuint *rb, GLsizei samples)
{
    GLuint fbo = 0;

    glGenRenderbuffers(1, rb);
    glBindRenderbuffer(GL_RENDERBUFFER, *rb);
    if (samples)
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, ifmt, 4, 4);
    else
        glRenderbufferStorage(GL_RENDERBUFFER, ifmt, 4, 4);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, *rb);
    return fbo;
}

static void dropFbo(GLuint fbo, GLuint rb)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
}

// GL 4.6 core 8.6
GPU_TEST(spec_core_textures_a, copy_tex_image_checks_the_read_framebuffer)
{
    GLuint rb, fbo, t = newTex(GL_TEXTURE_2D), empty = 0;
    GLint max_samples = 0;

    fbo = colourFbo(GL_RGBA8, &rb, 0);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, 0, 0, 2, 2, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, 0, 0, 2, 2, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 0, 0, 2, 2, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, -1, 2, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 2, 2, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glReadBuffer(GL_NONE);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 2, 2, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    dropFbo(fbo, rb);

    fbo = colourFbo(GL_RGBA8UI, &rb, 0);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 2, 2, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    dropFbo(fbo, rb);

    glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
    if (max_samples >= 4)
    {
        fbo = colourFbo(GL_RGBA8, &rb, 4);
        glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 2, 2, 0);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
        dropFbo(fbo, rb);
    }

    glGenFramebuffers(1, &empty);
    glBindFramebuffer(GL_FRAMEBUFFER, empty);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 2, 2, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_FRAMEBUFFER_OPERATION);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &empty);

    dropTex(GL_TEXTURE_2D, t);
}

/* ---------- 8.7 compressed texture images ---------- */

GPU_TEST(spec_core_textures_a, compressed_image_commands_check_their_arguments)
{
    static const GLubyte block[32] = { 0 };
    GLuint t, rect, t1, buf = 0;

    rect = newTex(GL_TEXTURE_RECTANGLE);
    glCompressedTexImage2D(GL_TEXTURE_RECTANGLE, 0, GL_COMPRESSED_RED_RGTC1, 4, 4, 0, 8, block);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    dropTex(GL_TEXTURE_RECTANGLE, rect);

    t1 = newTex(GL_TEXTURE_1D);
    glCompressedTexImage1D(GL_TEXTURE_1D, 0, GL_COMPRESSED_RED_RGTC1, 4, 0, 8, block);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    dropTex(GL_TEXTURE_1D, t1);

    t = newTex(GL_TEXTURE_2D);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RED_RGTC1, 4, 4, 0, -8, block);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RED_RGTC1, 8, 8, 0, 32, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // sub-images give no format conversion
    glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_COMPRESSED_RG_RGTC2, 16, block);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_COMPRESSED_RED, 8, block);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    // data + imageSize past the end of the unpack buffer
    glGenBuffers(1, &buf);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buf);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, 16, NULL, GL_STATIC_DRAW);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RED_RGTC1, 8, 8, 0, 32, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glDeleteBuffers(1, &buf);

    // with block pixel store on, skip pixels must be a whole number of blocks
    glPixelStorei(GL_UNPACK_COMPRESSED_BLOCK_WIDTH, 4);
    glPixelStorei(GL_UNPACK_COMPRESSED_BLOCK_HEIGHT, 4);
    glPixelStorei(GL_UNPACK_COMPRESSED_BLOCK_SIZE, 8);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 2);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RED_RGTC1, 4, 4, 0, 8, block);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_COMPRESSED_BLOCK_WIDTH, 0);
    glPixelStorei(GL_UNPACK_COMPRESSED_BLOCK_HEIGHT, 0);
    glPixelStorei(GL_UNPACK_COMPRESSED_BLOCK_SIZE, 0);
    dropTex(GL_TEXTURE_2D, t);
}

static void putBits(GLubyte *b, int pos, int n, unsigned v)
{
    for (int i = 0; i < n; i++)
        if (v & (1u << i))
            b[(pos + i) / 8] |= (GLubyte)(1u << ((pos + i) % 8));
}

// GL 4.6 core 8.7, appendix D: a BPTC mode 6 block with index 0 everywhere is endpoint 0
GPU_TEST(spec_core_textures_a, a_bptc_block_decodes_to_its_endpoint)
{
    GLubyte block[16] = { 0 }, back[16 * 4] = { 0 };
    GLuint t = newTex(GL_TEXTURE_2D), t3;
    int bad = 0;

    putBits(block, 0, 7, 1u << 6);
    putBits(block, 7, 7, 0x7F);     // R0
    putBits(block, 14, 7, 0x7F);    // R1
    putBits(block, 21, 7, 0x00);    // G0
    putBits(block, 28, 7, 0x00);    // G1
    putBits(block, 35, 7, 0x3F);    // B0
    putBits(block, 42, 7, 0x3F);    // B1
    putBits(block, 49, 7, 0x7F);    // A0
    putBits(block, 56, 7, 0x7F);    // A1
    putBits(block, 63, 2, 3);       // P0, P1

    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_BPTC_UNORM, 4, 4, 0, 16, block);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 16; i++)
        if (back[i * 4] != 255 || back[i * 4 + 1] != 1 || back[i * 4 + 2] != 127 || back[i * 4 + 3] != 255)
            bad++;
    CHECK_MSG(bad == 0, "%d texels wrong; first is %d,%d,%d,%d, want 255,1,127,255",
              bad, back[0], back[1], back[2], back[3]);
    dropTex(GL_TEXTURE_2D, t);

    // BPTC slices may make a 3D texture
    t3 = newTex(GL_TEXTURE_3D);
    glCompressedTexImage3D(GL_TEXTURE_3D, 0, GL_COMPRESSED_RGBA_BPTC_UNORM, 4, 4, 1, 0, 16, block);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    dropTex(GL_TEXTURE_3D, t3);
}

/* ---------- 8.8 multisample textures ---------- */

GPU_TEST(spec_core_textures_a, multisample_image_errors)
{
    GLint max_tex = 0, max_layers = 0, max_samples = 0;
    GLuint ms = newTex(GL_TEXTURE_2D_MULTISAMPLE), msa, imm = 0;

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex);
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &max_layers);
    glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, GL_RGBA8, GL_SAMPLES, 1, &max_samples);

    glTexImage2DMultisample(GL_TEXTURE_2D, 4, GL_RGBA8, 4, 4, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 0, GL_RGBA8, 4, 4, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, -1, 4, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, max_tex + 1, 4, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, max_samples + 1, GL_RGBA8, 4, 4, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_COMPRESSED_RED_RGTC1, 4, 4, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    // not color-renderable in table 8.12
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGB9_E5, 4, 4, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    dropTex(GL_TEXTURE_2D_MULTISAMPLE, ms);

    msa = newTex(GL_TEXTURE_2D_MULTISAMPLE_ARRAY);
    glTexImage3DMultisample(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, 4, GL_RGBA8, 4, 4, max_layers + 1, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexImage3DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, 4, 4, 2, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    dropTex(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, msa);

    imm = newTex(GL_TEXTURE_2D_MULTISAMPLE);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, 4, 4, GL_TRUE);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, 4, 4, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    // multisample textures have only level zero
    glTexParameteri(GL_TEXTURE_2D_MULTISAMPLE, GL_TEXTURE_BASE_LEVEL, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    dropTex(GL_TEXTURE_2D_MULTISAMPLE, imm);
}

// GL 4.6 core 8.8, 8.11.3
GPU_TEST(spec_core_textures_a, multisample_level_queries_report_the_image)
{
    GLint v = 0, max_samples = 0;
    GLuint ms = newTex(GL_TEXTURE_2D_MULTISAMPLE), t2;

    glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, GL_RGBA8, GL_SAMPLES, 1, &max_samples);
    if (max_samples < 4) { dropTex(GL_TEXTURE_2D_MULTISAMPLE, ms); SKIP("fewer than 4 samples"); }

    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 3, GL_RGBA8, 8, 4, GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_MULTISAMPLE, 0, GL_TEXTURE_SAMPLES, &v);
    CHECK_MSG(v >= 3 && v <= 4, "asked for 3 samples, got %d", v);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_MULTISAMPLE, 0, GL_TEXTURE_FIXED_SAMPLE_LOCATIONS, &v);
    CHECK_EQ_INT(v, GL_FALSE);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_MULTISAMPLE, 0, GL_TEXTURE_WIDTH, &v);
    CHECK_EQ_INT(v, 8);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_MULTISAMPLE, 0, GL_TEXTURE_INTERNAL_FORMAT, &v);
    CHECK_EQ_INT(v, GL_RGBA8);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_MULTISAMPLE, 1, GL_TEXTURE_WIDTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    dropTex(GL_TEXTURE_2D_MULTISAMPLE, ms);

    // a single-sample texture reports the defaults
    t2 = newTex(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    v = -1;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_FIXED_SAMPLE_LOCATIONS, &v);
    CHECK_EQ_INT(v, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    dropTex(GL_TEXTURE_2D, t2);
}

/* ---------- 8.9 buffer textures ---------- */

GPU_TEST(spec_core_textures_a, buffer_textures_take_only_table_formats)
{
    GLuint b = 0, t = newTex(GL_TEXTURE_BUFFER);

    glGenBuffers(1, &b);
    glBindBuffer(GL_TEXTURE_BUFFER, b);
    glBufferData(GL_TEXTURE_BUFFER, 256, NULL, GL_STATIC_DRAW);

    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGB8, b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGB16F, b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA, b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGB32F, b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_TEXTURE_BUFFER, 0);
    glDeleteBuffers(1, &b);
    dropTex(GL_TEXTURE_BUFFER, t);
}

GPU_TEST(spec_core_textures_a, detaching_a_buffer_resets_offset_and_size)
{
    GLuint b = 0, t = newTex(GL_TEXTURE_BUFFER);
    GLint align = 1, v = -1;

    glGetIntegerv(GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT, &align);
    glGenBuffers(1, &b);
    glBindBuffer(GL_ARRAY_BUFFER, b);
    glBufferData(GL_ARRAY_BUFFER, align * 4, NULL, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glTexBufferRange(GL_TEXTURE_BUFFER, GL_R32F, b, align, align);
    glGetTexLevelParameteriv(GL_TEXTURE_BUFFER, 0, GL_TEXTURE_BUFFER_OFFSET, &v);
    CHECK_EQ_INT(v, align);

    glTexBufferRange(GL_TEXTURE_BUFFER, GL_R32F, 0, 4, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_TEXTURE_BUFFER, 0, GL_TEXTURE_BUFFER_OFFSET, &v);
    CHECK_EQ_INT(v, 0);
    glGetTexLevelParameteriv(GL_TEXTURE_BUFFER, 0, GL_TEXTURE_BUFFER_SIZE, &v);
    CHECK_EQ_INT(v, 0);
    glGetTexLevelParameteriv(GL_TEXTURE_BUFFER, 0, GL_TEXTURE_BUFFER_DATA_STORE_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteBuffers(1, &b);
    dropTex(GL_TEXTURE_BUFFER, t);
}

/* ---------- 8.10 texture parameters ---------- */

GPU_TEST(spec_core_textures_a, tex_parameter_rejects_bad_targets_and_values)
{
    static const GLint sw[4] = { GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA };
    GLuint t = newTex(GL_TEXTURE_2D), rect, buf;

    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, 0.5f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, GL_RED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_LEQUAL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, sw);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    dropTex(GL_TEXTURE_2D, t);

    rect = newTex(GL_TEXTURE_RECTANGLE);
    glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_WRAP_T, GL_MIRRORED_REPEAT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_WRAP_S, GL_MIRROR_CLAMP_TO_EDGE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_BASE_LEVEL, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_WRAP_R, GL_REPEAT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    dropTex(GL_TEXTURE_RECTANGLE, rect);

    // a buffer texture has no texture parameters
    buf = newTex(GL_TEXTURE_BUFFER);
    glTexParameteri(GL_TEXTURE_BUFFER, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    dropTex(GL_TEXTURE_BUFFER, buf);

    glTextureParameteri(JUNK_NAME, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
}

/* ---------- 8.11 texture queries ---------- */

GPU_TEST(spec_core_textures_a, level_parameter_queries_check_target_and_level)
{
    GLint v = -1, max3d = 0;
    GLuint cube = 0, rect, t3, prx;

    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, GL_RGBA8, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_X, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGetTexLevelParameteriv(GL_TEXTURE_CUBE_MAP, 0, GL_TEXTURE_WIDTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    // the DSA form reads face zero
    glGetTextureLevelParameteriv(cube, 0, GL_TEXTURE_WIDTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(v, 8);
    dropTex(GL_TEXTURE_CUBE_MAP, cube);

    rect = newTex(GL_TEXTURE_RECTANGLE);
    glTexImage2D(GL_TEXTURE_RECTANGLE, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGetTexLevelParameteriv(GL_TEXTURE_RECTANGLE, 1, GL_TEXTURE_WIDTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    dropTex(GL_TEXTURE_RECTANGLE, rect);

    glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &max3d);
    t3 = newTex(GL_TEXTURE_3D);
    glGetTexLevelParameteriv(GL_TEXTURE_3D, ilog2(max3d), GL_TEXTURE_WIDTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_TEXTURE_3D, ilog2(max3d) + 1, GL_TEXTURE_WIDTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    dropTex(GL_TEXTURE_3D, t3);

    // compressed image size has no meaning for a proxy
    prx = newTex(GL_TEXTURE_2D);
    glTexImage2D(GL_PROXY_TEXTURE_2D, 0, GL_COMPRESSED_RED_RGTC1, 4, 4, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_PROXY_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    dropTex(GL_TEXTURE_2D, prx);
}

// GL 4.6 core 8.11.4, table 8.18
GPU_TEST(spec_core_textures_a, reading_a_red_texture_as_rgba_fills_zero_zero_one)
{
    static const GLubyte r[4] = { 77, 0, 0, 0 };
    GLubyte back[4] = { 1, 2, 3, 4 };
    GLuint t = newTex(GL_TEXTURE_2D);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, r);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(back[0] == 77 && back[1] == 0 && back[2] == 0 && back[3] == 255,
              "R8 read as RGBA gave %d,%d,%d,%d", back[0], back[1], back[2], back[3]);

    dropTex(GL_TEXTURE_2D, t);
}

GPU_TEST(spec_core_textures_a, get_tex_image_checks_level_and_pack_buffer)
{
    GLubyte back[64];
    GLuint rect = newTex(GL_TEXTURE_RECTANGLE), t, pb = 0;

    glTexImage2D(GL_TEXTURE_RECTANGLE, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGetTexImage(GL_TEXTURE_RECTANGLE, 1, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetTexImage(GL_TEXTURE_RECTANGLE, -1, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    dropTex(GL_TEXTURE_RECTANGLE, rect);

    t = newTex(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenBuffers(1, &pb);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pb);
    glBufferData(GL_PIXEL_PACK_BUFFER, 16, NULL, GL_STREAM_READ);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, (void *)4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, (void *)0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBufferData(GL_PIXEL_PACK_BUFFER, 64, NULL, GL_STREAM_READ);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_SHORT, (void *)1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, (void *)0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glDeleteBuffers(1, &pb);
    dropTex(GL_TEXTURE_2D, t);
}

GPU_TEST(spec_core_textures_a, get_texture_sub_image_checks_its_region_and_texture_kind)
{
    GLubyte back[256];
    GLuint t2 = 0, t1 = 0, ms = 0, buf = 0;

    glCreateTextures(GL_TEXTURE_2D, 1, &t2);
    glTextureStorage2D(t2, 1, GL_RGBA8, 4, 4);
    glGetTextureSubImage(t2, 0, 0, 0, 1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetTextureSubImage(t2, 0, 0, 0, 0, 1, 1, 2, GL_RGBA, GL_UNSIGNED_BYTE, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetTextureSubImage(t2, 0, -1, 0, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetTextureSubImage(t2, 0, 3, 0, 0, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetTextureSubImage(t2, 0, 0, 0, 0, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, 15, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glCreateTextures(GL_TEXTURE_1D, 1, &t1);
    glTextureStorage1D(t1, 1, GL_RGBA8, 4);
    glGetTextureSubImage(t1, 0, 0, 1, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetTextureSubImage(t1, 0, 0, 0, 0, 1, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glCreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &ms);
    glTextureStorage2DMultisample(ms, 4, GL_RGBA8, 4, 4, GL_TRUE);
    glGetTextureSubImage(ms, 0, 0, 0, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glCreateTextures(GL_TEXTURE_BUFFER, 1, &buf);
    glGetTextureSubImage(buf, 0, 0, 0, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteTextures(1, &t2);
    glDeleteTextures(1, &t1);
    glDeleteTextures(1, &ms);
    glDeleteTextures(1, &buf);
}

// GL 4.6 core 8.11.4: for a cube map, zoffset picks the face
GPU_TEST(spec_core_textures_a, get_texture_sub_image_reads_the_cube_face_asked_for)
{
    GLubyte face[6][4], back[8] = { 0 };
    GLuint cube = 0;

    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cube);
    glTextureStorage2D(cube, 1, GL_RGBA8, 1, 1);
    for (int f = 0; f < 6; f++)
    {
        face[f][0] = (GLubyte)(10 * (f + 1));
        face[f][1] = face[f][2] = 0;
        face[f][3] = 255;
        glTextureSubImage3D(cube, 0, 0, 0, f, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, face[f]);
    }

    glGetTextureSubImage(cube, 0, 0, 0, 3, 1, 1, 2, GL_RGBA, GL_UNSIGNED_BYTE, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(back[0], 40);
    CHECK_EQ_INT(back[4], 50);

    glDeleteTextures(1, &cube);
}

GPU_TEST(spec_core_textures_a, compressed_image_queries_check_blocks_and_sizes)
{
    GLubyte blocks[4 * 8] = { 0 }, back[64];
    GLuint t = 0;

    for (int i = 0; i < (int)sizeof blocks; i++)
        blocks[i] = (GLubyte)(i * 7);

    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RED_RGTC1, 8, 8, 0, sizeof blocks, blocks);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetCompressedTextureSubImage(t, 0, 2, 0, 0, 4, 4, 1, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetCompressedTextureSubImage(t, 0, 0, 0, 0, 2, 4, 1, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetnCompressedTexImage(GL_TEXTURE_2D, 0, -1, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetnCompressedTexImage(GL_TEXTURE_2D, 0, 16, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // the block at (4, 4) is the fourth one stored
    memset(back, 0, sizeof back);
    glGetCompressedTextureSubImage(t, 0, 4, 4, 0, 4, 4, 1, sizeof back, back);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK(memcmp(back, blocks + 24, 8) == 0);

    dropTex(GL_TEXTURE_2D, t);
}
