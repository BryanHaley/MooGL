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
 * Compatibility profile pixel operations, fixed-function texturing, texture
 * coordinate generation, evaluators, legacy vertex arrays, selection,
 * feedback and shadow mapping.
 */

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"
#include "legacy_gl.h"

#ifndef MGL_NO_COMPAT_PROFILE

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);

extern void glPixelTransferf(GLenum pname, GLfloat param);
extern void glPixelTransferi(GLenum pname, GLint param);
extern void glPixelMapfv(GLenum map, GLsizei mapsize, const GLfloat *values);
extern void glMapGrid1f(GLint un, GLfloat u1, GLfloat u2);
extern void glEvalMesh1(GLenum mode, GLint i1, GLint i2);
extern void glEvalCoord1f(GLfloat u);
extern void glPassThrough(GLfloat token);
extern void glTexCoord1f(GLfloat s);
extern void glGetTexGenfv(GLenum coord, GLenum pname, GLfloat *params);
extern void glHistogram(GLenum target, GLsizei width, GLenum internalformat, GLboolean sink);
extern void glGetHistogram(GLenum target, GLboolean reset, GLenum format, GLenum type, void *values);
extern void glMinmax(GLenum target, GLenum internalformat, GLboolean sink);
extern void glGetMinmax(GLenum target, GLboolean reset, GLenum format, GLenum type, void *values);

#define W 32
#define H 32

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

    if (!mgl_target_create(t, W, H, GL_RGBA8, 1))
    {
        MGLsetCurrentContext(was);
        destroyGLMContext(c);
        return NULL;
    }

    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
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

#define NEAR(a, b) (abs((int)(a) - (int)(b)) <= 3)
#define IS(p, r, g, b) (NEAR((p)[0], r) && NEAR((p)[1], g) && NEAR((p)[2], b))

#define EXPECT(t, x, y, r, g, b, what)                                                                    \
    do {                                                                                                  \
        unsigned char _p[4];                                                                              \
        pixel(t, x, y, _p);                                                                               \
        CHECK_MSG(IS(_p, r, g, b), "%s at %d,%d: %d %d %d, want %d %d %d", what, x, y, _p[0], _p[1], _p[2], \
                  r, g, b);                                                                               \
    } while (0)

static void windowOrtho(void)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, W, 0, H, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

// a 2x2 texture: red, green / blue, white
static GLuint checker(void)
{
    static const GLubyte px[16] = { 255,0,0,255,  0,255,0,255,  0,0,255,255,  255,255,255,255 };
    GLuint tex;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return tex;
}

static GLuint solid(GLenum target, const GLubyte rgba[4])
{
    GLuint tex;

    glGenTextures(1, &tex);
    glBindTexture(target, tex);
    glTexImage2D(target, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return tex;
}

// glBitmap rows from glRasterPos
GPU_TEST(legacy_pixels, bitmaps_tile_from_raster_pos_with_padded_rows)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    // 8x8, lower-left 4x4 lit; each row padded to 4 bytes by the default unpack alignment
    GLubyte glyph[8 * 4];
    GLfloat pos[4];

    CHECK(c != NULL);
    if (!c)
        return;

    memset(glyph, 0xFF, sizeof glyph);
    for (int r = 0; r < 8; r++)
        glyph[r * 4] = r < 4 ? 0xF0 : 0x00;

    windowOrtho();
    for (int row = 0; row < 2; row++)
    {
        glColor3f(1, 1, 1);
        glRasterPos2i(0, row * 16);
        // the colour was taken at glRasterPos
        glColor3f(1, 0, 0);
        for (int col = 0; col < 4; col++)
            glBitmap(8, 8, 0, 0, 8, 0, glyph);
    }
    glGetFloatv(GL_CURRENT_RASTER_POSITION, pos);
    CHECK_MSG(pos[0] == 32.0f && pos[1] == 16.0f, "raster pos %g %g, want 32 16", pos[0], pos[1]);

    for (int row = 0; row < 2; row++)
        for (int col = 0; col < 4; col++)
        {
            int x = col * 8, y = row * 16;

            EXPECT(&t, x + 1, y + 1, 255, 255, 255, "lit bit");
            EXPECT(&t, x + 6, y + 1, 0, 0, 0, "clear bit");
            EXPECT(&t, x + 1, y + 6, 0, 0, 0, "clear row");
        }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// glPixelZoom enlarging and flipping
GPU_TEST(legacy_pixels, draw_pixels_zooms_and_flips_padded_rows)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLubyte want[2][3][3] = {
        { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 } },
        { { 255, 255, 0 }, { 0, 255, 255 }, { 255, 0, 255 } },
    };
    // 3x2 RGB, rows are 9 bytes padded to 12 at the default alignment of 4
    GLubyte img[24];

    CHECK(c != NULL);
    if (!c)
        return;

    memset(img, 0xEE, sizeof img);
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 3; i++)
            memcpy(&img[j * 12 + i * 3], want[j][i], 3);

    windowOrtho();
    glPixelZoom(4, 4);
    glRasterPos2i(2, 2);
    glDrawPixels(3, 2, GL_RGB, GL_UNSIGNED_BYTE, img);

    // negative zoom grows down and left from the raster position
    glPixelZoom(-4, -4);
    glRasterPos2i(30, 30);
    glDrawPixels(3, 2, GL_RGB, GL_UNSIGNED_BYTE, img);
    glPixelZoom(1, 1);

    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 3; i++)
        {
            const GLubyte *w = want[j][i];

            EXPECT(&t, 4 + 4 * i, 4 + 4 * j, w[0], w[1], w[2], "zoomed");
            EXPECT(&t, 27 - 4 * i, 27 - 4 * j, w[0], w[1], w[2], "flipped");
        }
    EXPECT(&t, 15, 4, 0, 0, 0, "past the zoomed image");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// glReadPixels into GL_BGR and GL_BGRA
