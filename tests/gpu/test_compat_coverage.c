/*
 * test_compat_coverage.c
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
 * Compatibility profile clip plane, texture env, drawing and attribute checks.
 */

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"
#include "legacy_gl.h"

#ifndef MGL_NO_COMPAT_PROFILE

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);
extern void glGetClipPlane(GLenum plane, GLdouble *equation);
extern void glClientActiveTexture(GLenum unit);

#ifndef GL_PROGRAM_ERROR_STRING_ARB
#define GL_PROGRAM_ERROR_STRING_ARB 0x8874
#endif

#define W 32
#define H 32

static GLMContext was;

static GLMContext openCompat(MGLTestTarget *t, GLfloat clear_alpha)
{
    GLMContext c;

    was = MGLgetCurrentContext();
    c = createGLMContextProfile(GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_DEPTH_COMPONENT, GL_FLOAT,
                                GL_STENCIL_INDEX8, GL_UNSIGNED_BYTE, NULL, GL_CONTEXT_COMPATIBILITY_PROFILE_BIT);
    if (c == NULL)
        return NULL;

    MGLsetCurrentContext(c);
    CppCreateMGLRendererHeadless(c);

    if (!mgl_target_create(t, W, H, GL_RGBA8, 1))
    {
        MGLsetCurrentContext(was);
        destroyGLMContext(c);
        return NULL;
    }

    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, clear_alpha);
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

#define NEAR(a, b) (abs((int)(a) - (int)(b)) <= 3)
#define IS(p, r, g, b) (NEAR((p)[0], r) && NEAR((p)[1], g) && NEAR((p)[2], b))
#define OPEN(t, clear_alpha) \
    GLMContext c = openCompat(&t, clear_alpha); \
    CHECK(c != NULL); \
    if (!c) \
        return

#define FEQ(a, b) (fabs((double)(a) - (double)(b)) < 1e-4)

// The plane is moved to eye space by the inverse model-view when it is set,
// and clips fixed-function geometry there
REAL_GPU_TEST(compat_coverage, clip_planes_are_kept_in_eye_space_and_clip_fixed_function)
{
    static const GLdouble keep_right[4] = { 1, 0, 0, 0 };
    MGLTestTarget t;
    unsigned char cut[4], kept[4];
    GLdouble eq[4] = { 9, 9, 9, 9 };
    GLint max = 0;
    OPEN(t, 0);

    glGetIntegerv(GL_MAX_CLIP_PLANES, &max);
    CHECK_MSG(max >= 8, "MAX_CLIP_PLANES %d", max);
    glGetClipPlane(GL_CLIP_PLANE0, eq);
    CHECK_MSG(eq[0] == 0 && eq[1] == 0 && eq[2] == 0 && eq[3] == 0, "initial plane %g %g %g %g", eq[0], eq[1], eq[2],
              eq[3]);
    CHECK(!glIsEnabled(GL_CLIP_PLANE0));

    // x >= 0 in object space under a shift of +0.5 is x >= 0.5 in eye space
    glTranslatef(0.5f, 0, 0);
    glClipPlane(GL_CLIP_PLANE0, keep_right);
    glLoadIdentity();
    glGetClipPlane(GL_CLIP_PLANE0, eq);
    CHECK_MSG(FEQ(eq[0], 1) && FEQ(eq[1], 0) && FEQ(eq[2], 0) && FEQ(eq[3], -0.5), "eye plane %g %g %g %g", eq[0],
              eq[1], eq[2], eq[3]);

    glEnable(GL_CLIP_PLANE0);
    glColor3f(0, 1, 0);
    glRectf(-1, -1, 1, 1);
    glDisable(GL_CLIP_PLANE0);

    pixel(&t, 20, 16, cut);
    pixel(&t, 28, 16, kept);
    CHECK_MSG(IS(cut, 0, 0, 0), "left of x = 0.5 %d %d %d", cut[0], cut[1], cut[2]);
    CHECK_MSG(IS(kept, 0, 255, 0), "right of x = 0.5 %d %d %d", kept[0], kept[1], kept[2]);

    glClipPlane(GL_CLIP_PLANE0 + (GLenum)max, keep_right);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);

    closeCompat(c, &t);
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

