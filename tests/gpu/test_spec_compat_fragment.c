/*
 * test_spec_compat_fragment.c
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
 * The compatibility profile's fixed-function fragment and pixel side, checked
 * against the GL 4.6 compatibility spec: texture environments and GL_COMBINE,
 * the legacy texture formats, texture target priority, depth texture mode,
 * automatic mipmaps, colour sum, fog, point sprites, line and polygon
 * stipple, the raster position, bitmaps, pixel drawing, copying, reading and
 * transfer, and the accumulation buffer.
 */

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"
#include "legacy_gl.h"

#ifndef MGL_NO_COMPAT_PROFILE

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);
extern void glLineStipple(GLint factor, GLushort pattern);
extern void glPolygonStipple(const GLubyte *mask);
extern void glGetPolygonStipple(GLubyte *mask);
extern void glAccum(GLenum op, GLfloat value);
extern void glClearAccum(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
extern void glSecondaryColor3f(GLfloat r, GLfloat g, GLfloat b);
extern void glFogCoordf(GLfloat coord);
extern void glGetTexEnviv(GLenum target, GLenum pname, GLint *params);
extern void glGetTexEnvfv(GLenum target, GLenum pname, GLfloat *params);
extern void glTexEnviv(GLenum target, GLenum pname, const GLint *params);
extern void glTexCoord3f(GLfloat s, GLfloat t, GLfloat r);
extern void glWindowPos3f(GLfloat x, GLfloat y, GLfloat z);
extern void glPixelTransferf(GLenum pname, GLfloat param);
extern void glPixelMapfv(GLenum map, GLsizei mapsize, const GLfloat *values);
extern void glGetPixelMapfv(GLenum map, GLfloat *values);
extern void glGetPixelMapuiv(GLenum map, GLuint *values);

static GLMContext was;

static GLMContext openCompat(MGLTestTarget *t)
{
    GLMContext c;

    was = MGLgetCurrentContext();
    c = createGLMContextProfile(GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_DEPTH_COMPONENT, GL_FLOAT,
                                GL_STENCIL_INDEX8, GL_UNSIGNED_BYTE, NULL, GL_CONTEXT_COMPATIBILITY_PROFILE_BIT);
    if (c == NULL)
        return NULL;

    MGLsetCurrentContext(c);
    CppCreateMGLRendererHeadless(c);

    if (!mgl_target_create(t, 32, 32, GL_RGBA8, 1))
    {
        MGLsetCurrentContext(was);
        destroyGLMContext(c);
        return NULL;
    }

    glViewport(0, 0, 32, 32);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    return c;
}

static void closeCompat(GLMContext c, MGLTestTarget *t)
{
    mgl_target_destroy(t);
    MGLsetCurrentContext(was);
    destroyGLMContext(c);
}

static void pixel(const MGLTestTarget *t, int x, int y, unsigned char out[4])
{
    unsigned char *px = mgl_read_rgba8(t);

    memset(out, 0, 4);
    if (px)
        mgl_pixel_at(px, t, x, y, out);
    free(px);
}

// one unit is one pixel, origin bottom-left
static void pixelOrtho(void)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 32, 0, 32, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

// the whole viewport, with texture coordinates 0..1
static void quad(void)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0);
    glVertex2f(-1, -1);
    glTexCoord2f(1, 0);
    glVertex2f(1, -1);
    glTexCoord2f(1, 1);
    glVertex2f(1, 1);
    glTexCoord2f(0, 1);
    glVertex2f(-1, 1);
    glEnd();
}

static GLuint tex2D(GLint internal, GLsizei w, GLsizei h, GLenum format, const GLubyte *data)
{
    GLuint tex;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, GL_UNSIGNED_BYTE, data);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return tex;
}

static GLuint rgba1(GLubyte r, GLubyte g, GLubyte b, GLubyte a)
{
    const GLubyte px[4] = { r, g, b, a };

    return tex2D(GL_RGBA8, 1, 1, GL_RGBA, px);
}

static void env(GLenum pname, GLint value)
{
    glTexEnvi(GL_TEXTURE_ENV, pname, value);
}

#define NEAR(a, b) (abs((int)(a) - (int)(b)) <= 3)
#define IS(p, r, g, b) (NEAR((p)[0], r) && NEAR((p)[1], g) && NEAR((p)[2], b))
#define IS4(p, r, g, b, a) (IS(p, r, g, b) && NEAR((p)[3], a))
#define EXPECT4(p, r, g, b, a, what) \
    CHECK_MSG(IS4(p, r, g, b, a), "%s: %d %d %d %d, want %d %d %d %d", what, (p)[0], (p)[1], (p)[2], (p)[3], r, g, \
              b, a)

#define OPEN(t) \
    GLMContext c = openCompat(&t); \
    CHECK(c != NULL); \
    if (!c) \
        return

// --- texture environments (GL 4.6 compatibility 16.1, 16.2) ----------------------