GPU_TEST(legacy_pixels, read_pixels_packs_bgr_and_bgra_rows)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    GLubyte want[2][3][3];
    GLubyte buf[32];

    CHECK(c != NULL);
    if (!c)
        return;

    glEnable(GL_SCISSOR_TEST);
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 3; i++)
        {
            GLubyte *w = want[j][i];

            w[0] = (GLubyte)(10 + 40 * i);
            w[1] = (GLubyte)(20 + 100 * j);
            w[2] = (GLubyte)(200 - 30 * i - 50 * j);
            glScissor(i, j, 1, 1);
            glClearColor(w[0] / 255.0f, w[1] / 255.0f, w[2] / 255.0f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
    glDisable(GL_SCISSOR_TEST);

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    memset(buf, 0xAB, sizeof buf);
    glReadPixels(0, 0, 3, 2, GL_BGR, GL_UNSIGNED_BYTE, buf);
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 3; i++)
        {
            const GLubyte *p = &buf[j * 9 + i * 3];

            CHECK_MSG(p[0] == want[j][i][2] && p[1] == want[j][i][1] && p[2] == want[j][i][0],
                      "BGR %d,%d: %d %d %d", i, j, p[0], p[1], p[2]);
        }
    CHECK_EQ_UINT(buf[18], 0xAB);

    memset(buf, 0xAB, sizeof buf);
    glReadPixels(0, 0, 3, 2, GL_BGRA, GL_UNSIGNED_BYTE, buf);
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 3; i++)
        {
            const GLubyte *p = &buf[j * 12 + i * 4];

            CHECK_MSG(p[0] == want[j][i][2] && p[1] == want[j][i][1] && p[2] == want[j][i][0] && p[3] == 255,
                      "BGRA %d,%d: %d %d %d %d", i, j, p[0], p[1], p[2], p[3]);
        }
    CHECK_EQ_UINT(buf[24], 0xAB);

    // at alignment 4 a 9-byte row steps 12 bytes, leaving the gap alone
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    memset(buf, 0xAB, sizeof buf);
    glReadPixels(0, 0, 3, 2, GL_BGR, GL_UNSIGNED_BYTE, buf);
    CHECK(buf[9] == 0xAB && buf[10] == 0xAB && buf[11] == 0xAB);
    CHECK(buf[12] == want[1][0][2] && buf[13] == want[1][0][1] && buf[14] == want[1][0][0]);
    CHECK_EQ_UINT(buf[21], 0xAB);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

static void drawBlock(int x, int y, const GLubyte rgb[3])
{
    GLubyte img[4 * 4 * 4];

    for (int i = 0; i < 16; i++)
    {
        memcpy(&img[i * 4], rgb, 3);
        img[i * 4 + 3] = 255;
    }
    glRasterPos2i(x, y);
    glDrawPixels(4, 4, GL_RGBA, GL_UNSIGNED_BYTE, img);
}

// glPixelTransfer scale and bias
GPU_TEST(legacy_pixels, pixel_transfer_scales_and_biases_draws_and_reads)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLubyte col[3] = { 200, 100, 50 };
    GLubyte lum[4] = { 0 };

    CHECK(c != NULL);
    if (!c)
        return;

    windowOrtho();

    // only the red channel
    glPixelTransferf(GL_GREEN_SCALE, 0.0f);
    glPixelTransferf(GL_BLUE_SCALE, 0.0f);
    drawBlock(2, 2, col);
    glPixelTransferf(GL_GREEN_SCALE, 1.0f);
    glPixelTransferf(GL_BLUE_SCALE, 1.0f);
    EXPECT(&t, 3, 3, 200, 0, 0, "red only");

    // green 100/255 + 0.25 = 0.642
    glPixelTransferf(GL_GREEN_BIAS, 0.25f);
    drawBlock(10, 2, col);
    glPixelTransferf(GL_GREEN_BIAS, 0.0f);
    EXPECT(&t, 11, 3, 200, 164, 50, "green bias");

    // a luminance read sums the scaled channels: .3*200 + .59*100 + .11*50 = 124.5
    drawBlock(18, 2, col);
    glPixelTransferf(GL_RED_SCALE, 0.3f);
    glPixelTransferf(GL_GREEN_SCALE, 0.59f);
    glPixelTransferf(GL_BLUE_SCALE, 0.11f);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(19, 3, 2, 2, GL_LUMINANCE, GL_UNSIGNED_BYTE, lum);
    glPixelTransferf(GL_RED_SCALE, 1.0f);
    glPixelTransferf(GL_GREEN_SCALE, 1.0f);
    glPixelTransferf(GL_BLUE_SCALE, 1.0f);
    for (int i = 0; i < 4; i++)
        CHECK_MSG(abs(lum[i] - 125) <= 3, "luminance %d: %d, want 124.5", i, lum[i]);

    // the draw path is back to plain
    drawBlock(26, 2, col);
    EXPECT(&t, 27, 3, 200, 100, 50, "after reset");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// glPixelMap with GL_MAP_COLOR