#define IS4(p, r, g, b, a) (IS(p, r, g, b) && NEAR((p)[3], a))
#define EXPECT4(p, r, g, b, a, what) \
    CHECK_MSG(IS4(p, r, g, b, a), "%s: %d %d %d %d, want %d %d %d %d", what, (p)[0], (p)[1], (p)[2], (p)[3], r, g, \
              b, a)

// Table 16.2
GPU_TEST(compat_coverage, decal_blends_rgba_by_texture_alpha_and_keeps_the_fragment_alpha)
{
    MGLTestTarget t;
    static const GLubyte green[3] = { 0, 255, 0 };
    unsigned char p[4];
    GLuint a, b;
    OPEN(t, 1);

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

// Table 16.3: ADD sums colour; alpha multiplies, except intensity which adds
REAL_GPU_TEST(compat_coverage, add_sums_colour_and_adds_alpha_only_for_intensity)
{
    MGLTestTarget t;
    static const GLubyte q = 64;
    unsigned char p[4];
    GLuint rgba, inten;
    OPEN(t, 1);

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

// Table 16.4 INTERPOLATE: Arg0 Arg2 + Arg1 (1 - Arg2)
GPU_TEST(compat_coverage, combine_interpolate_mixes_texture_and_primary_by_the_constant_alpha)
{
    MGLTestTarget t;
    static const GLfloat constant[4] = { 0, 0, 0, 0.25f };
    unsigned char p[4];
    GLuint tex;
    OPEN(t, 1);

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

// one unit is one pixel, origin bottom-left
static void pixelOrtho(void)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 32, 0, 32, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

static void texQuad(float x0, float y0, float x1, float y1, float z)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0);
    glVertex3f(x0, y0, z);
    glTexCoord2f(1, 0);
    glVertex3f(x1, y0, z);
    glTexCoord2f(1, 1);
    glVertex3f(x1, y1, z);
    glTexCoord2f(0, 1);
    glVertex3f(x0, y1, z);
    glEnd();
}

static void at(const unsigned char *px, const MGLTestTarget *t, int x, int y, unsigned char out[4])
{
    memset(out, 0, 4);
    if (px)
        mgl_pixel_at(px, t, x, y, out);
}

#define EXPECT(px, t, x, y, r, g, b, what) \
    do \
    { \
        unsigned char p_[4]; \
        at(px, t, x, y, p_); \
        CHECK_MSG(IS(p_, r, g, b), "%s at %d,%d: %d %d %d, want %d %d %d", what, x, y, p_[0], p_[1], p_[2], r, g, \
                  b); \
    } while (0)

// GL 4.6 compat 10.1.5, 10.1.7, 10.1.9, 10.1.10: polygons, fans, quad strips, quads
REAL_GPU_TEST(compat_coverage, indexed_quads_quad_strips_polygons_and_fans_fill_their_shapes)
{
    static const GLfloat pos[][2] = {
        // quads 0..7
        { 0, 0 }, { 8, 0 }, { 8, 8 }, { 0, 8 }, { 16, 0 }, { 24, 0 }, { 24, 8 }, { 16, 8 },
        // quad strip 8..13, bottom and top pairs
        { 0, 12 }, { 0, 20 }, { 8, 12 }, { 8, 20 }, { 16, 12 }, { 16, 20 },
        // polygon 14..18, a house shape
        { 20, 12 }, { 30, 12 }, { 30, 20 }, { 25, 24 }, { 20, 20 },
        // fan 19..24, centre then the rim
        { 8, 28 }, { 0, 24 }, { 16, 24 }, { 16, 32 }, { 0, 32 }, { 0, 24 },
    };
    static const GLushort quads[8] = { 4, 5, 6, 7, 0, 1, 2, 3 };
    static const GLubyte strip[6] = { 8, 9, 10, 11, 12, 13 };
    static const GLuint poly[5] = { 14, 15, 16, 17, 18 };
    static const GLushort fan[6] = { 19, 20, 21, 22, 23, 24 };
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t, 0);

    pixelOrtho();
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, pos);
    glColor4ub(255, 0, 0, 255);
    glDrawElements(GL_QUADS, 8, GL_UNSIGNED_SHORT, quads);
    glColor4ub(0, 255, 0, 255);
    glDrawElements(GL_QUAD_STRIP, 6, GL_UNSIGNED_BYTE, strip);
    glColor4ub(0, 0, 255, 255);
    glDrawElements(GL_POLYGON, 5, GL_UNSIGNED_INT, poly);
    glColor4ub(255, 255, 0, 255);
    glDrawElements(GL_TRIANGLE_FAN, 6, GL_UNSIGNED_SHORT, fan);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 4, 4, 255, 0, 0, "first quad");
    EXPECT(px, &t, 20, 4, 255, 0, 0, "second quad");
    EXPECT(px, &t, 12, 4, 0, 0, 0, "between quads");
    EXPECT(px, &t, 4, 16, 0, 255, 0, "first strip quad");
    EXPECT(px, &t, 12, 16, 0, 255, 0, "second strip quad");
    EXPECT(px, &t, 25, 16, 0, 0, 255, "polygon body");
    EXPECT(px, &t, 25, 22, 0, 0, 255, "polygon roof");
    EXPECT(px, &t, 21, 23, 0, 0, 0, "outside the roof");
    EXPECT(px, &t, 2, 30, 255, 255, 0, "fan top left");
    EXPECT(px, &t, 14, 26, 255, 255, 0, "fan bottom right");
    EXPECT(px, &t, 28, 28, 0, 0, 0, "empty corner");
    free(px);

    glDisableClientState(GL_VERTEX_ARRAY);
    closeCompat(c, &t);
}