GPU_TEST(spec_compat_fragment, tex_env_starts_in_the_spec_default_state)
{
    static const struct { GLenum pname; GLint want; } d[] = {
        { GL_TEXTURE_ENV_MODE, GL_MODULATE }, { GL_COMBINE_RGB, GL_MODULATE }, { GL_COMBINE_ALPHA, GL_MODULATE },
        { GL_SRC0_RGB, GL_TEXTURE }, { GL_SRC1_RGB, GL_PREVIOUS }, { GL_SRC2_RGB, GL_CONSTANT },
        { GL_SRC0_ALPHA, GL_TEXTURE }, { GL_SRC1_ALPHA, GL_PREVIOUS }, { GL_SRC2_ALPHA, GL_CONSTANT },
        { GL_OPERAND0_RGB, GL_SRC_COLOR }, { GL_OPERAND1_RGB, GL_SRC_COLOR }, { GL_OPERAND2_RGB, GL_SRC_ALPHA },
        { GL_OPERAND0_ALPHA, GL_SRC_ALPHA }, { GL_OPERAND1_ALPHA, GL_SRC_ALPHA },
        { GL_OPERAND2_ALPHA, GL_SRC_ALPHA },
    };
    MGLTestTarget t;
    OPEN(t);

    for (int unit = 0; unit < 2; unit++)
    {
        GLfloat color[4] = { -1, -1, -1, -1 }, rgb_scale = 0, alpha_scale = 0;
        GLint replace = -1;

        glActiveTexture(GL_TEXTURE0 + unit);
        for (size_t i = 0; i < sizeof d / sizeof d[0]; i++)
        {
            GLint v = -1;

            glGetTexEnviv(GL_TEXTURE_ENV, d[i].pname, &v);
            CHECK_MSG(v == d[i].want, "unit %d pname 0x%04x: 0x%04x, want 0x%04x", unit, d[i].pname, v, d[i].want);
        }
        glGetTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, color);
        glGetTexEnvfv(GL_TEXTURE_ENV, GL_RGB_SCALE, &rgb_scale);
        glGetTexEnvfv(GL_TEXTURE_ENV, GL_ALPHA_SCALE, &alpha_scale);
        glGetTexEnviv(GL_POINT_SPRITE, GL_COORD_REPLACE, &replace);
        CHECK(color[0] == 0 && color[1] == 0 && color[2] == 0 && color[3] == 0);
        CHECK(rgb_scale == 1.0f && alpha_scale == 1.0f);
        CHECK_EQ_INT(replace, GL_FALSE);
        CHECK(!glIsEnabled(GL_TEXTURE_1D) && !glIsEnabled(GL_TEXTURE_2D) && !glIsEnabled(GL_TEXTURE_3D) &&
              !glIsEnabled(GL_TEXTURE_CUBE_MAP));
    }
    glActiveTexture(GL_TEXTURE0);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, tex_env_bad_target_is_invalid_enum_and_a_unit_past_the_fixed_ones_is_invalid_operation)
{
    MGLTestTarget t;
    GLint units = 0, combined = 0, v = 0;
    OPEN(t);

    mgl_drain_errors();
    glTexEnvi(GL_TEXTURE_2D, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);
    glTexEnvi(GL_TEXTURE_ENV, GL_FOG_DENSITY, 1);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);
    glGetTexEnviv(GL_TEXTURE_2D, GL_TEXTURE_ENV_MODE, &v);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);
    glGetTexEnviv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, &v);
    CHECK_EQ_INT(v, GL_MODULATE);

    // GL 4.6 compatibility 16.1 and 16.2: units past MAX_TEXTURE_UNITS have no environment or enables
    glGetIntegerv(GL_MAX_TEXTURE_UNITS, &units);
    glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &combined);
    CHECK_MSG(units >= 2, "MAX_TEXTURE_UNITS %d", units);
    if (combined > units)
    {
        glActiveTexture(GL_TEXTURE0 + units);
        CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
        CHECK_EQ_UINT(glGetError(), GL_INVALID_OPERATION);
        glEnable(GL_TEXTURE_2D);
        CHECK_EQ_UINT(glGetError(), GL_INVALID_OPERATION);
        glActiveTexture(GL_TEXTURE0);
    }
    mgl_drain_errors();

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, tex_env_colour_is_clamped_to_zero_one)
{
    MGLTestTarget t;
    static const GLfloat wide[4] = { 1.5f, -0.5f, 0.5f, 0.25f };
    const GLint ints[4] = { INT_MAX, 0, INT_MAX, 0 };
    GLfloat got[4] = { 0 };
    OPEN(t);

    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, wide);
    glGetTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, got);
    CHECK_MSG(got[0] == 1.0f && got[1] == 0.0f && got[2] == 0.5f && got[3] == 0.25f, "colour %g %g %g %g", got[0],
              got[1], got[2], got[3]);

    // integers map to [-1, 1] by equation 2.2
    glTexEnviv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, ints);
    glGetTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, got);
    CHECK_MSG(fabsf(got[0] - 1.0f) < 1e-4f && fabsf(got[1]) < 1e-6f, "integer colour %g %g", got[0], got[1]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Table 16.2
GPU_TEST(spec_compat_fragment, decal_blends_rgba_by_texture_alpha_and_keeps_the_fragment_alpha)
{
    MGLTestTarget t;
    static const GLubyte green[3] = { 0, 255, 0 };
    unsigned char p[4];
    GLuint a, b;
    OPEN(t);

    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_DECAL);
    glColor4f(0, 0, 1, 0.5f);

    a = rgba1(255, 0, 0, 64);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 64, 0, 191, 128, "RGBA decal");

    b = tex2D(GL_RGB8, 1, 1, GL_RGB, green);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 0, 255, 0, 128, "RGB decal");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &a);
    glDeleteTextures(1, &b);
    closeCompat(c, &t);
}

// Table 16.3: Cv = Cp (1 - Cs) + Cc Cs; only intensity blends alpha too
GPU_TEST(spec_compat_fragment, blend_mixes_toward_the_env_colour_and_intensity_blends_alpha)
{
    MGLTestTarget t;
    static const GLfloat envColor[4] = { 0, 1, 0, 1 };
    static const GLubyte q = 64;
    unsigned char p[4];
    GLuint lum, inten;
    OPEN(t);

    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_BLEND);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, envColor);
    glColor4f(1, 0, 0, 0.5f);

    lum = tex2D(GL_LUMINANCE8, 1, 1, GL_LUMINANCE, &q);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 191, 64, 0, 128, "luminance");

    inten = tex2D(GL_INTENSITY8, 1, 1, GL_LUMINANCE, &q);
    quad();
    pixel(&t, 16, 16, p);
    // 0.5 x 0.75 + 1 x 0.25
    EXPECT4(p, 191, 64, 0, 160, "intensity");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &lum);
    glDeleteTextures(1, &inten);
    closeCompat(c, &t);
}

// Table 16.3: ADD sums colour; alpha multiplies, except intensity which adds
GPU_TEST(spec_compat_fragment, add_sums_colour_and_adds_alpha_only_for_intensity)
{
    MGLTestTarget t;
    static const GLubyte q = 64;
    unsigned char p[4];
    GLuint rgba, inten;
    OPEN(t);

    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_ADD);
    glColor4f(0.5f, 0.25f, 0, 0.5f);

    rgba = rgba1(64, 64, 64, 128);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 191, 128, 64, 64, "RGBA");

    inten = tex2D(GL_INTENSITY8, 1, 1, GL_LUMINANCE, &q);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 191, 128, 64, 191, "intensity");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &rgba);
    glDeleteTextures(1, &inten);
    closeCompat(c, &t);
}

// Tables 16.1 and 16.2: what each legacy base format gives REPLACE
GPU_TEST(spec_compat_fragment, replace_takes_only_the_components_each_legacy_format_has)
{
    static const struct { GLint internal; GLenum format; GLubyte px[2]; GLubyte want[4]; const char *name; } f[4] = {
        { GL_ALPHA8, GL_ALPHA, { 64, 0 }, { 0, 0, 255, 64 }, "alpha" },
        { GL_LUMINANCE8, GL_LUMINANCE, { 64, 0 }, { 64, 64, 64, 128 }, "luminance" },
        { GL_LUMINANCE8_ALPHA8, GL_LUMINANCE_ALPHA, { 64, 191 }, { 64, 64, 64, 191 }, "luminance alpha" },
        { GL_INTENSITY8, GL_LUMINANCE, { 64, 0 }, { 64, 64, 64, 64 }, "intensity" },
    };
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t);

    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glColor4f(0, 0, 1, 0.5f);

    for (int i = 0; i < 4; i++)
    {
        GLuint tex = tex2D(f[i].internal, 1, 1, f[i].format, f[i].px);

        quad();
        pixel(&t, 16, 16, p);
        EXPECT4(p, f[i].want[0], f[i].want[1], f[i].want[2], f[i].want[3], f[i].name);
        glDeleteTextures(1, &tex);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Table 16.4 INTERPOLATE: Arg0 Arg2 + Arg1 (1 - Arg2)
GPU_TEST(spec_compat_fragment, combine_interpolate_mixes_texture_and_primary_by_the_constant_alpha)
{
    MGLTestTarget t;
    static const GLfloat constant[4] = { 0, 0, 0, 0.25f };
    unsigned char p[4];
    GLuint tex;
    OPEN(t);

    tex = rgba1(255, 0, 0, 255);
    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_COMBINE);
    env(GL_COMBINE_RGB, GL_INTERPOLATE);
    env(GL_SRC1_RGB, GL_PRIMARY_COLOR);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, constant);
    glColor4f(0, 0, 1, 1);
    quad();

    pixel(&t, 16, 16, p);
    EXPECT4(p, 64, 0, 191, 255, "interpolate");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// ADD_SIGNED: Arg0 + Arg1 - 0.5, then RGB_SCALE; ALPHA_SCALE alone scales alpha