GPU_TEST(legacy_pixels, pixel_map_inverts_colours_when_map_color_is_on)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLubyte col[3] = { 200, 100, 50 };
    GLfloat invert[256];

    CHECK(c != NULL);
    if (!c)
        return;

    for (int i = 0; i < 256; i++)
        invert[i] = 1.0f - i / 255.0f;

    windowOrtho();
    glPixelMapfv(GL_PIXEL_MAP_R_TO_R, 256, invert);
    glPixelMapfv(GL_PIXEL_MAP_G_TO_G, 256, invert);
    glPixelMapfv(GL_PIXEL_MAP_B_TO_B, 256, invert);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    // the maps do nothing until GL_MAP_COLOR is on
    drawBlock(2, 2, col);
    EXPECT(&t, 3, 3, 200, 100, 50, "map colour off");

    glPixelTransferi(GL_MAP_COLOR, GL_TRUE);
    drawBlock(10, 2, col);
    glPixelTransferi(GL_MAP_COLOR, GL_FALSE);
    EXPECT(&t, 11, 3, 55, 155, 205, "inverted");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// Imaging subset: colour matrix, histogram, minmax
GPU_TEST(legacy_pixels, imaging_subset_colour_matrix_histogram_and_minmax)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    // rows of the luminance matrix, column-major: every output channel is .3R + .59G + .11B
    static const GLfloat lum[16] = { 0.30f, 0.30f, 0.30f, 0.0f,  0.59f, 0.59f, 0.59f, 0.0f,
                                     0.11f, 0.11f, 0.11f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f };
    static const GLubyte col[3] = { 200, 100, 50 };
    GLint hist[256];
    GLubyte mm[2][4];
    const char *ext;

    CHECK(c != NULL);
    if (!c)
        return;

    ext = (const char *)glGetString(GL_EXTENSIONS);
    if (!ext || !strstr(ext, "GL_ARB_imaging"))
    {
        closeCompat(c, &t);
        SKIP("GL_ARB_imaging is not advertised");
    }

    windowOrtho();
    glMatrixMode(GL_COLOR);
    glLoadMatrixf(lum);
    glMatrixMode(GL_MODELVIEW);
    glHistogram(GL_HISTOGRAM, 256, GL_LUMINANCE, GL_FALSE);
    glEnable(GL_HISTOGRAM);
    glMinmax(GL_MINMAX, GL_RGB, GL_FALSE);
    glEnable(GL_MINMAX);

    drawBlock(2, 2, col);

    glMatrixMode(GL_COLOR);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glDisable(GL_HISTOGRAM);
    glDisable(GL_MINMAX);

    // 124.5 in every channel
    EXPECT(&t, 3, 3, 125, 125, 125, "colour matrix");

    memset(hist, 0, sizeof hist);
    glGetHistogram(GL_HISTOGRAM, GL_TRUE, GL_LUMINANCE, GL_INT, hist);
    CHECK_MSG(hist[124] + hist[125] == 16, "histogram bins 124/125: %d %d", hist[124], hist[125]);

    memset(mm, 0, sizeof mm);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetMinmax(GL_MINMAX, GL_TRUE, GL_RGBA, GL_UNSIGNED_BYTE, mm);
    CHECK_MSG(NEAR(mm[0][0], 125) && NEAR(mm[1][0], 125), "minmax red %d %d", mm[0][0], mm[1][0]);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// GL_MODULATE with a lit colour
GPU_TEST(legacy_pixels, lit_colour_modulates_the_texture)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLfloat dir[4] = { 0, 0, 1, 0 };
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glLightfv(GL_LIGHT0, GL_POSITION, dir);
    tex = checker();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    // default material: diffuse 0.8 plus 0.2 x 0.2 ambient = 0.84 -> 214
    glNormal3f(0, 0, 1);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1, -1);
    glTexCoord2f(1, 0); glVertex2f(1, -1);
    glTexCoord2f(1, 1); glVertex2f(1, 1);
    glTexCoord2f(0, 1); glVertex2f(-1, 1);
    glEnd();

    EXPECT(&t, 8, 8, 214, 0, 0, "red texel");
    EXPECT(&t, 24, 8, 0, 214, 0, "green texel");
    EXPECT(&t, 24, 24, 214, 214, 214, "white texel");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// GL_TEXTURE_1D in fixed function
GPU_TEST(legacy_pixels, one_dimensional_texture_picks_the_band)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLubyte bands[4][4] = { { 64, 0, 0, 255 }, { 128, 0, 0, 255 }, { 192, 0, 0, 255 }, { 255, 0, 0, 255 } };
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_1D, tex);
    glTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA8, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, bands);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glEnable(GL_TEXTURE_1D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);

    windowOrtho();
    // four bars, each with one constant coordinate: the reverse order of the bands
    for (int i = 0; i < 4; i++)
    {
        glTexCoord1f((3 - i) * 0.25f + 0.125f);
        glRectf(i * 8.0f, 0, i * 8.0f + 8, 32);
    }
    for (int i = 0; i < 4; i++)
        EXPECT(&t, i * 8 + 4, 16, bands[3 - i][0], 0, 0, "band");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// mip level choice and anisotropy
