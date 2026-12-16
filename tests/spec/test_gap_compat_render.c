/*
 * test_gap_compat_render.c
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
 * Fixed-function drawing the way old games use it, checked by the pixels it
 * makes against the GL 4.6 compatibility spec: indexed client arrays of every
 * index type, the old primitive kinds, interleaved arrays, lightmaps and
 * other multitexture chains, alpha test with blending, fog through real
 * depth, several lights at once, the texture matrix, decals and view models,
 * HUD overlays, copies from the framebuffer, the old texture formats,
 * display lists holding state, multipass depth tricks and texture updates
 * between draws.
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

static void at(const unsigned char *px, const MGLTestTarget *t, int x, int y, unsigned char out[4])
{
    memset(out, 0, 4);
    if (px)
        mgl_pixel_at(px, t, x, y, out);
}

#define NEAR(a, b) (abs((int)(a) - (int)(b)) <= 3)
#define IS(p, r, g, b) (NEAR((p)[0], r) && NEAR((p)[1], g) && NEAR((p)[2], b))
#define IS4(p, r, g, b, a) (IS(p, r, g, b) && NEAR((p)[3], a))

#define EXPECT(px, t, x, y, r, g, b, what) \
    do \
    { \
        unsigned char p_[4]; \
        at(px, t, x, y, p_); \
        CHECK_MSG(IS(p_, r, g, b), "%s at %d,%d: %d %d %d, want %d %d %d", what, x, y, p_[0], p_[1], p_[2], r, g, \
                  b); \
    } while (0)

#define EXPECT4(px, t, x, y, r, g, b, a, what) \
    do \
    { \
        unsigned char p_[4]; \
        at(px, t, x, y, p_); \
        CHECK_MSG(IS4(p_, r, g, b, a), "%s at %d,%d: %d %d %d %d, want %d %d %d %d", what, x, y, p_[0], p_[1], \
                  p_[2], p_[3], r, g, b, a); \
    } while (0)

#define OPEN(t) \
    GLMContext c = openCompat(&t); \
    CHECK(c != NULL); \
    if (!c) \
        return

// GL 4.6 compat 10.4, 10.3.10: DrawElements and DrawRangeElements, every index type
GPU_TEST(gap_compat_render, draw_elements_and_draw_range_elements_read_every_index_type)
{
    static const GLubyte colours[8][4] = {
        { 255, 0, 0, 255 },   { 0, 255, 0, 255 },   { 0, 0, 255, 255 },     { 255, 255, 0, 255 },
        { 0, 255, 255, 255 }, { 255, 0, 255, 255 }, { 255, 255, 255, 255 }, { 255, 128, 0, 255 },
    };
    GLfloat pos[32][2];
    GLubyte col[32][4];
    GLubyte ib[8][6];
    GLushort is[8][6];
    GLuint ii[8][6];
    GLushort ebo[18];
    GLuint buf;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    // 4 columns (ubyte, ushort, uint, ushort in a buffer) by 2 rows
    // (DrawElements, DrawRangeElements), one 4x8 quad per cell
    for (int q = 0; q < 8; q++)
    {
        float x0 = (q % 4) * 8 + 2, y0 = (q / 4) * 16 + 4;
        int b = q * 4;

        pos[b][0] = x0;
        pos[b][1] = y0;
        pos[b + 1][0] = x0 + 4;
        pos[b + 1][1] = y0;
        pos[b + 2][0] = x0 + 4;
        pos[b + 2][1] = y0 + 8;
        pos[b + 3][0] = x0;
        pos[b + 3][1] = y0 + 8;
        for (int v = 0; v < 4; v++)
            memcpy(col[b + v], colours[q], 4);
        GLuint idx[6] = { b, b + 1, b + 2, b, b + 2, b + 3 };
        for (int i = 0; i < 6; i++)
        {
            ib[q][i] = (GLubyte)idx[i];
            is[q][i] = (GLushort)idx[i];
            ii[q][i] = idx[i];
        }
    }
    memset(ebo, 0, sizeof(ebo));
    memcpy(ebo + 6, is[3], sizeof(is[3]));
    memcpy(ebo + 12, is[7], sizeof(is[7]));

    pixelOrtho();
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, pos);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, col);

    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_BYTE, ib[0]);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, is[1]);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, ii[2]);
    glDrawRangeElements(GL_TRIANGLES, 16, 19, 6, GL_UNSIGNED_BYTE, ib[4]);
    glDrawRangeElements(GL_TRIANGLES, 20, 23, 6, GL_UNSIGNED_SHORT, is[5]);
    glDrawRangeElements(GL_TRIANGLES, 24, 27, 6, GL_UNSIGNED_INT, ii[6]);

    // indices from a buffer while the vertices stay in client memory
    glGenBuffers(1, &buf);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buf);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(ebo), ebo, GL_STATIC_DRAW);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, (const void *)12);
    glDrawRangeElements(GL_TRIANGLES, 28, 31, 6, GL_UNSIGNED_SHORT, (const void *)24);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    for (int q = 0; q < 8; q++)
    {
        char what[32];

        snprintf(what, sizeof(what), "cell %d", q);
        EXPECT(px, &t, (q % 4) * 8 + 4, (q / 4) * 16 + 8, colours[q][0], colours[q][1], colours[q][2], what);
    }
    EXPECT(px, &t, 7, 8, 0, 0, 0, "gap between cells");
    EXPECT(px, &t, 4, 14, 0, 0, 0, "gap above a cell");
    free(px);

    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDeleteBuffers(1, &buf);
    closeCompat(c, &t);
}

// GL 4.6 compat 10.1.5, 10.1.7, 10.1.9, 10.1.10: polygons, fans, quad strips, quads
GPU_TEST(gap_compat_render, indexed_quads_quad_strips_polygons_and_fans_fill_their_shapes)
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
    OPEN(t);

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

typedef struct { GLfloat v[2]; } V2F;
typedef struct { GLfloat c[3], v[3]; } C3FV3F;
typedef struct { GLfloat t[2]; GLubyte c[4]; GLfloat v[3]; } T2FC4UBV3F;
typedef struct { GLfloat n[3], v[3]; } N3FV3F;

// GL 4.6 compat 10.4: InterleavedArrays sets and clears each array
GPU_TEST(gap_compat_render, interleaved_formats_set_their_arrays_and_draw_with_indices)
{
    static const GLubyte idx[6] = { 0, 1, 2, 0, 2, 3 };
    static const V2F a[4] = { { { 4, 4 } }, { { 12, 4 } }, { { 12, 12 } }, { { 4, 12 } } };
    static const C3FV3F b[4] = {
        { { 0, 1, 0 }, { 20, 4, 0 } }, { { 0, 1, 0 }, { 28, 4, 0 } },
        { { 0, 1, 0 }, { 28, 12, 0 } }, { { 0, 1, 0 }, { 20, 12, 0 } },
    };
    static const T2FC4UBV3F d[4] = {
        { { 0, 0 }, { 255, 128, 255, 255 }, { 4, 20, 0 } },  { { 1, 0 }, { 255, 128, 255, 255 }, { 12, 20, 0 } },
        { { 1, 1 }, { 255, 128, 255, 255 }, { 12, 28, 0 } }, { { 0, 1 }, { 255, 128, 255, 255 }, { 4, 28, 0 } },
    };
    static const N3FV3F e[4] = {
        { { 0.6f, 0, 0.8f }, { 20, 20, 0 } }, { { 0.6f, 0, 0.8f }, { 28, 20, 0 } },
        { { 0.6f, 0, 0.8f }, { 28, 28, 0 } }, { { 0.6f, 0, 0.8f }, { 20, 28, 0 } },
    };
    static const GLubyte yellow[4] = { 255, 255, 0, 255 };
    static const GLfloat black[4] = { 0, 0, 0, 1 };
    static const GLfloat white[4] = { 1, 1, 1, 1 };
    static const GLfloat dir[4] = { 0, 0, 1, 0 };
    GLint stride = -1;
    GLuint tex;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    pixelOrtho();
    glColor4ub(255, 0, 255, 255);
    glInterleavedArrays(GL_V2F, 0, a);
    CHECK(glIsEnabled(GL_VERTEX_ARRAY) && !glIsEnabled(GL_COLOR_ARRAY) && !glIsEnabled(GL_NORMAL_ARRAY) &&
          !glIsEnabled(GL_TEXTURE_COORD_ARRAY));
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_BYTE, idx);

    glInterleavedArrays(GL_C3F_V3F, 0, b);
    CHECK(glIsEnabled(GL_COLOR_ARRAY) && !glIsEnabled(GL_NORMAL_ARRAY));
    glGetIntegerv(GL_COLOR_ARRAY_STRIDE, &stride);
    CHECK_EQ_INT(stride, (int)sizeof(C3FV3F));
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_BYTE, idx);

    tex = tex2D(GL_RGBA8, 1, 1, GL_RGBA, yellow);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glInterleavedArrays(GL_T2F_C4UB_V3F, 0, d);
    CHECK(glIsEnabled(GL_COLOR_ARRAY) && glIsEnabled(GL_TEXTURE_COORD_ARRAY));
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_BYTE, idx);
    glDisable(GL_TEXTURE_2D);

    glEnable(GL_LIGHTING);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, white);
    glLightfv(GL_LIGHT0, GL_POSITION, dir);
    glEnable(GL_LIGHT0);
    glInterleavedArrays(GL_N3F_V3F, 0, e);
    CHECK(glIsEnabled(GL_NORMAL_ARRAY) && !glIsEnabled(GL_COLOR_ARRAY) && !glIsEnabled(GL_TEXTURE_COORD_ARRAY));
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_BYTE, idx);
    glDisable(GL_LIGHTING);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 8, 255, 0, 255, "V2F uses the current colour");
    EXPECT(px, &t, 24, 8, 0, 255, 0, "C3F_V3F colour");
    EXPECT(px, &t, 8, 24, 255, 128, 0, "T2F_C4UB_V3F texture times colour");
    EXPECT(px, &t, 24, 24, 204, 204, 204, "N3F_V3F normal lights");
    EXPECT(px, &t, 16, 16, 0, 0, 0, "between cells");
    free(px);

    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// GL 4.6 compat 16.1: each unit's texture function feeds the next unit;
// 10.3.3 ClientActiveTexture picks the texcoord array per unit
GPU_TEST(gap_compat_render, lightmap_on_unit_one_modulates_the_base_with_its_own_coords)
{
    static const GLfloat pos[4][2] = { { 0, 0 }, { 32, 0 }, { 32, 32 }, { 0, 32 } };
    static const GLfloat tc0[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    static const GLfloat tc1[4][2] = { { 0, 0 }, { 0, 0 }, { 1, 0 }, { 1, 0 } };
    static const GLushort idx[6] = { 0, 1, 2, 0, 2, 3 };
    static const GLubyte base[8] = { 255, 0, 0, 255, 255, 255, 255, 255 };
    static const GLubyte light[2] = { 255, 64 };
    GLuint bt, lt;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    pixelOrtho();
    glActiveTexture(GL_TEXTURE0);
    bt = tex2D(GL_RGBA8, 2, 1, GL_RGBA, base);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glActiveTexture(GL_TEXTURE1);
    lt = tex2D(GL_LUMINANCE, 2, 1, GL_LUMINANCE, light);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, pos);
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, 0, tc0);
    glClientActiveTexture(GL_TEXTURE1);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, 0, tc1);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, idx);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 8, 255, 0, 0, "red base, full light");
    EXPECT(px, &t, 24, 8, 255, 255, 255, "white base, full light");
    EXPECT(px, &t, 8, 24, 64, 0, 0, "red base, dim light");
    EXPECT(px, &t, 24, 24, 64, 64, 64, "white base, dim light");
    free(px);

    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glClientActiveTexture(GL_TEXTURE0);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisable(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &bt);
    glDeleteTextures(1, &lt);
    closeCompat(c, &t);
}

// GL 4.6 compat 16.1, table 16.1: replace, then add, then modulate
GPU_TEST(gap_compat_render, three_units_chain_replace_add_and_modulate)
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
    OPEN(t);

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

// GL 4.6 compat 17.3.2: the alpha test comes before the depth test and blending
GPU_TEST(gap_compat_render, alpha_test_drops_fragments_before_blending_and_depth_writes)
{
    static const GLubyte alpha[4] = { 0, 102, 153, 255 };
    GLuint tex;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    pixelOrtho();
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    tex = tex2D(GL_ALPHA, 4, 1, GL_ALPHA, alpha);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4ub(255, 0, 0, 255);
    texQuad(0, 0, 32, 32, 0);

    // farther away: shows only where the first draw left no depth
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glColor4ub(0, 255, 0, 255);
    texQuad(0, 0, 32, 32, -0.5f);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 4, 16, 0, 255, 0, "alpha 0 dropped");
    EXPECT(px, &t, 12, 16, 0, 255, 0, "alpha 0.4 dropped");
    EXPECT(px, &t, 20, 16, 153, 0, 102, "alpha 0.6 blended");
    EXPECT(px, &t, 28, 16, 255, 0, 0, "alpha 1 opaque");
    free(px);

    glDisable(GL_ALPHA_TEST);
    glDisable(GL_DEPTH_TEST);
    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

static void fogPair(void)
{
    glClear(GL_COLOR_BUFFER_BIT);
    glBegin(GL_QUADS);
    glVertex3f(-1, -1, -10);
    glVertex3f(0, -1, -10);
    glVertex3f(0, 1, -10);
    glVertex3f(-1, 1, -10);
    glVertex3f(0, -1, -20);
    glVertex3f(1, -1, -20);
    glVertex3f(1, 1, -20);
    glVertex3f(0, 1, -20);
    glEnd();
}

// GL 4.6 compat 16.4: fog factor from the eye distance, for each mode
GPU_TEST(gap_compat_render, linear_exp_and_exp2_fog_follow_eye_distance)
{
    static const GLfloat blue[4] = { 0, 0, 1, 1 };
    static const GLubyte green[4] = { 0, 255, 0, 255 };
    GLuint tex;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-1, 1, -1, 1, 0, 100);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glEnable(GL_FOG);
    glFogfv(GL_FOG_COLOR, blue);
    glColor4ub(255, 0, 0, 255);

    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 40);
    fogPair();
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 16, 191, 0, 64, "linear at 10");
    EXPECT(px, &t, 24, 16, 128, 0, 128, "linear at 20");
    free(px);

    glFogi(GL_FOG_MODE, GL_EXP);
    glFogf(GL_FOG_DENSITY, 0.0693147f);
    fogPair();
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 16, 128, 0, 128, "exp at 10");
    EXPECT(px, &t, 24, 16, 64, 0, 191, "exp at 20");
    free(px);

    glFogi(GL_FOG_MODE, GL_EXP2);
    glFogf(GL_FOG_DENSITY, 0.0832555f);
    fogPair();
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 16, 128, 0, 128, "exp2 at 10");
    EXPECT(px, &t, 24, 16, 16, 0, 239, "exp2 at 20");
    free(px);

    // fog applies to the textured colour
    tex = tex2D(GL_RGBA8, 1, 1, GL_RGBA, green);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    fogPair();
    glDisable(GL_TEXTURE_2D);
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 16, 0, 128, 128, "exp2 over a texture");
    free(px);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDisable(GL_FOG);
    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// GL 4.6 compat 12.2.1: directional, attenuated point and spot lights sum
GPU_TEST(gap_compat_render, directional_point_and_spot_lights_add_on_one_surface)
{
    static const GLfloat black[4] = { 0, 0, 0, 1 };
    static const GLfloat white[4] = { 1, 1, 1, 1 };
    static const GLfloat red[4] = { 1, 0, 0, 1 };
    static const GLfloat green[4] = { 0, 1, 0, 1 };
    static const GLfloat blue[4] = { 0, 0, 1, 1 };
    static const GLfloat dir[4] = { 0, 0, 1, 0 };
    static const GLfloat above[4] = { 16, 16, 8, 1 };
    static const GLfloat down[3] = { 0, 0, -1 };
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    pixelOrtho();
    glEnable(GL_LIGHTING);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, white);

    glLightfv(GL_LIGHT0, GL_DIFFUSE, red);
    glLightfv(GL_LIGHT0, GL_POSITION, dir);

    // every corner is sqrt(192) away with N.L = 1/sqrt(3); this gives 0.5
    glLightfv(GL_LIGHT1, GL_DIFFUSE, green);
    glLightfv(GL_LIGHT1, GL_POSITION, above);
    glLightf(GL_LIGHT1, GL_CONSTANT_ATTENUATION, 0);
    glLightf(GL_LIGHT1, GL_LINEAR_ATTENUATION, 1.0f / 12.0f);

    // corners sit 54.7 degrees off the spot axis
    glLightfv(GL_LIGHT2, GL_DIFFUSE, blue);
    glLightfv(GL_LIGHT2, GL_POSITION, above);
    glLightfv(GL_LIGHT2, GL_SPOT_DIRECTION, down);
    glLightf(GL_LIGHT2, GL_SPOT_CUTOFF, 60);
    glLightf(GL_LIGHT2, GL_SPOT_EXPONENT, 1);

    glLightfv(GL_LIGHT3, GL_DIFFUSE, white);
    glLightfv(GL_LIGHT3, GL_POSITION, above);
    glLightfv(GL_LIGHT3, GL_SPOT_DIRECTION, down);
    glLightf(GL_LIGHT3, GL_SPOT_CUTOFF, 30);

    for (int i = 0; i < 4; i++)
        glEnable(GL_LIGHT0 + i);

    glNormal3f(0, 0, 1);
    glBegin(GL_QUADS);
    glVertex2f(8, 8);
    glVertex2f(24, 8);
    glVertex2f(24, 24);
    glVertex2f(8, 24);
    glEnd();
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 16, 16, 255, 128, 85, "red + green / 2 + blue / 3");
    free(px);

    for (int i = 0; i < 4; i++)
        glDisable(GL_LIGHT0 + i);
    glDisable(GL_LIGHTING);
    closeCompat(c, &t);
}

static void fullTexQuad(void)
{
    texQuad(0, 0, 32, 32, 0);
}

// GL 4.6 compat 12.1.1, 12.1.3: the texture matrix, per unit, also after texgen
GPU_TEST(gap_compat_render, texture_matrix_moves_coords_per_unit_and_after_texgen)
{
    static const GLubyte rg[8] = { 255, 0, 0, 255, 0, 255, 0, 255 };
    static const GLfloat plane[4] = { 1.0f / 32, 0, 0, 0 };
    GLint depth = 0;
    GLuint tex;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    pixelOrtho();
    tex = tex2D(GL_RGBA8, 2, 1, GL_RGBA, rg);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);

    glMatrixMode(GL_TEXTURE);
    glPushMatrix();
    glTranslatef(0.5f, 0, 0);
    glGetIntegerv(GL_TEXTURE_STACK_DEPTH, &depth);
    CHECK_EQ_INT(depth, 2);
    glMatrixMode(GL_MODELVIEW);
    fullTexQuad();
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 16, 0, 255, 0, "shifted left half");
    EXPECT(px, &t, 24, 16, 255, 0, 0, "shifted right half wraps");
    free(px);

    glMatrixMode(GL_TEXTURE);
    glPopMatrix();
    // unit 1's matrix must not touch unit 0
    glActiveTexture(GL_TEXTURE1);
    glTranslatef(0.5f, 0, 0);
    glActiveTexture(GL_TEXTURE0);
    glMatrixMode(GL_MODELVIEW);
    fullTexQuad();
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 16, 255, 0, 0, "popped left half");
    EXPECT(px, &t, 24, 16, 0, 255, 0, "popped right half");
    free(px);

    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
    glTexGenfv(GL_S, GL_OBJECT_PLANE, plane);
    glEnable(GL_TEXTURE_GEN_S);
    glMatrixMode(GL_TEXTURE);
    glTranslatef(0.5f, 0, 0);
    glMatrixMode(GL_MODELVIEW);
    fullTexQuad();
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 8, 16, 0, 255, 0, "texgen then matrix, left");
    EXPECT(px, &t, 24, 16, 255, 0, 0, "texgen then matrix, right");
    free(px);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDisable(GL_TEXTURE_GEN_S);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glActiveTexture(GL_TEXTURE1);
    glLoadIdentity();
    glActiveTexture(GL_TEXTURE0);
    glMatrixMode(GL_MODELVIEW);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

static void slantedQuad(float x0, float y0, float x1, float y1)
{
    glBegin(GL_QUADS);
    glVertex3f(x0, y0, 0);
    glVertex3f(x1, y0, 0);
    glVertex3f(x1, y1, 0);
    glVertex3f(x0, y1, 0);
    glEnd();
}

// GL 4.6 compat 14.6.5: polygon offset on a sloped wall
GPU_TEST(gap_compat_render, polygon_offset_moves_a_coplanar_decal_in_front_or_behind)
{
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-1, 1, -1, 1, 1, 10);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0, 0, -2);
    glRotatef(30, 0, 1, 0);
    glEnable(GL_DEPTH_TEST);

    glColor4ub(255, 0, 0, 255);
    slantedQuad(-1.5f, -1.5f, 1.5f, 1.5f);

    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1, -1);
    glColor4ub(0, 255, 0, 255);
    slantedQuad(-1.2f, -0.5f, -0.2f, 0.5f);
    glPolygonOffset(1, 1);
    glColor4ub(0, 0, 255, 255);
    slantedQuad(0.3f, -0.5f, 1.3f, 0.5f);
    glDisable(GL_POLYGON_OFFSET_FILL);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 10, 16, 0, 255, 0, "pulled-in decal");
    EXPECT(px, &t, 20, 16, 255, 0, 0, "pushed-back decal hidden");
    EXPECT(px, &t, 16, 26, 255, 0, 0, "bare wall");
    free(px);

    glPolygonOffset(0, 0);
    glDisable(GL_DEPTH_TEST);
    closeCompat(c, &t);
}

static void flatQuad(float h, float z)
{
    glBegin(GL_QUADS);
    glVertex3f(-h, -h, z);
    glVertex3f(h, -h, z);
    glVertex3f(h, h, z);
    glVertex3f(-h, h, z);
    glEnd();
}

// GL 4.6 compat 13.8.1: DepthRange squeezes the written depth
GPU_TEST(gap_compat_render, a_view_model_in_a_near_depth_range_stays_in_front)
{
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-1, 1, -1, 1, 1, 10);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glEnable(GL_DEPTH_TEST);

    glDepthRange(0.1, 1);
    glColor4ub(255, 0, 0, 255);
    flatQuad(2, -1.5f);
    // the gun is farther in eye space but drawn in the near range
    glDepthRange(0, 0.1);
    glColor4ub(0, 255, 0, 255);
    flatQuad(2, -8);
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 16, 16, 0, 255, 0, "view model over the world");
    EXPECT(px, &t, 2, 2, 255, 0, 0, "world around it");
    free(px);

    // depth 0.185, between the gun's 0.097 and the world's 0.433
    glDepthRange(0, 1);
    glColor4ub(0, 0, 255, 255);
    flatQuad(2, -1.2f);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 16, 16, 0, 255, 0, "view model depth was written squeezed");
    EXPECT(px, &t, 2, 2, 0, 0, 255, "world depth was written squeezed");
    free(px);

    glDisable(GL_DEPTH_TEST);
    closeCompat(c, &t);
}

// GL 4.6 compat 12.1.1: push and pop around a 2D overlay
GPU_TEST(gap_compat_render, an_ortho_hud_inside_push_and_pop_leaves_the_3d_matrices)
{
    GLfloat proj[16];
    GLint pd = 0, md = 0, mode = 0;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-1, 1, -1, 1, 1, 10);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0, 0, -5);
    glEnable(GL_DEPTH_TEST);
    glColor4ub(255, 0, 0, 255);
    flatQuad(1, 0);

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, 32, 0, 32, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(1, 1, 1, 0.5f);
    glRectf(0, 0, 14, 14);
    glDisable(GL_BLEND);
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 4, 4, 128, 128, 128, "HUD over the background");
    EXPECT(px, &t, 13, 13, 255, 128, 128, "HUD over the object");
    EXPECT(px, &t, 17, 17, 255, 0, 0, "object outside the HUD");
    free(px);

    glGetIntegerv(GL_PROJECTION_STACK_DEPTH, &pd);
    glGetIntegerv(GL_MODELVIEW_STACK_DEPTH, &md);
    glGetIntegerv(GL_MATRIX_MODE, &mode);
    glGetFloatv(GL_PROJECTION_MATRIX, proj);
    CHECK_EQ_INT(pd, 1);
    CHECK_EQ_INT(md, 1);
    CHECK_EQ_UINT((GLuint)mode, GL_MODELVIEW);
    CHECK_MSG(fabsf(proj[0] - 1) < 1e-4f && fabsf(proj[10] + 11.0f / 9.0f) < 1e-4f, "projection %f %f", proj[0],
              proj[10]);

    // the same object again lands on the same pixels and depths
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glColor4ub(0, 255, 0, 255);
    flatQuad(1, 0);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 17, 17, 0, 255, 0, "object redrawn after the HUD");
    EXPECT(px, &t, 4, 4, 128, 128, 128, "HUD corner untouched");
    free(px);

    glDepthFunc(GL_LESS);
    glDisable(GL_DEPTH_TEST);
    closeCompat(c, &t);
}

// GL 4.6 compat 8.6: CopyTexSubImage2D, into a texture made with internalformat 3
GPU_TEST(gap_compat_render, copy_tex_sub_image_takes_a_framebuffer_region_into_an_old_rgb_texture)
{
    static GLubyte zeros[16 * 16 * 3];
    GLuint tex;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    pixelOrtho();
    tex = tex2D(3, 16, 16, GL_RGB, zeros);

    glColor4ub(255, 0, 0, 255);
    glRectf(0, 0, 16, 32);
    glColor4ub(0, 255, 0, 255);
    glRectf(16, 0, 32, 32);
    // framebuffer columns 12..19 go to texel columns 4..11
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 4, 0, 12, 0, 8, 16);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    fullTexQuad();
    glDisable(GL_TEXTURE_2D);

    // each texel is 2 pixels wide
    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 5, 10, 0, 0, 0, "texel 2 untouched");
    EXPECT(px, &t, 9, 10, 255, 0, 0, "texel 4");
    EXPECT(px, &t, 15, 10, 255, 0, 0, "texel 7");
    EXPECT(px, &t, 17, 10, 0, 255, 0, "texel 8");
    EXPECT(px, &t, 23, 10, 0, 255, 0, "texel 11");
    EXPECT(px, &t, 25, 10, 0, 0, 0, "texel 12 untouched");
    free(px);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// GL 4.6 compat 8.5, table 8.18: 1..4 mean LUMINANCE, LUMINANCE_ALPHA,
// RGB and RGBA; 16.1 REPLACE keeps only the components the format has
GPU_TEST(gap_compat_render, numeric_and_unsized_internal_formats_sample_as_their_base_format)
{
    static const GLubyte texel[4] = { 200, 100, 50, 128 };
    static const GLint formats[9] = { 1, GL_LUMINANCE, 2, GL_LUMINANCE_ALPHA, 3, GL_RGB, 4, GL_RGBA, GL_INTENSITY };
    static const GLubyte want[9][4] = {
        { 200, 200, 200, 40 },  { 200, 200, 200, 40 }, { 200, 200, 200, 128 },
        { 200, 200, 200, 128 }, { 200, 100, 50, 40 },  { 200, 100, 50, 40 },
        { 200, 100, 50, 128 },  { 200, 100, 50, 128 }, { 200, 200, 200, 200 },
    };
    GLuint tex[9];
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    pixelOrtho();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glColor4ub(10, 20, 30, 40);
    for (int i = 0; i < 9; i++)
    {
        tex[i] = tex2D(formats[i], 1, 1, GL_RGBA, texel);
        texQuad(i * 3, 0, i * 3 + 3, 32, 0);
    }
    glDisable(GL_TEXTURE_2D);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    for (int i = 0; i < 9; i++)
    {
        char what[32];

        snprintf(what, sizeof(what), "internalformat 0x%x", formats[i]);
        EXPECT4(px, &t, i * 3 + 1, 16, want[i][0], want[i][1], want[i][2], want[i][3], what);
    }
    free(px);

    glDeleteTextures(9, tex);
    closeCompat(c, &t);
}

// GL 4.6 compat 8.11.3: sizes of the stored components, zero for missing ones
GPU_TEST(gap_compat_render, old_formats_report_luminance_and_intensity_sizes)
{
    static const GLubyte texel[4] = { 200, 100, 50, 128 };
    GLint red = -1, alpha = -1, lum = -1, inten = -1;
    GLuint tex[3];
    MGLTestTarget t;
    OPEN(t);

    tex[0] = tex2D(3, 1, 1, GL_RGBA, texel);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_RED_SIZE, &red);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_ALPHA_SIZE, &alpha);
    CHECK_MSG(red > 0 && alpha == 0, "internalformat 3: red %d alpha %d", red, alpha);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    tex[1] = tex2D(2, 1, 1, GL_RGBA, texel);
    red = alpha = -1;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_LUMINANCE_SIZE, &lum);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_RED_SIZE, &red);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_ALPHA_SIZE, &alpha);
    CHECK_MSG(lum > 0 && red == 0 && alpha > 0, "internalformat 2: luminance %d red %d alpha %d", lum, red, alpha);

    tex[2] = tex2D(GL_INTENSITY, 1, 1, GL_RGBA, texel);
    red = alpha = -1;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTENSITY_SIZE, &inten);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_RED_SIZE, &red);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_ALPHA_SIZE, &alpha);
    CHECK_MSG(inten > 0 && red == 0 && alpha == 0, "INTENSITY: intensity %d red %d alpha %d", inten, red, alpha);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(3, tex);
    closeCompat(c, &t);
}

// GL 4.6 compat 21.4: a list stores the commands; state changes in it
// persist after CallList, and BindTexture keeps the name, not the texels
GPU_TEST(gap_compat_render, a_display_list_replays_its_texture_bind_matrix_push_and_colour)
{
    static const GLubyte redPx[4] = { 255, 0, 0, 255 };
    static const GLubyte greenPx[4] = { 0, 255, 0, 255 };
    static const GLubyte yellowPx[4] = { 255, 255, 0, 255 };
    GLuint red, green, list;
    GLint bound = 0, md = 0;
    GLfloat cur[4] = { 0 };
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    pixelOrtho();
    red = tex2D(GL_RGBA8, 1, 1, GL_RGBA, redPx);
    green = tex2D(GL_RGBA8, 1, 1, GL_RGBA, greenPx);
    glBindTexture(GL_TEXTURE_2D, red);

    list = glGenLists(1);
    glNewList(list, GL_COMPILE_AND_EXECUTE);
    glBindTexture(GL_TEXTURE_2D, green);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glPushMatrix();
    glTranslatef(8, 0, 0);
    texQuad(0, 0, 8, 8, 0);
    glPopMatrix();
    glDisable(GL_TEXTURE_2D);
    glColor4ub(0, 0, 255, 255);
    glEndList();

    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    CHECK_EQ_UINT((GLuint)bound, green);
    glGetFloatv(GL_CURRENT_COLOR, cur);
    CHECK_MSG(cur[0] == 0 && cur[1] == 0 && cur[2] == 1, "colour after compile-and-execute %f %f %f", cur[0],
              cur[1], cur[2]);

    glBindTexture(GL_TEXTURE_2D, red);
    glTranslatef(0, 16, 0);
    glColor4ub(255, 255, 255, 255);
    glCallList(list);
    glGetIntegerv(GL_MODELVIEW_STACK_DEPTH, &md);
    CHECK_EQ_INT(md, 1);
    // texturing is off and the colour blue again, both set by the list
    glRectf(0, 0, 4, 4);

    glBindTexture(GL_TEXTURE_2D, green);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, yellowPx);
    glLoadIdentity();
    glTranslatef(16, 0, 0);
    glCallList(list);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 12, 4, 0, 255, 0, "compile and execute drew");
    EXPECT(px, &t, 12, 20, 0, 255, 0, "call list bound its own texture");
    EXPECT(px, &t, 2, 18, 0, 0, 255, "state left by the list");
    EXPECT(px, &t, 28, 4, 255, 255, 0, "list sees the new texels");
    EXPECT(px, &t, 4, 4, 0, 0, 0, "push and pop kept the offset inside");
    free(px);

    glDeleteLists(list, 1);
    glDeleteTextures(1, &red);
    glDeleteTextures(1, &green);
    closeCompat(c, &t);
}

// GL 4.6 compat 17.4.2: colour and depth masks; 17.3.4 EQUAL on the same vertices
GPU_TEST(gap_compat_render, depth_prepass_then_equal_additive_passes_with_masks)
{
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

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

// GL 4.6 compat 8.5, 8.6: texel changes apply to later draws only
GPU_TEST(gap_compat_render, texture_updates_between_draws_keep_each_draws_texels)
{
    static const GLubyte redPx[4] = { 255, 0, 0, 255 };
    static const GLubyte greenPx[4] = { 0, 255, 0, 255 };
    static const GLubyte bluePx[16] = { 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255 };
    GLuint tex;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    pixelOrtho();
    tex = tex2D(GL_RGBA8, 1, 1, GL_RGBA, redPx);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    texQuad(0, 0, 10, 32, 0);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, greenPx);
    texQuad(11, 0, 21, 32, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, bluePx);
    texQuad(22, 0, 32, 32, 0);
    glDisable(GL_TEXTURE_2D);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 5, 16, 255, 0, 0, "before the sub-image update");
    EXPECT(px, &t, 16, 16, 0, 255, 0, "after the sub-image update");
    EXPECT(px, &t, 27, 16, 0, 0, 255, "after re-specifying");
    free(px);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// GL 4.6 compat 8.14.5: GENERATE_MIPMAP also follows CopyTexSubImage
GPU_TEST(gap_compat_render, generate_mipmap_remakes_levels_after_a_framebuffer_copy)
{
    static GLubyte redPx[4 * 4 * 4];
    GLuint tex;
    MGLTestTarget t;
    unsigned char *px;
    OPEN(t);

    for (int i = 0; i < 16; i++)
    {
        redPx[i * 4] = 255;
        redPx[i * 4 + 3] = 255;
    }
    pixelOrtho();
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, redPx);

    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 4, 4);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    // 4x4 texels on one pixel picks level 2
    texQuad(20, 20, 21, 21, 0);
    texQuad(8, 8, 12, 12, 0);
    glDisable(GL_TEXTURE_2D);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    EXPECT(px, &t, 20, 20, 0, 255, 0, "level 2 remade from the copy");
    EXPECT(px, &t, 10, 10, 0, 255, 0, "level 0 holds the copy");
    free(px);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

#endif // MGL_NO_COMPAT_PROFILE