// GL 4.6 compat 16.1, table 16.1: replace, then add, then modulate
GPU_TEST(compat_coverage, three_units_chain_replace_add_and_modulate)
{
    static const GLubyte t0[3] = { 128, 0, 0 };
    static const GLubyte t1[3] = { 0, 64, 0 };
    static const GLubyte t2[3] = { 128, 128, 128 };
    static const GLenum modes[3] = { GL_REPLACE, GL_ADD, GL_MODULATE };
    const GLubyte *data[3] = { t0, t1, t2 };
    GLuint tex[3];
    GLint units = 0;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t, 0);

    glGetIntegerv(GL_MAX_TEXTURE_UNITS, &units);
    if (units < 3)
    {
        closeCompat(c, &t);
        mgl_test_skip("fewer than 3 fixed-function texture units");
        return;
    }

    for (int u = 0; u < 3; u++)
    {
        glActiveTexture(GL_TEXTURE0 + u);
        tex[u] = tex2D(GL_RGB8, 1, 1, GL_RGB, data[u]);
        glEnable(GL_TEXTURE_2D);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, modes[u]);
    }
    glColor4ub(255, 255, 255, 255);
    glBegin(GL_QUADS);
    glMultiTexCoord2f(GL_TEXTURE0, 0.5f, 0.5f);
    glMultiTexCoord2f(GL_TEXTURE1, 0.5f, 0.5f);
    glMultiTexCoord2f(GL_TEXTURE2, 0.5f, 0.5f);
    glVertex2f(-1, -1);
    glVertex2f(1, -1);
    glVertex2f(1, 1);
    glVertex2f(-1, 1);
    glEnd();
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 16, 16, 64, 32, 0, "(unit0 + unit1) * unit2");
    free(px);

    for (int u = 2; u >= 0; u--)
    {
        glActiveTexture(GL_TEXTURE0 + u);
        glDisable(GL_TEXTURE_2D);
    }
    glDeleteTextures(3, tex);
    closeCompat(c, &t);
}