GPU_TEST(legacy_pixels, mip_level_follows_the_on_screen_size)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLubyte level_rgb[6][3] = {
        { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 255, 0 }, { 0, 255, 255 }, { 255, 0, 255 },
    };
    static GLubyte data[32 * 32 * 4];
    GLfloat largest = 0, got = 0;
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    for (int l = 0; l < 6; l++)
    {
        int s = 32 >> l;

        for (int i = 0; i < s * s; i++)
        {
            memcpy(&data[i * 4], level_rgb[l], 3);
            data[i * 4 + 3] = 255;
        }
        glTexImage2D(GL_TEXTURE_2D, l, GL_RGBA8, s, s, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);

    // the whole 32-texel texture on 16, 8 and 4 pixels: lambda 1, 2, 3 picks that level
    windowOrtho();
    {
        static const int x0[3] = { 0, 16, 24 }, size[3] = { 16, 8, 4 };

        for (int i = 0; i < 3; i++)
        {
            GLfloat a = (GLfloat)x0[i], b = (GLfloat)(x0[i] + size[i]), top = (GLfloat)size[i];

            glBegin(GL_QUADS);
            glTexCoord2f(0, 0); glVertex2f(a, 0);
            glTexCoord2f(1, 0); glVertex2f(b, 0);
            glTexCoord2f(1, 1); glVertex2f(b, top);
            glTexCoord2f(0, 1); glVertex2f(a, top);
            glEnd();
        }
        for (int i = 0; i < 3; i++)
        {
            const GLubyte *w = level_rgb[i + 1];

            EXPECT(&t, x0[i] + size[i] / 2, size[i] / 2, w[0], w[1], w[2], "mip level");
        }
    }

    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &largest);
    CHECK(largest >= 2.0f);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, largest);
    glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, &got);
    CHECK_MSG(got == largest, "anisotropy %g, want %g", got, largest);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// Generic texture compression
GPU_TEST(legacy_pixels, generic_compressed_texture_reports_and_samples)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    GLubyte red[4 * 4 * 4];
    GLint compressed = -1, ifmt = 0, size = 0;
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    for (int i = 0; i < 16; i++)
    {
        red[i * 4] = 255; red[i * 4 + 1] = 0; red[i * 4 + 2] = 0; red[i * 4 + 3] = 255;
    }
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &compressed);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &ifmt);
    CHECK_MSG(compressed == GL_TRUE || compressed == GL_FALSE, "GL_TEXTURE_COMPRESSED %d", compressed);
    if (compressed == GL_TRUE)
    {
        GLint n = 0, *formats;
        int listed = 0;

        // the generic request became one of the listed specific formats
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &size);
        CHECK(size > 0);
        glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &n);
        formats = calloc(n > 0 ? n : 1, sizeof(GLint));
        glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, formats);
        for (int i = 0; i < n; i++)
            listed |= formats[i] == ifmt;
        free(formats);
        CHECK_MSG(listed, "internal format 0x%x is not a listed compressed format", ifmt);
    }
    CHECK_MSG(ifmt != GL_COMPRESSED_RGBA, "internal format stayed the generic GL_COMPRESSED_RGBA");

    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1, -1);
    glTexCoord2f(1, 0); glVertex2f(1, -1);
    glTexCoord2f(1, 1); glVertex2f(1, 1);
    glTexCoord2f(0, 1); glVertex2f(-1, 1);
    glEnd();
    EXPECT(&t, 16, 16, 255, 0, 0, "compressed texel");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// 4 texels across: dark red, red, yellow, white
static GLuint stripes(void)
{
    static const GLubyte px[16] = { 128,0,0,255,  255,0,0,255,  255,255,0,255,  255,255,255,255 };
    GLuint tex;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    return tex;
}

static const GLubyte stripe_rgb[4][3] = { { 128, 0, 0 }, { 255, 0, 0 }, { 255, 255, 0 }, { 255, 255, 255 } };

// Texture coordinate generation: object linear and eye linear
GPU_TEST(legacy_pixels, linear_texgen_uses_object_or_eye_planes)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLfloat oplane[4] = { 0.25f, 0, 0, 0.5f }, splane[4] = { 0.5f, 0, 0, 0.5f };
    static const GLfloat tplane[4] = { 0, 0, 0, 0 };
    GLfloat stored[4] = { 0 };
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    tex = stripes();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);

    // object linear: s = 0.25x + 0.5 over object x in [-2, 2], whatever the modelview
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
    glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
    glTexGenfv(GL_S, GL_OBJECT_PLANE, oplane);
    glTexGenfv(GL_T, GL_OBJECT_PLANE, tplane);
    glMatrixMode(GL_MODELVIEW);
    glScalef(0.5f, 1, 1);
    glRectf(-2, -1, 2, 0);
    glLoadIdentity();
    for (int i = 0; i < 4; i++)
        EXPECT(&t, i * 8 + 4, 8, stripe_rgb[i][0], stripe_rgb[i][1], stripe_rgb[i][2], "object linear");

    // eye linear: the plane is taken through the inverse of the modelview
    // current at glTexGen time, here scale(2): s = 0.25x + 0.5
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    glScalef(2, 1, 1);
    glTexGenfv(GL_S, GL_EYE_PLANE, splane);
    glTexGenfv(GL_T, GL_EYE_PLANE, tplane);
    glLoadIdentity();
    glGetTexGenfv(GL_S, GL_EYE_PLANE, stored);
    CHECK_MSG(fabsf(stored[0] - 0.25f) < 1e-5f && fabsf(stored[3] - 0.5f) < 1e-5f, "eye plane %g %g %g %g",
              stored[0], stored[1], stored[2], stored[3]);
    glRectf(-1, 0, 1, 1);
    EXPECT(&t, 4, 24, 255, 0, 0, "eye linear left");
    EXPECT(&t, 12, 24, 255, 0, 0, "eye linear left");
    EXPECT(&t, 20, 24, 255, 255, 0, "eye linear right");
    EXPECT(&t, 28, 24, 255, 255, 0, "eye linear right");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// a quad of half size h centred at eye (cx, cy, -1)