GPU_TEST(spec_compat_fragment, combine_add_signed_is_scaled_by_rgb_scale_and_not_alpha)
{
    MGLTestTarget t;
    unsigned char p[4];
    GLuint tex;
    OPEN(t);

    tex = rgba1(128, 191, 64, 255);
    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_COMBINE);
    env(GL_COMBINE_RGB, GL_ADD_SIGNED);
    env(GL_SRC1_RGB, GL_PRIMARY_COLOR);
    env(GL_COMBINE_ALPHA, GL_REPLACE);
    env(GL_SRC0_ALPHA, GL_PRIMARY_COLOR);
    glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 2.0f);
    glColor4f(0.25f, 0.25f, 0.25f, 0.25f);
    quad();

    // (0.5, 0.75, 0.25) + 0.25 - 0.5, doubled
    pixel(&t, 16, 16, p);
    EXPECT4(p, 128, 255, 0, 64, "add signed x2");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, combine_subtract_takes_one_minus_operands_and_clamps_at_zero)
{
    MGLTestTarget t;
    unsigned char p[4];
    GLuint tex;
    OPEN(t);

    tex = rgba1(64, 191, 255, 255);
    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_COMBINE);
    env(GL_COMBINE_RGB, GL_SUBTRACT);
    env(GL_OPERAND0_RGB, GL_ONE_MINUS_SRC_COLOR);
    env(GL_SRC1_RGB, GL_PRIMARY_COLOR);
    glColor4f(0.5f, 0.5f, 0.5f, 1);
    quad();

    // (0.75, 0.25, 0) - 0.5
    pixel(&t, 16, 16, p);
    EXPECT4(p, 64, 0, 0, 255, "subtract");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// DOT3_RGB leaves alpha to COMBINE_ALPHA; DOT3_RGBA writes the dot product to alpha too
GPU_TEST(spec_compat_fragment, combine_dot3_rgba_overrides_the_alpha_function)
{
    MGLTestTarget t;
    unsigned char p[4];
    GLuint tex;
    OPEN(t);

    tex = rgba1(191, 128, 128, 255);
    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_COMBINE);
    env(GL_COMBINE_RGB, GL_DOT3_RGB);
    env(GL_SRC1_RGB, GL_PRIMARY_COLOR);
    env(GL_COMBINE_ALPHA, GL_REPLACE);
    env(GL_SRC0_ALPHA, GL_PRIMARY_COLOR);
    glColor4f(1, 0.5f, 0.5f, 0.25f);

    // 4 x (0.25 x 0.5)
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 128, 128, 128, 64, "dot3 rgb");

    env(GL_COMBINE_RGB, GL_DOT3_RGBA);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 128, 128, 128, 128, "dot3 rgba");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, combine_alpha_runs_its_own_function_operands_and_scale)
{
    MGLTestTarget t;
    unsigned char p[4];
    GLuint tex;
    OPEN(t);

    tex = rgba1(0, 128, 255, 64);
    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_COMBINE);
    env(GL_COMBINE_RGB, GL_REPLACE);
    env(GL_COMBINE_ALPHA, GL_MODULATE);
    env(GL_OPERAND0_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    env(GL_SRC1_ALPHA, GL_PRIMARY_COLOR);
    glTexEnvf(GL_TEXTURE_ENV, GL_ALPHA_SCALE, 2.0f);
    glColor4f(1, 1, 1, 0.5f);
    quad();

    // (1 - 0.25) x 0.5 x 2
    pixel(&t, 16, 16, p);
    EXPECT4(p, 0, 128, 255, 191, "alpha");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// 16.2: a TEXTUREn source reads unit n's texture, not the previous result
GPU_TEST(spec_compat_fragment, combine_texture_n_source_reads_another_units_texture)
{
    MGLTestTarget t;
    unsigned char p[4];
    GLuint red, green;
    OPEN(t);

    glActiveTexture(GL_TEXTURE0);
    red = rgba1(255, 0, 0, 255);
    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_MODULATE);

    glActiveTexture(GL_TEXTURE1);
    green = rgba1(0, 255, 0, 255);
    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_COMBINE);
    env(GL_COMBINE_RGB, GL_REPLACE);
    env(GL_SRC0_RGB, GL_TEXTURE0);
    glActiveTexture(GL_TEXTURE0);

    // unit 0 leaves black, unit 1 replaces it with unit 0's texel
    glColor4f(0, 0, 0, 1);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 255, 0, 0, 255, "crossbar");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &red);
    glDeleteTextures(1, &green);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, a_disabled_unit_between_two_enabled_units_passes_the_colour_on)
{
    MGLTestTarget t;
    unsigned char p[4];
    GLuint tex[3];
    OPEN(t);

    glActiveTexture(GL_TEXTURE0);
    tex[0] = rgba1(255, 0, 0, 255);
    glEnable(GL_TEXTURE_2D);

    // bound and set to replace, but off
    glActiveTexture(GL_TEXTURE1);
    tex[1] = rgba1(0, 255, 0, 255);
    env(GL_TEXTURE_ENV_MODE, GL_REPLACE);

    glActiveTexture(GL_TEXTURE2);
    tex[2] = rgba1(128, 128, 128, 255);
    glEnable(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE0);

    glColor4f(1, 1, 1, 1);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 128, 0, 0, 255, "red x skipped x grey");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(3, tex);
    closeCompat(c, &t);
}

// 16.2: cube map, then 3D, rectangle, 2D, 1D
GPU_TEST(spec_compat_fragment, the_highest_enabled_texture_target_wins_on_a_unit)
{
    MGLTestTarget t;
    static const GLubyte green[4] = { 0, 255, 0, 255 }, blue[4] = { 0, 0, 255, 255 };
    unsigned char p[4];
    GLuint t1, t2, cube;
    OPEN(t);

    glGenTextures(1, &t1);
    glBindTexture(GL_TEXTURE_1D, t1);
    glTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA8, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, green);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

    t2 = rgba1(255, 0, 0, 255);

    glGenTextures(1, &cube);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    for (int i = 0; i < 6; i++)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, blue);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

    env(GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glTexCoord3f(0.5f, 0.5f, 1.0f);
    glEnable(GL_TEXTURE_1D);
    glEnable(GL_TEXTURE_2D);
    glRectf(-1, -1, 1, 1);
    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 255, 0, 0), "1D and 2D on: %d %d %d, want the 2D red", p[0], p[1], p[2]);

    glEnable(GL_TEXTURE_CUBE_MAP);
    glRectf(-1, -1, 1, 1);
    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 0, 0, 255), "cube on too: %d %d %d, want the cube blue", p[0], p[1], p[2]);

    glDisable(GL_TEXTURE_CUBE_MAP);
    glDisable(GL_TEXTURE_2D);
    glRectf(-1, -1, 1, 1);
    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 0, 255, 0), "1D alone: %d %d %d, want green", p[0], p[1], p[2]);
    glDisable(GL_TEXTURE_1D);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &t1);
    glDeleteTextures(1, &t2);
    glDeleteTextures(1, &cube);
    closeCompat(c, &t);
}

