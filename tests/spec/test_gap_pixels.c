/*
 * test_gap_pixels.c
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
 * Getting pixels in and out of GL: integer and float read conversions, reads
 * that hang off the framebuffer, empty images, converted uploads into 3D,
 * array, cube and mip-level images, pack image height for 3D and cube reads,
 * cube completeness for whole-cube reads, copies from float and integer
 * buffers and into layer-faces, 1D arrays and other levels, level agreement
 * for completeness, integer and stencil upload clamping and half floats.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "mgl_test.h"
#include "harness.h"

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

// an RGBA8 4x4 target whose texel (x,y) is (x*40+10, y*40+10, 7, 255)
static int patternTarget(MGLTestTarget *t)
{
    GLubyte src[4 * 4 * 4];

    if (!mgl_target_create(t, 4, 4, GL_RGBA8, 0)) return 0;

    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
        {
            GLubyte *p = src + (y * 4 + x) * 4;
            p[0] = (GLubyte)(x * 40 + 10); p[1] = (GLubyte)(y * 40 + 10); p[2] = 7; p[3] = 255;
        }

    glTextureSubImage2D(t->color, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, src);
    return 1;
}

static const char *VS =
    "#version 460 core\n"
    "layout(location = 0) in vec2 p;\n"
    "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";

// Draws fs (sampling unit 0) over a 4x4 RGBA8 target and returns the centre pixel.
static int drawSample(const char *fs, GLubyte out[4])
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo = 0;

    prog = mgl_build_program(VS, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not build: %s", log);
    if (!prog) return 0;

    glActiveTexture(GL_TEXTURE31);
    if (!mgl_target_create(&t, 4, 4, GL_RGBA8, 0))
    {
        glActiveTexture(GL_TEXTURE0);
        glDeleteProgram(prog);
        CHECK_MSG(0, "no target");
        return 0;
    }
    glActiveTexture(GL_TEXTURE0);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glClearColor(0.5f, 0.5f, 0.5f, 0.5f);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(0, 0, 0, 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glReadPixels(2, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);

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

static const char *FS_2D =
    "#version 460 core\n"
    "layout(binding = 0) uniform sampler2D s;\n"
    "out vec4 c;\n"
    "void main() { c = texture(s, vec2(0.5)); }\n";

static const char *FS_CUBE =
    "#version 460 core\n"
    "layout(binding = 0) uniform samplerCube s;\n"
    "out vec4 c;\n"
    "void main() { c = texture(s, vec3(1.0, 0.0, 0.0)); }\n";

static int near(int a, int b, int tol)
{
    return abs(a - b) <= tol;
}

/* ---------- 18.2 reading pixels ---------- */

// GL 4.6 core 18.2.8: an integer colour is clamped to the range of type
GPU_TEST(gap_pixels, integer_reads_clamp_to_the_range_of_the_type)
{
    static const GLint ci[4] = { -5, 300, 70000, -70000 };
    static const GLuint cu[4] = { 0xFFFFFFFFu, 200, 40000, 5 };
    MGLTestTarget t;
    GLbyte b[4];
    GLubyte ub[4];
    GLshort s[4];
    GLushort us[4];
    GLuint ui[4];
    GLint i4[4];

    if (!mgl_target_create(&t, 4, 4, GL_RGBA32I, 0)) SKIP("no RGBA32I target");
    glClearBufferiv(GL_COLOR, 0, ci);

    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_BYTE, b);
    CHECK_MSG(b[0] == -5 && b[1] == 127 && b[2] == 127 && b[3] == -128,
              "RGBA32I as BYTE: %d,%d,%d,%d, want -5,127,127,-128", b[0], b[1], b[2], b[3]);
    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, ub);
    CHECK_MSG(ub[0] == 0 && ub[1] == 255 && ub[2] == 255 && ub[3] == 0,
              "RGBA32I as UNSIGNED_BYTE: %d,%d,%d,%d, want 0,255,255,0", ub[0], ub[1], ub[2], ub[3]);
    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_SHORT, s);
    CHECK_MSG(s[0] == -5 && s[1] == 300 && s[2] == 32767 && s[3] == -32768,
              "RGBA32I as SHORT: %d,%d,%d,%d, want -5,300,32767,-32768", s[0], s[1], s[2], s[3]);
    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, us);
    CHECK_MSG(us[0] == 0 && us[1] == 300 && us[2] == 65535 && us[3] == 0,
              "RGBA32I as UNSIGNED_SHORT: %d,%d,%d,%d, want 0,300,65535,0", us[0], us[1], us[2], us[3]);
    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, ui);
    CHECK_MSG(ui[0] == 0 && ui[1] == 300 && ui[2] == 70000 && ui[3] == 0,
              "RGBA32I as UNSIGNED_INT: %u,%u,%u,%u, want 0,300,70000,0", ui[0], ui[1], ui[2], ui[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    mgl_target_destroy(&t);

    if (!mgl_target_create(&t, 4, 4, GL_RGBA32UI, 0)) SKIP("no RGBA32UI target");
    glClearBufferuiv(GL_COLOR, 0, cu);

    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_INT, i4);
    CHECK_MSG(i4[0] == 2147483647 && i4[1] == 200 && i4[2] == 40000 && i4[3] == 5,
              "RGBA32UI as INT: %d,%d,%d,%d, want 2147483647,200,40000,5", i4[0], i4[1], i4[2], i4[3]);
    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_BYTE, b);
    CHECK_MSG(b[0] == 127 && b[1] == 127 && b[2] == 127 && b[3] == 5,
              "RGBA32UI as BYTE: %d,%d,%d,%d, want 127,127,127,5", b[0], b[1], b[2], b[3]);
    glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, us);
    CHECK_MSG(us[0] == 65535 && us[1] == 200 && us[2] == 40000 && us[3] == 5,
              "RGBA32UI as UNSIGNED_SHORT: %d,%d,%d,%d, want 65535,200,40000,5", us[0], us[1], us[2], us[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    mgl_target_destroy(&t);
}

// GL 4.6 core 18.2.8: a float buffer read into a non-float type is clamped
// to [0, 1] even with read clamping off, signed types included
GPU_TEST(gap_pixels, float_reads_into_fixed_point_types_clamp_to_zero_one)
{
    static const GLfloat c[4] = { -0.5f, 2.0f, 0.5f, 1.0f };
    static const GLenum fmts[2] = { GL_RGBA32F, GL_RGBA16F };
    MGLTestTarget t;
    GLbyte b[4];
    GLshort s[4];
    GLushort us[4];
    GLuint packed = 0;

    glClampColor(GL_CLAMP_READ_COLOR, GL_FALSE);

    for (int f = 0; f < 2; f++)
    {
        if (!mgl_target_create(&t, 4, 4, fmts[f], 0)) { CHECK_MSG(0, "no target %x", fmts[f]); continue; }
        glClearBufferfv(GL_COLOR, 0, c);

        glReadPixels(1, 1, 1, 1, GL_RGBA, GL_BYTE, b);
        CHECK_MSG(b[0] == 0 && b[1] == 127 && near(b[2], 64, 1) && b[3] == 127,
                  "%x as BYTE: %d,%d,%d,%d, want 0,127,64,127", fmts[f], b[0], b[1], b[2], b[3]);
        glReadPixels(1, 1, 1, 1, GL_RGBA, GL_SHORT, s);
        CHECK_MSG(s[0] == 0 && s[1] == 32767 && near(s[2], 16384, 1) && s[3] == 32767,
                  "%x as SHORT: %d,%d,%d,%d, want 0,32767,16384,32767", fmts[f], s[0], s[1], s[2], s[3]);
        glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_SHORT, us);
        CHECK_MSG(us[0] == 0 && us[1] == 65535 && near(us[2], 32768, 1) && us[3] == 65535,
                  "%x as UNSIGNED_SHORT: %d,%d,%d,%d, want 0,65535,32768,65535", fmts[f], us[0], us[1], us[2],
                  us[3]);
        glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, &packed);
        CHECK_MSG((packed & 0x3FF) == 0 && ((packed >> 10) & 0x3FF) == 1023 &&
                  near((int)((packed >> 20) & 0x3FF), 512, 1) && (packed >> 30) == 3,
                  "%x as 2_10_10_10_REV: 0x%08x", fmts[f], packed);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        mgl_target_destroy(&t);
    }

    glClampColor(GL_CLAMP_READ_COLOR, GL_FIXED_ONLY);
}