static void eyeQuad(GLfloat cx, GLfloat cy, GLfloat h)
{
    glBegin(GL_QUADS);
    glVertex2f(cx - h, cy - h);
    glVertex2f(cx + h, cy - h);
    glVertex2f(cx + h, cy + h);
    glVertex2f(cx - h, cy + h);
    glEnd();
}

static void eyeAtMinusOne(void)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-1, 1, -1, 1, 0.5, 2);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0, 0, -1);
}

// Sphere mapping
GPU_TEST(legacy_pixels, sphere_map_texgen_follows_the_normal)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    tex = checker();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
    glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    eyeAtMinusOne();

    // looking down -z, s = nx/2 + 0.5 and t = ny/2 + 0.5; at every corner of
    // these quads s and t stay in (0.55, 0.9) and (0.1, 0.45)
    glNormal3f(0.5f, 0.5f, 0.70710678f);
    eyeQuad(-0.5f, 0, 0.25f);
    glNormal3f(-0.5f, -0.5f, 0.70710678f);
    eyeQuad(0.5f, 0, 0.25f);

    EXPECT(&t, 8, 16, 255, 255, 255, "normal up-right");
    EXPECT(&t, 24, 16, 255, 0, 0, "normal down-left");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// Cube map with reflection and normal map texgen
GPU_TEST(legacy_pixels, cube_map_texgen_picks_the_face)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLubyte face_rgba[6][4] = {
        { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 },
        { 255, 255, 0, 255 }, { 0, 255, 255, 255 }, { 255, 0, 255, 255 },
    };
    // centres, and normals that reflect the view along +X, -X, +Y, -Y, +Z, -Z
    static const GLfloat centre[6][2] = { { -0.5f, 0.5f }, { 0, 0.5f }, { 0.5f, 0.5f },
                                          { -0.5f, -0.5f }, { 0, -0.5f }, { 0.5f, -0.5f } };
    static const GLfloat refl_n[6][3] = { { 1, 0, 1 }, { -1, 0, 1 }, { 0, 1, 1 }, { 0, -1, 1 }, { 0, 0, 1 }, { 1, 0, 0 } };
    static const GLfloat face_n[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    static const GLenum modes[2] = { GL_REFLECTION_MAP, GL_NORMAL_MAP };
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_CUBE_MAP, tex);
    for (int f = 0; f < 6; f++)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, face_rgba[f]);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_CUBE_MAP);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    glEnable(GL_TEXTURE_GEN_R);
    eyeAtMinusOne();

    for (int m = 0; m < 2; m++)
    {
        const char *what = m ? "normal map" : "reflection map";

        glClear(GL_COLOR_BUFFER_BIT);
        glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, modes[m]);
        glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, modes[m]);
        glTexGeni(GL_R, GL_TEXTURE_GEN_MODE, modes[m]);
        for (int f = 0; f < 6; f++)
        {
            const GLfloat *n = m ? face_n[f] : refl_n[f];
            GLfloat len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);

            glNormal3f(n[0] / len, n[1] / len, n[2] / len);
            eyeQuad(centre[f][0], centre[f][1], 0.15f);
        }
        for (int f = 0; f < 6; f++)
        {
            int x = (int)((centre[f][0] + 1) * 16), y = (int)((centre[f][1] + 1) * 16);

            EXPECT(&t, x, y, face_rgba[f][0], face_rgba[f][1], face_rgba[f][2], what);
        }
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// Multitexture
GPU_TEST(legacy_pixels, two_modulating_units_multiply)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLubyte a[4] = { 255, 128, 255, 255 }, b[4] = { 128, 255, 255, 255 };
    GLuint ta, tb, tc;

    CHECK(c != NULL);
    if (!c)
        return;

    glActiveTexture(GL_TEXTURE0);
    tc = checker();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glActiveTexture(GL_TEXTURE1);
    tb = solid(GL_TEXTURE_2D, b);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    // unit 0 reads the checker's white texel, unit 1 its solid colour
    glColor3f(1, 1, 1);
    glBegin(GL_QUADS);
    glMultiTexCoord2f(GL_TEXTURE0, 0.75f, 0.75f);
    glMultiTexCoord2f(GL_TEXTURE1, 0.5f, 0.5f);
    glVertex2f(-1, -1); glVertex2f(0, -1); glVertex2f(0, 1); glVertex2f(-1, 1);
    glEnd();
    EXPECT(&t, 8, 16, 128, 255, 255, "white times unit 1");

    // unit 0 now a solid colour too: the product of both
    glActiveTexture(GL_TEXTURE0);
    ta = solid(GL_TEXTURE_2D, a);
    glBegin(GL_QUADS);
    glVertex2f(0, -1); glVertex2f(1, -1); glVertex2f(1, 1); glVertex2f(0, 1);
    glEnd();
    EXPECT(&t, 24, 16, 128, 128, 255, "product");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &ta);
    glDeleteTextures(1, &tb);
    glDeleteTextures(1, &tc);
    closeCompat(c, &t);
}