// GL 4.6 compat 17.4.2: colour and depth masks; 17.3.4 EQUAL on the same vertices
GPU_TEST(compat_coverage, depth_prepass_then_equal_additive_passes_with_masks)
{
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t, 0);

    pixelOrtho();
    glEnable(GL_DEPTH_TEST);

    // depth only: an occluder on the left, the surface everywhere
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glColor4ub(255, 255, 255, 255);
    texQuad(0, 0, 16, 32, 0.5f);
    texQuad(0, 0, 32, 32, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glDepthMask(GL_FALSE);
    glDepthFunc(GL_EQUAL);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glColor4ub(255, 0, 0, 255);
    texQuad(0, 0, 32, 32, 0);
    glColorMask(GL_FALSE, GL_TRUE, GL_FALSE, GL_TRUE);
    glColor4ub(255, 255, 255, 255);
    texQuad(0, 0, 32, 32, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 16, 0, 0, 0, "occluded part");
    EXPECT(px, &t, 24, 16, 255, 255, 0, "red pass plus green-only pass");
    free(px);

    // the passes left the depth alone: 0.375 hides behind 0.25 but not 0.5
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glColor4ub(0, 0, 255, 255);
    texQuad(0, 0, 32, 32, 0.25f);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 16, 0, 0, 0, "behind the occluder");
    EXPECT(px, &t, 24, 16, 0, 0, 255, "in front of the surface");
    free(px);

    glDisable(GL_DEPTH_TEST);
    closeCompat(c, &t);
}

#define CHECK_ERR(want, what) \
    do { GLenum _e = glGetError(); CHECK_MSG(_e == (want), "%s: error 0x%x, want 0x%x", what, _e, (want)); } while (0)

static GLint geti(GLenum pname)
{
    GLint v = -12345;

    glGetIntegerv(pname, &v);
    return v;
}

// compatibility 21.6
GPU_TEST(compat_coverage, attribute_stacks_overflow_and_underflow_at_their_depths)
{
    MGLTestTarget t;
    GLint max, cmax;
    OPEN(t, 1);

    max = geti(GL_MAX_ATTRIB_STACK_DEPTH);
    cmax = geti(GL_MAX_CLIENT_ATTRIB_STACK_DEPTH);
    CHECK_MSG(max >= 16 && max <= 1024, "GL_MAX_ATTRIB_STACK_DEPTH %d", max);
    CHECK_MSG(cmax >= 16 && cmax <= 1024, "GL_MAX_CLIENT_ATTRIB_STACK_DEPTH %d", cmax);
    CHECK_EQ_INT(geti(GL_ATTRIB_STACK_DEPTH), 0);

    for (GLint i = 0; i < max && i < 1024; i++)
        glPushAttrib(GL_ALL_ATTRIB_BITS);
    CHECK_ERR(GL_NO_ERROR, "filling the attribute stack");
    CHECK_EQ_INT(geti(GL_ATTRIB_STACK_DEPTH), max);
    glPushAttrib(GL_CURRENT_BIT);
    CHECK_ERR(GL_STACK_OVERFLOW, "glPushAttrib on a full stack");
    CHECK_EQ_INT(geti(GL_ATTRIB_STACK_DEPTH), max);
    for (GLint i = 0; i < max && i < 1024; i++)
        glPopAttrib();

    for (GLint i = 0; i < cmax && i < 1024; i++)
        glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);
    CHECK_EQ_INT(geti(GL_CLIENT_ATTRIB_STACK_DEPTH), cmax);
    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    CHECK_ERR(GL_STACK_OVERFLOW, "glPushClientAttrib on a full stack");
    for (GLint i = 0; i < cmax && i < 1024; i++)
        glPopClientAttrib();
    CHECK_EQ_INT(geti(GL_CLIENT_ATTRIB_STACK_DEPTH), 0);
    glPopClientAttrib();
    CHECK_ERR(GL_STACK_UNDERFLOW, "glPopClientAttrib on an empty stack");

    closeCompat(c, &t);
}