// GL 4.6 core 18.2.3, 18.2.9: pixels inside the framebuffer land where the
// read rectangle puts them, even when part of it hangs off the edge
GPU_TEST(gap_pixels, a_read_partly_outside_the_framebuffer_keeps_the_inside_pixels_in_place)
{
    static const int org[3][2] = { { -2, -1 }, { 2, 3 }, { -1, 2 } };
    MGLTestTarget t;
    GLubyte out[4 * 4 * 4 + 16];
    GLuint pbo = 0;

    if (!patternTarget(&t)) SKIP("no target");

    for (int o = 0; o < 3; o++)
    {
        int bad = 0;

        memset(out, 0xEE, sizeof out);
        glReadPixels(org[o][0], org[o][1], 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, out);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

        for (int j = 0; j < 4; j++)
            for (int i = 0; i < 4; i++)
            {
                int fx = org[o][0] + i, fy = org[o][1] + j;
                const GLubyte *p = out + (j * 4 + i) * 4;

                if (fx < 0 || fx >= 4 || fy < 0 || fy >= 4) continue;
                if (p[0] != fx * 40 + 10 || p[1] != fy * 40 + 10 || p[2] != 7) bad++;
            }

        CHECK_MSG(bad == 0, "read at (%d,%d): %d inside pixels misplaced", org[o][0], org[o][1], bad);
        for (int k = 64; k < (int)sizeof out; k++)
            if (out[k] != 0xEE) { CHECK_MSG(0, "read at (%d,%d) wrote past the rectangle", org[o][0], org[o][1]); break; }
    }

    // the same through a pack buffer
    glGenBuffers(1, &pbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    memset(out, 0xEE, sizeof out);
    glBufferData(GL_PIXEL_PACK_BUFFER, 64, out, GL_STREAM_READ);
    glReadPixels(-2, -1, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, (void *)0);
    glGetBufferSubData(GL_PIXEL_PACK_BUFFER, 0, 64, out);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glDeleteBuffers(1, &pbo);
    {
        const GLubyte *p = out + (1 * 4 + 2) * 4;   // pixel (0,0)
        const GLubyte *q = out + (3 * 4 + 3) * 4;   // pixel (1,2)

        CHECK_MSG(p[0] == 10 && p[1] == 10, "pack buffer pixel (0,0) is %d,%d", p[0], p[1]);
        CHECK_MSG(q[0] == 50 && q[1] == 90, "pack buffer pixel (1,2) is %d,%d", q[0], q[1]);
    }

    // wholly outside is no error
    glReadPixels(40, 40, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    mgl_target_destroy(&t);
}

/* ---------- empty images and transfers ---------- */

// GL 4.6 core 8.5, 8.6, 8.11.4, 18.2: only negative sizes are errors; zero
// sized images, sub-images, copies and reads are legal and write nothing
GPU_TEST(gap_pixels, empty_images_copies_and_reads_are_legal_and_write_nothing)
{
    GLubyte src[4 * 4 * 4], out[64];
    GLint w = -1;
    GLuint tex, arr;
    MGLTestTarget t;

    if (!mgl_run_in_child("gap_pixels.empty_images_copies_and_reads_are_legal_and_write_nothing",
                          mgl_metal_validation_env))
        return;

    for (int i = 0; i < (int)sizeof src; i++) src[i] = (GLubyte)(i * 7 + 1);
    if (!patternTarget(&t)) SKIP("no target");

    tex = newTex(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &w);
    CHECK_EQ_INT(w, 0);

    memset(out, 0xEE, sizeof out);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(out[0] == 0xEE && out[63] == 0xEE, "reading an empty level wrote data");

    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    CHECK_EQ_INT(w, 0);

    arr = newTex(GL_TEXTURE_2D_ARRAY);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 2, 2, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    dropTex(GL_TEXTURE_2D_ARRAY, arr);

    // zero-sized sub-images and copies on a real image change nothing
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 4, GL_RGBA, GL_UNSIGNED_BYTE, src + 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 4, 4, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, src + 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 1, 1, 0, 0, 0, 2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTextureSubImage(tex, 0, 1, 1, 0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof out, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    {
        GLubyte back[64];

        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
        CHECK_MSG(memcmp(back, src, sizeof back) == 0, "an empty sub-image or copy changed the texels");
    }

    memset(out, 0xEE, sizeof out);
    glReadPixels(0, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glReadPixels(1, 1, 0, 3, GL_RGBA, GL_FLOAT, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(out[0] == 0xEE && out[63] == 0xEE, "an empty read wrote data");

    dropTex(GL_TEXTURE_2D, tex);
    mgl_target_destroy(&t);
}

// GL 4.6 core 8.17: every level used must have the same internal format and a
// positive size; otherwise the texture samples as (0, 0, 0, 1)
GPU_TEST(gap_pixels, levels_that_disagree_make_the_texture_sample_as_incomplete)
{
    static const GLubyte red[16 * 4] = {
        255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
        255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
        255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
        255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255 };
    GLubyte px[4];
    GLuint tex, cube;

    if (!mgl_run_in_child("gap_pixels.levels_that_disagree_make_the_texture_sample_as_incomplete",
                          mgl_metal_validation_env))
        return;

    tex = newTex(GL_TEXTURE_2D);
    for (int l = 0; l < 3; l++)
        glTexImage2D(GL_TEXTURE_2D, l, GL_RGBA8, 4 >> l, 4 >> l, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    if (drawSample(FS_2D, px))
        CHECK_MSG(px[0] == 255 && px[1] == 0 && px[3] == 255, "complete chain drew %d,%d,%d,%d",
                  px[0], px[1], px[2], px[3]);

    // level 0 respecified in another format: mipmapping sees an incomplete chain
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    if (drawSample(FS_2D, px))
        CHECK_MSG(px[0] == 0 && px[1] == 0 && px[2] == 0 && px[3] == 255,
                  "level 0 in another format drew %d,%d,%d,%d, want 0,0,0,255", px[0], px[1], px[2], px[3]);

    // without mipmapping only the base level counts
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    if (drawSample(FS_2D, px))
        CHECK_MSG(px[0] == 255 && px[3] == 255, "base level alone drew %d,%d,%d,%d", px[0], px[1], px[2], px[3]);

    // an empty base level is never complete
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    if (drawSample(FS_2D, px))
        CHECK_MSG(px[0] == 0 && px[1] == 0 && px[2] == 0 && px[3] == 255,
                  "empty base level drew %d,%d,%d,%d, want 0,0,0,255", px[0], px[1], px[2], px[3]);
    dropTex(GL_TEXTURE_2D, tex);

    // a cube whose faces differ in format is not cube complete
    cube = newTex(GL_TEXTURE_CUBE_MAP);
    for (int f = 0; f < 6; f++)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, f == 3 ? GL_RGBA16F : GL_RGBA8, 2, 2, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    if (drawSample(FS_CUBE, px))
        CHECK_MSG(px[0] == 0 && px[1] == 0 && px[2] == 0 && px[3] == 255,
                  "cube with a face in another format drew %d,%d,%d,%d, want 0,0,0,255", px[0], px[1], px[2], px[3]);
    dropTex(GL_TEXTURE_CUBE_MAP, cube);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 8.5 uploads with conversion ---------- */

// GL 4.6 core 8.5: a converted upload fills every slice and layer it names
GPU_TEST(gap_pixels, converted_uploads_fill_every_slice_of_3d_and_array_textures)
{
    GLubyte rgb[3 * 2 * 3 * 3], back[3 * 2 * 3 * 4];
    GLfloat fl[2 * 2 * 2 * 4], fb[2 * 2 * 3 * 4];
    GLubyte layer0[2 * 2 * 4], ub[2 * 2 * 2 * 4];
    GLuint t3, arr, h3, pbo;
    int bad = 0;

    // RGB bytes into RGBA8 3D, rows packed tight
    for (int z = 0; z < 3; z++)
        for (int y = 0; y < 2; y++)
            for (int x = 0; x < 3; x++)
            {
                GLubyte *p = rgb + ((z * 2 + y) * 3 + x) * 3;
                p[0] = (GLubyte)(x * 50 + 1); p[1] = (GLubyte)(y * 60 + 2); p[2] = (GLubyte)(z * 70 + 3);
            }
    t3 = newTex(GL_TEXTURE_3D);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 3, 2, 3, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    memset(back, 0, sizeof back);
    glGetTexImage(GL_TEXTURE_3D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    for (int i = 0; i < 18; i++)
        if (memcmp(back + i * 4, rgb + i * 3, 3) != 0 || back[i * 4 + 3] != 255) bad++;
    CHECK_MSG(bad == 0, "RGB into a 3D RGBA8: %d of 18 texels wrong", bad);
    dropTex(GL_TEXTURE_3D, t3);

    // floats into layers 1 and 2 of an RGBA8 array, layer 0 left alone
    for (int i = 0; i < (int)sizeof layer0; i++) layer0[i] = (GLubyte)(i + 100);
    for (int i = 0; i < 8; i++)
    {
        GLfloat *p = fl + i * 4;
        if (i < 4) { p[0] = 1.0f; p[1] = 0.5f; p[2] = 0.0f; p[3] = -1.0f; }
        else       { p[0] = 2.0f; p[1] = 0.25f; p[2] = 0.75f; p[3] = 0.5f; }
    }
    arr = newTex(GL_TEXTURE_2D_ARRAY);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 2, 2, 3);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, layer0);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 1, 2, 2, 2, GL_RGBA, GL_FLOAT, fl);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTextureSubImage(arr, 0, 0, 0, 0, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof layer0, ub);
    CHECK_MSG(memcmp(ub, layer0, sizeof layer0) == 0, "layer 0 changed");
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA, GL_FLOAT, fb);
    {
        const GLfloat *l1 = fb + 16, *l2 = fb + 32 + 12;

        CHECK_MSG(fabsf(l1[0] - 1.0f) < 0.01f && fabsf(l1[1] - 128 / 255.0f) < 0.01f && l1[2] == 0.0f &&
                  l1[3] == 0.0f, "layer 1 reads %g,%g,%g,%g, want 1,0.5,0,0", l1[0], l1[1], l1[2], l1[3]);
        CHECK_MSG(fabsf(l2[0] - 1.0f) < 0.01f && fabsf(l2[1] - 0.25f) < 0.01f && fabsf(l2[2] - 0.75f) < 0.01f &&
                  fabsf(l2[3] - 0.5f) < 0.01f, "layer 2 reads %g,%g,%g,%g, want 1,0.25,0.75,0.5",
                  l2[0], l2[1], l2[2], l2[3]);
    }
    dropTex(GL_TEXTURE_2D_ARRAY, arr);

    // bytes from an unpack buffer into slice 1 of a half-float 3D texture
    for (int i = 0; i < (int)sizeof ub; i++) ub[i] = (GLubyte)(i * 8);
    glGenBuffers(1, &pbo);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, 8 + sizeof ub, NULL, GL_STATIC_DRAW);
    glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 8, sizeof ub, ub);
    // storage reads no pixels, so a bound unpack buffer does not matter
    h3 = newTex(GL_TEXTURE_3D);
    glTexStorage3D(GL_TEXTURE_3D, 1, GL_RGBA16F, 2, 2, 3);
    CHECK_MSG(mgl_drain_errors() == GL_NO_ERROR, "TexStorage3D failed while an unpack buffer was bound");
    dropTex(GL_TEXTURE_3D, h3);

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    h3 = newTex(GL_TEXTURE_3D);
    glTexStorage3D(GL_TEXTURE_3D, 1, GL_RGBA16F, 2, 2, 3);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 1, 2, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, (const void *)8);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glDeleteBuffers(1, &pbo);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexImage(GL_TEXTURE_3D, 0, GL_RGBA, GL_FLOAT, fb);
    bad = 0;
    for (int i = 0; i < 32; i++)
        if (fabsf(fb[16 + i] - ub[i] / 255.0f) > 0.002f) bad++;
    CHECK_MSG(bad == 0, "bytes from an unpack buffer into RGBA16F slices: %d of 32 values wrong", bad);
    dropTex(GL_TEXTURE_3D, h3);
}

// GL 4.6 core 8.5: conversion also applies to mip levels and cube faces
GPU_TEST(gap_pixels, converted_uploads_reach_mip_levels_and_cube_faces)
{
    static const GLfloat f1[4] = { 0.5f, 1.5f, -1.0f, 0.25f };
    static const GLushort g565[4] = { 0x07E0, 0x07E0, 0x07E0, 0x07E0 };
    static const GLushort us[2 * 2 * 4] = {
        0x8000, 0xFFFF, 0, 0x4000, 0x8000, 0xFFFF, 0, 0x4000,
        0x8000, 0xFFFF, 0, 0x4000, 0x8000, 0xFFFF, 0, 0x4000 };
    GLubyte bgra[6][2 * 2 * 4], back[2 * 2 * 4 * 2], l2[4];
    GLuint tex, cube, arr;

    tex = newTex(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexImage2D(GL_TEXTURE_2D, 2, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_FLOAT, f1);
    glGetTexImage(GL_TEXTURE_2D, 2, GL_RGBA, GL_UNSIGNED_BYTE, l2);
    CHECK_MSG(near(l2[0], 128, 1) && l2[1] == 255 && l2[2] == 0 && near(l2[3], 64, 1),
              "level 2 from floats: %d,%d,%d,%d, want 128,255,0,64", l2[0], l2[1], l2[2], l2[3]);
    dropTex(GL_TEXTURE_2D, tex);

    cube = newTex(GL_TEXTURE_CUBE_MAP);
    for (int f = 0; f < 6; f++)
    {
        for (int i = 0; i < 4; i++)
        {
            bgra[f][i * 4 + 0] = (GLubyte)(f * 10 + 1);   // blue
            bgra[f][i * 4 + 1] = (GLubyte)(f * 10 + 2);
            bgra[f][i * 4 + 2] = (GLubyte)(f * 10 + 3);   // red
            bgra[f][i * 4 + 3] = (GLubyte)(200 + f);
        }
        if (f == 5)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGB8, 2, 2, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5,
                         g565);
        else
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA8, 2, 2, 0, GL_BGRA, GL_UNSIGNED_BYTE,
                         bgra[f]);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    for (int f = 0; f < 5; f++)
    {
        glGetTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
        CHECK_MSG(back[0] == f * 10 + 3 && back[1] == f * 10 + 2 && back[2] == f * 10 + 1 && back[3] == 200 + f &&
                  back[12] == f * 10 + 3, "face %d reads %d,%d,%d,%d", f, back[0], back[1], back[2], back[3]);
    }
    glGetTexImage(GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_MSG(back[0] == 0 && back[1] == 255 && back[2] == 0 && back[3] == 255 && back[13] == 255,
              "5_6_5 face reads %d,%d,%d,%d, want 0,255,0,255", back[0], back[1], back[2], back[3]);
    dropTex(GL_TEXTURE_CUBE_MAP, cube);

    // unsigned shorts into level 1 of an RGBA8 array
    arr = newTex(GL_TEXTURE_2D_ARRAY);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 4, 4, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 2, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 1, 0, 0, 1, 2, 2, 1, GL_RGBA, GL_UNSIGNED_SHORT, us);
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA, GL_UNSIGNED_BYTE, back);
    CHECK_MSG(near(back[16], 128, 1) && back[17] == 255 && back[18] == 0 && near(back[19], 64, 1),
              "level 1 layer 1 from shorts: %d,%d,%d,%d, want 128,255,0,64", back[16], back[17], back[18], back[19]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    dropTex(GL_TEXTURE_2D_ARRAY, arr);
}

// GL 4.6 core 8.5: integer formats clamp to their own range, whatever the type
GPU_TEST(gap_pixels, integer_uploads_clamp_to_the_range_of_the_internal_format)
{
    static const GLint i2[2] = { -5, 300 };
    static const GLint big[2] = { 70000, -70000 };
    static const GLuint u2[2] = { 70000, 0xFFFFFFFFu };
    static const GLubyte ub2[4] = { 200, 5, 0, 0 };
    static const GLbyte b2[4] = { -1, 9, 0, 0 };
    GLint got[2];
    GLuint tex = newTex(GL_TEXTURE_2D);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, 2, 1, 0, GL_RED_INTEGER, GL_INT, i2);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_INT, got);
    CHECK_MSG(got[0] == 0 && got[1] == 255, "R8UI from INT -5,300: %d,%d, want 0,255", got[0], got[1]);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16I, 2, 1, 0, GL_RED_INTEGER, GL_INT, big);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_INT, got);
    CHECK_MSG(got[0] == 32767 && got[1] == -32768, "R16I from INT: %d,%d, want 32767,-32768", got[0], got[1]);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, 2, 1, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, u2);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_INT, got);
    CHECK_MSG(got[0] == 65535 && got[1] == 65535, "R16UI from UNSIGNED_INT: %d,%d, want 65535,65535", got[0], got[1]);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32I, 2, 1, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, u2);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_INT, got);
    CHECK_MSG(got[0] == 70000 && got[1] == 2147483647, "R32I from UNSIGNED_INT: %d,%d, want 70000,2147483647",
              got[0], got[1]);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8I, 2, 1, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, ub2);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_INT, got);
    CHECK_MSG(got[0] == 127 && got[1] == 5, "R8I from UNSIGNED_BYTE 200,5: %d,%d, want 127,5", got[0], got[1]);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, 2, 1, 0, GL_RED_INTEGER, GL_BYTE, b2);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_INT, got);
    CHECK_MSG(got[0] == 0 && got[1] == 9, "R8UI from BYTE -1,9: %d,%d, want 0,9", got[0], got[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_2D, tex);
}