// Point sprite texture origin
GPU_TEST(legacy_pixels, point_sprite_lower_left_origin_flips_the_texture)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    GLint origin = 0;
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    tex = checker();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_POINT_SPRITE);
    glTexEnvi(GL_POINT_SPRITE, GL_COORD_REPLACE, GL_TRUE);
    glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_LOWER_LEFT);
    glGetIntegerv(GL_POINT_SPRITE_COORD_ORIGIN, &origin);
    CHECK_EQ_INT(origin, GL_LOWER_LEFT);
    glPointSize(16.0f);

    glBegin(GL_POINTS);
    glVertex2f(0, 0);
    glEnd();

    // t now runs bottom to top, so the bottom row is texel row 0
    EXPECT(&t, 12, 12, 255, 0, 0, "bottom left");
    EXPECT(&t, 12, 20, 0, 0, 255, "top left");
    EXPECT(&t, 20, 20, 255, 255, 255, "top right");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// 1D evaluator Bezier curve
GPU_TEST(legacy_pixels, one_dimensional_evaluator_draws_a_bezier_curve)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    // B(t) = (1-t)^3 P0 + 3t(1-t)^2 P1 + 3t^2(1-t) P2 + t^3 P3 over u in [0, 100]
    static const GLfloat ctrl[4][3] = { { 4.5f, 8.5f, 0 }, { 4.5f, 28.5f, 0 }, { 28.5f, 28.5f, 0 }, { 28.5f, 8.5f, 0 } };

    CHECK(c != NULL);
    if (!c)
        return;

    windowOrtho();
    glMap1f(GL_MAP1_VERTEX_3, 0.0f, 100.0f, 3, 4, &ctrl[0][0]);
    glEnable(GL_MAP1_VERTEX_3);

    // u = 0, 50, 100: the ends and B(0.5) = (P0 + 3 P1 + 3 P2 + P3) / 8 = (16.5, 23.5)
    glColor3f(1, 1, 1);
    glMapGrid1f(2, 0.0f, 100.0f);
    glEvalMesh1(GL_POINT, 0, 2);
    // B(0.25) = (8.25, 19.75)
    glColor3f(1, 0, 0);
    glBegin(GL_POINTS);
    glEvalCoord1f(25.0f);
    glEnd();

    EXPECT(&t, 4, 8, 255, 255, 255, "start");
    EXPECT(&t, 16, 23, 255, 255, 255, "middle");
    EXPECT(&t, 28, 8, 255, 255, 255, "end");
    EXPECT(&t, 8, 19, 255, 0, 0, "quarter");
    EXPECT(&t, 16, 8, 0, 0, 0, "under the curve");

    // the curve as a line strip passes through the middle, flat there
    glClear(GL_COLOR_BUFFER_BIT);
    glColor3f(0, 1, 0);
    glMapGrid1f(100, 0.0f, 100.0f);
    glEvalMesh1(GL_LINE, 0, 100);
    EXPECT(&t, 16, 23, 0, 255, 0, "line middle");
    EXPECT(&t, 16, 16, 0, 0, 0, "line inside");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDisable(GL_MAP1_VERTEX_3);
    closeCompat(c, &t);
}

typedef struct { GLubyte c[4]; GLfloat v[3]; } C4UBV3F;
typedef struct { GLfloat t[2]; GLfloat v[3]; } T2FV3F;

// Interleaved arrays
REAL_GPU_TEST(legacy_pixels, interleaved_arrays_set_up_and_draw)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const C4UBV3F left[4] = {
        { { 255, 255, 0, 255 }, { -1, -1, 0 } }, { { 255, 255, 0, 255 }, { 0, -1, 0 } },
        { { 255, 255, 0, 255 }, { 0, 1, 0 } },   { { 255, 255, 0, 255 }, { -1, 1, 0 } },
    };
    static const T2FV3F right[4] = {
        { { 0, 0 }, { 0, -1, 0 } }, { { 1, 0 }, { 1, -1, 0 } }, { { 1, 1 }, { 1, 1, 0 } }, { { 0, 1 }, { 0, 1, 0 } },
    };
    GLint stride = 0;
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    glInterleavedArrays(GL_C4UB_V3F, 0, left);
    CHECK(glIsEnabled(GL_COLOR_ARRAY) && glIsEnabled(GL_VERTEX_ARRAY) && !glIsEnabled(GL_TEXTURE_COORD_ARRAY));
    glGetIntegerv(GL_VERTEX_ARRAY_STRIDE, &stride);
    CHECK_EQ_INT(stride, sizeof(C4UBV3F));
    glDrawArrays(GL_QUADS, 0, 4);
    EXPECT(&t, 8, 16, 255, 255, 0, "colour and vertex");

    tex = checker();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    // this format turns the colour array off, so the current colour applies
    glInterleavedArrays(GL_T2F_V3F, 0, right);
    CHECK(!glIsEnabled(GL_COLOR_ARRAY) && glIsEnabled(GL_TEXTURE_COORD_ARRAY));
    glColor3f(1, 1, 1);
    glDrawArrays(GL_QUADS, 0, 4);
    EXPECT(&t, 20, 8, 255, 0, 0, "texture bottom left");
    EXPECT(&t, 28, 24, 255, 255, 255, "texture top right");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// legacy array pointers into buffer objects, updated through glMapBuffer