GPU_TEST(compat_coverage, color_buffer_bit_restores_blend_mask_clear_alpha_and_logic_op)
{
    MGLTestTarget t;
    GLfloat clear[4];
    GLboolean mask[4];
    OPEN(t, 1);

    glClearColor(0.25f, 0.5f, 0.75f, 1);
    glPushAttrib(GL_COLOR_BUFFER_BIT);
    glClearColor(1, 1, 1, 1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColorMask(GL_FALSE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_XOR);
    glDepthFunc(GL_GREATER);
    glPopAttrib();

    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    CHECK(clear[0] == 0.25f && clear[2] == 0.75f);
    CHECK(mask[0] == GL_TRUE);
    CHECK(!glIsEnabled(GL_BLEND) && !glIsEnabled(GL_ALPHA_TEST) && !glIsEnabled(GL_COLOR_LOGIC_OP));
    CHECK_EQ_INT(geti(GL_BLEND_SRC_RGB), GL_ONE);
    CHECK_EQ_INT(geti(GL_ALPHA_TEST_FUNC), GL_ALWAYS);
    CHECK_EQ_INT(geti(GL_LOGIC_OP_MODE), GL_COPY);
    // not in the group
    CHECK_EQ_INT(geti(GL_DEPTH_FUNC), GL_GREATER);
    CHECK_ERR(GL_NO_ERROR, "GL_COLOR_BUFFER_BIT");

    closeCompat(c, &t);
}

GPU_TEST(compat_coverage, enable_bit_restores_compatibility_enables_on_every_unit)
{
    static const GLenum caps[] = { GL_TEXTURE_2D, GL_TEXTURE_GEN_S, GL_LIGHT1, GL_CLIP_PLANE0, GL_LINE_STIPPLE,
                                   GL_AUTO_NORMAL, GL_MAP1_VERTEX_3, GL_FOG, GL_NORMALIZE, GL_POINT_SMOOTH,
                                   GL_COLOR_MATERIAL, GL_ALPHA_TEST };
    MGLTestTarget t;
    OPEN(t, 1);

    glPushAttrib(GL_ENABLE_BIT);
    for (int i = 0; i < (int)(sizeof caps / sizeof caps[0]); i++)
        glEnable(caps[i]);
    glActiveTexture(GL_TEXTURE1);
    glEnable(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE0);
    glShadeModel(GL_FLAT);
    glPopAttrib();

    for (int i = 0; i < (int)(sizeof caps / sizeof caps[0]); i++)
        CHECK_MSG(!glIsEnabled(caps[i]), "0x%x still on", caps[i]);
    glActiveTexture(GL_TEXTURE1);
    CHECK_MSG(!glIsEnabled(GL_TEXTURE_2D), "unit 1 GL_TEXTURE_2D still on");
    glActiveTexture(GL_TEXTURE0);
    CHECK_EQ_INT(geti(GL_SHADE_MODEL), GL_FLAT);
    CHECK_ERR(GL_NO_ERROR, "GL_ENABLE_BIT");

    closeCompat(c, &t);
}

GPU_TEST(compat_coverage, client_vertex_array_bit_restores_arrays_pointers_and_bindings)
{
    static const GLfloat verts[9] = { 0 };
    MGLTestTarget t;
    GLuint buf;
    void *p = (void *)1;
    OPEN(t, 1);

    glGenBuffers(1, &buf);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(3, GL_FLOAT, 12, verts);
    glEnableClientState(GL_NORMAL_ARRAY);
    glClientActiveTexture(GL_TEXTURE1);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPopClientAttrib();

    CHECK(!glIsEnabled(GL_VERTEX_ARRAY) && !glIsEnabled(GL_NORMAL_ARRAY));
    glGetPointerv(GL_VERTEX_ARRAY_POINTER, &p);
    CHECK(p == NULL);
    CHECK_EQ_INT(geti(GL_VERTEX_ARRAY_STRIDE), 0);
    CHECK_EQ_INT(geti(GL_CLIENT_ACTIVE_TEXTURE), GL_TEXTURE0);
    glClientActiveTexture(GL_TEXTURE1);
    CHECK_MSG(!glIsEnabled(GL_TEXTURE_COORD_ARRAY), "unit 1 texture coordinate array still on");
    glClientActiveTexture(GL_TEXTURE0);
    CHECK_EQ_INT(geti(GL_ARRAY_BUFFER_BINDING), 0);
    CHECK_EQ_INT(geti(GL_UNPACK_ALIGNMENT), 2);
    CHECK_ERR(GL_NO_ERROR, "GL_CLIENT_VERTEX_ARRAY_BIT");

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glDeleteBuffers(1, &buf);
    closeCompat(c, &t);
}

// compatibility 10.1 and 10.3.1: polygons and quad strips draw through a
// program from client memory on vertex array zero
REAL_GPU_TEST(compat_coverage, a_program_draws_polygons_and_quad_strips_from_client_memory)
{
    static const char *vs =
        "#version 330 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
    static const char *fs =
        "#version 330 core\n"
        "out vec4 color;\n"
        "void main() { color = vec4(1.0, 0.0, 1.0, 1.0); }\n";
    // bottom left as a five-sided polygon, bottom right as a quad strip
    static const GLfloat poly[10] = { -1, -1, 0, -1, 0, 0, -0.5f, 0, -1, 0 };
    static const GLfloat strip[8] = { 0, -1, 1, -1, 0, 0, 1, 0 };
    static const GLfloat top[8] = { -1, 0, 0, 0, 0, 1, -1, 1 };
    static const GLubyte idx[4] = { 0, 1, 2, 3 };
    MGLTestTarget t;
    unsigned char a[4], b[4], d[4], none[4];
    char log[512] = "";
    GLuint prog;
    OPEN(t, 1);

    prog = mgl_build_program(vs, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program: %s", log);
    if (prog)
    {
        glUseProgram(prog);
        CHECK_EQ_INT(geti(GL_VERTEX_ARRAY_BINDING), 0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, poly);
        glDrawArrays(GL_POLYGON, 0, 5);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, strip);
        glDrawArrays(GL_QUAD_STRIP, 0, 4);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, top);
        glDrawElements(GL_POLYGON, 4, GL_UNSIGNED_BYTE, idx);
        CHECK_ERR(GL_NO_ERROR, "drawing");

        pixel(&t, 4, 4, a);
        pixel(&t, 27, 4, b);
        pixel(&t, 4, 27, d);
        pixel(&t, 24, 24, none);
        CHECK_MSG(IS(a, 255, 0, 255), "GL_POLYGON %d %d %d", a[0], a[1], a[2]);
        CHECK_MSG(IS(b, 255, 0, 255), "GL_QUAD_STRIP %d %d %d", b[0], b[1], b[2]);
        CHECK_MSG(IS(d, 255, 0, 255), "indexed GL_POLYGON %d %d %d", d[0], d[1], d[2]);
        CHECK_MSG(IS(none, 0, 0, 0), "top right %d %d %d", none[0], none[1], none[2]);

        glDisableVertexAttribArray(0);
        glUseProgram(0);
        glDeleteProgram(prog);
    }

    closeCompat(c, &t);
}