// GL 4.6 core 8.5: stencil indices are masked to the stencil bits
GPU_TEST(gap_pixels, stencil_uploads_are_masked_to_the_stencil_bits)
{
    static const GLushort s16[4] = { 0x1FF, 0x37, 0x100, 0xFF };
    static const GLuint s32[4] = { 0x12345680u, 1, 2, 3 };
    GLubyte got[4];
    GLuint tex = newTex(GL_TEXTURE_2D), fbo;

    glTexImage2D(GL_TEXTURE_2D, 0, GL_STENCIL_INDEX8, 4, 1, 0, GL_STENCIL_INDEX, GL_UNSIGNED_SHORT, s16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    memset(got, 0xEE, sizeof got);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, got);
    CHECK_MSG(got[0] == 0xFF && got[1] == 0x37 && got[2] == 0 && got[3] == 0xFF,
              "STENCIL_INDEX8 from shorts: %x,%x,%x,%x, want ff,37,0,ff", got[0], got[1], got[2], got[3]);

    // the same values through a framebuffer
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, tex, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
    {
        memset(got, 0xEE, sizeof got);
        glReadPixels(0, 0, 4, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, got);
        CHECK_MSG(got[0] == 0xFF && got[1] == 0x37 && got[2] == 0 && got[3] == 0xFF,
                  "stencil read through a framebuffer: %x,%x,%x,%x", got[0], got[1], got[2], got[3]);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);

    glBindTexture(GL_TEXTURE_2D, tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 1, GL_STENCIL_INDEX, GL_UNSIGNED_INT, s32);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, got);
    CHECK_MSG(got[0] == 0x80 && got[1] == 1 && got[3] == 3, "STENCIL_INDEX8 from uints: %x,%x,%x,%x, want 80,1,2,3",
              got[0], got[1], got[2], got[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_2D, tex);
}