REAL_GPU_TEST(legacy_pixels, legacy_pointers_read_buffer_objects_at_offsets)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    static const GLfloat pos[4][3] = { { -1, -1, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { -1, 1, 0 } };
    static const GLfloat nrm[4][3] = { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } };
    static const GLfloat uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    static const GLushort idx[6] = { 0, 1, 2, 0, 2, 3 };
    static const GLfloat dir[4] = { 0, 0, 1, 0 };
    GLuint bufs[2], tex;
    GLfloat *mapped;

    CHECK(c != NULL);
    if (!c)
        return;

    glGenBuffers(2, bufs);
    glBindBuffer(GL_ARRAY_BUFFER, bufs[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof pos + sizeof nrm + sizeof uv, NULL, GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof pos, pos);
    glBufferSubData(GL_ARRAY_BUFFER, sizeof pos, sizeof nrm, nrm);
    glBufferSubData(GL_ARRAY_BUFFER, sizeof pos + sizeof nrm, sizeof uv, uv);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, bufs[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);

    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, (const void *)0);
    glNormalPointer(GL_FLOAT, 0, (const void *)sizeof pos);
    glTexCoordPointer(2, GL_FLOAT, 0, (const void *)(sizeof pos + sizeof nrm));
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glLightfv(GL_LIGHT0, GL_POSITION, dir);
    tex = checker();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    // lit 0.84 -> 214 times the texel
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, (const void *)0);
    EXPECT(&t, 4, 8, 214, 0, 0, "left quad, red texel");
    EXPECT(&t, 4, 24, 0, 0, 214, "left quad, blue texel");
    EXPECT(&t, 20, 8, 0, 0, 0, "right half before the update");

    // move the positions right by one through a mapped pointer
    glBindBuffer(GL_ARRAY_BUFFER, bufs[0]);
    mapped = glMapBuffer(GL_ARRAY_BUFFER, GL_READ_WRITE);
    CHECK(mapped != NULL);
    if (mapped)
    {
        for (int i = 0; i < 4; i++)
            mapped[i * 3] += 1.0f;
        CHECK(glUnmapBuffer(GL_ARRAY_BUFFER) == GL_TRUE);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, (const void *)0);
    EXPECT(&t, 20, 8, 214, 0, 0, "moved quad, red texel");
    EXPECT(&t, 28, 24, 214, 214, 214, "moved quad, white texel");
    EXPECT(&t, 4, 8, 0, 0, 0, "left half after the update");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glDeleteBuffers(2, bufs);
    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

// a quad across x0..x1 whose depth runs from z0 on the left to z1 on the right
static void slantedQuad(GLfloat x0, GLfloat x1, GLfloat z0, GLfloat z1)
{
    glBegin(GL_QUADS);
    glVertex3f(x0, -0.2f, z0);
    glVertex3f(x1, -0.2f, z1);
    glVertex3f(x1, 0.2f, z1);
    glVertex3f(x0, 0.2f, z0);
    glEnd();
}

static double selDepth(GLuint d)
{
    return d / 4294967295.0;
}