#define VPT GL_VERTEX_PROGRAM_ARB
#define FPT GL_FRAGMENT_PROGRAM_ARB

// within 3 of each wanted value; a negative want is not checked
static bool near4(const unsigned char p[4], int r, int g, int b, int a)
{
    int want[4] = { r, g, b, a };

    for (int i = 0; i < 4; i++)
        if (want[i] >= 0 && abs(p[i] - want[i]) > 3)
            return false;
    return true;
}

#define PX "%d %d %d %d"
#define PV(p) (p)[0], (p)[1], (p)[2], (p)[3]

static void drawCentre(const MGLTestTarget *t, unsigned char out[4])
{
    glClear(GL_COLOR_BUFFER_BIT);
    quad();
    pixel(t, W / 2, H / 2, out);
}

// a new program bound on target with text loaded; *err gets the first GL error
static GLuint load(GLenum target, const char *text, GLenum *err)
{
    GLuint p = 0;
    GLenum e;

    mgl_drain_errors();
    glGenProgramsARB(1, &p);
    glBindProgramARB(target, p);
    glProgramStringARB(target, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(text), text);
    e = mgl_drain_errors();
    if (err)
        *err = e;
    return p;
}

static const char *errorString(void)
{
    const char *s = (const char *)glGetString(GL_PROGRAM_ERROR_STRING_ARB);
    return s ? s : "(null)";
}