// --- legacy texture parameters (8.10, 8.14.5, 8.23.1) ------------------------------

GPU_TEST(spec_compat_fragment, depth_texture_mode_starts_as_luminance_and_alpha_puts_depth_in_alpha)
{
    MGLTestTarget t;
    static const GLfloat half = 0.5f;
    unsigned char p[4];
    GLint mode = 0;
    GLuint tex;
    OPEN(t);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, 1, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, &half);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE, &mode);
    CHECK_EQ_INT(mode, GL_LUMINANCE);

    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glColor4f(0, 1, 0, 1);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 128, 128, 128, 255, "luminance");

    glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE, GL_ALPHA);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE, &mode);
    CHECK_EQ_INT(mode, GL_ALPHA);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 0, 255, 0, 128, "alpha");

    mgl_drain_errors();
    glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE, GL_RGBA);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, generate_mipmap_remakes_the_lower_levels_after_each_base_upload)
{
    MGLTestTarget t;
    GLubyte img[4 * 4 * 4], level2[4] = { 0 };
    GLint on = -1;
    GLuint tex;
    OPEN(t);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, &on);
    CHECK_EQ_INT(on, GL_FALSE);

    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, &on);
    CHECK_EQ_INT(on, GL_TRUE);

    for (int i = 0; i < 16; i++)
    {
        img[i * 4] = 255; img[i * 4 + 1] = 0; img[i * 4 + 2] = 0; img[i * 4 + 3] = 255;
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
    glGetTexImage(GL_TEXTURE_2D, 2, GL_RGBA, GL_UNSIGNED_BYTE, level2);
    CHECK_MSG(IS(level2, 255, 0, 0), "after TexImage: %d %d %d", level2[0], level2[1], level2[2]);

    for (int i = 0; i < 16; i++)
    {
        img[i * 4] = 0; img[i * 4 + 2] = 255;
    }
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, img);
    glGetTexImage(GL_TEXTURE_2D, 2, GL_RGBA, GL_UNSIGNED_BYTE, level2);
    CHECK_MSG(IS(level2, 0, 0, 255), "after TexSubImage: %d %d %d", level2[0], level2[1], level2[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// --- colour sum and fog (16.3, 16.4) -----------------------------------------------

GPU_TEST(spec_compat_fragment, colour_sum_adds_the_secondary_rgb_but_not_its_alpha)
{
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t);

    CHECK(!glIsEnabled(GL_COLOR_SUM));
    glColor4f(0.25f, 0, 0, 0.5f);
    glSecondaryColor3f(0, 0.5f, 0);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 64, 0, 0, 128, "colour sum off");

    glEnable(GL_COLOR_SUM);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 64, 128, 0, 128, "colour sum on");

    glSecondaryColor3f(1, 0.5f, 0);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 255, 128, 0, 128, "clamped sum");
    glDisable(GL_COLOR_SUM);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, fog_starts_in_the_spec_default_state)
{
    MGLTestTarget t;
    GLint mode = 0, src = 0;
    GLfloat density = 0, start = -1, end = 0, index = -1, color[4] = { -1, -1, -1, -1 };
    OPEN(t);

    glGetIntegerv(GL_FOG_MODE, &mode);
    glGetIntegerv(GL_FOG_COORD_SRC, &src);
    glGetFloatv(GL_FOG_DENSITY, &density);
    glGetFloatv(GL_FOG_START, &start);
    glGetFloatv(GL_FOG_END, &end);
    glGetFloatv(GL_FOG_INDEX, &index);
    glGetFloatv(GL_FOG_COLOR, color);

    CHECK(!glIsEnabled(GL_FOG));
    CHECK_EQ_INT(mode, GL_EXP);
    CHECK_EQ_INT(src, GL_FRAGMENT_DEPTH);
    CHECK(density == 1.0f && start == 0.0f && end == 1.0f && index == 0.0f);
    CHECK(color[0] == 0 && color[1] == 0 && color[2] == 0 && color[3] == 0);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// with FOG_COORD as the source, c is the fog coordinate; f is clamped and alpha is left alone
GPU_TEST(spec_compat_fragment, fog_coord_source_uses_the_coordinate_and_clamps_the_factor)
{
    MGLTestTarget t;
    static const GLfloat blue[4] = { 0, 0, 1, 1 };
    unsigned char p[4];
    OPEN(t);

    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogfv(GL_FOG_COLOR, blue);
    glFogi(GL_FOG_COORD_SRC, GL_FOG_COORD);
    glColor4f(1, 0, 0, 0.5f);

    // f = (4 - 1) / 4
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 4);
    glFogCoordf(1);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 191, 0, 64, 128, "coordinate 1");

    // f = 1.5 and -0.5 before clamping
    glFogf(GL_FOG_START, 2);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 255, 0, 0, 128, "before the start");
    glFogCoordf(5);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 0, 0, 255, 128, "past the end");

    // back to fragment depth: the quad is at the eye, c = 0, f = 2
    glFogi(GL_FOG_COORD_SRC, GL_FRAGMENT_DEPTH);
    quad();
    pixel(&t, 16, 16, p);
    EXPECT4(p, 255, 0, 0, 128, "fragment depth");
    glDisable(GL_FOG);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, fog_rejects_a_negative_density_and_unknown_modes)
{
    MGLTestTarget t;
    GLfloat density = 0;
    GLint mode = 0;
    OPEN(t);

    mgl_drain_errors();
    glFogf(GL_FOG_DENSITY, -1.0f);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_VALUE);
    glFogi(GL_FOG_MODE, GL_MODULATE);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);
    glFogi(GL_FOG_COORD_SRC, GL_LINEAR);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);

    glGetFloatv(GL_FOG_DENSITY, &density);
    glGetIntegerv(GL_FOG_MODE, &mode);
    CHECK(density == 1.0f);
    CHECK_EQ_INT(mode, GL_EXP);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, fog_and_colour_sum_do_nothing_while_a_fragment_shader_runs)
{
    static const char *vs = "#version 120\nvoid main() { gl_Position = gl_Vertex; }\n";
    static const char *fs = "#version 120\nvoid main() { gl_FragColor = vec4(0.5, 0.0, 0.0, 1.0); }\n";
    static const GLfloat blue[4] = { 0, 0, 1, 1 };
    MGLTestTarget t;
    unsigned char p[4];
    char log[512];
    GLuint prog;
    OPEN(t);

    prog = mgl_build_program(vs, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program: %s", log);
    if (prog)
    {
        glEnable(GL_FOG);
        glFogi(GL_FOG_MODE, GL_LINEAR);
        glFogi(GL_FOG_COORD_SRC, GL_FOG_COORD);
        glFogf(GL_FOG_START, 0);
        glFogf(GL_FOG_END, 1);
        glFogfv(GL_FOG_COLOR, blue);
        glFogCoordf(10);
        glEnable(GL_COLOR_SUM);
        glSecondaryColor3f(0, 1, 0);

        glUseProgram(prog);
        glRectf(-1, -1, 1, 1);
        glUseProgram(0);
        glDisable(GL_FOG);
        glDisable(GL_COLOR_SUM);

        pixel(&t, 16, 16, p);
        EXPECT4(p, 128, 0, 0, 255, "shader output");
        glDeleteProgram(prog);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- points and stipples (14.4, 14.5.2.1, 14.6.2) ----------------------------------

// 14.4: with sprites on, the point smooth enable is ignored and the point is a full square
GPU_TEST(spec_compat_fragment, point_sprites_ignore_point_smooth)
{
    MGLTestTarget t;
    unsigned char *px, corner[4] = { 0 }, centre[4] = { 0 };
    OPEN(t);

    pixelOrtho();
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_POINT_SMOOTH);
    glEnable(GL_POINT_SPRITE);
    glPointSize(8);
    glColor3f(1, 1, 1);
    glBegin(GL_POINTS);
    glVertex2f(16, 16);
    glEnd();
    glDisable(GL_POINT_SPRITE);
    glDisable(GL_POINT_SMOOTH);
    glDisable(GL_BLEND);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 12, 12, corner);
        mgl_pixel_at(px, &t, 16, 16, centre);
    }
    free(px);
    CHECK_MSG(IS(centre, 255, 255, 255), "centre %d", centre[0]);
    CHECK_MSG(IS(corner, 255, 255, 255), "square's corner %d, want fully covered", corner[0]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, coord_replace_applies_only_to_the_units_that_ask_for_it)
{
    MGLTestTarget t;
    static const GLubyte redGreen[8] = { 255, 0, 0, 255, 0, 255, 0, 255 };
    static const GLubyte blackWhite[8] = { 0, 0, 0, 255, 255, 255, 255, 255 };
    unsigned char *px, left[4] = { 0 }, right[4] = { 0 };
    GLuint a, b;
    OPEN(t);

    pixelOrtho();
    glActiveTexture(GL_TEXTURE0);
    a = tex2D(GL_RGBA8, 2, 1, GL_RGBA, redGreen);
    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glTexEnvi(GL_POINT_SPRITE, GL_COORD_REPLACE, GL_TRUE);

    // unit 1 keeps its own coordinate, which is on the white texel
    glActiveTexture(GL_TEXTURE1);
    b = tex2D(GL_RGBA8, 2, 1, GL_RGBA, blackWhite);
    glEnable(GL_TEXTURE_2D);
    env(GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glActiveTexture(GL_TEXTURE0);

    glEnable(GL_POINT_SPRITE);
    glPointSize(16);
    glBegin(GL_POINTS);
    glMultiTexCoord2f(GL_TEXTURE1, 0.75f, 0.5f);
    glVertex2f(16, 16);
    glEnd();
    glDisable(GL_POINT_SPRITE);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 10, 16, left);
        mgl_pixel_at(px, &t, 21, 16, right);
    }
    free(px);
    CHECK_MSG(IS(left, 255, 0, 0), "left %d %d %d, want red", left[0], left[1], left[2]);
    CHECK_MSG(IS(right, 0, 255, 0), "right %d %d %d, want green", right[0], right[1], right[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &a);
    glDeleteTextures(1, &b);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, line_stipple_state_defaults_and_clamps_the_factor)
{
    MGLTestTarget t;
    GLint pattern = 0, repeat = 0;
    OPEN(t);

    CHECK(!glIsEnabled(GL_LINE_STIPPLE));
    glGetIntegerv(GL_LINE_STIPPLE_PATTERN, &pattern);
    glGetIntegerv(GL_LINE_STIPPLE_REPEAT, &repeat);
    CHECK_EQ_INT(pattern, 0xFFFF);
    CHECK_EQ_INT(repeat, 1);

    glLineStipple(0, 0x1234);
    glGetIntegerv(GL_LINE_STIPPLE_PATTERN, &pattern);
    glGetIntegerv(GL_LINE_STIPPLE_REPEAT, &repeat);
    CHECK_EQ_INT(pattern, 0x1234);
    CHECK_EQ_INT(repeat, 1);

    glLineStipple(300, 0x1234);
    glGetIntegerv(GL_LINE_STIPPLE_REPEAT, &repeat);
    CHECK_EQ_INT(repeat, 256);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// the counter runs on through a strip but starts again for each separate line
GPU_TEST(spec_compat_fragment, line_stipple_counter_continues_along_a_strip_and_restarts_per_line)
{
    MGLTestTarget t;
    unsigned char *px, s1[4] = { 0 }, s2[4] = { 0 }, l1[4] = { 0 }, l2[4] = { 0 };
    OPEN(t);

    pixelOrtho();
    glColor3f(1, 1, 1);
    glEnable(GL_LINE_STIPPLE);
    glLineStipple(1, 0x00FF);

    glBegin(GL_LINE_STRIP);
    glVertex2f(0.5f, 8.5f);
    glVertex2f(8.5f, 8.5f);
    glVertex2f(16.5f, 8.5f);
    glEnd();

    glBegin(GL_LINES);
    glVertex2f(0.5f, 16.5f);
    glVertex2f(8.5f, 16.5f);
    glVertex2f(8.5f, 16.5f);
    glVertex2f(16.5f, 16.5f);
    glEnd();
    glDisable(GL_LINE_STIPPLE);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 4, 8, s1);
        mgl_pixel_at(px, &t, 12, 8, s2);
        mgl_pixel_at(px, &t, 4, 16, l1);
        mgl_pixel_at(px, &t, 12, 16, l2);
    }
    free(px);
    CHECK_MSG(IS(s1, 255, 255, 255), "strip first segment %d", s1[0]);
    CHECK_MSG(IS(s2, 0, 0, 0), "strip second segment %d, want off (bits 8 to 15)", s2[0]);
    CHECK_MSG(IS(l1, 255, 255, 255) && IS(l2, 255, 255, 255), "separate lines %d %d, want both on", l1[0], l2[0]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 14.6.2: polygon stipple masks polygons only
GPU_TEST(spec_compat_fragment, polygon_stipple_leaves_points_and_lines_alone)
{
    MGLTestTarget t;
    GLubyte none[128];
    unsigned char *px, poly[4] = { 0 }, line[4] = { 0 }, point[4] = { 0 };
    OPEN(t);

    memset(none, 0, sizeof none);
    pixelOrtho();
    glEnable(GL_POLYGON_STIPPLE);
    glPolygonStipple(none);

    glColor3f(1, 0, 0);
    glRectf(0, 0, 32, 32);
    glColor3f(1, 1, 1);
    glBegin(GL_LINES);
    glVertex2f(0, 4.5f);
    glVertex2f(32, 4.5f);
    glEnd();
    glColor3f(0, 1, 0);
    glBegin(GL_POINTS);
    glVertex2f(20.5f, 20.5f);
    glEnd();
    glDisable(GL_POLYGON_STIPPLE);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 10, 26, poly);
        mgl_pixel_at(px, &t, 10, 4, line);
        mgl_pixel_at(px, &t, 20, 20, point);
    }
    free(px);
    CHECK_MSG(IS(poly, 0, 0, 0), "polygon %d %d %d, want masked", poly[0], poly[1], poly[2]);
    CHECK_MSG(IS(line, 255, 255, 255), "line %d %d %d", line[0], line[1], line[2]);
    CHECK_MSG(IS(point, 0, 255, 0), "point %d %d %d", point[0], point[1], point[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// the pattern is unpacked like a BITMAP DrawPixels, so UNPACK_LSB_FIRST applies
GPU_TEST(spec_compat_fragment, polygon_stipple_reads_back_and_unpacks_with_lsb_first)
{
    MGLTestTarget t;
    GLubyte mask[128], got[128];
    unsigned char *px, first[4] = { 0 }, eighth[4] = { 0 };
    OPEN(t);

    for (int i = 0; i < 128; i++)
        mask[i] = (GLubyte)(i * 7 + 1);
    glPolygonStipple(mask);
    memset(got, 0, sizeof got);
    glGetPolygonStipple(got);
    CHECK(memcmp(mask, got, sizeof mask) == 0);

    memset(mask, 0, sizeof mask);
    mask[0] = 0x01;
    glPixelStorei(GL_UNPACK_LSB_FIRST, GL_TRUE);
    glPolygonStipple(mask);
    glPixelStorei(GL_UNPACK_LSB_FIRST, GL_FALSE);
    glGetPolygonStipple(got);
    CHECK_MSG(got[0] == 0x80, "first byte read back 0x%02x, want 0x80", got[0]);

    pixelOrtho();
    glEnable(GL_POLYGON_STIPPLE);
    glColor3f(1, 1, 1);
    glRectf(0, 0, 32, 32);
    glDisable(GL_POLYGON_STIPPLE);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 0, 0, first);
        mgl_pixel_at(px, &t, 7, 0, eighth);
    }
    free(px);
    CHECK_MSG(IS(first, 255, 255, 255) && IS(eighth, 0, 0, 0), "x 0 %d, x 7 %d, want only x 0 lit", first[0],
              eighth[0]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- raster position and bitmaps (14.7, 14.8) --------------------------------------

GPU_TEST(spec_compat_fragment, raster_position_starts_in_the_spec_default_state)
{
    MGLTestTarget t;
    GLfloat pos[4], color[4], second[4], tc[4], dist = -1;
    GLint valid = 0;
    OPEN(t);

    glGetIntegerv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
    glGetFloatv(GL_CURRENT_RASTER_POSITION, pos);
    glGetFloatv(GL_CURRENT_RASTER_COLOR, color);
    glGetFloatv(GL_CURRENT_RASTER_SECONDARY_COLOR, second);
    glGetFloatv(GL_CURRENT_RASTER_TEXTURE_COORDS, tc);
    glGetFloatv(GL_CURRENT_RASTER_DISTANCE, &dist);

    CHECK_EQ_INT(valid, GL_TRUE);
    CHECK(pos[0] == 0 && pos[1] == 0 && pos[2] == 0 && pos[3] == 1);
    CHECK(color[0] == 1 && color[1] == 1 && color[2] == 1 && color[3] == 1);
    CHECK(second[0] == 0 && second[1] == 0 && second[2] == 0 && second[3] == 1);
    CHECK(tc[0] == 0 && tc[1] == 0 && tc[2] == 0 && tc[3] == 1);
    CHECK(dist == 0);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, raster_pos_transforms_like_a_vertex_and_keeps_its_colour_coords_and_distance)
{
    MGLTestTarget t;
    GLfloat pos[4], color[4], tc[4], dist = 0;
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 32, 0, 32, -10, 10);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0, 0, -3);

    glColor4f(0.25f, 0.5f, 0.75f, 1);
    glTexCoord2f(0.5f, 0.25f);
    glRasterPos3f(8, 4, 0);
    glColor4f(1, 0, 0, 1);

    glGetFloatv(GL_CURRENT_RASTER_POSITION, pos);
    glGetFloatv(GL_CURRENT_RASTER_COLOR, color);
    glGetFloatv(GL_CURRENT_RASTER_TEXTURE_COORDS, tc);
    glGetFloatv(GL_CURRENT_RASTER_DISTANCE, &dist);

    // eye z -3 in a -10..10 ortho is depth 0.65
    CHECK_MSG(fabsf(pos[0] - 8) < 1e-3f && fabsf(pos[1] - 4) < 1e-3f && fabsf(pos[2] - 0.65f) < 1e-3f &&
              fabsf(pos[3] - 1) < 1e-3f, "position %g %g %g %g", pos[0], pos[1], pos[2], pos[3]);
    CHECK_MSG(fabsf(color[0] - 0.25f) < 1e-3f && fabsf(color[1] - 0.5f) < 1e-3f && fabsf(color[2] - 0.75f) < 1e-3f,
              "colour %g %g %g", color[0], color[1], color[2]);
    CHECK_MSG(tc[0] == 0.5f && tc[1] == 0.25f && tc[2] == 0 && tc[3] == 1, "coords %g %g %g %g", tc[0], tc[1], tc[2],
              tc[3]);
    CHECK_MSG(fabsf(dist - 3) < 1e-3f, "distance %g", dist);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// a culled raster position is invalid, and bitmaps and pixel draws are then ignored
GPU_TEST(spec_compat_fragment, an_invalid_raster_position_drops_bitmaps_and_pixel_draws)
{
    MGLTestTarget t;
    GLubyte ones[8], red[4 * 4 * 4];
    unsigned char p[4];
    GLint valid = 1;
    OPEN(t);

    memset(ones, 0xFF, sizeof ones);
    for (int i = 0; i < 16; i++)
    {
        red[i * 4] = 255; red[i * 4 + 1] = 0; red[i * 4 + 2] = 0; red[i * 4 + 3] = 255;
    }

    // z = 2 is past the far plane of the identity projection
    glRasterPos3f(0, 0, 2);
    glGetIntegerv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
    CHECK_EQ_INT(valid, GL_FALSE);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glBitmap(8, 8, 0, 0, 0, 0, ones);
    glDrawPixels(4, 4, GL_RGBA, GL_UNSIGNED_BYTE, red);
    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 0, 0, 0), "drawn while invalid: %d %d %d", p[0], p[1], p[2]);

    glWindowPos2i(4, 4);
    glGetIntegerv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
    CHECK_EQ_INT(valid, GL_TRUE);
    glDrawPixels(4, 4, GL_RGBA, GL_UNSIGNED_BYTE, red);
    pixel(&t, 5, 5, p);
    CHECK_MSG(IS(p, 255, 0, 0), "drawn once valid: %d %d %d", p[0], p[1], p[2]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, window_pos_maps_z_through_the_depth_range_and_zeroes_the_distance)
{
    static const struct { GLfloat z, want; } zs[3] = { { 0.5f, 0.4f }, { -1.0f, 0.2f }, { 2.0f, 0.6f } };
    MGLTestTarget t;
    GLfloat pos[4], color[4], dist = -1;
    OPEN(t);

    glDepthRange(0.2, 0.6);
    glColor4f(0, 0.5f, 1, 1);
    for (int i = 0; i < 3; i++)
    {
        glWindowPos3f(3, 5, zs[i].z);
        glGetFloatv(GL_CURRENT_RASTER_POSITION, pos);
        CHECK_MSG(pos[0] == 3 && pos[1] == 5 && fabsf(pos[2] - zs[i].want) < 1e-4f && pos[3] == 1,
                  "z %g: %g %g %g %g, want depth %g", zs[i].z, pos[0], pos[1], pos[2], pos[3], zs[i].want);
    }
    glGetFloatv(GL_CURRENT_RASTER_COLOR, color);
    glGetFloatv(GL_CURRENT_RASTER_DISTANCE, &dist);
    CHECK(color[0] == 0 && color[1] == 0.5f && color[2] == 1);
    CHECK(dist == 0);
    glDepthRange(0, 1);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// lower left at floor(raster - origin); UNPACK_LSB_FIRST picks the bit order
GPU_TEST(spec_compat_fragment, bitmap_origin_offsets_the_rectangle_and_lsb_first_reverses_bits)
{
    MGLTestTarget t;
    GLubyte ones[8], lsb = 0x01;
    unsigned char *px, ll[4] = { 0 }, left[4] = { 0 }, below[4] = { 0 }, ur[4] = { 0 }, past[4] = { 0 };
    unsigned char l0[4] = { 0 }, l7[4] = { 0 };
    OPEN(t);

    memset(ones, 0xFF, sizeof ones);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glColor3f(1, 1, 1);

    // (10 - 2.5, 10 - 1) floors to (7, 9)
    glWindowPos2i(10, 10);
    glBitmap(8, 8, 2.5f, 1.0f, 0, 0, ones);

    glWindowPos2i(20, 24);
    glPixelStorei(GL_UNPACK_LSB_FIRST, GL_TRUE);
    glBitmap(8, 1, 0, 0, 0, 0, &lsb);
    glPixelStorei(GL_UNPACK_LSB_FIRST, GL_FALSE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 7, 9, ll);
        mgl_pixel_at(px, &t, 6, 9, left);
        mgl_pixel_at(px, &t, 7, 8, below);
        mgl_pixel_at(px, &t, 14, 16, ur);
        mgl_pixel_at(px, &t, 15, 16, past);
        mgl_pixel_at(px, &t, 20, 24, l0);
        mgl_pixel_at(px, &t, 27, 24, l7);
    }
    free(px);
    CHECK_MSG(IS(ll, 255, 255, 255) && IS(ur, 255, 255, 255), "inside %d %d", ll[0], ur[0]);
    CHECK_MSG(IS(left, 0, 0, 0) && IS(below, 0, 0, 0) && IS(past, 0, 0, 0), "outside %d %d %d", left[0], below[0],
              past[0]);
    CHECK_MSG(IS(l0, 255, 255, 255) && IS(l7, 0, 0, 0), "lsb first: x 0 %d, x 7 %d", l0[0], l7[0]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- drawing, copying and reading pixels (8.4, 18.1 to 18.3) -----------------------

// 18.1.2: colour groups take the raster position's depth, and go through the depth test
GPU_TEST(spec_compat_fragment, draw_pixels_takes_the_raster_depth_through_the_depth_test)
{
    MGLTestTarget t;
    GLubyte red[4 * 4 * 4];
    unsigned char *px, near_[4] = { 0 }, far_[4] = { 0 };
    OPEN(t);

    for (int i = 0; i < 16; i++)
    {
        red[i * 4] = 255; red[i * 4 + 1] = 0; red[i * 4 + 2] = 0; red[i * 4 + 3] = 255;
    }
    glClearDepth(0.5);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);

    glWindowPos3f(2, 2, 0.25f);
    glDrawPixels(4, 4, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glWindowPos3f(10, 2, 0.75f);
    glDrawPixels(4, 4, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glDisable(GL_DEPTH_TEST);
    glClearDepth(1.0);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 3, 3, near_);
        mgl_pixel_at(px, &t, 11, 3, far_);
    }
    free(px);
    CHECK_MSG(IS(near_, 255, 0, 0), "in front %d %d %d", near_[0], near_[1], near_[2]);
    CHECK_MSG(IS(far_, 0, 0, 0), "behind %d %d %d", far_[0], far_[1], far_[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// luminance fills red, green and blue; a missing alpha is 1, missing colour is 0
GPU_TEST(spec_compat_fragment, draw_pixels_expands_luminance_and_alpha_groups)
{
    MGLTestTarget t;
    static const GLubyte la[2] = { 64, 128 }, l = 64, a = 64;
    unsigned char *px, pla[4] = { 0 }, pl[4] = { 0 }, pa[4] = { 0 };
    OPEN(t);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glWindowPos2i(2, 2);
    glDrawPixels(1, 1, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, la);
    glWindowPos2i(4, 2);
    glDrawPixels(1, 1, GL_LUMINANCE, GL_UNSIGNED_BYTE, &l);
    glWindowPos2i(6, 2);
    glDrawPixels(1, 1, GL_ALPHA, GL_UNSIGNED_BYTE, &a);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 2, 2, pla);
        mgl_pixel_at(px, &t, 4, 2, pl);
        mgl_pixel_at(px, &t, 6, 2, pa);
    }
    free(px);
    EXPECT4(pla, 64, 64, 64, 128, "luminance alpha");
    EXPECT4(pl, 64, 64, 64, 255, "luminance");
    EXPECT4(pa, 0, 0, 0, 64, "alpha");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, pixel_rectangle_commands_reject_bad_sizes_types_and_integer_formats)
{
    MGLTestTarget t;
    GLubyte px[16] = { 0 };
    OPEN(t);

    glWindowPos2i(0, 0);
    mgl_drain_errors();
    glDrawPixels(-1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_VALUE);
    glDrawPixels(1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_OPERATION);
    glBitmap(-1, 1, 0, 0, 0, 0, px);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_VALUE);
    glCopyPixels(0, 0, -1, 1, GL_COLOR);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_VALUE);
    glCopyPixels(0, 0, 1, 1, GL_RGBA);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);

    closeCompat(c, &t);
}

