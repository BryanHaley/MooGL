/*
 * test_spec_compat_vertex.c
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
 * The compatibility profile's fixed-function vertex side, checked against the
 * GL 4.6 compatibility spec: current values and their conversions, Begin and
 * End, Rect, the old client arrays, the matrix stacks, normal transformation,
 * lighting, texture coordinate generation state, user clip planes and the
 * raster position.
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
extern void glColor3b(GLbyte r, GLbyte g, GLbyte b);
extern void glSecondaryColor3f(GLfloat r, GLfloat g, GLfloat b);
extern void glNormal3s(GLshort x, GLshort y, GLshort z);
extern void glNormal3b(GLbyte x, GLbyte y, GLbyte z);
extern void glTexCoord1f(GLfloat s);
extern void glTexCoord4f(GLfloat s, GLfloat t, GLfloat r, GLfloat q);
extern void glMultiTexCoord3f(GLenum unit, GLfloat s, GLfloat t, GLfloat r);
extern void glFogCoordf(GLfloat f);
extern void glRecti(GLint x1, GLint y1, GLint x2, GLint y2);
extern void glRectfv(const GLfloat *v1, const GLfloat *v2);
extern void glLoadMatrixd(const GLdouble *m);
extern void glLoadTransposeMatrixf(const GLfloat *m);
extern void glMultTransposeMatrixf(const GLfloat *m);
extern void glGetLightfv(GLenum light, GLenum pname, GLfloat *params);
extern void glGetMaterialfv(GLenum face, GLenum pname, GLfloat *params);
extern void glGetTexGenfv(GLenum coord, GLenum pname, GLfloat *params);
extern void glGetTexGeniv(GLenum coord, GLenum pname, GLint *params);
extern void glGetClipPlane(GLenum plane, GLdouble *equation);
extern void glWindowPos3f(GLfloat x, GLfloat y, GLfloat z);
extern void glFogCoordPointer(GLenum type, GLsizei stride, const void *ptr);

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
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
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

// lighting on with nothing but what the test adds: no ambient anywhere,
// white diffuse material, light 0 shining down -z
static void plainLighting(void)
{
    static const GLfloat black[4] = { 0, 0, 0, 1 };
    static const GLfloat white[4] = { 1, 1, 1, 1 };
    static const GLfloat dir[4] = { 0, 0, 1, 0 };

    glEnable(GL_LIGHTING);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, white);
    glLightfv(GL_LIGHT0, GL_POSITION, dir);
    glEnable(GL_LIGHT0);
}

#define NEAR(a, b) (abs((int)(a) - (int)(b)) <= 3)
#define IS(p, r, g, b) (NEAR((p)[0], r) && NEAR((p)[1], g) && NEAR((p)[2], b))
#define FEQ(a, b) (fabs((double)(a) - (double)(b)) < 1e-4)
#define VEC4(v, a, b, c, d) (FEQ((v)[0], a) && FEQ((v)[1], b) && FEQ((v)[2], c) && FEQ((v)[3], d))

#define OPEN(t) \
    GLMContext c = openCompat(&t); \
    CHECK(c != NULL); \
    if (!c) \
        return

// --- current values (compatibility 10.2) ------------------------------------

GPU_TEST(spec_compat_vertex, current_values_start_at_the_spec_defaults)
{
    MGLTestTarget t;
    GLfloat v[4];
    GLboolean edge = GL_FALSE;
    OPEN(t);

    // 10.2.4
    glGetFloatv(GL_CURRENT_COLOR, v);
    CHECK_MSG(VEC4(v, 1, 1, 1, 1), "colour %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetFloatv(GL_CURRENT_SECONDARY_COLOR, v);
    CHECK_MSG(VEC4(v, 0, 0, 0, 1), "secondary %g %g %g %g", v[0], v[1], v[2], v[3]);
    v[3] = 7;
    glGetFloatv(GL_CURRENT_NORMAL, v);
    CHECK_MSG(FEQ(v[0], 0) && FEQ(v[1], 0) && FEQ(v[2], 1), "normal %g %g %g", v[0], v[1], v[2]);
    glGetFloatv(GL_CURRENT_TEXTURE_COORDS, v);
    CHECK_MSG(VEC4(v, 0, 0, 0, 1), "texcoord 0 %g %g %g %g", v[0], v[1], v[2], v[3]);
    glActiveTexture(GL_TEXTURE1);
    glGetFloatv(GL_CURRENT_TEXTURE_COORDS, v);
    glActiveTexture(GL_TEXTURE0);
    CHECK_MSG(VEC4(v, 0, 0, 0, 1), "texcoord 1 %g %g %g %g", v[0], v[1], v[2], v[3]);
    v[0] = 5;
    glGetFloatv(GL_CURRENT_FOG_COORD, v);
    CHECK_MSG(FEQ(v[0], 0), "fog coord %g", v[0]);
    glGetBooleanv(GL_EDGE_FLAG, &edge);
    CHECK_EQ_INT(edge, GL_TRUE);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 10.2.2: three-value colours set alpha to 1, float colours are not clamped,
// unsigned bytes map 255 to 1
GPU_TEST(spec_compat_vertex, colour_commands_fill_alpha_and_convert_unsigned_values)
{
    MGLTestTarget t;
    GLfloat v[4];
    OPEN(t);

    glColor4f(0.1f, 0.2f, 0.3f, 0.4f);
    glColor3f(0.5f, 0.6f, 0.7f);
    glGetFloatv(GL_CURRENT_COLOR, v);
    CHECK_MSG(VEC4(v, 0.5, 0.6, 0.7, 1), "Color3f %g %g %g %g", v[0], v[1], v[2], v[3]);

    glColor4f(2, -1, 0.5f, 3);
    glGetFloatv(GL_CURRENT_COLOR, v);
    CHECK_MSG(VEC4(v, 2, -1, 0.5, 3), "out of range Color4f %g %g %g %g", v[0], v[1], v[2], v[3]);

    glColor4ub(255, 0, 51, 102);
    glGetFloatv(GL_CURRENT_COLOR, v);
    CHECK_MSG(VEC4(v, 1, 0, 0.2, 0.4), "Color4ub %g %g %g %g", v[0], v[1], v[2], v[3]);

    glSecondaryColor3f(0.25f, 0.5f, 0.75f);
    glGetFloatv(GL_CURRENT_SECONDARY_COLOR, v);
    CHECK_MSG(VEC4(v, 0.25, 0.5, 0.75, 1), "secondary %g %g %g %g", v[0], v[1], v[2], v[3]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// GL 4.2 and later convert signed normalized values as max(c / (2^(b-1) - 1), -1),
// so 0 stays exactly 0 (compatibility 2.3.5.1, used by 10.2.2 and 12.2)
GPU_TEST(spec_compat_vertex, signed_integer_colours_and_normals_keep_zero_exact)
{
    MGLTestTarget t;
    GLfloat v[4];
    OPEN(t);

    glColor3b(0, 127, -128);
    glGetFloatv(GL_CURRENT_COLOR, v);
    CHECK_MSG(VEC4(v, 0, 1, -1, 1), "Color3b(0, 127, -128) %g %g %g %g", v[0], v[1], v[2], v[3]);

    glNormal3s(0, -32767, 32767);
    glGetFloatv(GL_CURRENT_NORMAL, v);
    CHECK_MSG(FEQ(v[0], 0) && FEQ(v[1], -1) && FEQ(v[2], 1), "Normal3s %g %g %g", v[0], v[1], v[2]);

    glNormal3b(-127, 0, 64);
    glGetFloatv(GL_CURRENT_NORMAL, v);
    CHECK_MSG(FEQ(v[0], -1) && FEQ(v[1], 0) && FEQ(v[2], 64.0 / 127.0), "Normal3b %g %g %g", v[0], v[1], v[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 10.2.2: TexCoord is MultiTexCoord on unit 0, missing coordinates are 0 and q
// is 1; the current texture coordinates query follows the active texture
GPU_TEST(spec_compat_vertex, texture_and_fog_coordinates_fill_missing_components)
{
    MGLTestTarget t;
    GLfloat v[4];
    OPEN(t);

    glTexCoord4f(9, 9, 9, 9);
    glTexCoord1f(3);
    glGetFloatv(GL_CURRENT_TEXTURE_COORDS, v);
    CHECK_MSG(VEC4(v, 3, 0, 0, 1), "TexCoord1f %g %g %g %g", v[0], v[1], v[2], v[3]);

    glMultiTexCoord3f(GL_TEXTURE1, 4, 5, 6);
    glGetFloatv(GL_CURRENT_TEXTURE_COORDS, v);
    CHECK_MSG(VEC4(v, 3, 0, 0, 1), "unit 0 after setting unit 1 %g %g %g %g", v[0], v[1], v[2], v[3]);
    glActiveTexture(GL_TEXTURE1);
    glGetFloatv(GL_CURRENT_TEXTURE_COORDS, v);
    glActiveTexture(GL_TEXTURE0);
    CHECK_MSG(VEC4(v, 4, 5, 6, 1), "unit 1 %g %g %g %g", v[0], v[1], v[2], v[3]);

    glFogCoordf(2.5f);
    glGetFloatv(GL_CURRENT_FOG_COORD, v);
    CHECK_MSG(FEQ(v[0], 2.5), "fog coord %g", v[0]);

    // normals are not normalized when specified
    glNormal3f(1, 2, 3);
    glGetFloatv(GL_CURRENT_NORMAL, v);
    CHECK_MSG(FEQ(v[0], 1) && FEQ(v[1], 2) && FEQ(v[2], 3), "normal %g %g %g", v[0], v[1], v[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- Begin and End (compatibility 10.7) --------------------------------------

// 10.7.2: generic attribute 0 inside Begin/End is a vertex; 10.7.3: current
// values set inside the pair stay current after End
GPU_TEST(spec_compat_vertex, attribute_zero_makes_a_vertex_and_values_outlive_end)
{
    MGLTestTarget t;
    unsigned char in[4], out[4];
    GLfloat v[4];
    OPEN(t);

    pixelOrtho();
    glBegin(GL_TRIANGLES);
    glColor3f(1, 0, 0);
    glVertexAttrib2f(0, 0, 0);
    glVertexAttrib2f(0, 16, 0);
    glColor3f(0, 1, 0);
    glColor3f(1, 0, 0);
    glNormal3f(0, 1, 0);
    glVertexAttrib4f(0, 0, 32, 0, 1);
    glColor3f(0, 0, 1);
    glEnd();

    pixel(&t, 3, 8, in);
    pixel(&t, 28, 28, out);
    CHECK_MSG(IS(in, 255, 0, 0), "inside the triangle %d %d %d", in[0], in[1], in[2]);
    CHECK_MSG(IS(out, 0, 0, 0), "outside the triangle %d %d %d", out[0], out[1], out[2]);

    glGetFloatv(GL_CURRENT_COLOR, v);
    CHECK_MSG(VEC4(v, 0, 0, 1, 1), "colour after End %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetFloatv(GL_CURRENT_NORMAL, v);
    CHECK_MSG(FEQ(v[0], 0) && FEQ(v[1], 1) && FEQ(v[2], 0), "normal after End %g %g %g", v[0], v[1], v[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 10.7 and 10.7.5. glGetError is itself not allowed inside the pair, so each
// error is read after End.
GPU_TEST(spec_compat_vertex, begin_and_end_reject_bad_modes_nesting_and_other_commands)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 };
    MGLTestTarget t;
    OPEN(t);

    glBegin(0x000F);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);

    glEnd();
    CHECK_EQ_UINT(glGetError(), GL_INVALID_OPERATION);

    glBegin(GL_TRIANGLES);
    glBegin(GL_POINTS);
    glEnd();
    CHECK_MSG(glGetError() == GL_INVALID_OPERATION, "Begin inside Begin");

    // the commands the spec allows between Begin and End
    glBegin(GL_POINTS);
    glColor3f(1, 1, 1);
    glSecondaryColor3f(0, 0, 0);
    glNormal3f(0, 0, 1);
    glTexCoord2f(0, 0);
    glMultiTexCoord2f(GL_TEXTURE1, 0, 0);
    glFogCoordf(0);
    glEdgeFlag(GL_TRUE);
    glMaterialfv(GL_FRONT, GL_EMISSION, red);
    glVertexAttrib4f(1, 0, 0, 0, 1);
    glEnd();
    CHECK_MSG(glGetError() == GL_NO_ERROR, "allowed commands raised an error");

    glBegin(GL_POINTS);
    glLoadIdentity();
    glEnd();
    CHECK_MSG(glGetError() == GL_INVALID_OPERATION, "LoadIdentity inside Begin");

    glBegin(GL_POINTS);
    glRectf(0, 0, 1, 1);
    glEnd();
    CHECK_MSG(glGetError() == GL_INVALID_OPERATION, "Rect inside Begin");

    glBegin(GL_POINTS);
    glRasterPos2f(0, 0);
    glEnd();
    CHECK_MSG(glGetError() == GL_INVALID_OPERATION, "RasterPos inside Begin");

    glBegin(GL_POINTS);
    glEnable(GL_LIGHTING);
    glEnd();
    CHECK_MSG(glGetError() == GL_INVALID_OPERATION, "Enable inside Begin");
    CHECK_MSG(!glIsEnabled(GL_LIGHTING), "Enable inside Begin took effect");

    glBegin(GL_POINTS);
    glShadeModel(GL_FLAT);
    glEnd();
    CHECK_MSG(glGetError() == GL_INVALID_OPERATION, "ShadeModel inside Begin");
    mgl_drain_errors();

    closeCompat(c, &t);
}

// 10.8: Rect is a POLYGON through (x1,y1) (x2,y1) (x2,y2) (x1,y2), so swapped
// corners wind the other way and are culled as a back face
GPU_TEST(spec_compat_vertex, rect_winds_from_its_first_corner_to_its_second)
{
    static const GLfloat a[2] = { 32, 16 }, b[2] = { 16, 32 };
    MGLTestTarget t;
    unsigned char ccw[4], cw[4], cwv[4];
    OPEN(t);

    pixelOrtho();
    glEnable(GL_CULL_FACE);
    glColor3f(0, 1, 0);
    glRecti(0, 0, 16, 32);
    glRecti(32, 0, 16, 16);
    glRectfv(a, b);
    glDisable(GL_CULL_FACE);

    pixel(&t, 8, 16, ccw);
    pixel(&t, 24, 8, cw);
    pixel(&t, 24, 24, cwv);
    CHECK_MSG(IS(ccw, 0, 255, 0), "counter-clockwise rect %d %d %d", ccw[0], ccw[1], ccw[2]);
    CHECK_MSG(IS(cw, 0, 0, 0), "clockwise Recti was not culled %d %d %d", cw[0], cw[1], cw[2]);
    CHECK_MSG(IS(cwv, 0, 0, 0), "clockwise Rectfv was not culled %d %d %d", cwv[0], cwv[1], cwv[2]);

    // without culling the swapped corners still cover their area
    glRecti(32, 0, 16, 16);
    pixel(&t, 24, 8, cw);
    CHECK_MSG(IS(cw, 0, 255, 0), "clockwise rect without culling %d %d %d", cw[0], cw[1], cw[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 10.7.5 and 12.2.2: Material may change between the vertices of one Begin/End
GPU_TEST(spec_compat_vertex, material_changes_inside_begin_and_end_reach_the_next_vertices)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 };
    static const GLfloat green[4] = { 0, 1, 0, 1 };
    MGLTestTarget t;
    unsigned char left[4], right[4];
    OPEN(t);

    pixelOrtho();
    plainLighting();
    glDisable(GL_LIGHT0);

    glBegin(GL_TRIANGLES);
    glMaterialfv(GL_FRONT, GL_EMISSION, red);
    glVertex2f(0, 0); glVertex2f(14, 0); glVertex2f(0, 32);
    glMaterialfv(GL_FRONT, GL_EMISSION, green);
    glVertex2f(18, 0); glVertex2f(32, 0); glVertex2f(32, 32);
    glEnd();

    pixel(&t, 3, 8, left);
    pixel(&t, 29, 8, right);
    CHECK_MSG(IS(left, 255, 0, 0), "first triangle %d %d %d", left[0], left[1], left[2]);
    CHECK_MSG(IS(right, 0, 255, 0), "second triangle %d %d %d", right[0], right[1], right[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- client vertex arrays (compatibility 10.3.3, 10.7.4) ----------------------

// ArrayElement sends element i of each enabled array, as the matching
// Color/Vertex calls would, so it also changes the current colour
GPU_TEST(spec_compat_vertex, array_element_sends_each_enabled_array)
{
    static const GLfloat pos[4][2] = { { 0, 0 }, { 16, 0 }, { 0, 32 }, { 0, 0 } };
    static const GLubyte col[4][4] = { { 255, 0, 0, 255 }, { 255, 0, 0, 255 }, { 255, 0, 0, 255 }, { 0, 0, 255, 255 } };
    MGLTestTarget t;
    unsigned char in[4], out[4];
    GLfloat v[4];
    OPEN(t);

    pixelOrtho();
    glVertexPointer(2, GL_FLOAT, 0, pos);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, col);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);

    glBegin(GL_TRIANGLES);
    glArrayElement(0);
    glArrayElement(1);
    glArrayElement(2);
    glEnd();

    pixel(&t, 3, 8, in);
    pixel(&t, 28, 28, out);
    CHECK_MSG(IS(in, 255, 0, 0), "inside %d %d %d", in[0], in[1], in[2]);
    CHECK_MSG(IS(out, 0, 0, 0), "outside %d %d %d", out[0], out[1], out[2]);

    // with the vertex array off it is just a Color call
    glDisableClientState(GL_VERTEX_ARRAY);
    glArrayElement(3);
    glGetFloatv(GL_CURRENT_COLOR, v);
    CHECK_MSG(VEC4(v, 0, 0, 1, 1), "colour from element 3 %g %g %g %g", v[0], v[1], v[2], v[3]);

    glDisableClientState(GL_COLOR_ARRAY);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 10.6: initial array state; the queries read back what the pointer calls set
GPU_TEST(spec_compat_vertex, client_array_state_defaults_and_reads_back)
{
    static const GLshort data[16] = { 0 };
    MGLTestTarget t;
    GLint i = -1;
    void *p = (void *)1;
    OPEN(t);

    glGetIntegerv(GL_VERTEX_ARRAY_SIZE, &i);
    CHECK_EQ_INT(i, 4);
    glGetIntegerv(GL_VERTEX_ARRAY_TYPE, &i);
    CHECK_EQ_INT(i, GL_FLOAT);
    glGetIntegerv(GL_VERTEX_ARRAY_STRIDE, &i);
    CHECK_EQ_INT(i, 0);
    glGetIntegerv(GL_COLOR_ARRAY_SIZE, &i);
    CHECK_EQ_INT(i, 4);
    glGetIntegerv(GL_NORMAL_ARRAY_TYPE, &i);
    CHECK_EQ_INT(i, GL_FLOAT);
    glGetIntegerv(GL_TEXTURE_COORD_ARRAY_SIZE, &i);
    CHECK_EQ_INT(i, 4);
    glGetIntegerv(GL_CLIENT_ACTIVE_TEXTURE, &i);
    CHECK_EQ_INT(i, GL_TEXTURE0);
    glGetPointerv(GL_VERTEX_ARRAY_POINTER, &p);
    CHECK(p == NULL);
    CHECK(!glIsEnabled(GL_VERTEX_ARRAY));
    CHECK(!glIsEnabled(GL_COLOR_ARRAY));
    CHECK(!glIsEnabled(GL_NORMAL_ARRAY));
    CHECK(!glIsEnabled(GL_TEXTURE_COORD_ARRAY));
    CHECK(!glIsEnabled(GL_FOG_COORD_ARRAY));

    glVertexPointer(3, GL_SHORT, 12, data);
    glGetIntegerv(GL_VERTEX_ARRAY_SIZE, &i);
    CHECK_EQ_INT(i, 3);
    glGetIntegerv(GL_VERTEX_ARRAY_TYPE, &i);
    CHECK_EQ_INT(i, GL_SHORT);
    glGetIntegerv(GL_VERTEX_ARRAY_STRIDE, &i);
    CHECK_EQ_INT(i, 12);
    glGetPointerv(GL_VERTEX_ARRAY_POINTER, &p);
    CHECK(p == (void *)data);

    glEnableClientState(GL_VERTEX_ARRAY);
    CHECK(glIsEnabled(GL_VERTEX_ARRAY));
    glDisableClientState(GL_VERTEX_ARRAY);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 10.3.3: ClientActiveTexture picks the texture coordinate array that
// TexCoordPointer, the client state calls and the array queries use
GPU_TEST(spec_compat_vertex, client_active_texture_selects_the_texcoord_array)
{
    static const GLfloat data[8] = { 0 };
    MGLTestTarget t;
    GLint i = -1, max = 0;
    OPEN(t);

    glClientActiveTexture(GL_TEXTURE1);
    glTexCoordPointer(2, GL_FLOAT, 8, data);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    CHECK(glIsEnabled(GL_TEXTURE_COORD_ARRAY));
    glGetIntegerv(GL_TEXTURE_COORD_ARRAY_SIZE, &i);
    CHECK_EQ_INT(i, 2);

    glClientActiveTexture(GL_TEXTURE0);
    CHECK_MSG(!glIsEnabled(GL_TEXTURE_COORD_ARRAY), "unit 0's array came on with unit 1's");
    glGetIntegerv(GL_TEXTURE_COORD_ARRAY_SIZE, &i);
    CHECK_EQ_INT(i, 4);

    // the server-side active texture has nothing to do with it
    glActiveTexture(GL_TEXTURE1);
    CHECK(!glIsEnabled(GL_TEXTURE_COORD_ARRAY));
    glActiveTexture(GL_TEXTURE0);

    glGetIntegerv(GL_MAX_TEXTURE_COORDS, &max);
    glClientActiveTexture(GL_TEXTURE0 + (GLenum)max);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);
    glGetIntegerv(GL_CLIENT_ACTIVE_TEXTURE, &i);
    CHECK_EQ_INT(i, GL_TEXTURE0);

    glClientActiveTexture(GL_TEXTURE1);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glClientActiveTexture(GL_TEXTURE0);

    closeCompat(c, &t);
}

// 10.3.3 table 10.4 and the VertexAttribPointer errors it inherits
GPU_TEST(spec_compat_vertex, legacy_pointer_calls_reject_bad_sizes_types_and_strides)
{
    static const GLfloat data[16] = { 0 };
    MGLTestTarget t;
    GLuint vao = 0;
    OPEN(t);

    glVertexPointer(1, GL_FLOAT, 0, data);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "VertexPointer size 1");
    glVertexPointer(2, GL_FLOAT, -4, data);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "VertexPointer negative stride");
    glColorPointer(2, GL_FLOAT, 0, data);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "ColorPointer size 2");
    glNormalPointer(GL_UNSIGNED_BYTE, 0, data);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "NormalPointer unsigned byte");
    glTexCoordPointer(3, GL_UNSIGNED_INT_10F_11F_11F_REV, 0, data);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "TexCoordPointer 10F_11F_11F");
    glFogCoordPointer(GL_INT, 0, data);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "FogCoordPointer int");
    glInterleavedArrays(GL_V2F, -1, data);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "InterleavedArrays negative stride");
    glInterleavedArrays(GL_RGBA, 0, data);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "InterleavedArrays unknown format");

    // client memory is for vertex array object zero only (10.3.2)
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexPointer(2, GL_FLOAT, 0, data);
    CHECK_MSG(glGetError() == GL_INVALID_OPERATION, "client pointer on a named vertex array object");
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    mgl_drain_errors();

    closeCompat(c, &t);
}

// Table 10.4: vertex coordinates are cast, normals are normalized
GPU_TEST(spec_compat_vertex, short_positions_are_cast_and_byte_normals_are_normalized)
{
    static const GLshort pos[4][2] = { { 0, 0 }, { 32, 0 }, { 32, 32 }, { 0, 32 } };
    static const GLbyte nrm[4][3] = { { 0, 0, 64 }, { 0, 0, 64 }, { 0, 0, 64 }, { 0, 0, 64 } };
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t);

    pixelOrtho();
    plainLighting();
    glVertexPointer(2, GL_SHORT, 0, pos);
    glNormalPointer(GL_BYTE, 0, nrm);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glDrawArrays(GL_QUADS, 0, 4);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);

    // n.L = 64 / 127
    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 128, 128, 128), "lit by a byte normal %d %d %d, want 128", p[0], p[1], p[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Table 10.4: colour arrays may use the BGRA component order
GPU_TEST(spec_compat_vertex, bgra_colour_arrays_read_blue_first)
{
    static const GLfloat pos[4][2] = { { 0, 0 }, { 32, 0 }, { 32, 32 }, { 0, 32 } };
    static const GLubyte bgra[4][4] = { { 0, 0, 255, 255 }, { 0, 0, 255, 255 }, { 0, 0, 255, 255 }, { 0, 0, 255, 255 } };
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t);

    pixelOrtho();
    glVertexPointer(2, GL_FLOAT, 0, pos);
    glColorPointer(GL_BGRA, GL_UNSIGNED_BYTE, 0, bgra);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glDrawArrays(GL_QUADS, 0, 4);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);

    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 255, 0, 0), "BGRA colour array %d %d %d, want red", p[0], p[1], p[2]);
    mgl_drain_errors();

    closeCompat(c, &t);
}

// --- matrices (compatibility 12.1.1) -----------------------------------------

static bool isIdentity(const GLfloat *m)
{
    for (int i = 0; i < 16; i++)
        if (!FEQ(m[i], (i % 5) == 0 ? 1.0 : 0.0))
            return false;
    return true;
}

GPU_TEST(spec_compat_vertex, matrix_state_starts_as_identity_stacks_of_one)
{
    MGLTestTarget t;
    GLfloat m[16];
    GLint i = 0;
    OPEN(t);

    glGetIntegerv(GL_MATRIX_MODE, &i);
    CHECK_EQ_INT(i, GL_MODELVIEW);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK(isIdentity(m));
    glGetFloatv(GL_PROJECTION_MATRIX, m);
    CHECK(isIdentity(m));
    glGetFloatv(GL_TEXTURE_MATRIX, m);
    CHECK(isIdentity(m));
    glGetIntegerv(GL_MODELVIEW_STACK_DEPTH, &i);
    CHECK_EQ_INT(i, 1);
    glGetIntegerv(GL_PROJECTION_STACK_DEPTH, &i);
    CHECK_EQ_INT(i, 1);
    glGetIntegerv(GL_TEXTURE_STACK_DEPTH, &i);
    CHECK_EQ_INT(i, 1);
    glGetIntegerv(GL_MAX_MODELVIEW_STACK_DEPTH, &i);
    CHECK_MSG(i >= 32, "MAX_MODELVIEW_STACK_DEPTH %d", i);
    glGetIntegerv(GL_MAX_PROJECTION_STACK_DEPTH, &i);
    CHECK_MSG(i >= 2, "MAX_PROJECTION_STACK_DEPTH %d", i);
    glGetIntegerv(GL_MAX_TEXTURE_STACK_DEPTH, &i);
    CHECK_MSG(i >= 2, "MAX_TEXTURE_STACK_DEPTH %d", i);

    glMatrixMode(GL_COLOR_INDEX);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);
    glGetIntegerv(GL_MATRIX_MODE, &i);
    CHECK_EQ_INT(i, GL_MODELVIEW);

    closeCompat(c, &t);
}

// LoadMatrix is column-major, MultMatrix multiplies on the right (C' = C M),
// and the transpose forms take and give row-major matrices
GPU_TEST(spec_compat_vertex, matrix_loads_are_column_major_and_multiply_on_the_right)
{
    static const GLfloat translate[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 6, 7, 1 };
    static const GLfloat translate_rows[16] = { 1, 0, 0, 5, 0, 1, 0, 6, 0, 0, 1, 7, 0, 0, 0, 1 };
    static const GLfloat scale[16] = { 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1 };
    static const GLdouble translate_d[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 6, 7, 1 };
    MGLTestTarget t;
    GLfloat m[16];
    OPEN(t);

    glLoadMatrixf(translate);
    glMultMatrixf(scale);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[0], 2) && FEQ(m[12], 5) && FEQ(m[13], 6) && FEQ(m[15], 1),
              "T * S gave m0 %g m12 %g m13 %g", m[0], m[12], m[13]);

    glLoadTransposeMatrixf(translate_rows);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[12], 5) && FEQ(m[13], 6) && FEQ(m[14], 7) && FEQ(m[3], 0), "LoadTransposeMatrix m12 %g m3 %g",
              m[12], m[3]);

    glLoadIdentity();
    glMultMatrixf(scale);
    glMultTransposeMatrixf(translate_rows);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[0], 2) && FEQ(m[12], 10) && FEQ(m[14], 14), "S * T gave m0 %g m12 %g", m[0], m[12]);

    glLoadMatrixd(translate_d);
    glGetFloatv(GL_TRANSPOSE_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[3], 5) && FEQ(m[7], 6) && FEQ(m[11], 7) && FEQ(m[12], 0), "transposed query m3 %g m12 %g", m[3],
              m[12]);

    // the other stacks are untouched
    glGetFloatv(GL_PROJECTION_MATRIX, m);
    CHECK(isIdentity(m));
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 12.1.1: Rotate is counter-clockwise about a normalized axis; Frustum and
// Ortho build the matrices in the spec
GPU_TEST(spec_compat_vertex, rotate_frustum_and_ortho_build_the_spec_matrices)
{
    MGLTestTarget t;
    GLfloat m[16];
    OPEN(t);

    glRotatef(90, 0, 0, 2);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[0], 0) && FEQ(m[1], 1) && FEQ(m[4], -1) && FEQ(m[5], 0) && FEQ(m[10], 1),
              "Rotate(90, z) m0 %g m1 %g m4 %g m5 %g", m[0], m[1], m[4], m[5]);

    glLoadIdentity();
    glRotatef(90, 1, 0, 0);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[5], 0) && FEQ(m[6], 1) && FEQ(m[9], -1), "Rotate(90, x) m6 %g m9 %g", m[6], m[9]);

    glLoadIdentity();
    glFrustum(-1, 1, -2, 2, 1, 3);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[0], 1) && FEQ(m[5], 0.5) && FEQ(m[8], 0) && FEQ(m[10], -2) && FEQ(m[11], -1) &&
              FEQ(m[14], -3) && FEQ(m[15], 0),
              "Frustum m0 %g m5 %g m10 %g m11 %g m14 %g m15 %g", m[0], m[5], m[10], m[11], m[14], m[15]);

    glLoadIdentity();
    glFrustum(0, 2, 0, 1, 1, 3);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[8], 1) && FEQ(m[9], 1), "off-centre Frustum m8 %g m9 %g", m[8], m[9]);

    glLoadIdentity();
    glOrtho(0, 4, 0, 2, -1, 3);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[0], 0.5) && FEQ(m[5], 1) && FEQ(m[10], -0.5) && FEQ(m[12], -1) && FEQ(m[13], -1) &&
              FEQ(m[14], -0.5) && FEQ(m[15], 1),
              "Ortho m0 %g m5 %g m10 %g m12 %g m13 %g m14 %g", m[0], m[5], m[10], m[12], m[13], m[14]);
    glLoadIdentity();
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_vertex, frustum_and_ortho_reject_degenerate_volumes)
{
    MGLTestTarget t;
    GLfloat m[16];
    OPEN(t);

    glFrustum(-1, 1, -1, 1, 0, 10);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "Frustum near 0");
    glFrustum(-1, 1, -1, 1, 1, -10);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "Frustum far negative");
    glFrustum(1, 1, -1, 1, 1, 10);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "Frustum left == right");
    glFrustum(-1, 1, -1, 1, 2, 2);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "Frustum near == far");
    glOrtho(-1, 1, 3, 3, -1, 1);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "Ortho bottom == top");
    glOrtho(-1, 1, -1, 1, 4, 4);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "Ortho near == far");

    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(isIdentity(m), "a rejected call changed the matrix");

    closeCompat(c, &t);
}

// 12.1.1: pushing a full stack or popping the last entry is an error that
// leaves the stack alone; each texture unit has its own stack
GPU_TEST(spec_compat_vertex, matrix_stacks_overflow_and_underflow)
{
    MGLTestTarget t;
    GLfloat m[16];
    GLint max = 0, depth = 0;
    OPEN(t);

    glGetIntegerv(GL_MAX_MODELVIEW_STACK_DEPTH, &max);
    for (int i = 1; i < max; i++)
        glPushMatrix();
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    glTranslatef(3, 0, 0);
    glPushMatrix();
    CHECK_EQ_UINT(glGetError(), GL_STACK_OVERFLOW);
    glGetIntegerv(GL_MODELVIEW_STACK_DEPTH, &depth);
    CHECK_EQ_INT(depth, max);
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK_MSG(FEQ(m[12], 3), "the top matrix after an overflow %g", m[12]);
    for (int i = 1; i < max; i++)
        glPopMatrix();
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK(isIdentity(m));

    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    CHECK_EQ_UINT(glGetError(), GL_STACK_UNDERFLOW);
    glGetIntegerv(GL_PROJECTION_STACK_DEPTH, &depth);
    CHECK_EQ_INT(depth, 1);

    glMatrixMode(GL_TEXTURE);
    glActiveTexture(GL_TEXTURE1);
    glPushMatrix();
    glScalef(2, 2, 2);
    glGetIntegerv(GL_TEXTURE_STACK_DEPTH, &depth);
    CHECK_EQ_INT(depth, 2);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_STACK_DEPTH, &depth);
    CHECK_EQ_INT(depth, 1);
    glGetFloatv(GL_TEXTURE_MATRIX, m);
    CHECK_MSG(isIdentity(m), "unit 0's texture matrix changed with unit 1's");
    glActiveTexture(GL_TEXTURE1);
    glPopMatrix();
    glActiveTexture(GL_TEXTURE0);
    glMatrixMode(GL_MODELVIEW);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- normals (compatibility 12.1.2, 12.2.2) -----------------------------------

// Normals go through the inverse model-view; light positions and spot
// directions through the model-view in effect when they are set
GPU_TEST(spec_compat_vertex, normals_and_light_positions_go_to_eye_space)
{
    static const GLfloat dir[4] = { 0, 0, 1, 0 };
    static const GLfloat down[3] = { 0, 0, -1 };
    MGLTestTarget t;
    unsigned char p[4];
    GLfloat v[4];
    OPEN(t);

    plainLighting();

    // a normal on +z turned 60 degrees away from the light
    glRotatef(60, 0, 1, 0);
    glNormal3f(0, 0, 1);
    glRectf(-1, -1, 1, 1);
    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 128, 128, 128), "rotated normal %d %d %d, want 128", p[0], p[1], p[2]);

    // the light set under the same rotation, the surface drawn without it
    glLightfv(GL_LIGHT0, GL_POSITION, dir);
    glLightfv(GL_LIGHT0, GL_SPOT_DIRECTION, down);
    glLoadIdentity();
    glClear(GL_COLOR_BUFFER_BIT);
    glRectf(-1, -1, 1, 1);
    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 128, 128, 128), "rotated light %d %d %d, want 128", p[0], p[1], p[2]);

    glGetLightfv(GL_LIGHT0, GL_POSITION, v);
    CHECK_MSG(VEC4(v, sin(M_PI / 3), 0, 0.5, 0), "eye-space position %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetLightfv(GL_LIGHT0, GL_SPOT_DIRECTION, v);
    CHECK_MSG(FEQ(v[0], -sin(M_PI / 3)) && FEQ(v[1], 0) && FEQ(v[2], -0.5), "eye-space spot direction %g %g %g", v[0],
              v[1], v[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 12.1.2: a uniform scale of 2 halves the transformed normal unless
// RESCALE_NORMAL or NORMALIZE is on
GPU_TEST(spec_compat_vertex, rescale_normal_and_normalize_undo_a_uniform_scale)
{
    MGLTestTarget t;
    unsigned char plain[4], rescaled[4], normalized[4];
    GLboolean on = GL_TRUE;
    OPEN(t);

    glGetBooleanv(GL_RESCALE_NORMAL, &on);
    CHECK_EQ_INT(on, GL_FALSE);
    glGetBooleanv(GL_NORMALIZE, &on);
    CHECK_EQ_INT(on, GL_FALSE);

    plainLighting();
    glScalef(2, 2, 2);
    glNormal3f(0, 0, 1);

    glRectf(-0.5f, -0.5f, 0.5f, 0.5f);
    pixel(&t, 16, 16, plain);

    glEnable(GL_RESCALE_NORMAL);
    glRectf(-0.5f, -0.5f, 0.5f, 0.5f);
    pixel(&t, 16, 16, rescaled);
    glDisable(GL_RESCALE_NORMAL);

    glEnable(GL_NORMALIZE);
    glRectf(-0.5f, -0.5f, 0.5f, 0.5f);
    pixel(&t, 16, 16, normalized);
    glDisable(GL_NORMALIZE);

    CHECK_MSG(IS(plain, 128, 128, 128), "scaled normal %d %d %d, want 128", plain[0], plain[1], plain[2]);
    CHECK_MSG(IS(rescaled, 255, 255, 255), "RESCALE_NORMAL %d %d %d", rescaled[0], rescaled[1], rescaled[2]);
    CHECK_MSG(IS(normalized, 255, 255, 255), "NORMALIZE %d %d %d", normalized[0], normalized[1], normalized[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- lighting (compatibility 12.2) --------------------------------------------

// Table 12.1 and 12.2.5
GPU_TEST(spec_compat_vertex, lighting_state_starts_at_the_table_defaults)
{
    MGLTestTarget t;
    GLfloat v[4];
    GLint i = 0;
    OPEN(t);

    glGetLightfv(GL_LIGHT0, GL_DIFFUSE, v);
    CHECK(VEC4(v, 1, 1, 1, 1));
    glGetLightfv(GL_LIGHT0, GL_SPECULAR, v);
    CHECK(VEC4(v, 1, 1, 1, 1));
    glGetLightfv(GL_LIGHT1, GL_DIFFUSE, v);
    CHECK(VEC4(v, 0, 0, 0, 1));
    glGetLightfv(GL_LIGHT1, GL_SPECULAR, v);
    CHECK(VEC4(v, 0, 0, 0, 1));
    glGetLightfv(GL_LIGHT1, GL_AMBIENT, v);
    CHECK(VEC4(v, 0, 0, 0, 1));
    glGetLightfv(GL_LIGHT1, GL_POSITION, v);
    CHECK_MSG(VEC4(v, 0, 0, 1, 0), "position %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetLightfv(GL_LIGHT1, GL_SPOT_DIRECTION, v);
    CHECK(FEQ(v[0], 0) && FEQ(v[1], 0) && FEQ(v[2], -1));
    glGetLightfv(GL_LIGHT1, GL_SPOT_CUTOFF, v);
    CHECK(FEQ(v[0], 180));
    glGetLightfv(GL_LIGHT1, GL_SPOT_EXPONENT, v);
    CHECK(FEQ(v[0], 0));
    glGetLightfv(GL_LIGHT1, GL_CONSTANT_ATTENUATION, v);
    CHECK(FEQ(v[0], 1));
    glGetLightfv(GL_LIGHT1, GL_LINEAR_ATTENUATION, v);
    CHECK(FEQ(v[0], 0));
    glGetLightfv(GL_LIGHT1, GL_QUADRATIC_ATTENUATION, v);
    CHECK(FEQ(v[0], 0));

    glGetMaterialfv(GL_FRONT, GL_AMBIENT, v);
    CHECK(VEC4(v, 0.2, 0.2, 0.2, 1));
    glGetMaterialfv(GL_BACK, GL_DIFFUSE, v);
    CHECK(VEC4(v, 0.8, 0.8, 0.8, 1));
    glGetMaterialfv(GL_FRONT, GL_SPECULAR, v);
    CHECK(VEC4(v, 0, 0, 0, 1));
    glGetMaterialfv(GL_FRONT, GL_EMISSION, v);
    CHECK(VEC4(v, 0, 0, 0, 1));
    glGetMaterialfv(GL_FRONT, GL_SHININESS, v);
    CHECK(FEQ(v[0], 0));

    glGetFloatv(GL_LIGHT_MODEL_AMBIENT, v);
    CHECK(VEC4(v, 0.2, 0.2, 0.2, 1));
    glGetIntegerv(GL_LIGHT_MODEL_LOCAL_VIEWER, &i);
    CHECK_EQ_INT(i, GL_FALSE);
    glGetIntegerv(GL_LIGHT_MODEL_TWO_SIDE, &i);
    CHECK_EQ_INT(i, GL_FALSE);
    glGetIntegerv(GL_LIGHT_MODEL_COLOR_CONTROL, &i);
    CHECK_EQ_INT(i, GL_SINGLE_COLOR);
    glGetIntegerv(GL_COLOR_MATERIAL_FACE, &i);
    CHECK_EQ_INT(i, GL_FRONT_AND_BACK);
    glGetIntegerv(GL_COLOR_MATERIAL_PARAMETER, &i);
    CHECK_EQ_INT(i, GL_AMBIENT_AND_DIFFUSE);
    glGetIntegerv(GL_SHADE_MODEL, &i);
    CHECK_EQ_INT(i, GL_SMOOTH);
    glGetIntegerv(GL_MAX_LIGHTS, &i);
    CHECK_MSG(i >= 8, "MAX_LIGHTS %d", i);
    CHECK(!glIsEnabled(GL_LIGHTING));
    CHECK(!glIsEnabled(GL_LIGHT0));
    CHECK(!glIsEnabled(GL_COLOR_MATERIAL));
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 12.2.2 errors, and 13.6 for ShadeModel
GPU_TEST(spec_compat_vertex, lighting_calls_reject_bad_names_and_out_of_range_values)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 };
    MGLTestTarget t;
    GLfloat v[4];
    GLint max = 0;
    OPEN(t);

    glGetIntegerv(GL_MAX_LIGHTS, &max);
    glLightfv(GL_LIGHT0 + (GLenum)max, GL_DIFFUSE, red);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "light past MAX_LIGHTS");
    glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 95);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "spot cutoff 95");
    glLightf(GL_LIGHT0, GL_SPOT_EXPONENT, 129);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "spot exponent 129");
    glLightf(GL_LIGHT0, GL_LINEAR_ATTENUATION, -1);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "negative attenuation");
    glLightf(GL_LIGHT0, GL_POSITION, 1);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "scalar Light with POSITION");
    glMaterialf(GL_FRONT, GL_SHININESS, 129);
    CHECK_MSG(glGetError() == GL_INVALID_VALUE, "shininess 129");
    glMaterialf(GL_FRONT, GL_DIFFUSE, 1);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "scalar Material with DIFFUSE");
    glMaterialfv(GL_LEFT, GL_DIFFUSE, red);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "Material face LEFT");
    glLightModeli(GL_LIGHT_MODEL_COLOR_CONTROL, GL_FRONT);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "bad colour control");
    glColorMaterial(GL_FRONT, GL_SHININESS);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "ColorMaterial SHININESS");
    glShadeModel(GL_LINE);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "ShadeModel LINE");

    glGetLightfv(GL_LIGHT0, GL_SPOT_CUTOFF, v);
    CHECK_MSG(FEQ(v[0], 180), "cutoff after a rejected call %g", v[0]);
    glGetMaterialfv(GL_FRONT, GL_DIFFUSE, v);
    CHECK_MSG(VEC4(v, 0.8, 0.8, 0.8, 1), "diffuse after rejected calls %g %g %g", v[0], v[1], v[2]);

    closeCompat(c, &t);
}

// 12.2.1: with two-sided lighting a back face uses the back material and -n
GPU_TEST(spec_compat_vertex, two_sided_lighting_lights_back_faces_with_the_back_material)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 };
    static const GLfloat green[4] = { 0, 1, 0, 1 };
    MGLTestTarget t;
    unsigned char front[4], back_one[4], back_two[4];
    OPEN(t);

    plainLighting();
    glMaterialfv(GL_FRONT, GL_DIFFUSE, red);
    glMaterialfv(GL_BACK, GL_DIFFUSE, green);

    // left counter-clockwise and facing the light, right clockwise facing away
    glNormal3f(0, 0, 1);
    glRectf(-1, -1, 0, 1);
    glNormal3f(0, 0, -1);
    glRectf(1, -1, 0, 1);
    pixel(&t, 8, 16, front);
    pixel(&t, 24, 16, back_one);

    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    glRectf(1, -1, 0, 1);
    pixel(&t, 24, 16, back_two);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_FALSE);

    CHECK_MSG(IS(front, 255, 0, 0), "front face %d %d %d", front[0], front[1], front[2]);
    CHECK_MSG(IS(back_one, 0, 0, 0), "back face, one-sided %d %d %d", back_one[0], back_one[1], back_one[2]);
    CHECK_MSG(IS(back_two, 0, 255, 0), "back face, two-sided %d %d %d", back_two[0], back_two[1], back_two[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 12.2.1: SEPARATE_SPECULAR_COLOR moves the specular term to the secondary
// colour, which is added after texturing
GPU_TEST(spec_compat_vertex, separate_specular_survives_a_black_modulating_texture)
{
    static const GLfloat black[4] = { 0, 0, 0, 1 };
    static const GLfloat white[4] = { 1, 1, 1, 1 };
    static const GLubyte texel[4] = { 0, 0, 0, 255 };
    MGLTestTarget t;
    unsigned char single[4], separate[4];
    GLuint tex;
    OPEN(t);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);

    plainLighting();
    glMaterialfv(GL_FRONT, GL_DIFFUSE, black);
    glMaterialfv(GL_FRONT, GL_SPECULAR, white);
    glNormal3f(0, 0, 1);

    glRectf(-1, -1, 0, 1);
    glLightModeli(GL_LIGHT_MODEL_COLOR_CONTROL, GL_SEPARATE_SPECULAR_COLOR);
    glRectf(0, -1, 1, 1);
    glLightModeli(GL_LIGHT_MODEL_COLOR_CONTROL, GL_SINGLE_COLOR);

    pixel(&t, 8, 16, single);
    pixel(&t, 24, 16, separate);
    CHECK_MSG(IS(single, 0, 0, 0), "single colour %d %d %d", single[0], single[1], single[2]);
    CHECK_MSG(IS(separate, 255, 255, 255), "separate specular %d %d %d", separate[0], separate[1], separate[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDisable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// 12.2.1 equation 12.3: a local viewer uses the direction to the eye for the
// half vector instead of (0, 0, 1)
GPU_TEST(spec_compat_vertex, local_viewer_changes_the_half_vector)
{
    static const GLfloat black[4] = { 0, 0, 0, 1 };
    static const GLfloat white[4] = { 1, 1, 1, 1 };
    MGLTestTarget t;
    unsigned char far_eye[4], near_eye[4];
    OPEN(t);

    plainLighting();
    glMaterialfv(GL_FRONT, GL_DIFFUSE, black);
    glMaterialfv(GL_FRONT, GL_SPECULAR, white);
    glMaterialf(GL_FRONT, GL_SHININESS, 128);
    glNormal3f(0, 0, 1);

    // every vertex sits off to the side of the eye at z = 0
    glRectf(0.5f, -1, 1, 0);
    glLightModeli(GL_LIGHT_MODEL_LOCAL_VIEWER, GL_TRUE);
    glRectf(0.5f, 0, 1, 1);
    glLightModeli(GL_LIGHT_MODEL_LOCAL_VIEWER, GL_FALSE);

    pixel(&t, 28, 8, far_eye);
    pixel(&t, 28, 24, near_eye);
    CHECK_MSG(IS(far_eye, 255, 255, 255), "infinite viewer %d %d %d", far_eye[0], far_eye[1], far_eye[2]);
    CHECK_MSG(IS(near_eye, 0, 0, 0), "local viewer %d %d %d", near_eye[0], near_eye[1], near_eye[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 12.2.1 equation 12.4: attenuation applies to positional lights only
GPU_TEST(spec_compat_vertex, attenuation_dims_positional_lights_only)
{
    static const GLfloat point[4] = { 0, 0, 2, 1 };
    static const GLfloat dir[4] = { 0, 0, 1, 0 };
    MGLTestTarget t;
    unsigned char positional[4], directional[4];
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glOrtho(-0.05, 0.05, -0.05, 0.05, -1, 1);
    glMatrixMode(GL_MODELVIEW);

    plainLighting();
    glLightf(GL_LIGHT0, GL_CONSTANT_ATTENUATION, 0);
    glLightf(GL_LIGHT0, GL_QUADRATIC_ATTENUATION, 1);
    glNormal3f(0, 0, 1);

    // distance 2: 1 / 2^2
    glLightfv(GL_LIGHT0, GL_POSITION, point);
    glRectf(-0.05f, -0.05f, 0, 0.05f);
    glLightfv(GL_LIGHT0, GL_POSITION, dir);
    glRectf(0, -0.05f, 0.05f, 0.05f);

    pixel(&t, 8, 16, positional);
    pixel(&t, 24, 16, directional);
    CHECK_MSG(IS(positional, 64, 64, 64), "positional %d %d %d, want 64", positional[0], positional[1],
              positional[2]);
    CHECK_MSG(IS(directional, 255, 255, 255), "directional %d %d %d", directional[0], directional[1], directional[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 12.2.1: enabled lights add up, a disabled one adds nothing, and the lit
// alpha is the diffuse material's alpha
GPU_TEST(spec_compat_vertex, lights_add_up_and_lit_alpha_is_the_diffuse_alpha)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 };
    static const GLfloat green[4] = { 0, 1, 0, 1 };
    static const GLfloat quarter[4] = { 1, 1, 1, 0.25f };
    MGLTestTarget t;
    unsigned char both[4], one[4];
    OPEN(t);

    plainLighting();
    glLightfv(GL_LIGHT0, GL_DIFFUSE, red);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, green);
    glEnable(GL_LIGHT1);
    glMaterialfv(GL_FRONT, GL_DIFFUSE, quarter);
    glNormal3f(0, 0, 1);

    glRectf(-1, -1, 0, 1);
    glDisable(GL_LIGHT1);
    glRectf(0, -1, 1, 1);

    pixel(&t, 8, 16, both);
    pixel(&t, 24, 16, one);
    CHECK_MSG(IS(both, 255, 255, 0) && NEAR(both[3], 64), "two lights %d %d %d %d", both[0], both[1], both[2],
              both[3]);
    CHECK_MSG(IS(one, 255, 0, 0) && NEAR(one[3], 64), "light 1 off %d %d %d %d", one[0], one[1], one[2], one[3]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// 12.2.3: COLOR_MATERIAL writes the current colour into the material, and the
// written value stays after it is turned off
GPU_TEST(spec_compat_vertex, color_material_writes_the_current_colour_into_the_material)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 };
    MGLTestTarget t;
    unsigned char p[4];
    GLfloat v[4];
    OPEN(t);

    glColorMaterial(GL_FRONT, GL_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
    glColor3f(1, 0, 0);
    glGetMaterialfv(GL_FRONT, GL_DIFFUSE, v);
    CHECK_MSG(VEC4(v, 1, 0, 0, 1), "tracked front diffuse %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetMaterialfv(GL_BACK, GL_DIFFUSE, v);
    CHECK_MSG(VEC4(v, 0.8, 0.8, 0.8, 1), "back diffuse %g %g %g %g", v[0], v[1], v[2], v[3]);

    glDisable(GL_COLOR_MATERIAL);
    glColor3f(0, 1, 0);
    glGetMaterialfv(GL_FRONT, GL_DIFFUSE, v);
    CHECK_MSG(VEC4(v, 1, 0, 0, 1), "front diffuse after disabling %g %g %g %g", v[0], v[1], v[2], v[3]);

    // choosing a mode while enabled copies the colour at once
    glEnable(GL_COLOR_MATERIAL);
    glColor3f(0, 0, 1);
    glColorMaterial(GL_FRONT, GL_AMBIENT);
    glGetMaterialfv(GL_FRONT, GL_AMBIENT, v);
    CHECK_MSG(VEC4(v, 0, 0, 1, 1), "ambient on ColorMaterial %g %g %g %g", v[0], v[1], v[2], v[3]);

    // a tracked property follows the colour, not Material
    glColorMaterial(GL_FRONT_AND_BACK, GL_EMISSION);
    plainLighting();
    glDisable(GL_LIGHT0);
    glColor3f(0, 1, 0);
    glMaterialfv(GL_FRONT, GL_EMISSION, red);
    glRectf(-1, -1, 1, 1);
    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 0, 255, 0), "tracked emission %d %d %d", p[0], p[1], p[2]);
    glDisable(GL_COLOR_MATERIAL);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- texture coordinate generation (compatibility 12.1.3) ----------------------

GPU_TEST(spec_compat_vertex, texgen_state_defaults_errors_and_units)
{
    static const GLfloat plane[4] = { 1, 2, 3, 4 };
    MGLTestTarget t;
    GLfloat v[4];
    GLint mode = 0;
    OPEN(t);

    for (GLenum coord = GL_S; coord <= GL_Q; coord++)
    {
        int k = (int)(coord - GL_S);

        glGetTexGeniv(coord, GL_TEXTURE_GEN_MODE, &mode);
        CHECK_MSG(mode == GL_EYE_LINEAR, "coord %d mode 0x%x", k, mode);
        glGetTexGenfv(coord, GL_OBJECT_PLANE, v);
        CHECK_MSG(VEC4(v, k == 0, k == 1, 0, 0), "coord %d object plane %g %g %g %g", k, v[0], v[1], v[2], v[3]);
        glGetTexGenfv(coord, GL_EYE_PLANE, v);
        CHECK_MSG(VEC4(v, k == 0, k == 1, 0, 0), "coord %d eye plane %g %g %g %g", k, v[0], v[1], v[2], v[3]);
        CHECK(!glIsEnabled(GL_TEXTURE_GEN_S + (GLenum)k));
    }

    glTexGeni(GL_R, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "SPHERE_MAP on R");
    glTexGeni(GL_Q, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "REFLECTION_MAP on Q");
    glTexGeni(GL_Q, GL_TEXTURE_GEN_MODE, GL_NORMAL_MAP);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "NORMAL_MAP on Q");
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_LINEAR);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "mode LINEAR");
    glTexGenfv(GL_S, GL_POSITION, plane);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "pname POSITION");
    glTexGeni(GL_S + 4, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
    CHECK_MSG(glGetError() == GL_INVALID_ENUM, "coord past Q");
    glGetTexGeniv(GL_R, GL_TEXTURE_GEN_MODE, &mode);
    CHECK_EQ_INT(mode, GL_EYE_LINEAR);

    // object planes come back as given, whatever the model-view
    glTranslatef(5, 0, 0);
    glTexGenfv(GL_T, GL_OBJECT_PLANE, plane);
    glGetTexGenfv(GL_T, GL_OBJECT_PLANE, v);
    CHECK_MSG(VEC4(v, 1, 2, 3, 4), "object plane %g %g %g %g", v[0], v[1], v[2], v[3]);
    glLoadIdentity();

    // each texture unit has its own
    glActiveTexture(GL_TEXTURE1);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
    glEnable(GL_TEXTURE_GEN_S);
    glActiveTexture(GL_TEXTURE0);
    glGetTexGeniv(GL_S, GL_TEXTURE_GEN_MODE, &mode);
    CHECK_EQ_INT(mode, GL_EYE_LINEAR);
    CHECK(!glIsEnabled(GL_TEXTURE_GEN_S));
    glActiveTexture(GL_TEXTURE1);
    CHECK(glIsEnabled(GL_TEXTURE_GEN_S));
    glDisable(GL_TEXTURE_GEN_S);
    glActiveTexture(GL_TEXTURE0);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// --- user clip planes (compatibility 13.7) -------------------------------------

// The plane is moved to eye space by the inverse model-view when it is set,
// and clips fixed-function geometry there
GPU_TEST(spec_compat_vertex, clip_planes_are_kept_in_eye_space_and_clip_fixed_function)
{
    static const GLdouble keep_right[4] = { 1, 0, 0, 0 };
    MGLTestTarget t;
    unsigned char cut[4], kept[4];
    GLdouble eq[4] = { 9, 9, 9, 9 };
    GLint max = 0;
    OPEN(t);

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

// --- raster position (compatibility 14.7) --------------------------------------

GPU_TEST(spec_compat_vertex, raster_position_starts_at_the_spec_defaults)
{
    MGLTestTarget t;
    GLfloat v[4];
    GLboolean valid = GL_FALSE;
    OPEN(t);

    glGetFloatv(GL_CURRENT_RASTER_POSITION, v);
    CHECK_MSG(VEC4(v, 0, 0, 0, 1), "position %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetBooleanv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
    CHECK_EQ_INT(valid, GL_TRUE);
    glGetFloatv(GL_CURRENT_RASTER_COLOR, v);
    CHECK_MSG(VEC4(v, 1, 1, 1, 1), "colour %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetFloatv(GL_CURRENT_RASTER_SECONDARY_COLOR, v);
    CHECK_MSG(VEC4(v, 0, 0, 0, 1), "secondary %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetFloatv(GL_CURRENT_RASTER_TEXTURE_COORDS, v);
    CHECK_MSG(VEC4(v, 0, 0, 0, 1), "texcoords %g %g %g %g", v[0], v[1], v[2], v[3]);
    v[0] = 5;
    glGetFloatv(GL_CURRENT_RASTER_DISTANCE, v);
    CHECK_MSG(FEQ(v[0], 0), "distance %g", v[0]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// RasterPos runs the point through the matrices like a vertex: window x, y, z,
// clip w, eye distance, texture matrix, and invalid once clipped away
GPU_TEST(spec_compat_vertex, raster_pos_transforms_like_a_vertex)
{
    MGLTestTarget t;
    GLfloat v[4];
    GLboolean valid = GL_FALSE;
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glFrustum(-1, 1, -1, 1, 1, 10);
    glMatrixMode(GL_TEXTURE);
    glScalef(2, 2, 1);
    glMatrixMode(GL_MODELVIEW);

    glColor4f(0.2f, 0.4f, 0.6f, 0.8f);
    glSecondaryColor3f(0.5f, 0.25f, 0);
    glTexCoord2f(0.25f, 0.5f);
    glRasterPos3f(0, 0, -3);

    // z_ndc = (11 / 9 * 3 - 20 / 9) / 3 = 13 / 27
    glGetFloatv(GL_CURRENT_RASTER_POSITION, v);
    CHECK_MSG(VEC4(v, 16, 16, (13.0 / 27.0 + 1) / 2, 3), "position %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetBooleanv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
    CHECK_EQ_INT(valid, GL_TRUE);
    glGetFloatv(GL_CURRENT_RASTER_DISTANCE, v);
    CHECK_MSG(FEQ(v[0], 3), "distance %g", v[0]);
    glGetFloatv(GL_CURRENT_RASTER_COLOR, v);
    CHECK_MSG(VEC4(v, 0.2, 0.4, 0.6, 0.8), "colour %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetFloatv(GL_CURRENT_RASTER_SECONDARY_COLOR, v);
    CHECK_MSG(VEC4(v, 0.5, 0.25, 0, 1), "secondary %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetFloatv(GL_CURRENT_RASTER_TEXTURE_COORDS, v);
    CHECK_MSG(VEC4(v, 0.5, 1, 0, 1), "texcoords %g %g %g %g", v[0], v[1], v[2], v[3]);

    // in front of the near plane
    glRasterPos3f(0, 0, -0.5f);
    glGetBooleanv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
    CHECK_EQ_INT(valid, GL_FALSE);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// RasterPos colours are made "just as is done for a vertex", so lighting applies
GPU_TEST(spec_compat_vertex, raster_pos_takes_the_lit_colour)
{
    static const GLfloat blue[4] = { 0, 0, 1, 1 };
    MGLTestTarget t;
    GLfloat v[4];
    OPEN(t);

    plainLighting();
    glDisable(GL_LIGHT0);
    glMaterialfv(GL_FRONT, GL_EMISSION, blue);
    glColor3f(1, 1, 1);
    glRasterPos2f(0, 0);

    glGetFloatv(GL_CURRENT_RASTER_COLOR, v);
    CHECK_MSG(VEC4(v, 0, 0, 1, 1), "lit raster colour %g %g %g %g, want emission 0 0 1 1", v[0], v[1], v[2], v[3]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// WindowPos takes window coordinates as they are: no clipping, z mapped to the
// depth range, w of 1, and texture coordinates without the texture matrix
GPU_TEST(spec_compat_vertex, window_pos_sets_window_coordinates_directly)
{
    MGLTestTarget t;
    GLfloat v[4];
    GLboolean valid = GL_FALSE;
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glOrtho(0, 1, 0, 1, -1, 1);
    glMatrixMode(GL_TEXTURE);
    glScalef(2, 2, 1);
    glMatrixMode(GL_MODELVIEW);
    glTexCoord2f(0.25f, 0.5f);

    glWindowPos3f(-4, 40, 2);
    glGetFloatv(GL_CURRENT_RASTER_POSITION, v);
    CHECK_MSG(VEC4(v, -4, 40, 1, 1), "position %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetBooleanv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
    CHECK_EQ_INT(valid, GL_TRUE);
    glGetFloatv(GL_CURRENT_RASTER_TEXTURE_COORDS, v);
    CHECK_MSG(VEC4(v, 0.25, 0.5, 0, 1), "texcoords %g %g %g %g", v[0], v[1], v[2], v[3]);

    glDepthRange(0.5, 1);
    glWindowPos3f(1, 2, 0.25f);
    glDepthRange(0, 1);
    glGetFloatv(GL_CURRENT_RASTER_POSITION, v);
    CHECK_MSG(VEC4(v, 1, 2, 0.625, 1), "position in depth range 0.5..1 %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetFloatv(GL_CURRENT_RASTER_DISTANCE, v);
    CHECK_MSG(FEQ(v[0], 0), "distance %g", v[0]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// With the fog source set to FOG_COORD both RasterPos and WindowPos take the
// current fog coordinate as the raster distance
GPU_TEST(spec_compat_vertex, raster_distance_is_the_fog_coordinate_when_fog_uses_it)
{
    MGLTestTarget t;
    GLfloat d = 0;
    OPEN(t);

    glFogi(GL_FOG_COORD_SRC, GL_FOG_COORD);
    glFogCoordf(7);

    glWindowPos2i(4, 4);
    glGetFloatv(GL_CURRENT_RASTER_DISTANCE, &d);
    CHECK_MSG(FEQ(d, 7), "WindowPos distance %g, want 7", d);

    d = 0;
    glRasterPos3f(0, 0, 0.5f);
    glGetFloatv(GL_CURRENT_RASTER_DISTANCE, &d);
    CHECK_MSG(FEQ(d, 7), "RasterPos distance %g, want 7", d);

    glFogi(GL_FOG_COORD_SRC, GL_FRAGMENT_DEPTH);
    glRasterPos3f(0, 0, 0.5f);
    glGetFloatv(GL_CURRENT_RASTER_DISTANCE, &d);
    CHECK_MSG(FEQ(d, 0.5), "RasterPos eye distance %g, want 0.5", d);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

#endif /* MGL_NO_COMPAT_PROFILE */