// GL 4.6 core 8.5, 2.3.4.2: half-float texels hold values outside [0, 1]
// exactly, and float uploads are rounded to the nearest half
GPU_TEST(gap_pixels, half_float_textures_keep_values_outside_zero_one)
{
    static const GLushort h[4] = { 0x63D0, 0xC100, 0x7BFF, 0x0400 };   // 1000, -2.5, 65504, 2^-14
    static const GLfloat hf[4] = { 1000.0f, -2.5f, 65504.0f, 6.103515625e-5f };
    static const GLfloat f[4] = { 1.0f / 3.0f, -0.001f, 3000.7f, 0.1f };
    GLushort hb[4];
    GLfloat fb[4];
    GLuint tex = newTex(GL_TEXTURE_2D);
    MGLTestTarget t;

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 1, 1, 0, GL_RGBA, GL_HALF_FLOAT, h);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_HALF_FLOAT, hb);
    CHECK_MSG(memcmp(hb, h, sizeof h) == 0, "RGBA16F half round trip: %04x,%04x,%04x,%04x", hb[0], hb[1], hb[2],
              hb[3]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, fb);
    CHECK_MSG(memcmp(fb, hf, sizeof hf) == 0, "RGBA16F as FLOAT: %g,%g,%g,%g", fb[0], fb[1], fb[2], fb[3]);

    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, f);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, fb);
    for (int i = 0; i < 4; i++)
        CHECK_MSG(fabsf(fb[i] - f[i]) <= fabsf(f[i]) * (1.0f / 1024.0f), "float %g stored as half %g", f[i], fb[i]);

    // half data into a float texture is exact
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 1, 1, 0, GL_RGBA, GL_HALF_FLOAT, h);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, fb);
    CHECK_MSG(memcmp(fb, hf, sizeof hf) == 0, "RGBA32F from halves: %g,%g,%g,%g", fb[0], fb[1], fb[2], fb[3]);
    dropTex(GL_TEXTURE_2D, tex);

    // and a half-float framebuffer reads back as halves unclamped
    if (mgl_target_create(&t, 2, 2, GL_RGBA16F, 0))
    {
        glClearBufferfv(GL_COLOR, 0, hf);
        glReadPixels(1, 1, 1, 1, GL_RGBA, GL_HALF_FLOAT, hb);
        CHECK_MSG(memcmp(hb, h, sizeof h) == 0, "RGBA16F framebuffer as HALF_FLOAT: %04x,%04x,%04x,%04x",
                  hb[0], hb[1], hb[2], hb[3]);
        mgl_target_destroy(&t);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 8.11.4 texture image queries ---------- */

// GL 4.6 core 8.11.4: 3D, array and cube reads apply PACK_IMAGE_HEIGHT and
// PACK_SKIP_IMAGES, into client memory or a pack buffer
GPU_TEST(gap_pixels, texture_reads_of_3d_arrays_and_cubes_use_pack_image_height_and_skip_images)
{
    GLubyte src[2 * 2 * 6 * 4], out[8 * 24 + 16];
    GLuint t3, cube, arr, pbo;
    int bad = 0, stray = 0;

    for (int z = 0; z < 6; z++)
        for (int y = 0; y < 2; y++)
            for (int x = 0; x < 2; x++)
            {
                GLubyte *p = src + ((z * 2 + y) * 2 + x) * 4;
                p[0] = (GLubyte)(x + 1); p[1] = (GLubyte)(y + 1); p[2] = (GLubyte)(z + 1); p[3] = 200;
            }

    // each image takes 3 rows of 8 bytes; one image skipped first
#define CHECK_LAYOUT(what, base, n)                                                              \
    do {                                                                                         \
        bad = stray = 0;                                                                         \
        for (int z = 0; z < (n); z++)                                                            \
            for (int r = 0; r < 3; r++)                                                          \
            {                                                                                    \
                const GLubyte *row = (base) + (1 + z) * 24 + r * 8;                              \
                if (r < 2) { if (memcmp(row, src + (z * 2 + r) * 8, 8) != 0) bad++; }            \
                else if (row[0] != 0xEE || row[7] != 0xEE) stray++;                              \
            }                                                                                    \
        for (int k = 0; k < 24; k++) if ((base)[k] != 0xEE) { stray++; break; }                  \
        CHECK_MSG(bad == 0 && stray == 0, "%s: %d rows wrong, %d padding areas written", what,   \
                  bad, stray);                                                                   \
    } while (0)

    glPixelStorei(GL_PACK_IMAGE_HEIGHT, 3);
    glPixelStorei(GL_PACK_SKIP_IMAGES, 1);

    t3 = newTex(GL_TEXTURE_3D);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 2, 2, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    memset(out, 0xEE, sizeof out);
    glGetTexImage(GL_TEXTURE_3D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_LAYOUT("3D", out, 3);
    dropTex(GL_TEXTURE_3D, t3);

    cube = newTex(GL_TEXTURE_CUBE_MAP);
    for (int f = 0; f < 6; f++)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, src + f * 16);
    memset(out, 0xEE, sizeof out);
    glGetTextureImage(cube, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof out, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_LAYOUT("cube", out, 6);
    dropTex(GL_TEXTURE_CUBE_MAP, cube);

    arr = newTex(GL_TEXTURE_2D_ARRAY);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 2, 2, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    glGenBuffers(1, &pbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    memset(out, 0xEE, sizeof out);
    glBufferData(GL_PIXEL_PACK_BUFFER, sizeof out, out, GL_STREAM_READ);
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA, GL_UNSIGNED_BYTE, (void *)16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetBufferSubData(GL_PIXEL_PACK_BUFFER, 0, sizeof out, out);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glDeleteBuffers(1, &pbo);
    CHECK_MSG(out[0] == 0xEE && out[15] == 0xEE, "bytes before the pack offset were written");
    CHECK_LAYOUT("array into a pack buffer", out + 16, 3);
    dropTex(GL_TEXTURE_2D_ARRAY, arr);
#undef CHECK_LAYOUT

    glPixelStorei(GL_PACK_IMAGE_HEIGHT, 0);
    glPixelStorei(GL_PACK_SKIP_IMAGES, 0);
}

// GL 4.6 core 8.11.4: whole-cube reads need a cube-complete texture; single
// faces can still be read
GPU_TEST(gap_pixels, whole_cube_reads_need_a_cube_complete_texture)
{
    GLubyte src[4 * 4 * 4], out[6 * 4 * 4 * 4];
    GLuint cube;

    memset(src, 0x5A, sizeof src);

    // five faces only
    cube = newTex(GL_TEXTURE_CUBE_MAP);
    for (int f = 0; f < 5; f++)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    memset(out, 0xEE, sizeof out);
    glGetTextureImage(cube, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof out, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetTextureSubImage(cube, 0, 0, 0, 0, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof out, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_MSG(out[0] == 0xEE, "a refused cube read wrote data");
    glGetTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(out[0] == 0x5A, "single face read gave %x", out[0]);

    glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    glGetTextureImage(cube, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof out, out);
    CHECK_MSG(mgl_drain_errors() == GL_NO_ERROR, "the cube with its sixth face added is still refused");
    dropTex(GL_TEXTURE_CUBE_MAP, cube);

    // one face of another size, or of another format
    for (int k = 0; k < 2; k++)
    {
        cube = newTex(GL_TEXTURE_CUBE_MAP);
        for (int f = 0; f < 6; f++)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, k == 1 && f == 5 ? GL_RGBA16F : GL_RGBA8,
                         k == 0 && f == 5 ? 4 : 2, k == 0 && f == 5 ? 4 : 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
        glGetTextureImage(cube, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof out, out);
        CHECK_MSG(mgl_drain_errors() == GL_INVALID_OPERATION, "a cube with one face of another %s was read whole",
                  k == 0 ? "size" : "format");
        dropTex(GL_TEXTURE_CUBE_MAP, cube);
    }
}

/* ---------- 8.6 copies from the framebuffer ---------- */

// GL 4.6 core 8.6: a copy is processed like an upload, so a float texture
// keeps what the float buffer holds and others clamp it
GPU_TEST(gap_pixels, copies_from_a_float_buffer_keep_what_the_texture_can_hold)
{
    static const GLfloat c[4] = { 2.0f, -1.0f, 0.5f, 1000.0f };
    MGLTestTarget t;
    GLfloat fb[16];
    GLubyte ub[16];
    GLuint tex;

    if (!mgl_target_create(&t, 4, 4, GL_RGBA32F, 0)) SKIP("no RGBA32F target");
    glClearBufferfv(GL_COLOR, 0, c);
    tex = newTex(GL_TEXTURE_2D);

    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 1, 1, 2, 2, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, fb);
    CHECK_MSG(memcmp(fb, c, sizeof c) == 0, "into RGBA32F: %g,%g,%g,%g", fb[0], fb[1], fb[2], fb[3]);

    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 1, 1, 2, 2, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, fb);
    CHECK_MSG(memcmp(fb, c, sizeof c) == 0, "into RGBA16F: %g,%g,%g,%g", fb[0], fb[1], fb[2], fb[3]);

    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F, 1, 1, 2, 2, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, fb);
    CHECK_MSG(fb[0] == 2.0f && fb[1] == 0.0f && fb[2] == 0.5f && fb[3] == 1.0f,
              "into R11F_G11F_B10F: %g,%g,%g,%g, want 2,0,0.5,1", fb[0], fb[1], fb[2], fb[3]);

    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 2, 2, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, ub);
    CHECK_MSG(ub[0] == 255 && ub[1] == 0 && near(ub[2], 128, 1) && ub[3] == 255,
              "into RGBA8: %d,%d,%d,%d, want 255,0,128,255", ub[0], ub[1], ub[2], ub[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    dropTex(GL_TEXTURE_2D, tex);
    mgl_target_destroy(&t);
}

// GL 4.6 core 8.6, 8.5: integer copies keep values and clamp to a narrower format
GPU_TEST(gap_pixels, copies_from_an_integer_buffer_clamp_to_the_texture_range)
{
    static const GLint ci[4] = { -5, 300, 70000, -70000 };
    static const GLuint cu[4] = { 0xFFFFFFFFu, 5, 256, 0 };
    MGLTestTarget t;
    GLint got[16];
    GLuint tex;

    if (!mgl_target_create(&t, 4, 4, GL_RGBA32I, 0)) SKIP("no RGBA32I target");
    glClearBufferiv(GL_COLOR, 0, ci);
    tex = newTex(GL_TEXTURE_2D);

    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32I, 0, 0, 2, 2, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA_INTEGER, GL_INT, got);
    CHECK_MSG(memcmp(got, ci, sizeof ci) == 0, "into RGBA32I: %d,%d,%d,%d", got[0], got[1], got[2], got[3]);

    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8I, 0, 0, 2, 2, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA_INTEGER, GL_INT, got);
    CHECK_MSG(got[0] == -5 && got[1] == 127 && got[2] == 127 && got[3] == -128,
              "into RGBA8I: %d,%d,%d,%d, want -5,127,127,-128", got[0], got[1], got[2], got[3]);

    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16I, 0, 0, 2, 2, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA_INTEGER, GL_INT, got);
    CHECK_MSG(got[0] == -5 && got[1] == 300 && got[2] == 32767 && got[3] == -32768,
              "into RGBA16I: %d,%d,%d,%d, want -5,300,32767,-32768", got[0], got[1], got[2], got[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    mgl_target_destroy(&t);

    if (mgl_target_create(&t, 4, 4, GL_RGBA32UI, 0))
    {
        glClearBufferuiv(GL_COLOR, 0, cu);
        glBindTexture(GL_TEXTURE_2D, tex);
        glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, 0, 0, 2, 2, 0);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA_INTEGER, GL_INT, got);
        CHECK_MSG(got[0] == 255 && got[1] == 5 && got[2] == 255 && got[3] == 0,
                  "into RGBA8UI: %d,%d,%d,%d, want 255,5,255,0", got[0], got[1], got[2], got[3]);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        mgl_target_destroy(&t);
    }

    dropTex(GL_TEXTURE_2D, tex);
}