// 18.3.1: copied pixels go through the pixel transfer and the zoom like DrawPixels
GPU_TEST(spec_compat_fragment, copy_pixels_applies_the_pixel_transfer_and_zoom)
{
    MGLTestTarget t;
    unsigned char *px, in[4] = { 0 }, corner[4] = { 0 }, past[4] = { 0 };
    OPEN(t);

    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 2, 2);
    glClearColor(200 / 255.0f, 100 / 255.0f, 50 / 255.0f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1);

    glPixelZoom(2, 2);
    glPixelTransferf(GL_RED_SCALE, 0.5f);
    glWindowPos2i(10, 10);
    glCopyPixels(0, 0, 2, 2, GL_COLOR);
    glPixelTransferf(GL_RED_SCALE, 1.0f);
    glPixelZoom(1, 1);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 10, 10, in);
        mgl_pixel_at(px, &t, 13, 13, corner);
        mgl_pixel_at(px, &t, 14, 14, past);
    }
    free(px);
    CHECK_MSG(IS(in, 100, 100, 50) && IS(corner, 100, 100, 50), "copy %d %d %d, corner %d %d %d", in[0], in[1],
              in[2], corner[0], corner[1], corner[2]);
    CHECK_MSG(IS(past, 0, 0, 0), "past the zoomed copy %d %d %d", past[0], past[1], past[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, pixel_transfer_and_zoom_start_in_the_spec_default_state)
{
    MGLTestTarget t;
    GLfloat scale = 0, bias = -1, zoom[2] = { 0, 0 };
    GLint map = -1;
    OPEN(t);

    glGetFloatv(GL_RED_SCALE, &scale);
    glGetFloatv(GL_ALPHA_BIAS, &bias);
    glGetIntegerv(GL_MAP_COLOR, &map);
    glGetFloatv(GL_ZOOM_X, &zoom[0]);
    glGetFloatv(GL_ZOOM_Y, &zoom[1]);
    CHECK(scale == 1.0f && bias == 0.0f && zoom[0] == 1.0f && zoom[1] == 1.0f);
    CHECK_EQ_INT(map, GL_FALSE);

    mgl_drain_errors();
    glPixelTransferf(GL_TEXTURE_2D, 1.0f);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, pixel_maps_check_their_size_clamp_colour_entries_and_read_back)
{
    MGLTestTarget t;
    static const GLfloat two[2] = { 0.25f, 2.0f };
    GLfloat got[2] = { -1, -1 };
    GLuint ui[2] = { 0, 0 };
    GLint size = 0, max = 0;
    GLfloat big[257];
    OPEN(t);

    glGetIntegerv(GL_PIXEL_MAP_R_TO_R_SIZE, &size);
    glGetPixelMapfv(GL_PIXEL_MAP_R_TO_R, got);
    CHECK_EQ_INT(size, 1);
    CHECK(got[0] == 0.0f);
    glGetIntegerv(GL_MAX_PIXEL_MAP_TABLE, &max);
    CHECK_MSG(max >= 32, "MAX_PIXEL_MAP_TABLE %d", max);

    // colour entries are clamped to [0, 1] as they are stored
    glPixelMapfv(GL_PIXEL_MAP_R_TO_R, 2, two);
    glGetIntegerv(GL_PIXEL_MAP_R_TO_R_SIZE, &size);
    glGetPixelMapfv(GL_PIXEL_MAP_R_TO_R, got);
    glGetPixelMapuiv(GL_PIXEL_MAP_R_TO_R, ui);
    CHECK_EQ_INT(size, 2);
    CHECK_MSG(got[0] == 0.25f && got[1] == 1.0f, "map %g %g, want 0.25 1", got[0], got[1]);
    CHECK_EQ_UINT(ui[1], 0xFFFFFFFFu);

    mgl_drain_errors();
    memset(big, 0, sizeof big);
    glPixelMapfv(GL_PIXEL_MAP_G_TO_G, 0, big);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_VALUE);
    if (max < 257)
    {
        glPixelMapfv(GL_PIXEL_MAP_G_TO_G, max + 1, big);
        CHECK_EQ_UINT(glGetError(), GL_INVALID_VALUE);
    }
    // maps addressed by a colour index take power-of-two sizes
    glPixelMapfv(GL_PIXEL_MAP_I_TO_R, 3, big);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_VALUE);
    glPixelMapfv(GL_TEXTURE_2D, 2, big);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);
    glGetIntegerv(GL_PIXEL_MAP_R_TO_R_SIZE, &size);
    CHECK_EQ_INT(size, 2);

    closeCompat(c, &t);
}

