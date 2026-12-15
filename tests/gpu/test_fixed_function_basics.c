/*
 * test_fixed_function_basics.c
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
 * Fixed-function basics in a compatibility context: primitives, stipples,
 * culling, stencil, the matrix stacks, lighting, blending, smoothing, fog
 * and the accumulation buffer.
 */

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
extern void glAccum(GLenum op, GLfloat value);
extern void glClearAccum(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);

static GLMContext was;

static GLMContext openSized(MGLTestTarget *t, int w, int h)
{
    GLMContext c;

    was = MGLgetCurrentContext();
    c = createGLMContextProfile(GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_DEPTH_COMPONENT, GL_FLOAT,
                                GL_STENCIL_INDEX8, GL_UNSIGNED_BYTE, NULL, GL_CONTEXT_COMPATIBILITY_PROFILE_BIT);
    if (c == NULL)
        return NULL;

    MGLsetCurrentContext(c);
    CppCreateMGLRendererHeadless(c);

    if (!mgl_target_create(t, w, h, GL_RGBA8, 1))
    {
        MGLsetCurrentContext(was);
        destroyGLMContext(c);
        return NULL;
    }

    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    return c;
}

static GLMContext openCompat(MGLTestTarget *t)
{
    return openSized(t, 32, 32);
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
static void pixelOrtho(int w, int h)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, w, 0, h, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

#define NEAR(a, b) (abs((int)(a) - (int)(b)) <= 3)
#define IS(p, r, g, b) (NEAR((p)[0], r) && NEAR((p)[1], g) && NEAR((p)[2], b))
#define U8(f) ((int)lround((f) * 255.0))

#define OPEN(t) \
    GLMContext c = openCompat(&t); \
    CHECK(c != NULL); \
    if (!c) \
        return

// Clear colour, then an aspect-corrected glOrtho and glRectf
GPU_TEST(fixed_function, aspect_corrected_ortho_keeps_a_rectangle_square)
{
    MGLTestTarget t;
    unsigned char p[4];
    GLMContext c = openSized(&t, 64, 32);
    GLfloat aspect = 64.0f / 32.0f;

    CHECK(c != NULL);
    if (!c)
        return;

    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-100 * aspect, 100 * aspect, -100, 100, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    // x -25..25 of -200..200 is pixels 28..35, y -25..25 of -100..100 is 12..19
    glColor3f(1, 0, 0);
    glRectf(-25, 25, 25, -25);

    pixel(&t, 32, 16, p);
    CHECK_MSG(IS(p, 255, 0, 0), "centre %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 29, 13, p);
    CHECK_MSG(IS(p, 255, 0, 0), "lower left inside %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 34, 18, p);
    CHECK_MSG(IS(p, 255, 0, 0), "upper right inside %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 26, 16, p);
    CHECK_MSG(IS(p, 0, 0, 255), "left of it %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 37, 16, p);
    CHECK_MSG(IS(p, 0, 0, 255), "right of it %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 32, 21, p);
    CHECK_MSG(IS(p, 0, 0, 255), "above it %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 32, 10, p);
    CHECK_MSG(IS(p, 0, 0, 255), "below it %d %d %d", p[0], p[1], p[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// glPointSize and the point size range queries
GPU_TEST(fixed_function, a_point_of_size_n_covers_n_by_n_pixels)
{
    MGLTestTarget t;
    unsigned char *px, p[4];
    GLfloat range[2] = { 0, 0 }, granularity = 0;
    OPEN(t);

    glGetFloatv(GL_POINT_SIZE_RANGE, range);
    glGetFloatv(GL_POINT_SIZE_GRANULARITY, &granularity);
    CHECK_MSG(range[0] <= 1.0f && range[1] >= 4.0f, "point size range %g..%g", range[0], range[1]);
    CHECK_MSG(granularity > 0.0f, "granularity %g", granularity);

    pixelOrtho(32, 32);
    glColor3f(1, 1, 1);
    glPointSize(4);
    // centre on a pixel corner: 6..10, so pixels 6..9
    glBegin(GL_POINTS);
    glVertex2f(8, 8);
    glEnd();
    glPointSize(1);
    glBegin(GL_POINTS);
    glVertex2f(20.5f, 20.5f);
    glEnd();

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    for (int y = 4; px && y < 12; y++)
        for (int x = 4; x < 12; x++)
        {
            int in = x >= 6 && x <= 9 && y >= 6 && y <= 9;

            mgl_pixel_at(px, &t, x, y, p);
            CHECK_MSG(in ? IS(p, 255, 255, 255) : IS(p, 0, 0, 0), "size 4 at %d,%d: %d", x, y, p[0]);
        }
    for (int y = 19; px && y <= 21; y++)
        for (int x = 19; x <= 21; x++)
        {
            int in = x == 20 && y == 20;

            mgl_pixel_at(px, &t, x, y, p);
            CHECK_MSG(in ? IS(p, 255, 255, 255) : IS(p, 0, 0, 0), "size 1 at %d,%d: %d", x, y, p[0]);
        }
    free(px);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// GL_LINES, GL_LINE_STRIP and GL_LINE_LOOP over the same four corners
GPU_TEST(fixed_function, lines_strips_and_loops_join_vertices_differently)
{
    static const GLenum modes[3] = { GL_LINES, GL_LINE_STRIP, GL_LINE_LOOP };
    static const char *names[3] = { "lines", "strip", "loop" };
    MGLTestTarget t;
    unsigned char bottom[4], right[4], top[4], left[4];
    OPEN(t);

    pixelOrtho(32, 32);
    glColor3f(1, 1, 1);

    for (int m = 0; m < 3; m++)
    {
        glClear(GL_COLOR_BUFFER_BIT);
        glBegin(modes[m]);
        glVertex2f(4.5f, 4.5f);
        glVertex2f(27.5f, 4.5f);
        glVertex2f(27.5f, 27.5f);
        glVertex2f(4.5f, 27.5f);
        glEnd();

        pixel(&t, 16, 4, bottom);
        pixel(&t, 27, 16, right);
        pixel(&t, 16, 27, top);
        pixel(&t, 4, 16, left);
        CHECK_MSG(IS(bottom, 255, 255, 255), "%s: bottom edge %d", names[m], bottom[0]);
        CHECK_MSG(IS(top, 255, 255, 255), "%s: top edge %d", names[m], top[0]);
        // separate lines leave out the edge between the pairs; only the loop closes
        CHECK_MSG(m == 0 ? IS(right, 0, 0, 0) : IS(right, 255, 255, 255), "%s: right edge %d", names[m], right[0]);
        CHECK_MSG(m == 2 ? IS(left, 255, 255, 255) : IS(left, 0, 0, 0), "%s: left edge %d", names[m], left[0]);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// glLineStipple: bit i of the pattern, lowest first, covers pixels i*factor..i*factor+factor-1
GPU_TEST(fixed_function, line_stipple_repeats_the_pattern_by_factor)
{
    static const struct { int row, factor; GLushort pattern; } lines[3] = {
        { 8, 1, 0x00FF }, { 16, 1, 0x5555 }, { 24, 2, 0x00FF },
    };
    MGLTestTarget t;
    unsigned char *px, p[4];
    OPEN(t);

    pixelOrtho(32, 32);
    glColor3f(1, 1, 1);
    glEnable(GL_LINE_STIPPLE);
    for (int i = 0; i < 3; i++)
    {
        glLineStipple(lines[i].factor, lines[i].pattern);
        glBegin(GL_LINES);
        glVertex2f(0.5f, lines[i].row + 0.5f);
        glVertex2f(31.5f, lines[i].row + 0.5f);
        glEnd();
    }
    glDisable(GL_LINE_STIPPLE);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    for (int i = 0; px && i < 3; i++)
    {
        int wrong = 0, first = -1;

        for (int x = 0; x < 30; x++)
        {
            int bit = (x / lines[i].factor) % 16;
            int on = (lines[i].pattern >> bit) & 1;

            mgl_pixel_at(px, &t, x, lines[i].row, p);
            if (!(on ? IS(p, 255, 255, 255) : IS(p, 0, 0, 0)))
            {
                wrong++;
                if (first < 0)
                    first = x;
            }
        }
        CHECK_MSG(wrong == 0, "pattern 0x%04x factor %d: %d of 30 pixels wrong, first at x %d", lines[i].pattern,
                  lines[i].factor, wrong, first);
    }
    free(px);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

static int stippleBit(int x, int y)
{
    return (x + 2 * y) % 5 == 0;
}

// glPolygonStipple: the 32x32 mask is tied to the window, not the polygon
GPU_TEST(fixed_function, polygon_stipple_is_aligned_to_the_window)
{
    GLubyte mask[128];
    MGLTestTarget t;
    unsigned char *px, p[4];
    OPEN(t);

    // first row is the bottom one, most significant bit first
    memset(mask, 0, sizeof mask);
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++)
            if (stippleBit(x, y))
                mask[y * 4 + x / 8] |= 0x80 >> (x % 8);

    pixelOrtho(32, 32);
    glColor3f(1, 0, 0);
    glEnable(GL_POLYGON_STIPPLE);
    glPolygonStipple(mask);
    glRectf(5, 5, 27, 27);
    glDisable(GL_POLYGON_STIPPLE);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    {
        int wrong = 0, fx = -1, fy = -1;

        for (int y = 6; px && y < 26; y++)
            for (int x = 6; x < 26; x++)
            {
                int on = stippleBit(x, y);

                mgl_pixel_at(px, &t, x, y, p);
                if (!(on ? IS(p, 255, 0, 0) : IS(p, 0, 0, 0)) && wrong++ == 0)
                {
                    fx = x;
                    fy = y;
                }
            }
        CHECK_MSG(wrong == 0, "%d of 400 pixels wrong, first at %d,%d", wrong, fx, fy);
    }
    free(px);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// glFrontFace(GL_CW) with culling and the depth test
GPU_TEST(fixed_function, clockwise_front_faces_survive_culling_and_depth_keeps_the_nearest)
{
    MGLTestTarget t;
    unsigned char near_[4], fan[4], culled[4];
    OPEN(t);

    pixelOrtho(32, 32);
    glFrontFace(GL_CW);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);

    // clockwise, nearer than the fan, drawn first
    glColor3f(0, 0, 1);
    glBegin(GL_QUADS);
    glVertex3f(4, 10, 0.5f); glVertex3f(4, 20, 0.5f); glVertex3f(10, 20, 0.5f); glVertex3f(10, 10, 0.5f);
    glEnd();

    // clockwise fan over the left half
    glColor3f(0, 1, 0);
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(2, 2); glVertex2f(2, 30); glVertex2f(14, 30); glVertex2f(14, 2);
    glEnd();

    // counter-clockwise, so a back face here
    glColor3f(1, 0, 0);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(18, 2, 0.9f); glVertex3f(30, 2, 0.9f); glVertex3f(30, 30, 0.9f); glVertex3f(18, 30, 0.9f);
    glEnd();

    pixel(&t, 7, 15, near_);
    pixel(&t, 12, 25, fan);
    pixel(&t, 24, 16, culled);
    CHECK_MSG(IS(near_, 0, 0, 255), "nearer quad %d %d %d", near_[0], near_[1], near_[2]);
    CHECK_MSG(IS(fan, 0, 255, 0), "fan %d %d %d", fan[0], fan[1], fan[2]);
    CHECK_MSG(IS(culled, 0, 0, 0), "back face %d %d %d", culled[0], culled[1], culled[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Stencil written by draws that always fail, then a masked GL_NOTEQUAL test
GPU_TEST(fixed_function, stencil_from_failing_draws_masks_a_later_draw)
{
    static const struct { int x; int red; } probes[5] = {
        { 2, 1 }, { 8, 0 }, { 16, 1 }, { 24, 0 }, { 30, 1 },
    };
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t);

    pixelOrtho(32, 32);
    glClearStencil(0);
    glClear(GL_STENCIL_BUFFER_BIT);
    glEnable(GL_STENCIL_TEST);

    // nothing drawn, but the stencil counts up: 1 in 4..11 and 20..27, 2 in 12..19
    glStencilFunc(GL_NEVER, 0, 0);
    glStencilOp(GL_INCR, GL_INCR, GL_INCR);
    glColor3f(1, 1, 1);
    glRectf(4, 4, 20, 28);
    glRectf(12, 4, 28, 28);

    // only where the low bit is not 1
    glStencilFunc(GL_NOTEQUAL, 1, 1);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glColor3f(1, 0, 0);
    glRectf(0, 0, 32, 32);
    glDisable(GL_STENCIL_TEST);

    for (int i = 0; i < 5; i++)
    {
        pixel(&t, probes[i].x, 16, p);
        CHECK_MSG(probes[i].red ? IS(p, 255, 0, 0) : IS(p, 0, 0, 0), "x %d: %d %d %d", probes[i].x, p[0], p[1], p[2]);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Nested glPushMatrix, glRotatef and glTranslatef, like a planet and its moon
GPU_TEST(fixed_function, nested_rotate_then_translate_orbits_a_moon_around_its_planet)
{
    MGLTestTarget t;
    unsigned char sun[4], planet[4], moon[4], unrotated[4], moon_unrotated[4];
    GLint depth = 0;
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-16, 16, -16, 16, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glColor3f(1, 1, 0);
    glRectf(-2, -2, 2, 2);

    glPushMatrix();
    // planet at (0, 10)
    glRotatef(90, 0, 0, 1);
    glTranslatef(10, 0, 0);
    glColor3f(0, 0, 1);
    glRectf(-2, -2, 2, 2);
    // the moon turns a further 90 degrees in the planet's frame: (-5, 10)
    glPushMatrix();
    glRotatef(90, 0, 0, 1);
    glTranslatef(5, 0, 0);
    glGetIntegerv(GL_MODELVIEW_STACK_DEPTH, &depth);
    glColor3f(1, 1, 1);
    glRectf(-2, -2, 2, 2);
    glPopMatrix();
    glPopMatrix();
    CHECK_EQ_INT(depth, 3);

    pixel(&t, 16, 16, sun);
    pixel(&t, 16, 26, planet);
    pixel(&t, 11, 26, moon);
    pixel(&t, 26, 16, unrotated);
    pixel(&t, 21, 26, moon_unrotated);
    CHECK_MSG(IS(sun, 255, 255, 0), "sun %d %d %d", sun[0], sun[1], sun[2]);
    CHECK_MSG(IS(planet, 0, 0, 255), "planet %d %d %d", planet[0], planet[1], planet[2]);
    CHECK_MSG(IS(moon, 255, 255, 255), "moon %d %d %d", moon[0], moon[1], moon[2]);
    CHECK_MSG(IS(unrotated, 0, 0, 0), "planet without its turn %d %d %d", unrotated[0], unrotated[1], unrotated[2]);
    CHECK_MSG(IS(moon_unrotated, 0, 0, 0), "moon without its turn %d %d %d", moon_unrotated[0], moon_unrotated[1],
              moon_unrotated[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// glFrustum for a 60 degree field of view: the same square twice as far is half as wide
GPU_TEST(fixed_function, frustum_projects_farther_objects_smaller)
{
    MGLTestTarget t;
    unsigned char p[4];
    double top = tan(30.0 * M_PI / 180.0);
    // half the screen width at depth 10
    GLfloat a = (GLfloat)(0.5 * 10.0 * top);
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-top, top, -top, top, 1.0, 400.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    // at depth 10 it spans window 16..24
    glColor3f(1, 0, 0);
    glBegin(GL_QUADS);
    glVertex3f(0, 0, -10); glVertex3f(a, 0, -10); glVertex3f(a, a, -10); glVertex3f(0, a, -10);
    glEnd();
    // at depth 20 it spans window 12..16
    glColor3f(0, 1, 0);
    glBegin(GL_QUADS);
    glVertex3f(-a, -a, -20); glVertex3f(0, -a, -20); glVertex3f(0, 0, -20); glVertex3f(-a, 0, -20);
    glEnd();

    pixel(&t, 17, 17, p);
    CHECK_MSG(IS(p, 255, 0, 0), "near inside low %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 22, 22, p);
    CHECK_MSG(IS(p, 255, 0, 0), "near inside high %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 25, 25, p);
    CHECK_MSG(IS(p, 0, 0, 0), "past the near square %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 13, 13, p);
    CHECK_MSG(IS(p, 0, 255, 0), "far inside %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 10, 10, p);
    CHECK_MSG(IS(p, 0, 0, 0), "past the far square %d %d %d", p[0], p[1], p[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// glLoadMatrixf and glMultMatrixf take column-major matrices; a planar shadow matrix flattens onto z = 0
GPU_TEST(fixed_function, planar_shadow_matrix_flattens_geometry_onto_the_plane)
{
    static const GLfloat plane[4] = { 0, 0, 1, 0 };
    static const GLfloat light[4] = { 0, 0, 20, 1 };
    GLfloat move[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  -4, -4, 0, 1 };
    GLfloat shadow[16], back[16];
    GLfloat dot = plane[0] * light[0] + plane[1] * light[1] + plane[2] * light[2] + plane[3] * light[3];
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t);

    // row i, column j: dot * (i == j) - light[i] * plane[j]
    for (int col = 0; col < 4; col++)
        for (int row = 0; row < 4; row++)
            shadow[col * 4 + row] = (row == col ? dot : 0.0f) - light[row] * plane[col];

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-16, 16, -16, 16, -100, 100);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(move);
    glGetFloatv(GL_MODELVIEW_MATRIX, back);
    CHECK_MSG(back[12] == -4 && back[13] == -4 && back[14] == 0, "translation read back %g %g %g", back[12], back[13],
              back[14]);

    // a square at height 10, half way to the light, casts a shadow twice its size: (4,4)..(8,8), then moved by -4
    glMultMatrixf(shadow);
    glTranslatef(0, 0, 10);
    glColor3f(0.5f, 0.5f, 0.5f);
    glRectf(2, 2, 4, 4);

    pixel(&t, 17, 17, p);
    CHECK_MSG(IS(p, 128, 128, 128), "shadow low %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 19, 19, p);
    CHECK_MSG(IS(p, 128, 128, 128), "shadow high %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 14, 14, p);
    CHECK_MSG(IS(p, 0, 0, 0), "below the shadow %d %d %d", p[0], p[1], p[2]);
    pixel(&t, 22, 22, p);
    CHECK_MSG(IS(p, 0, 0, 0), "past the shadow %d %d %d", p[0], p[1], p[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Smooth shading of a triangle with red, green and blue corners
GPU_TEST(fixed_function, smooth_shading_mixes_corner_colours_by_position)
{
    static const int probes[3][2] = { { 8, 8 }, { 20, 4 }, { 4, 20 } };
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t);

    pixelOrtho(32, 32);
    glShadeModel(GL_SMOOTH);
    glBegin(GL_TRIANGLES);
    glColor3f(1, 0, 0); glVertex2f(0, 0);
    glColor3f(0, 1, 0); glVertex2f(32, 0);
    glColor3f(0, 0, 1); glVertex2f(0, 32);
    glEnd();

    for (int i = 0; i < 3; i++)
    {
        double g = (probes[i][0] + 0.5) / 32.0, b = (probes[i][1] + 0.5) / 32.0, r = 1.0 - g - b;

        pixel(&t, probes[i][0], probes[i][1], p);
        CHECK_MSG(IS(p, U8(r), U8(g), U8(b)), "%d,%d: %d %d %d, want %d %d %d", probes[i][0], probes[i][1], p[0], p[1],
                  p[2], U8(r), U8(g), U8(b));
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Global ambient light times a colour-tracked ambient material, plus emission
GPU_TEST(fixed_function, global_ambient_times_tracked_colour_plus_emission)
{
    static const GLfloat ambient[4] = { 0.5f, 0.5f, 0.5f, 1 };
    static const GLfloat emission[4] = { 0, 0, 0.25f, 1 };
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t);

    glEnable(GL_LIGHTING);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
    glColorMaterial(GL_FRONT, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
    glMaterialfv(GL_FRONT, GL_EMISSION, emission);

    // 0.5 x (1, 0.4, 0) + (0, 0, 0.25)
    glColor3f(1, 0.4f, 0);
    glNormal3f(0, 0, 1);
    glRectf(-1, -1, 1, 1);

    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, 128, 51, 64), "lit %d %d %d", p[0], p[1], p[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Diffuse light at 60 degrees to a normal that GL_NORMALIZE has to shorten
GPU_TEST(fixed_function, diffuse_light_at_sixty_degrees_gives_half)
{
    static const GLfloat ambient[4] = { 0.3f, 0.3f, 0.3f, 1 };
    static const GLfloat diffuse[4] = { 0.7f, 0.7f, 0.7f, 1 };
    MGLTestTarget t;
    unsigned char p[4];
    GLfloat dir[4] = { (GLfloat)sin(M_PI / 3), 0, (GLfloat)cos(M_PI / 3), 0 };
    OPEN(t);

    glEnable(GL_LIGHTING);
    glLightfv(GL_LIGHT0, GL_AMBIENT, ambient);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
    glLightfv(GL_LIGHT0, GL_POSITION, dir);
    glEnable(GL_LIGHT0);
    glColorMaterial(GL_FRONT, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_NORMALIZE);

    // (0.2 global + 0.3 light) ambient + 0.7 x cos 60 diffuse = 0.85 of the colour
    glColor3f(1, 0.5f, 0);
    glNormal3f(0, 0, 3);
    glRectf(-1, -1, 1, 1);

    pixel(&t, 16, 16, p);
    CHECK_MSG(IS(p, U8(0.85), U8(0.425), 0), "lit %d %d %d", p[0], p[1], p[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Specular highlight: (N.H) to the power of GL_SHININESS
GPU_TEST(fixed_function, specular_follows_the_shininess_power)
{
    static const GLfloat black[4] = { 0, 0, 0, 1 };
    static const GLfloat white[4] = { 1, 1, 1, 1 };
    static const GLfloat dir[4] = { 0, 0, 1, 0 };
    MGLTestTarget t;
    unsigned char sharp[4], wide[4];
    double nh = cos(M_PI / 6);
    OPEN(t);

    glEnable(GL_LIGHTING);
    glLightfv(GL_LIGHT0, GL_POSITION, dir);
    glLightfv(GL_LIGHT0, GL_SPECULAR, white);
    glEnable(GL_LIGHT0);
    glMaterialfv(GL_FRONT, GL_AMBIENT, black);
    glMaterialfv(GL_FRONT, GL_DIFFUSE, black);
    glMaterialfv(GL_FRONT, GL_SPECULAR, white);

    // light and viewer both on +z, so H is +z and N.H = cos 30
    glNormal3f((GLfloat)sin(M_PI / 6), 0, (GLfloat)nh);
    glMaterialf(GL_FRONT, GL_SHININESS, 8);
    glRectf(-1, -1, 0, 1);
    glMaterialf(GL_FRONT, GL_SHININESS, 1);
    glRectf(0, -1, 1, 1);

    pixel(&t, 8, 16, sharp);
    pixel(&t, 24, 16, wide);
    CHECK_MSG(IS(sharp, U8(pow(nh, 8)), U8(pow(nh, 8)), U8(pow(nh, 8))), "shininess 8: %d %d %d, want %d", sharp[0],
              sharp[1], sharp[2], U8(pow(nh, 8)));
    CHECK_MSG(IS(wide, U8(nh), U8(nh), U8(nh)), "shininess 1: %d %d %d, want %d", wide[0], wide[1], wide[2], U8(nh));
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Spotlight cutoff and exponent; points are lit at their single vertex
GPU_TEST(fixed_function, spotlight_lights_inside_its_cone_only)
{
    static const GLfloat white[4] = { 1, 1, 1, 1 };
    static const GLfloat ambient[4] = { 0.1f, 0.1f, 0.1f, 1 };
    static const GLfloat pos[4] = { 0, 0, 4, 1 };
    static const GLfloat down[3] = { 0, 0, -1 };
    MGLTestTarget t;
    unsigned char in[4], out[4];
    // (4,0,0) is 45 degrees off the axis: spot cos^2 45 = 0.5, N.L = cos 45
    double lit = 0.1 + 0.5 * cos(M_PI / 4);
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-16, 16, -16, 16, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glEnable(GL_LIGHTING);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
    glLightfv(GL_LIGHT0, GL_POSITION, pos);
    glLightfv(GL_LIGHT0, GL_SPOT_DIRECTION, down);
    glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 60);
    glLightf(GL_LIGHT0, GL_SPOT_EXPONENT, 2);
    glEnable(GL_LIGHT0);
    glMaterialfv(GL_FRONT, GL_AMBIENT, white);
    glMaterialfv(GL_FRONT, GL_DIFFUSE, white);

    glPointSize(4);
    glNormal3f(0, 0, 1);
    glBegin(GL_POINTS);
    glVertex3f(4, 0, 0);
    // about 72 degrees off the axis, outside the 60 degree cone
    glVertex3f(-12, 0, 0);
    glEnd();

    pixel(&t, 19, 15, in);
    pixel(&t, 3, 15, out);
    CHECK_MSG(IS(in, U8(lit), U8(lit), U8(lit)), "in the cone %d %d %d, want %d", in[0], in[1], in[2], U8(lit));
    CHECK_MSG(IS(out, U8(0.1), U8(0.1), U8(0.1)), "outside %d %d %d, want %d", out[0], out[1], out[2], U8(0.1));
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// A mirror image made with glScalef(1, -1, 1) needs glFrontFace swapped, then a see-through floor blends over it
GPU_TEST(fixed_function, mirrored_object_shows_through_a_blended_floor)
{
    MGLTestTarget t;
    unsigned char mirrored[4], culled[4], above[4];
    OPEN(t);

    pixelOrtho(32, 32);
    glEnable(GL_CULL_FACE);

    glPushMatrix();
    glTranslatef(0, 16, 0);
    glScalef(1, -1, 1);
    glColor3f(1, 0, 0);
    // the mirror turns these counter-clockwise rectangles clockwise
    glFrontFace(GL_CW);
    glRectf(4, 2, 14, 10);
    glFrontFace(GL_CCW);
    glRectf(18, 2, 28, 10);
    glPopMatrix();

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0, 0, 1, 0.25f);
    glRectf(0, 0, 32, 16);
    glDisable(GL_BLEND);

    // 0.25 x blue + 0.75 x what was there
    pixel(&t, 8, 10, mirrored);
    pixel(&t, 23, 10, culled);
    pixel(&t, 8, 24, above);
    CHECK_MSG(IS(mirrored, U8(0.75), 0, U8(0.25)), "mirrored %d %d %d", mirrored[0], mirrored[1], mirrored[2]);
    CHECK_MSG(IS(culled, 0, 0, U8(0.25)), "culled %d %d %d", culled[0], culled[1], culled[2]);
    CHECK_MSG(IS(above, 0, 0, 0), "above the floor %d %d %d", above[0], above[1], above[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// GL_POINT_SMOOTH and GL_LINE_SMOOTH with blending: full inside, partial at the edge
GPU_TEST(fixed_function, smooth_points_and_lines_blend_their_edges)
{
    MGLTestTarget t;
    unsigned char *px, centre[4], corner[4], edge[4], far_[4], row7[4], row8[4], row5[4], row10[4];
    OPEN(t);

    pixelOrtho(32, 32);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor3f(1, 1, 1);

    // a disc of radius 4 around (16, 24)
    glEnable(GL_POINT_SMOOTH);
    glPointSize(8);
    glBegin(GL_POINTS);
    glVertex2f(16, 24);
    glEnd();
    glDisable(GL_POINT_SMOOTH);

    // one pixel wide, on the boundary between rows 7 and 8
    glEnable(GL_LINE_SMOOTH);
    glBegin(GL_LINES);
    glVertex2f(2, 8);
    glVertex2f(30, 8);
    glEnd();
    glDisable(GL_LINE_SMOOTH);
    glDisable(GL_BLEND);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 16, 24, centre);
        // inside the square a plain point would fill, but every part of it is past the radius
        mgl_pixel_at(px, &t, 19, 27, corner);
        // its corner nearest the centre is 3.6 away, its farthest 5
        mgl_pixel_at(px, &t, 18, 27, edge);
        mgl_pixel_at(px, &t, 26, 24, far_);
        mgl_pixel_at(px, &t, 16, 7, row7);
        mgl_pixel_at(px, &t, 16, 8, row8);
        mgl_pixel_at(px, &t, 16, 5, row5);
        mgl_pixel_at(px, &t, 16, 10, row10);
    }
    free(px);

    CHECK_MSG(IS(centre, 255, 255, 255), "point centre %d", centre[0]);
    CHECK_MSG(corner[0] < 8, "point square's corner %d", corner[0]);
    CHECK_MSG(edge[0] >= 8 && edge[0] <= 247, "point edge %d, want partial", edge[0]);
    CHECK_MSG(IS(far_, 0, 0, 0), "past the point %d", far_[0]);
    CHECK_MSG(row7[0] >= 40 && row7[0] <= 215, "line row below %d, want about half", row7[0]);
    CHECK_MSG(row8[0] >= 40 && row8[0] <= 215, "line row above %d, want about half", row8[0]);
    CHECK_MSG(IS(row5, 0, 0, 0) && IS(row10, 0, 0, 0), "away from the line %d %d", row5[0], row10[0]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// GL_EXP and GL_EXP2 fog factors
GPU_TEST(fixed_function, exponential_fog_factors)
{
    static const GLfloat blue[4] = { 0, 0, 1, 1 };
    static const struct { GLenum mode; float depth; const char *name; } fogs[2] = {
        { GL_EXP, 2, "exp" }, { GL_EXP2, 3, "exp2" },
    };
    const float density = 0.5f;
    MGLTestTarget t;
    unsigned char p[4];
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-1, 1, -1, 1, 0, 10);
    glMatrixMode(GL_MODELVIEW);

    glEnable(GL_FOG);
    glFogf(GL_FOG_DENSITY, density);
    glFogfv(GL_FOG_COLOR, blue);
    glColor3f(1, 0, 0);

    for (int i = 0; i < 2; i++)
    {
        double dz = density * fogs[i].depth;
        // f = e^-(dz) or e^-(dz)^2; colour is f x red + (1 - f) x blue
        double f = fogs[i].mode == GL_EXP ? exp(-dz) : exp(-dz * dz);

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glFogi(GL_FOG_MODE, fogs[i].mode);
        glLoadIdentity();
        glTranslatef(0, 0, -fogs[i].depth);
        glRectf(-1, -1, 1, 1);

        pixel(&t, 16, 16, p);
        CHECK_MSG(IS(p, U8(f), 0, U8(1 - f)), "%s: %d %d %d, want %d 0 %d", fogs[i].name, p[0], p[1], p[2], U8(f),
                  U8(1 - f));
    }
    glDisable(GL_FOG);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// glAccum GL_LOAD, GL_ACCUM, GL_MULT and GL_RETURN average two frames
GPU_TEST(fixed_function, accumulation_buffer_averages_frames)
{
    MGLTestTarget t;
    GLint bits = 0;
    GLubyte p[4] = { 0 };
    OPEN(t);

    // only the default framebuffer can have an accumulation buffer
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGetIntegerv(GL_ACCUM_RED_BITS, &bits);
    if (bits == 0)
    {
        mgl_drain_errors();
        glAccum(GL_LOAD, 1.0f);
        CHECK_EQ_UINT(glGetError(), GL_INVALID_OPERATION);
        closeCompat(c, &t);
        mgl_test_skip("no accumulation buffer");
        return;
    }

    glClearAccum(0, 0, 0, 0);
    glClear(GL_ACCUM_BUFFER_BIT);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glAccum(GL_LOAD, 0.5f);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glAccum(GL_ACCUM, 0.5f);
    // (0.5, 0, 0.5) halved, then doubled back on the way out
    glAccum(GL_MULT, 0.5f);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glAccum(GL_RETURN, 2.0f);

    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    CHECK_MSG(IS(p, 128, 0, 128), "averaged %d %d %d", p[0], p[1], p[2]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// GL_RETURN writes only inside the scissor box and through the colour mask; GL_ADD adds to every pixel
GPU_TEST(fixed_function, accumulation_return_keeps_to_the_scissor_and_colour_mask)
{
    MGLTestTarget t;
    GLint bits = 0;
    GLubyte in[4] = { 0 }, out[4] = { 0 };
    OPEN(t);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGetIntegerv(GL_ACCUM_RED_BITS, &bits);
    CHECK_MSG(bits >= 16, "accumulation bits %d", bits);

    glClearAccum(0.25f, 0, 0, 0);
    glClear(GL_ACCUM_BUFFER_BIT);
    glAccum(GL_ADD, 0.25f);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    // accumulator is (0.5, 0.25, 0.25, 0.25); only red and alpha may change, inside x 4..7
    glEnable(GL_SCISSOR_TEST);
    glScissor(4, 0, 4, 4);
    glColorMask(GL_TRUE, GL_FALSE, GL_FALSE, GL_TRUE);
    glAccum(GL_RETURN, 1.0f);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_SCISSOR_TEST);

    glReadPixels(5, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, in);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_MSG(abs(in[0] - 128) <= 1 && in[1] == 0 && in[2] == 0 && abs(in[3] - 64) <= 1,
              "inside %d %d %d %d, want 128 0 0 64", in[0], in[1], in[2], in[3]);
    CHECK_MSG(out[0] == 0 && out[1] == 0 && out[2] == 0 && out[3] == 0, "outside %d %d %d %d", out[0], out[1], out[2],
              out[3]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

#endif // MGL_NO_COMPAT_PROFILE