// GL 4.6 core 8.6: zoffset picks a layer-face of a cube array, a face of a
// cube (CopyTextureSubImage3D) and a layer of an array level
GPU_TEST(gap_pixels, copy_sub_image_3d_lands_in_the_layer_face_or_layer_named)
{
    static const GLfloat green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    GLubyte fill[2 * 2 * 12 * 4], out[2 * 2 * 12 * 4];
    MGLTestTarget t;
    GLuint ca, cube, arr;
    int bad = 0;

    if (!mgl_target_create(&t, 4, 4, GL_RGBA8, 0)) SKIP("no target");
    glClearBufferfv(GL_COLOR, 0, green);
    memset(fill, 0x22, sizeof fill);

    ca = newTex(GL_TEXTURE_CUBE_MAP_ARRAY);
    glTexStorage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 1, GL_RGBA8, 2, 2, 12);
    glTexSubImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, 0, 0, 0, 2, 2, 12, GL_RGBA, GL_UNSIGNED_BYTE, fill);
    glCopyTexSubImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, 0, 0, 7, 0, 0, 2, 2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexImage(GL_TEXTURE_CUBE_MAP_ARRAY, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    for (int lf = 0; lf < 12; lf++)
        for (int i = 0; i < 4; i++)
        {
            const GLubyte *p = out + (lf * 4 + i) * 4;
            int want_g = lf == 7 ? 255 : 0x22;
            if (p[1] != want_g || p[0] != (lf == 7 ? 0 : 0x22)) bad++;
        }
    CHECK_MSG(bad == 0, "cube array copy to layer-face 7: %d texels wrong", bad);
    dropTex(GL_TEXTURE_CUBE_MAP_ARRAY, ca);

    cube = newTex(GL_TEXTURE_CUBE_MAP);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, 1, GL_RGBA8, 2, 2);
    for (int f = 0; f < 6; f++)
        glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, 0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, fill);
    glCopyTextureSubImage3D(cube, 0, 0, 0, 4, 1, 1, 2, 2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_Z, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_MSG(out[0] == 0 && out[1] == 255 && out[13] == 255, "+Z face after the copy: %d,%d", out[0], out[1]);
    glGetTexImage(GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_MSG(out[0] == 0x22 && out[1] == 0x22, "-Y face changed to %d,%d", out[0], out[1]);
    glGetTexImage(GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_MSG(out[0] == 0x22 && out[1] == 0x22, "-Z face changed to %d,%d", out[0], out[1]);
    dropTex(GL_TEXTURE_CUBE_MAP, cube);

    arr = newTex(GL_TEXTURE_2D_ARRAY);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 2, GL_RGBA8, 4, 4, 3);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 1, 0, 0, 0, 2, 2, 3, GL_RGBA, GL_UNSIGNED_BYTE, fill);
    glCopyTexSubImage3D(GL_TEXTURE_2D_ARRAY, 1, 1, 0, 2, 0, 0, 1, 2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);
    bad = 0;
    for (int l = 0; l < 3; l++)
        for (int y = 0; y < 2; y++)
            for (int x = 0; x < 2; x++)
            {
                const GLubyte *p = out + ((l * 2 + y) * 2 + x) * 4;
                int hit = l == 2 && x == 1;
                if (p[1] != (hit ? 255 : 0x22)) bad++;
            }
    CHECK_MSG(bad == 0, "array level 1 copy to layer 2 column 1: %d texels wrong", bad);
    dropTex(GL_TEXTURE_2D_ARRAY, arr);

    mgl_target_destroy(&t);
}