// selection with nested names
GPU_TEST(legacy_pixels, selection_records_the_name_stack_and_depth_range)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    enum { PARENT_A = 1, PARENT_B = 2, CHILD_A = 3, CHILD_B = 4 };
    GLuint buf[64];
    GLint hits;

    CHECK(c != NULL);
    if (!c)
        return;

    memset(buf, 0, sizeof buf);
    glSelectBuffer(64, buf);
    glRenderMode(GL_SELECT);
    glInitNames();
    glPushName(0);

    // window depth is (z + 1) / 2
    glLoadName(PARENT_A);
    slantedQuad(-0.9f, -0.5f, -0.5f, 0.5f);
    glPushName(CHILD_A);
    slantedQuad(-0.4f, -0.3f, 0.2f, 0.2f);
    glPopName();

    // parent B is out of view; its child is not
    glLoadName(PARENT_B);
    slantedQuad(1.5f, 2.0f, 0, 0);
    glPushName(CHILD_B);
    slantedQuad(0.3f, 0.4f, -0.6f, -0.6f);
    glPopName();

    hits = glRenderMode(GL_RENDER);
    CHECK_EQ_INT(hits, 3);
    if (hits == 3)
    {
        // parent A: one name, depth 0.25 to 0.75
        CHECK_EQ_UINT(buf[0], 1);
        CHECK_NEAR(selDepth(buf[1]), 0.25, 1e-3);
        CHECK_NEAR(selDepth(buf[2]), 0.75, 1e-3);
        CHECK_EQ_UINT(buf[3], PARENT_A);
        // its child: both names, bottom of the stack first
        CHECK_EQ_UINT(buf[4], 2);
        CHECK_NEAR(selDepth(buf[5]), 0.6, 1e-3);
        CHECK_NEAR(selDepth(buf[6]), 0.6, 1e-3);
        CHECK_EQ_UINT(buf[7], PARENT_A);
        CHECK_EQ_UINT(buf[8], CHILD_A);
        // parent B's child
        CHECK_EQ_UINT(buf[9], 2);
        CHECK_NEAR(selDepth(buf[10]), 0.2, 1e-3);
        CHECK_NEAR(selDepth(buf[11]), 0.2, 1e-3);
        CHECK_EQ_UINT(buf[12], PARENT_B);
        CHECK_EQ_UINT(buf[13], CHILD_B);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

// feedback buffer and glPassThrough
GPU_TEST(legacy_pixels, feedback_returns_window_coordinates_and_markers)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    GLfloat fb[64];
    GLint n;

    CHECK(c != NULL);
    if (!c)
        return;

    memset(fb, 0, sizeof fb);
    glFeedbackBuffer(64, GL_2D, fb);
    glRenderMode(GL_FEEDBACK);
    glPassThrough(5.0f);
    glBegin(GL_TRIANGLES);
    glVertex2f(-0.5f, -0.5f);
    glVertex2f(0.5f, -0.5f);
    glVertex2f(0, 0.5f);
    glEnd();
    n = glRenderMode(GL_RENDER);

    // a 32x32 viewport: x_w = (x + 1) * 16
    {
        static const GLfloat want[10] = { GL_PASS_THROUGH_TOKEN, 5, GL_POLYGON_TOKEN, 3, 8, 8, 24, 8, 16, 24 };

        CHECK_EQ_INT(n, 10);
        for (int i = 0; i < 10 && n == 10; i++)
            CHECK_MSG(fabsf(fb[i] - want[i]) < 1e-3f, "GL_2D value %d: %g, want %g", i, fb[i], want[i]);
    }

    // GL_3D_COLOR adds window z and the RGBA colour
    memset(fb, 0, sizeof fb);
    glFeedbackBuffer(64, GL_3D_COLOR, fb);
    glRenderMode(GL_FEEDBACK);
    glColor4f(1, 0.5f, 0, 1);
    glBegin(GL_POINTS);
    glVertex3f(0.25f, -0.25f, 0.5f);
    glEnd();
    n = glRenderMode(GL_RENDER);
    {
        static const GLfloat want[8] = { GL_POINT_TOKEN, 20, 12, 0.75f, 1, 0.5f, 0, 1 };

        CHECK_EQ_INT(n, 8);
        for (int i = 0; i < 8 && n == 8; i++)
            CHECK_MSG(fabsf(fb[i] - want[i]) < 1e-3f, "GL_3D_COLOR value %d: %g, want %g", i, fb[i], want[i]);
    }

    // nothing reached the framebuffer
    EXPECT(&t, 16, 12, 0, 0, 0, "feedback mode");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    closeCompat(c, &t);
}

static void depthQuad(GLfloat x0, GLfloat x1, GLfloat z)
{
    glBegin(GL_QUADS);
    glVertex3f(x0, -1, z);
    glVertex3f(x1, -1, z);
    glVertex3f(x1, 1, z);
    glVertex3f(x0, 1, z);
    glEnd();
}

// fixed-function shadow map
GPU_TEST(legacy_pixels, shadow_map_compares_eye_linear_r_with_the_depth_texture)
{
    MGLTestTarget t;
    GLMContext c = openCompat(&t);
    // light projection and modelview are identity, so the planes are just scale and bias by one half
    static const GLfloat sp[4] = { 0.5f, 0, 0, 0.5f }, tp[4] = { 0, 0.5f, 0, 0.5f };
    static const GLfloat rp[4] = { 0, 0, 0.5f, 0.5f }, qp[4] = { 0, 0, 0, 1 };
    GLuint tex;

    CHECK(c != NULL);
    if (!c)
        return;

    // the light's view: an occluder over the left half (depth 0.25), the floor behind (depth 0.75)
    glEnable(GL_DEPTH_TEST);
    glColor3f(1, 1, 1);
    depthQuad(-1, 0, -0.5f);
    depthQuad(-1, 1, 0.5f);
    glDisable(GL_DEPTH_TEST);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, 0, 0, W, H, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE, GL_INTENSITY);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glTexGenfv(GL_S, GL_EYE_PLANE, sp);
    glTexGenfv(GL_T, GL_EYE_PLANE, tp);
    glTexGenfv(GL_R, GL_EYE_PLANE, rp);
    glTexGenfv(GL_Q, GL_EYE_PLANE, qp);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    glTexGeni(GL_R, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    glTexGeni(GL_Q, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    glEnable(GL_TEXTURE_GEN_R);
    glEnable(GL_TEXTURE_GEN_Q);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    // the camera sees only the floor, a little in front of its depth: r = 0.745
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    depthQuad(-1, 1, 0.49f);

    EXPECT(&t, 8, 16, 0, 0, 0, "shadowed (0.745 > 0.25)");
    EXPECT(&t, 24, 16, 255, 255, 255, "lit (0.745 <= 0.75)");
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    closeCompat(c, &t);
}

#endif /* MGL_NO_COMPAT_PROFILE */