// draws the viewport with the given programs (NULL leaves that stage to fixed
// function) and reads the centre
static void drawArb(const MGLTestTarget *t, const char *vp, const char *fp, unsigned char out[4])
{
    GLuint v = 0, f = 0;
    GLenum e;

    memset(out, 0, 4);
    if (vp)
    {
        v = load(VPT, vp, &e);
        CHECK_MSG(e == GL_NO_ERROR, "vertex program did not load: 0x%x %s", e, errorString());
        glEnable(VPT);
    }
    if (fp)
    {
        f = load(FPT, fp, &e);
        CHECK_MSG(e == GL_NO_ERROR, "fragment program did not load: 0x%x %s", e, errorString());
        glEnable(FPT);
    }

    drawCentre(t, out);

    glDisable(VPT);
    glDisable(FPT);
    glBindProgramARB(VPT, 0);
    glBindProgramARB(FPT, 0);
    if (v)
        glDeleteProgramsARB(1, &v);
    if (f)
        glDeleteProgramsARB(1, &f);
}

// ARB_fragment_program 3.11.5: ADD SUB MUL MAD ABS MIN FLR FRC DST
GPU_TEST(compat_coverage, arb_arithmetic_instructions)
{
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t, 0);
    static const char *A =
        "!!ARBfp1.0\n"
        "PARAM a = {0.25, 0.5, 0.75, 1.0};\n"
        "TEMP r;\n"
        "ADD r.x, a.x, a.y;\n"
        "SUB r.y, a.w, a.z;\n"
        "MUL r.z, a.y, a.z;\n"
        "MAD r.w, a.x, a.y, a.x;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *B =
        "!!ARBfp1.0\n"
        "PARAM n = {-0.25, 1.5, -0.5, 3.75};\n"
        "PARAM h = {0.5, 0.5, 0.5, 0.5};\n"
        "TEMP r, f;\n"
        "ABS r.x, n.x;\n"
        "MIN r.y, n, h;\n"
        "FLR f, n;\n"
        "ADD r.z, f.z, n.y;\n"
        "FRC f, n;\n"
        "MOV r.w, f.x;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *D =
        "!!ARBfp1.0\n"
        "PARAM a = {9.0, 4.0, 0.5, 9.0};\n"
        "PARAM b = {9.0, 0.125, 9.0, 0.75};\n"
        "DST result.color, a, b;\n"
        "END\n";

    drawArb(&t, NULL, A, p);
    CHECK_MSG(near4(p, 191, 64, 96, 96), "ADD SUB MUL MAD: " PX, PV(p));
    // FLR(-0.5) is -1 and FRC(-0.25) is 0.75
    drawArb(&t, NULL, B, p);
    CHECK_MSG(near4(p, 64, 128, 128, 191), "ABS MIN FLR FRC: " PX, PV(p));
    drawArb(&t, NULL, D, p);
    CHECK_MSG(near4(p, 255, 128, 128, 191), "DST: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

#endif /* MGL_NO_COMPAT_PROFILE */