// GL 4.6 core 8.6: a copy into a 1D array makes framebuffer rows its layers,
// and CopyTexImage1D takes one row
GPU_TEST(gap_pixels, copies_into_one_dimensional_textures_take_framebuffer_rows)
{
    MGLTestTarget t;
    GLubyte out[4 * 2 * 4];
    GLuint a1, t1;
    int bad = 0;

    if (!patternTarget(&t)) SKIP("no target");

    a1 = newTex(GL_TEXTURE_1D_ARRAY);
    glCopyTexImage2D(GL_TEXTURE_1D_ARRAY, 0, GL_RGBA8, 0, 1, 4, 2, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetTexImage(GL_TEXTURE_1D_ARRAY, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    for (int l = 0; l < 2; l++)
        for (int x = 0; x < 4; x++)
        {
            const GLubyte *p = out + (l * 4 + x) * 4;
            if (p[0] != x * 40 + 10 || p[1] != (l + 1) * 40 + 10) bad++;
        }
    CHECK_MSG(bad == 0, "1D array layers from rows 1 and 2: %d texels wrong", bad);
    dropTex(GL_TEXTURE_1D_ARRAY, a1);

    t1 = newTex(GL_TEXTURE_1D);
    glCopyTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA8, 1, 2, 3, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    memset(out, 0, sizeof out);
    glGetTexImage(GL_TEXTURE_1D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_MSG(out[0] == 50 && out[1] == 90 && out[8] == 130 && out[9] == 90,
              "1D copy of row 2 from x 1: %d,%d .. %d,%d", out[0], out[1], out[8], out[9]);
    dropTex(GL_TEXTURE_1D, t1);

    mgl_target_destroy(&t);
}

// GL 4.6 core 8.6, 18.2: one level of a texture can be copied into another
// level of the same texture, and a level attachment reads back that level
GPU_TEST(gap_pixels, copy_between_two_levels_of_one_texture)
{
    GLubyte src[4 * 4 * 4], out[2 * 2 * 4];
    GLuint tex, fbo;
    int bad = 0;

    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
        {
            GLubyte *p = src + (y * 4 + x) * 4;
            p[0] = (GLubyte)(x * 40 + 10); p[1] = (GLubyte)(y * 40 + 10); p[2] = 7; p[3] = 255;
        }

    tex = newTex(GL_TEXTURE_2D);
    glTexStorage2D(GL_TEXTURE_2D, 2, GL_RGBA8, 4, 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, src);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 1, 0, 0, 2, 1, 2, 2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetTexImage(GL_TEXTURE_2D, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);
    for (int y = 0; y < 2; y++)
        for (int x = 0; x < 2; x++)
        {
            const GLubyte *p = out + (y * 2 + x) * 4;
            if (p[0] != (x + 2) * 40 + 10 || p[1] != (y + 1) * 40 + 10) bad++;
        }
    CHECK_MSG(bad == 0, "level 1 from level 0 (2,1): %d texels wrong", bad);

    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 1);
    memset(out, 0, sizeof out);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_MSG(out[0] == 130 && out[1] == 90, "reading the level 1 attachment gave %d,%d, want 130,90", out[0], out[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    dropTex(GL_TEXTURE_2D, tex);
}