// 18.2.7: luminance is R + G + B, clamped; alpha reads on its own
GPU_TEST(spec_compat_fragment, read_pixels_luminance_sums_rgb_and_alpha_reads_alone)
{
    MGLTestTarget t;
    GLubyte la[2] = { 0 }, a = 0, l = 0;
    OPEN(t);

    glClearColor(64 / 255.0f, 64 / 255.0f, 64 / 255.0f, 128 / 255.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(1, 1, 1, 1, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, la);
    glReadPixels(1, 1, 1, 1, GL_ALPHA, GL_UNSIGNED_BYTE, &a);
    CHECK_MSG(NEAR(la[0], 192) && NEAR(la[1], 128), "luminance alpha %d %d, want 192 128", la[0], la[1]);
    CHECK_MSG(NEAR(a, 128), "alpha %d", a);

    glClearColor(200 / 255.0f, 200 / 255.0f, 200 / 255.0f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glReadPixels(1, 1, 1, 1, GL_LUMINANCE, GL_UNSIGNED_BYTE, &l);
    CHECK_MSG(l == 255, "clamped luminance %d", l);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glClearColor(0, 0, 0, 1);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- the accumulation buffer (17.4.3, 17.4.5) -------------------------------------

static int accumBits(void)
{
    GLint bits = 0;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGetIntegerv(GL_ACCUM_RED_BITS, &bits);
    return bits;
}

GPU_TEST(spec_compat_fragment, accum_needs_an_accumulation_buffer_and_a_known_op)
{
    MGLTestTarget t;
    GLint bits = -1;
    OPEN(t);

    // a framebuffer object has no accumulation buffer
    mgl_target_bind(&t);
    glGetIntegerv(GL_ACCUM_RED_BITS, &bits);
    CHECK_EQ_INT(bits, 0);
    mgl_drain_errors();
    glAccum(GL_LOAD, 1.0f);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_OPERATION);

    if (accumBits() == 0)
    {
        closeCompat(c, &t);
        mgl_test_skip("no accumulation buffer");
        return;
    }

    glAccum(GL_TEXTURE_2D, 1.0f);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);

    // draw and read framebuffers must be the same
    glBindFramebuffer(GL_READ_FRAMEBUFFER, t.fbo);
    glAccum(GL_LOAD, 1.0f);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_OPERATION);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_fragment, clear_accum_value_starts_at_zero_and_is_clamped_to_minus_one_one)
{
    MGLTestTarget t;
    GLfloat v[4] = { -9, -9, -9, -9 };
    OPEN(t);

    glGetFloatv(GL_ACCUM_CLEAR_VALUE, v);
    CHECK(v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 0);

    glClearAccum(2.0f, -3.0f, 0.5f, -0.25f);
    glGetFloatv(GL_ACCUM_CLEAR_VALUE, v);
    CHECK_MSG(v[0] == 1.0f && v[1] == -1.0f && v[2] == 0.5f && v[3] == -0.25f, "clear value %g %g %g %g", v[0], v[1],
              v[2], v[3]);
    glClearAccum(0, 0, 0, 0);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// values are signed in [-1, 1]; only RETURN clamps
GPU_TEST(spec_compat_fragment, accumulation_values_are_signed_and_return_clamps)
{
    MGLTestTarget t;
    GLubyte p[4] = { 0 };
    OPEN(t);

    if (accumBits() == 0)
    {
        closeCompat(c, &t);
        mgl_test_skip("no accumulation buffer");
        return;
    }

    glClearAccum(0.5f, 0.5f, 0.5f, 0.5f);
    glClear(GL_ACCUM_BUFFER_BIT);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // (0.25, 0.5, 0.5, 0.25), tripled out
    glAccum(GL_ACCUM, -0.25f);
    glAccum(GL_RETURN, 3.0f);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    EXPECT4(p, 191, 255, 255, 191, "clamped return");

    // dips below zero and comes back
    glAccum(GL_ADD, -0.75f);
    glAccum(GL_ADD, 1.0f);
    glAccum(GL_RETURN, 1.0f);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    EXPECT4(p, 128, 191, 191, 128, "after going negative");

    glClearAccum(0, 0, 0, 0);
    glClearColor(0, 0, 0, 1);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

#endif // MGL_NO_COMPAT_PROFILE
