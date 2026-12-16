/*
 * test_gap_raster.c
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
 * Geometry to pixels and basic shader maths, from the GL 4.6 core spec and
 * GLSL 4.60: which pixels triangles, lines and points light, shared edges,
 * winding, provoking vertices, clipping, viewport, polygon offset slope,
 * depth and attribute interpolation, gl_FragCoord, derivatives, draw buffer
 * routing, discard, and the precision and integer rules of common built-ins.
 */

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

#include "mgl_test.h"
#include "harness.h"

static const char *SMOOTH_VS =
    "#version 460 core\n"
    "layout(location = 0) in vec4 pos;\n"
    "layout(location = 1) in vec4 col;\n"
    "out vec4 c;\n"
    "void main() { gl_Position = pos; c = col; }\n";

static const char *SMOOTH_FS =
    "#version 460 core\n"
    "in vec4 c;\n"
    "out vec4 o;\n"
    "void main() { o = c; }\n";

static GLuint build(const char *vs, const char *fs)
{
    char log[2048] = "";
    GLuint p = mgl_build_program(vs, fs, log, sizeof log);

    CHECK_MSG(p != 0, "build: %s", log);
    return p;
}

// x y z w r g b a per vertex
typedef struct { float v[256 * 8]; int n; } Verts;

static void put(Verts *s, float x, float y, float z, float w, float r, float g, float b, float a)
{
    float *p = &s->v[s->n++ * 8];

    p[0] = x; p[1] = y; p[2] = z; p[3] = w;
    p[4] = r; p[5] = g; p[6] = b; p[7] = a;
}

// window position in a size x size viewport at the origin
static void putWin(Verts *s, float wx, float wy, int size, float r, float g, float b, float a)
{
    put(s, wx / size * 2.0f - 1.0f, wy / size * 2.0f - 1.0f, 0.0f, 1.0f, r, g, b, a);
}

typedef struct { GLuint vao, vbo; } Mesh;

static void meshCreate(Mesh *m, const Verts *s)
{
    glGenVertexArrays(1, &m->vao);
    glBindVertexArray(m->vao);
    glGenBuffers(1, &m->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
    glBufferData(GL_ARRAY_BUFFER, s->n * 8 * (GLsizeiptr)sizeof(float), s->v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, (void *)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, (void *)16);
    glEnableVertexAttribArray(1);
}

static void meshDestroy(Mesh *m)
{
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteVertexArrays(1, &m->vao);
    glDeleteBuffers(1, &m->vbo);
}

static void fullQuad(Verts *s, float z, float w, float r, float g, float b, float a)
{
    static const float P[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };

    for (int i = 0; i < 6; i++)
        put(s, P[i][0] * w, P[i][1] * w, z * w, w, r, g, b, a);
}

static int countLit(const MGLTestTarget *t, int channel)
{
    unsigned char *px = mgl_read_rgba8(t);
    int n = 0;

    for (int i = 0; px && i < t->width * t->height; i++)
        n += px[i * 4 + channel] > 127;

    free(px);
    return n;
}

static void readFloat4(int x, int y, float out[4])
{
    out[0] = out[1] = out[2] = out[3] = -999.0f;
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_FLOAT, out);
}

static float readDepth(int x, int y)
{
    float d = -1.0f;

    glReadPixels(x, y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
    return d;
}

// RGBA8 colour plus a float depth texture
typedef struct { GLuint fbo, color, depth; } DepthTarget;

static int depthTargetCreate(DepthTarget *t, int size)
{
    glGenTextures(1, &t->color);
    glBindTexture(GL_TEXTURE_2D, t->color);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, size, size);
    glGenTextures(1, &t->depth);
    glBindTexture(GL_TEXTURE_2D, t->depth);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_DEPTH_COMPONENT32F, size, size);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &t->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->color, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t->depth, 0);
    glViewport(0, 0, size, size);

    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

static void depthTargetDestroy(DepthTarget *t)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &t->fbo);
    glDeleteTextures(1, &t->color);
    glDeleteTextures(1, &t->depth);
}

/* ---------- 14.6.1 triangle rasterization ---------- */

// GL 4.6 core 14.6.1: a fragment is made exactly when its centre is inside
GPU_TEST(gap_raster, a_triangle_lights_exactly_the_pixels_whose_centres_are_inside)
{
    static const float tri[2][3][2] = {
        { { 2.25f, 2.25f }, { 10.25f, 2.25f }, { 2.25f, 10.25f } },
        { { 2.25f, 2.25f }, { 2.25f, 10.25f }, { 10.25f, 2.25f } },
    };
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 3; i++)
            putWin(&s, tri[k][i][0], tri[k][i][1], 16, 0, 1, 0, 1);

    // a line of three points and a sliver that holds no pixel centre
    putWin(&s, 3, 12, 16, 0, 1, 0, 1);
    putWin(&s, 8, 13, 16, 0, 1, 0, 1);
    putWin(&s, 13, 14, 16, 0, 1, 0, 1);
    putWin(&s, 12.6f, 8.6f, 16, 0, 1, 0, 1);
    putWin(&s, 13.4f, 8.6f, 16, 0, 1, 0, 1);
    putWin(&s, 13.0f, 9.4f, 16, 0, 1, 0, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);

    for (int k = 0; k < 2; k++)
    {
        unsigned char *px;
        int wrong = 0, first = -1;

        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, k * 3, 3);
        px = mgl_read_rgba8(&t);

        for (int y = 0; px && y < 16; y++)
            for (int x = 0; x < 16; x++)
            {
                int want = x >= 2 && y >= 2 && x + y <= 11;
                int got = px[(y * 16 + x) * 4 + 1] > 127;

                if (want != got)
                {
                    wrong++;
                    if (first < 0) first = y * 16 + x;
                }
            }

        free(px);
        CHECK_MSG(wrong == 0, "%s triangle: %d pixels wrong, first at (%d, %d)", k ? "clockwise" : "ccw",
                  wrong, first % 16, first / 16);
    }

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 6, 6);
    CHECK_MSG(countLit(&t, 1) == 0, "zero-area triangle and centre-free sliver lit %d pixels", countLit(&t, 1));

    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

static void gridMesh(Verts *s, int centred)
{
    float gx[5][5], gy[5][5];
    const float c = 64.0f / 255.0f;

    for (int j = 0; j < 5; j++)
        for (int i = 0; i < 5; i++)
        {
            gx[j][i] = i * 8.0f;
            gy[j][i] = j * 8.0f;

            if (i > 0 && i < 4) gx[j][i] += centred ? 0.5f : ((i * 7 + j * 3) % 5 - 2) * 0.73f + 0.13f;
            if (j > 0 && j < 4) gy[j][i] += centred ? 0.5f : ((i * 3 + j * 5) % 7 - 3) * 0.61f + 0.29f;
        }

    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++)
        {
            int ax = i, ay = j, bx = i + 1, by = j, cx = i + 1, cy = j + 1, dx = i, dy = j + 1;

            if ((i + j) & 1)
            {
                putWin(s, gx[ay][ax], gy[ay][ax], 32, c, 0, 0, 1);
                putWin(s, gx[by][bx], gy[by][bx], 32, c, 0, 0, 1);
                putWin(s, gx[cy][cx], gy[cy][cx], 32, c, 0, 0, 1);
                putWin(s, gx[ay][ax], gy[ay][ax], 32, c, 0, 0, 1);
                putWin(s, gx[cy][cx], gy[cy][cx], 32, c, 0, 0, 1);
                putWin(s, gx[dy][dx], gy[dy][dx], 32, c, 0, 0, 1);
            }
            else
            {
                putWin(s, gx[ay][ax], gy[ay][ax], 32, c, 0, 0, 1);
                putWin(s, gx[by][bx], gy[by][bx], 32, c, 0, 0, 1);
                putWin(s, gx[dy][dx], gy[dy][dx], 32, c, 0, 0, 1);
                putWin(s, gx[by][bx], gy[by][bx], 32, c, 0, 0, 1);
                putWin(s, gx[cy][cx], gy[cy][cx], 32, c, 0, 0, 1);
                putWin(s, gx[dy][dx], gy[dy][dx], 32, c, 0, 0, 1);
            }
        }
}

// GL 4.6 core 14.6.1: triangles sharing an edge make each fragment on it once
GPU_TEST(gap_raster, a_mesh_of_triangles_hits_every_pixel_exactly_once)
{
    static const float rim[9][2] = { { 0, 0 }, { 16.5f, 0 }, { 32, 0 }, { 32, 16.5f }, { 32, 32 },
                                     { 16.5f, 32 }, { 0, 32 }, { 0, 16.5f }, { 0, 0 } };
    static const char *what[3] = { "jittered grid", "grid on pixel centres", "fan from a pixel centre" };
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    int start[3], count[3];
    const float c = 64.0f / 255.0f;

    if (!prog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0))
        return;

    start[0] = s.n; gridMesh(&s, 0); count[0] = s.n - start[0];
    start[1] = s.n; gridMesh(&s, 1); count[1] = s.n - start[1];
    start[2] = s.n;
    putWin(&s, 16.5f, 16.5f, 32, c, 0, 0, 1);
    for (int i = 0; i < 9; i++)
        putWin(&s, rim[i][0], rim[i][1], 32, c, 0, 0, 1);
    count[2] = s.n - start[2];

    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    for (int k = 0; k < 3; k++)
    {
        unsigned char *px;
        int gaps = 0, doubles = 0, first = -1;

        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(k == 2 ? GL_TRIANGLE_FAN : GL_TRIANGLES, start[k], count[k]);
        px = mgl_read_rgba8(&t);

        for (int i = 0; px && i < 32 * 32; i++)
        {
            int r = px[i * 4];

            if (r == 64) continue;
            if (r == 0) gaps++; else doubles++;
            if (first < 0) first = i;
        }

        free(px);
        CHECK_MSG(gaps == 0 && doubles == 0, "%s: %d pixels missed, %d hit twice or more, first at (%d, %d)",
                  what[k], gaps, doubles, first % 32, first / 32);
    }

    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 10.1.4, 10.1.6, 14.6.1: later strip and fan triangles keep the first one's facing
GPU_TEST(gap_raster, strip_and_fan_triangles_all_face_the_same_way)
{
    static const GLushort fanIdx[6] = { 4, 0, 1, 2, 3, 0 };
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS), ebo;
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;

    if (!prog || !mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        return;

    // strip: 0..3, fan: 4..9 (centre then a closed ring), ring for indices: 10..14
    put(&s, -1, -1, 0, 1, 0, 1, 0, 1);
    put(&s, 1, -1, 0, 1, 0, 1, 0, 1);
    put(&s, -1, 1, 0, 1, 0, 1, 0, 1);
    put(&s, 1, 1, 0, 1, 0, 1, 0, 1);
    put(&s, 0, 0, 0, 1, 0, 1, 0, 1);
    put(&s, -1, -1, 0, 1, 0, 1, 0, 1);
    put(&s, 1, -1, 0, 1, 0, 1, 0, 1);
    put(&s, 1, 1, 0, 1, 0, 1, 0, 1);
    put(&s, -1, 1, 0, 1, 0, 1, 0, 1);
    put(&s, -1, -1, 0, 1, 0, 1, 0, 1);
    put(&s, -1, -1, 0, 1, 0, 1, 0, 1);
    put(&s, 1, -1, 0, 1, 0, 1, 0, 1);
    put(&s, 1, 1, 0, 1, 0, 1, 0, 1);
    put(&s, -1, 1, 0, 1, 0, 1, 0, 1);
    put(&s, 0, 0, 0, 1, 0, 1, 0, 1);

    meshCreate(&m, &s);
    glGenBuffers(1, &ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof fanIdx, fanIdx, GL_STATIC_DRAW);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glEnable(GL_CULL_FACE);

    for (int front = 0; front < 2; front++)
    {
        int want = front ? 0 : 64;

        glCullFace(front ? GL_FRONT : GL_BACK);

        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        CHECK_MSG(countLit(&t, 1) == want, "strip with %s culled lit %d pixels, want %d",
                  front ? "front" : "back", countLit(&t, 1), want);

        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLE_FAN, 4, 6);
        CHECK_MSG(countLit(&t, 1) == want, "fan with %s culled lit %d pixels, want %d",
                  front ? "front" : "back", countLit(&t, 1), want);

        glClear(GL_COLOR_BUFFER_BIT);
        glDrawElementsBaseVertex(GL_TRIANGLE_FAN, 6, GL_UNSIGNED_SHORT, NULL, 10);
        CHECK_MSG(countLit(&t, 1) == want, "indexed fan with %s culled lit %d pixels, want %d",
                  front ? "front" : "back", countLit(&t, 1), want);
    }

    // a clockwise front face turns it round
    glFrontFace(GL_CW);
    glCullFace(GL_BACK);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    CHECK_MSG(countLit(&t, 1) == 0, "strip with clockwise fronts and backs culled lit %d pixels", countLit(&t, 1));

    glFrontFace(GL_CCW);
    glDisable(GL_CULL_FACE);
    glUseProgram(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    meshDestroy(&m);
    glDeleteBuffers(1, &ebo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 13.6 provoking vertex ---------- */

// GL 4.6 core 13.6, table 13.2
GPU_TEST(gap_raster, flat_values_come_from_the_provoking_vertex_of_lines_strips_loops_and_fans)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(location = 0) in vec4 pos;\n"
        "flat out vec4 c;\n"
        "void main() { gl_Position = pos; c = vec4(float(gl_VertexID + 1) * 32.0 / 255.0, 0, 0, 1); }\n";
    static const char *fs =
        "#version 460 core\n"
        "flat in vec4 c;\n"
        "out vec4 o;\n"
        "void main() { o = c; }\n";
    static const struct {
        const char *name; GLenum mode; int n; float v[4][2]; int px, py, last, first;
    } cases[] = {
        { "line", GL_LINES, 2, { { 2.5f, 6.5f }, { 13.5f, 6.5f } }, 8, 6, 1, 0 },
        { "second strip segment", GL_LINE_STRIP, 3, { { 2.5f, 3.5f }, { 13.5f, 3.5f }, { 13.5f, 14.5f } },
          13, 9, 2, 1 },
        { "closing loop segment", GL_LINE_LOOP, 3, { { 2.5f, 2.5f }, { 13.5f, 2.5f }, { 13.5f, 13.5f } },
          8, 8, 0, 2 },
        { "second strip triangle", GL_TRIANGLE_STRIP, 4, { { 0, 0 }, { 16, 0 }, { 0, 16 }, { 16, 16 } },
          12, 12, 3, 1 },
        { "second fan triangle", GL_TRIANGLE_FAN, 4, { { 0, 0 }, { 16, 0 }, { 16, 16 }, { 0, 16 } },
          3, 12, 3, 2 },
    };
    GLuint prog = build(vs, fs);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        for (int v = 0; v < 4; v++)
            putWin(&s, cases[i].v[v][0], cases[i].v[v][1], 16, 0, 0, 0, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);

    for (int conv = 0; conv < 2; conv++)
    {
        glProvokingVertex(conv ? GL_FIRST_VERTEX_CONVENTION : GL_LAST_VERTEX_CONVENTION);

        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        {
            unsigned char px[4];
            int want = conv ? cases[i].first : cases[i].last;

            glClear(GL_COLOR_BUFFER_BIT);
            // gl_VertexID counts from first, so each case starts at 0
            glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, (void *)(i * 4 * 32));
            glDrawArrays(cases[i].mode, 0, cases[i].n);
            glReadPixels(cases[i].px, cases[i].py, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
            CHECK_MSG(px[0] == (want + 1) * 32, "%s, %s vertex convention: got vertex %d, want %d",
                      cases[i].name, conv ? "first" : "last", (px[0] + 16) / 32 - 1, want);
        }
    }

    glProvokingVertex(GL_LAST_VERTEX_CONVENTION);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 14.5 lines, 14.4 points ---------- */

// GL 4.6 core 14.5.1 rule 4: joined x-major segments neither double nor drop the joint
GPU_TEST(gap_raster, a_line_strip_neither_doubles_nor_drops_its_joint_and_a_loop_closes)
{
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    unsigned char *px;
    const float c = 64.0f / 255.0f;
    int total = 0, bad = 0, closing = 0;

    if (!prog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0))
        return;

    putWin(&s, 2.5f, 4.5f, 32, c, 0, 0, 1);
    putWin(&s, 12.5f, 4.5f, 32, c, 0, 0, 1);
    putWin(&s, 28.5f, 10.5f, 32, c, 0, 0, 1);
    putWin(&s, 4.5f, 20.5f, 32, c, 0, 0, 1);
    putWin(&s, 28.5f, 20.5f, 32, c, 0, 0, 1);
    putWin(&s, 16.5f, 30.5f, 32, c, 0, 0, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_LINE_STRIP, 0, 3);
    px = mgl_read_rgba8(&t);

    for (int x = 0; px && x < 32; x++)
    {
        int n = 0;

        for (int y = 0; y < 32; y++)
        {
            int r = px[(y * 32 + x) * 4];

            if (r != 0 && r != 64) bad++;
            n += r != 0;
        }

        total += n;
        if (x >= 3 && x <= 26)
            CHECK_MSG(n == 1, "column %d has %d fragments, want 1", x, n);
    }

    free(px);
    CHECK_MSG(bad == 0, "%d pixels were hit twice", bad);
    CHECK_MSG(total >= 25 && total <= 27, "strip made %d fragments, want 26 +- 1", total);

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_LINE_LOOP, 3, 3);
    px = mgl_read_rgba8(&t);

    for (int y = 22; px && y < 30; y++)
        for (int x = 5; x < 15; x++)
            closing += px[(y * 32 + x) * 4] != 0;

    free(px);
    CHECK_MSG(closing >= 6, "closing segment of the loop lit %d pixels", closing);

    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 13.7, 14.4: a point is clipped by its centre only, and the viewport does not cut it
GPU_TEST(gap_raster, a_wide_point_is_kept_or_dropped_whole_by_its_centre)
{
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    unsigned char px[4];

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    put(&s, 0, 0, 1.5f, 1, 0, 1, 0, 1);
    putWin(&s, 8.0f, 8.0f, 16, 0, 1, 0, 1);
    putWin(&s, 7.0f, 4.0f, 8, 0, 1, 0, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glPointSize(4.0f);

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 0, 1);
    CHECK_MSG(countLit(&t, 1) == 0, "point beyond the far plane lit %d pixels", countLit(&t, 1));

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 1, 1);
    CHECK_MSG(countLit(&t, 1) == 16, "size 4 point on a pixel corner lit %d pixels, want 16", countLit(&t, 1));

    // centre inside an 8x8 viewport, square reaching one column past it
    glViewport(0, 0, 8, 8);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 2, 1);
    glReadPixels(8, 3, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(countLit(&t, 1) == 16 && px[1] == 255, "point at the viewport edge lit %d pixels, (8, 3) = %d",
              countLit(&t, 1), px[1]);
    glViewport(0, 0, 16, 16);

    glPointSize(1.0f);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 14.6.4: point mode draws each vertex as a point of the current size
GPU_TEST(gap_raster, polygon_mode_point_draws_only_the_vertices)
{
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    unsigned char px[4];

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    putWin(&s, 2.5f, 2.5f, 16, 0, 1, 0, 1);
    putWin(&s, 12.5f, 2.5f, 16, 0, 1, 0, 1);
    putWin(&s, 2.5f, 12.5f, 16, 0, 1, 0, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glPolygonMode(GL_FRONT_AND_BACK, GL_POINT);

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_MSG(countLit(&t, 1) == 3, "point mode lit %d pixels, want 3", countLit(&t, 1));
    glReadPixels(12, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[1] == 255, "vertex pixel (12, 2) not lit");

    glPointSize(3.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_MSG(countLit(&t, 1) == 27, "size 3 point mode lit %d pixels, want 27", countLit(&t, 1));

    glPointSize(1.0f);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 14.6.5 polygon offset ---------- */

// GL 4.6 core 14.6.5: o = m * factor + r * units, then limited by the clamp
GPU_TEST(gap_raster, polygon_offset_factor_scales_with_the_depth_slope_and_obeys_the_clamp)
{
    static const struct { float factor, clamp, want; } cases[] = {
        { 0.0f, 0.0f, 0.53125f },
        { 2.0f, 0.0f, 0.65625f },
        { -2.0f, 0.0f, 0.40625f },
        { 2.0f, 0.05f, 0.58125f },
        { -2.0f, -0.05f, 0.48125f },
        { 2.0f, -0.05f, 0.65625f },
    };
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    DepthTarget t;
    Verts s = { .n = 0 };
    Mesh m;

    if (!prog)
        return;

    if (!depthTargetCreate(&t, 16))
    {
        CHECK_MSG(0, "depth target incomplete");
        depthTargetDestroy(&t);
        glDeleteProgram(prog);
        return;
    }

    // window depth = x / 16, so dz/dx = 1/16 and dz/dy = 0
    put(&s, -1, -1, -1, 1, 0, 1, 0, 1);
    put(&s, 1, -1, 1, 1, 0, 1, 0, 1);
    put(&s, 1, 1, 1, 1, 0, 1, 0, 1);
    put(&s, -1, -1, -1, 1, 0, 1, 0, 1);
    put(&s, 1, 1, 1, 1, 0, 1, 0, 1);
    put(&s, -1, 1, -1, 1, 0, 1, 0, 1);

    meshCreate(&m, &s);
    glUseProgram(prog);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glEnable(GL_POLYGON_OFFSET_FILL);

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
    {
        float d;

        glPolygonOffsetClamp(cases[i].factor, 0.0f, cases[i].clamp);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        d = readDepth(8, 8);
        CHECK_MSG(fabsf(d - cases[i].want) < 2e-3f, "factor %g clamp %g: depth %g, want %g", cases[i].factor,
                  cases[i].clamp, d, cases[i].want);
    }

    glPolygonOffsetClamp(0.0f, 0.0f, 0.0f);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    depthTargetDestroy(&t);
}

/* ---------- 13.8 viewport, 13.7 clipping ---------- */

// GL 4.6 core 13.8.1: the viewport maps -1..1 onto its rectangle, sub-pixel origins included
GPU_TEST(gap_raster, the_viewport_maps_the_clip_square_onto_its_rectangle)
{
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    unsigned char *px;
    GLint subpixel = 0;
    int wrong = 0;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    fullQuad(&s, 0, 1, 0, 1, 0, 1);
    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(3, 5, 10, 6);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    px = mgl_read_rgba8(&t);

    for (int y = 0; px && y < 16; y++)
        for (int x = 0; x < 16; x++)
            wrong += (px[(y * 16 + x) * 4 + 1] > 127) != (x >= 3 && x < 13 && y >= 5 && y < 11);

    free(px);
    CHECK_MSG(wrong == 0, "viewport (3, 5, 10, 6): %d pixels wrong", wrong);

    glGetIntegerv(GL_VIEWPORT_SUBPIXEL_BITS, &subpixel);
    if (subpixel > 0)
    {
        unsigned char p[4][4];

        // covers x 2.75..10.75: pixel centres 3.5 to 10.5
        glClear(GL_COLOR_BUFFER_BIT);
        glViewportIndexedf(0, 2.75f, 4.0f, 8.0f, 8.0f);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glReadPixels(2, 6, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p[0]);
        glReadPixels(3, 6, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p[1]);
        glReadPixels(10, 6, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p[2]);
        glReadPixels(11, 6, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p[3]);
        CHECK_MSG(p[0][1] == 0 && p[1][1] == 255 && p[2][1] == 255 && p[3][1] == 0,
                  "viewport x 2.75 with %d sub-pixel bits: columns 2, 3, 10, 11 read %d %d %d %d", subpixel,
                  p[0][1], p[1][1], p[2][1], p[3][1]);
    }

    glViewport(0, 0, 16, 16);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 13.7, 13.7.1: only the part with w > 0 is drawn and outputs stay perspective correct
GPU_TEST(gap_raster, a_triangle_with_a_vertex_behind_the_eye_draws_only_the_part_in_front)
{
    static const double M[3][3] = { { -0.5, 0.5, 0.2 }, { -0.5, -0.5, 1.0 }, { 1.0, 1.0, -1.0 } };
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    unsigned char *px;
    int inside = 0, missing = 0, extra = 0, colour = 0, firstBad = -1;
    double det;

    if (!prog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0))
        return;

    put(&s, -0.5f, -0.5f, 0, 1, 1, 0, 0, 1);
    put(&s, 0.5f, -0.5f, 0, 1, 0, 1, 0, 1);
    put(&s, 0.2f, 1.0f, 0, -1, 0, 0, 1, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    px = mgl_read_rgba8(&t);

    det = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) +
          M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);

    for (int y = 0; px && y < 32; y++)
        for (int x = 0; x < 32; x++)
        {
            double p[3] = { (x + 0.5) / 16.0 - 1.0, (y + 0.5) / 16.0 - 1.0, 1.0 }, k[3], sum = 0, mag = 0, lo;
            const unsigned char *q = &px[(y * 32 + x) * 4];
            int lit = q[3] > 127;

            // Cramer's rule: clip-space weights of the point that lands on this pixel
            for (int j = 0; j < 3; j++)
            {
                double a[3][3];

                memcpy(a, M, sizeof a);
                for (int i = 0; i < 3; i++)
                    a[i][j] = p[i];
                k[j] = (a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
                        a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                        a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0])) / det;
                sum += k[j];
                mag += fabs(k[j]);
            }

            lo = fmin(k[0], fmin(k[1], k[2])) / mag;

            if (lo > 0.03)
            {
                inside++;
                if (!lit) { missing++; if (firstBad < 0) firstBad = y * 32 + x; continue; }

                for (int i = 0; i < 3; i++)
                    if (fabs(q[i] - k[i] / sum * 255.0) > 4.0)
                    {
                        colour++;
                        if (firstBad < 0) firstBad = y * 32 + x;
                        break;
                    }
            }
            else if (lo < -0.03 && fmax(k[0], fmax(k[1], k[2])) / mag > 0.03 && lit)
            {
                extra++;
                if (firstBad < 0) firstBad = y * 32 + x;
            }
            else if (fmax(k[0], fmax(k[1], k[2])) < 0 && lit)
            {
                // the mirrored part behind the eye
                extra++;
                if (firstBad < 0) firstBad = y * 32 + x;
            }
        }

    free(px);
    CHECK_MSG(inside > 300, "only %d pixels expected inside", inside);
    CHECK_MSG(missing == 0 && extra == 0 && colour == 0,
              "%d visible pixels missing, %d hidden pixels drawn, %d wrong colours, first at (%d, %d)", missing,
              extra, colour, firstBad % 32, firstBad / 32);

    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 13.7, 14.6.1: a huge triangle is clipped and its outputs still match the pixel
GPU_TEST(gap_raster, a_huge_triangle_keeps_its_interpolated_values)
{
    const float K = 10000.0f;
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    float worst = 0;
    int wx = -1, wy = -1;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA32F, 0))
        return;

    put(&s, -1, -1, 0, 1, -1, -1, 0, 1);
    put(&s, K, -1, 0, 1, K, -1, 0, 1);
    put(&s, -1, K, 0, 1, -1, K, 0, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(-5, -5, -5, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    for (int y = 0; y < 16; y += 5)
        for (int x = 0; x < 16; x += 5)
        {
            float f[4], ex = (x + 0.5f) / 8.0f - 1.0f, ey = (y + 0.5f) / 8.0f - 1.0f;
            float e;

            readFloat4(x, y, f);
            e = fmaxf(fabsf(f[0] - ex), fabsf(f[1] - ey));
            if (e > worst) { worst = e; wx = x; wy = y; }
        }

    CHECK_MSG(worst < 5e-3f, "worst error %g at (%d, %d)", worst, wx, wy);

    glClearColor(0, 0, 0, 0);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 13.7: user clip distances clip points by the vertex and lines where they cross zero
GPU_TEST(gap_raster, clip_distances_cut_points_whole_and_lines_at_the_crossing)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(location = 0) in vec4 pos;\n"
        "layout(location = 1) in vec4 col;\n"
        "out vec4 c;\n"
        "void main() { gl_Position = pos; c = col; gl_ClipDistance[0] = pos.x; }\n";
    GLuint prog = build(vs, SMOOTH_FS);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    unsigned char *px;
    int leftLit = 0, rightLit = 0;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    putWin(&s, 4.0f, 8.0f, 16, 0, 1, 0, 1);
    putWin(&s, 9.0f, 8.0f, 16, 0, 1, 0, 1);
    putWin(&s, 1.5f, 4.5f, 16, 0, 1, 0, 1);
    putWin(&s, 14.5f, 4.5f, 16, 0, 1, 0, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glEnable(GL_CLIP_DISTANCE0);
    glPointSize(6.0f);

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 0, 1);
    CHECK_MSG(countLit(&t, 1) == 0, "point with a negative distance lit %d pixels", countLit(&t, 1));

    // the square reaches x < 8 where the distance would be negative
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 1, 1);
    CHECK_MSG(countLit(&t, 1) == 36, "size 6 point with a positive distance lit %d pixels, want 36",
              countLit(&t, 1));

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_LINES, 2, 2);
    px = mgl_read_rgba8(&t);
    for (int x = 0; px && x < 16; x++)
    {
        int lit = px[(4 * 16 + x) * 4 + 1] > 127;

        if (x <= 6) leftLit += lit;
        if (x >= 9 && x <= 13) rightLit += lit;
    }
    free(px);
    CHECK_MSG(leftLit == 0 && rightLit == 5, "line: %d pixels lit left of the plane, %d of 5 right of it",
              leftLit, rightLit);

    glPointSize(1.0f);
    glDisable(GL_CLIP_DISTANCE0);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 14.6.1, 15.2.2 interpolation and fragment built-ins ---------- */

// GL 4.6 core 14.6.1 eq. 14.10: depth is interpolated linearly in window space
GPU_TEST(gap_raster, depth_is_interpolated_linearly_on_screen_not_in_perspective)
{
    GLuint prog = build(SMOOTH_VS, SMOOTH_FS);
    DepthTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    float d;
    static const float P[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };

    if (!prog)
        return;

    if (!depthTargetCreate(&t, 16))
    {
        CHECK_MSG(0, "depth target incomplete");
        depthTargetDestroy(&t);
        glDeleteProgram(prog);
        return;
    }

    // left edge w 1 and z -0.5, right edge w 3 and z 0.5 (after the divide)
    for (int i = 0; i < 6; i++)
    {
        float w = P[i][0] < 0 ? 1.0f : 3.0f, z = P[i][0] < 0 ? -0.5f : 0.5f;

        put(&s, P[i][0] * w, P[i][1] * w, z * w, w, 0, 1, 0, 1);
    }

    meshCreate(&m, &s);
    glUseProgram(prog);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    d = readDepth(7, 8);
    CHECK_MSG(fabsf(d - (0.25f + 0.5f * 7.5f / 16.0f)) < 1e-3f, "depth at x 7.5 is %g, want %g", d,
              0.25f + 0.5f * 7.5f / 16.0f);

    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    depthTargetDestroy(&t);
}

// GL 4.6 core 15.2.2: gl_FragCoord.z is the window depth and .w is 1 / clip w
GPU_TEST(gap_raster, frag_coord_z_is_window_depth_and_w_is_one_over_clip_w)
{
    static const char *fs =
        "#version 460 core\n"
        "out vec4 o;\n"
        "void main() { o = vec4(gl_FragCoord.z, gl_FragCoord.w, 0, 1); }\n";
    GLuint prog = build(SMOOTH_VS, fs);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    float f[4];

    if (!prog || !mgl_target_create(&t, 8, 8, GL_RGBA32F, 0))
        return;

    fullQuad(&s, 0.5f, 2.0f, 0, 0, 0, 1);
    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    readFloat4(3, 5, f);
    CHECK_MSG(fabsf(f[0] - 0.75f) < 1e-4f && fabsf(f[1] - 0.5f) < 1e-4f, "z %g w %g, want 0.75 0.5", f[0], f[1]);

    glDepthRange(0.2, 0.6);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    readFloat4(3, 5, f);
    CHECK_MSG(fabsf(f[0] - 0.5f) < 1e-4f, "z with depth range 0.2..0.6 is %g, want 0.5", f[0]);
    glDepthRange(0.0, 1.0);

    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GLSL 4.60 8.14: derivatives are rates of change along window x and y
GPU_TEST(gap_raster, derivatives_follow_window_x_and_y)
{
    static const char *fsCoord =
        "#version 460 core\n"
        "uniform float k;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float v = (gl_FragCoord.x * 3.0 + gl_FragCoord.y * 5.0) * k;\n"
        "    o = vec4(dFdx(v), dFdy(v), fwidth(v), dFdyFine(gl_FragCoord.y) + 10.0 * dFdxCoarse(gl_FragCoord.x));\n"
        "}\n";
    static const char *fsInput =
        "#version 460 core\n"
        "in vec4 c;\n"
        "out vec4 o;\n"
        "void main() { o = vec4(dFdx(c.x), dFdy(c.y), dFdyCoarse(c.x), dFdxFine(c.y)); }\n";
    static const float want[2][4] = { { 3, 5, 8, 11 }, { 1, -1, 0, 0 } };
    GLuint prog[2] = { build(SMOOTH_VS, fsCoord), build(SMOOTH_VS, fsInput) };
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    static const float P[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };

    if (!prog[0] || !prog[1] || !mgl_target_create(&t, 16, 16, GL_RGBA32F, 0))
        return;

    // c.x rises 1 per pixel to the right, c.y falls 1 per pixel upward
    for (int i = 0; i < 6; i++)
        put(&s, P[i][0], P[i][1], 0, 1, P[i][0] * 8.0f, -P[i][1] * 8.0f, 0, 1);

    meshCreate(&m, &s);
    mgl_target_bind(&t);

    for (int p = 0; p < 2; p++)
    {
        int bad = 0;
        float got[4] = { 0 };

        glUseProgram(prog[p]);
        if (p == 0)
            glUniform1f(glGetUniformLocation(prog[0], "k"), 1.0f);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        for (int y = 1; y < 16; y += 3)
            for (int x = 1; x < 16; x += 3)
            {
                float f[4];

                readFloat4(x, y, f);
                for (int i = 0; i < 4; i++)
                    if (fabsf(f[i] - want[p][i]) > 1e-3f)
                    {
                        if (!bad) memcpy(got, f, sizeof got);
                        bad++;
                        break;
                    }
            }

        CHECK_MSG(bad == 0, "%s: %d pixels wrong, one read %g %g %g %g, want %g %g %g %g",
                  p ? "smooth input" : "gl_FragCoord", bad, got[0], got[1], got[2], got[3], want[p][0],
                  want[p][1], want[p][2], want[p][3]);
    }

    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog[0]);
    glDeleteProgram(prog[1]);
    mgl_target_destroy(&t);
}

/* ---------- 17.4.1 fragment outputs, 15.2 discard ---------- */

// GL 4.6 core 15.2.3, 17.4.1: output location i goes to the attachment named by draw buffer i
GPU_TEST(gap_raster, draw_buffers_route_float_and_integer_outputs_to_the_listed_attachments)
{
    static const char *fs =
        "#version 460 core\n"
        "layout(location = 0) out vec4 a;\n"
        "layout(location = 1) out vec4 b;\n"
        "layout(location = 2) out ivec4 c;\n"
        "void main() { a = vec4(1.5, -2.25, 0, 0); b = vec4(0, 1, 0, 1); c = ivec4(-7, 0, 0, 0); }\n";
    static const GLenum bufs[3] = { GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    static const GLenum fmt[3] = { GL_RGBA8, GL_R32I, GL_RG32F };
    GLuint prog = build(SMOOTH_VS, fs), fbo, tex[3];
    Verts s = { .n = 0 };
    Mesh m;
    unsigned char rgba[4] = { 0 };
    GLint i32 = 0;
    float rg[2] = { 0 };
    static const GLint zeroI[4] = { 0 };
    static const GLfloat zeroF[4] = { 0 };

    if (!prog)
        return;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(3, tex);
    for (int i = 0; i < 3; i++)
    {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, fmt[i], 8, 8);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, tex[i], 0);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    glDrawBuffers(3, bufs);
    glViewport(0, 0, 8, 8);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    // draw buffer 0 is attachment 2 (float), 1 is attachment 0, 2 is attachment 1 (integer)
    glClearBufferfv(GL_COLOR, 0, zeroF);
    glClearBufferfv(GL_COLOR, 1, zeroF);
    glClearBufferiv(GL_COLOR, 2, zeroI);

    fullQuad(&s, 0, 1, 0, 0, 0, 1);
    meshCreate(&m, &s);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    glReadPixels(4, 4, 1, 1, GL_RED_INTEGER, GL_INT, &i32);
    glReadBuffer(GL_COLOR_ATTACHMENT2);
    glReadPixels(4, 4, 1, 1, GL_RG, GL_FLOAT, rg);
    glReadBuffer(GL_COLOR_ATTACHMENT0);

    CHECK_MSG(rgba[0] == 0 && rgba[1] == 255 && rgba[3] == 255, "attachment 0 read %d %d %d %d, want green",
              rgba[0], rgba[1], rgba[2], rgba[3]);
    CHECK_MSG(i32 == -7, "attachment 1 read %d, want -7", i32);
    CHECK_MSG(rg[0] == 1.5f && rg[1] == -2.25f, "attachment 2 read %g %g, want 1.5 -2.25", rg[0], rg[1]);

    glUseProgram(0);
    meshDestroy(&m);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(3, tex);
    glDeleteProgram(prog);
}

// GL 4.6 core 15.2: a discarded fragment updates no colour, depth, stencil or sample count
GPU_TEST(gap_raster, discard_leaves_colour_depth_stencil_and_the_sample_count_alone)
{
    static const char *fs =
        "#version 460 core\n"
        "out vec4 o;\n"
        "void main() { if (gl_FragCoord.x < 8.0) discard; o = vec4(0, 1, 0, 1); }\n";
    GLuint prog = build(SMOOTH_VS, fs), q, samples = 0;
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;
    unsigned char lc[4], rc[4], ls = 9, rs = 9;
    float ld, rd;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 1))
        return;

    fullQuad(&s, 0, 1, 0, 0, 0, 1);
    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glClearDepth(1.0);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);

    glGenQueries(1, &q);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_SAMPLES_PASSED);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &samples);

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(3, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, lc);
    glReadPixels(12, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rc);
    ld = readDepth(3, 8);
    rd = readDepth(12, 8);
    glReadPixels(3, 8, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &ls);
    glReadPixels(12, 8, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &rs);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);

    CHECK_MSG(lc[1] == 0 && fabsf(ld - 1.0f) < 1e-4f && ls == 0,
              "discarded pixel: green %d depth %g stencil %d, want 0 1 0", lc[1], ld, ls);
    CHECK_MSG(rc[1] == 255 && fabsf(rd - 0.5f) < 1e-3f && rs == 1,
              "kept pixel: green %d depth %g stencil %d, want 255 0.5 1", rc[1], rd, rs);
    CHECK_MSG(samples == 128, "samples passed %u, want 128", samples);

    glDeleteQueries(1, &q);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilFunc(GL_ALWAYS, 0, 0xFF);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_DEPTH_TEST);
    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- GLSL 4.60 built-in maths ---------- */

static const char *MATH_FS =
    "#version 460 core\n"
    "uniform int fn;\n"
    "uniform float a[16];\n"
    "uniform float b[16];\n"
    "out vec4 o;\n"
    "void main() {\n"
    "    int i = int(gl_FragCoord.x);\n"
    "    float x = a[i], y = b[i], r = 0.0;\n"
    "    switch (fn) {\n"
    "    case 0: r = pow(x, y); break;\n"
    "    case 1: r = exp(x); break;\n"
    "    case 2: r = exp2(x); break;\n"
    "    case 3: r = log(x); break;\n"
    "    case 4: r = log2(x); break;\n"
    "    case 5: r = sqrt(x); break;\n"
    "    case 6: r = inversesqrt(x); break;\n"
    "    case 7: r = x / y; break;\n"
    "    case 8: r = length(normalize(vec3(x, y, 1.0))); break;\n"
    "    case 9: r = mod(x, y); break;\n"
    "    case 10: r = fract(x); break;\n"
    "    case 11: r = atan(x, y); break;\n"
    "    case 12: r = sin(x); break;\n"
    "    case 13: r = cos(x); break;\n"
    "    case 14: r = floor(x); break;\n"
    "    case 15: r = roundEven(x); break;\n"
    "    case 16: r = trunc(x); break;\n"
    "    case 17: r = step(x, y); break;\n"
    "    case 18: r = sign(x); break;\n"
    "    case 19: r = atan(x); break;\n"
    "    case 20: r = clamp(x, 0.0, y); break;\n"
    "    }\n"
    "    o = vec4(r, 0.0, 0.0, 1.0);\n"
    "}\n";

typedef struct { GLuint prog; Mesh m; MGLTestTarget t; } MathRig;

static int mathRigCreate(MathRig *r)
{
    Verts s = { .n = 0 };

    r->prog = build(SMOOTH_VS, MATH_FS);
    if (!r->prog || !mgl_target_create(&r->t, 16, 1, GL_RGBA32F, 0))
        return 0;

    fullQuad(&s, 0, 1, 0, 0, 0, 1);
    meshCreate(&r->m, &s);
    mgl_target_bind(&r->t);
    glUseProgram(r->prog);
    return 1;
}

static void mathRigDestroy(MathRig *r)
{
    glUseProgram(0);
    meshDestroy(&r->m);
    glDeleteProgram(r->prog);
    mgl_target_destroy(&r->t);
}

static void mathRun(MathRig *r, int fn, const float *a, const float *b, int n, float *out)
{
    float A[16] = { 0 }, B[16] = { 0 }, px[16 * 4];

    memcpy(A, a, n * sizeof(float));
    if (b) memcpy(B, b, n * sizeof(float));
    glUniform1i(glGetUniformLocation(r->prog, "fn"), fn);
    glUniform1fv(glGetUniformLocation(r->prog, "a"), 16, A);
    glUniform1fv(glGetUniformLocation(r->prog, "b"), 16, B);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glReadPixels(0, 0, 16, 1, GL_RGBA, GL_FLOAT, px);

    for (int i = 0; i < n; i++)
        out[i] = px[i * 4];
}

static double ulpOf(double v)
{
    int e;

    if (v == 0.0) return ldexp(1.0, -149);
    frexp(v, &e);
    return ldexp(1.0, e - 24);
}

static double log2Err(double x)
{
    return (x >= 0.5 && x <= 2.0) ? ldexp(1.0, -21) : 3.0 * ulpOf(log2(x));
}

// GLSL 4.60 4.7.1: precision of the built-ins the table lists
GPU_TEST(gap_raster, float_built_ins_stay_within_the_glsl_precision_table)
{
    static const float ex[10] = { -8, -2.5f, -1, 0, 0.5f, 1, 2.2f, 5, 9, 15 };
    static const float lg[10] = { 1e-4f, 0.1f, 0.5f, 0.7f, 1.0f, 1.3f, 1.99f, 3, 1000, 1e6f };
    static const float sq[10] = { 1e-6f, 0.01f, 0.5f, 1, 2, 3, 10, 123.456f, 1e4f, 1e7f };
    static const float dx[9] = { 1, 2, 10, 1e5f, -5, 0.1f, 123.456f, 1, 3e6f };
    static const float dy[9] = { 3, 7, 3, 7, 9, 0.3f, -7.89f, 1e-3f, 1.7f };
    static const float px[8] = { 2, 0.5f, 3, 10, 7.5f, 1.5f, 100, 0.1f };
    static const float py[8] = { 10, 3, 0.5f, -2, 2.2f, -1.3f, 0.25f, 1.7f };
    static const float nx[5] = { 3, 0.1f, 100, 1e-3f, -7 };
    static const float ny[5] = { 4, 0.2f, -50, 1e-3f, 2 };
    MathRig r;
    float out[16];

    if (!mathRigCreate(&r))
        return;

    mathRun(&r, 2, ex, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = exp2((double)ex[i]), tol = (3.0 + 2.0 * fabs(ex[i])) * ulpOf(e);
        CHECK_MSG(fabs(out[i] - e) <= tol, "exp2(%g) = %.9g, want %.9g (%.1f ulp)", ex[i], out[i], e,
                  fabs(out[i] - e) / ulpOf(e));
    }

    mathRun(&r, 1, ex, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = exp((double)ex[i]), tol = (3.0 + 2.0 * fabs(ex[i])) * ulpOf(e);
        CHECK_MSG(fabs(out[i] - e) <= tol, "exp(%g) = %.9g, want %.9g (%.1f ulp)", ex[i], out[i], e,
                  fabs(out[i] - e) / ulpOf(e));
    }

    mathRun(&r, 4, lg, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = log2((double)lg[i]);
        CHECK_MSG(fabs(out[i] - e) <= log2Err(lg[i]), "log2(%g) = %.9g, want %.9g", lg[i], out[i], e);
    }

    mathRun(&r, 3, lg, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = log((double)lg[i]);
        double tol = (lg[i] >= 0.5f && lg[i] <= 2.0f) ? ldexp(1.0, -21) : 3.0 * ulpOf(e);
        CHECK_MSG(fabs(out[i] - e) <= tol, "log(%g) = %.9g, want %.9g", lg[i], out[i], e);
    }

    mathRun(&r, 6, sq, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = 1.0 / sqrt((double)sq[i]);
        CHECK_MSG(fabs(out[i] - e) <= 2.0 * ulpOf(e), "inversesqrt(%g) = %.9g, want %.9g (%.1f ulp)", sq[i],
                  out[i], e, fabs(out[i] - e) / ulpOf(e));
    }

    // inherited from 1 / inversesqrt: 2 + 2.5 ulp
    mathRun(&r, 5, sq, NULL, 10, out);
    for (int i = 0; i < 10; i++)
    {
        double e = sqrt((double)sq[i]);
        CHECK_MSG(fabs(out[i] - e) <= 5.0 * ulpOf(e), "sqrt(%g) = %.9g, want %.9g (%.1f ulp)", sq[i], out[i], e,
                  fabs(out[i] - e) / ulpOf(e));
    }

    mathRun(&r, 7, dx, dy, 9, out);
    for (int i = 0; i < 9; i++)
    {
        double e = (double)dx[i] / dy[i];
        CHECK_MSG(fabs(out[i] - e) <= 2.5 * ulpOf(e) + ulpOf(e) * 0.5, "%g / %g = %.9g, want %.9g (%.1f ulp)",
                  dx[i], dy[i], out[i], e, fabs(out[i] - e) / ulpOf(e));
    }

    // inherited from exp2(y * log2(x))
    mathRun(&r, 0, px, py, 8, out);
    for (int i = 0; i < 8; i++)
    {
        double l = log2((double)px[i]), t = py[i] * l, e = pow((double)px[i], (double)py[i]);
        double terr = fabs(py[i]) * log2Err(px[i]) + ulpOf(t);
        double tol = e * terr * log(2.0) + (3.0 + 2.0 * fabs(t)) * ulpOf(e) + ulpOf(e);
        CHECK_MSG(fabs(out[i] - e) <= tol, "pow(%g, %g) = %.9g, want %.9g (tol %g)", px[i], py[i], out[i], e, tol);
    }

    mathRun(&r, 8, nx, ny, 5, out);
    for (int i = 0; i < 5; i++)
        CHECK_MSG(fabs(out[i] - 1.0) <= 1e-5, "length(normalize(%g, %g, 1)) = %.9g", nx[i], ny[i], out[i]);

    mathRigDestroy(&r);
}

// GLSL 4.60 8.1, 8.3: mod, fract, floor and friends follow their formulas, atan(y, x) keeps the quadrant
GPU_TEST(gap_raster, mod_fract_rounding_and_atan_follow_the_glsl_definitions)
{
    static const struct { int fn; float x, y; double want, tol; const char *what; } cases[] = {
        { 9, -1.0f, 3.0f, 2.0, 1e-5, "mod(-1, 3)" },
        { 9, 5.5f, -2.0f, -0.5, 1e-5, "mod(5.5, -2)" },
        { 9, -7.5f, 2.0f, 0.5, 1e-5, "mod(-7.5, 2)" },
        { 9, 7.0f, 2.5f, 2.0, 1e-5, "mod(7, 2.5)" },
        { 10, -0.25f, 0, 0.75, 1e-6, "fract(-0.25)" },
        { 10, -1.75f, 0, 0.25, 1e-6, "fract(-1.75)" },
        { 14, -0.5f, 0, -1.0, 0, "floor(-0.5)" },
        { 14, -2.0f, 0, -2.0, 0, "floor(-2)" },
        { 16, -2.7f, 0, -2.0, 0, "trunc(-2.7)" },
        { 15, 2.5f, 0, 2.0, 0, "roundEven(2.5)" },
        { 15, 3.5f, 0, 4.0, 0, "roundEven(3.5)" },
        { 15, -2.5f, 0, -2.0, 0, "roundEven(-2.5)" },
        { 17, 1.0f, 1.0f, 1.0, 0, "step(1, 1)" },
        { 17, 1.0f, 0.999f, 0.0, 0, "step(1, 0.999)" },
        { 18, -3.0f, 0, -1.0, 0, "sign(-3)" },
        { 18, 0.0f, 0, 0.0, 0, "sign(0)" },
        { 20, -4.0f, 2.0f, 0.0, 0, "clamp(-4, 0, 2)" },
        { 20, 5.0f, 2.0f, 2.0, 0, "clamp(5, 0, 2)" },
        // atan and sin/cos precision is not in the table; these are loose sanity bounds
        { 11, 1.0f, -1.0f, 3.0 * M_PI / 4.0, 1e-3, "atan(1, -1)" },
        { 11, -1.0f, -1.0f, -3.0 * M_PI / 4.0, 1e-3, "atan(-1, -1)" },
        { 11, 1.0f, 0.0f, M_PI / 2.0, 1e-3, "atan(1, 0)" },
        { 11, -1.0f, 0.0f, -M_PI / 2.0, 1e-3, "atan(-1, 0)" },
        { 11, 0.0f, 1.0f, 0.0, 1e-3, "atan(0, 1)" },
        { 11, 0.5f, -2.0f, 2.896613990462929, 1e-3, "atan(0.5, -2)" },
        { 19, 1.0f, 0, M_PI / 4.0, 1e-3, "atan(1)" },
        { 19, -1e6f, 0, -M_PI / 2.0, 1e-3, "atan(-1e6)" },
        { 12, 0.5235987756f, 0, 0.5, 1.0 / 2048, "sin(pi/6)" },
        { 12, -1.5707963268f, 0, -1.0, 1.0 / 2048, "sin(-pi/2)" },
        { 12, 3.0f, 0, 0.1411200081, 1.0 / 2048, "sin(3)" },
        { 13, -3.0f, 0, -0.9899924966, 1.0 / 2048, "cos(-3)" },
        { 13, 1.5707963268f, 0, 0.0, 1.0 / 2048, "cos(pi/2)" },
        { 13, 0.001f, 0, 0.9999995, 1.0 / 2048, "cos(0.001)" },
    };
    MathRig r;

    if (!mathRigCreate(&r))
        return;

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
    {
        float out[1];

        mathRun(&r, cases[i].fn, &cases[i].x, &cases[i].y, 1, out);
        CHECK_MSG(fabs(out[0] - cases[i].want) <= cases[i].tol, "%s = %.9g, want %.9g", cases[i].what, out[0],
                  cases[i].want);
    }

    mathRigDestroy(&r);
}

// GLSL 4.60 4.1.3, 5.9: integer maths wraps to 32 bits, >> keeps the sign, float to int truncates
GPU_TEST(gap_raster, integer_maths_wraps_and_right_shift_keeps_the_sign)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform int fn;\n"
        "uniform int a[16];\n"
        "uniform int b[16];\n"
        "uniform float f[16];\n"
        "out ivec4 o;\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x), x = a[i], y = b[i], r = 0;\n"
        "    uint ux = uint(x), uy = uint(y);\n"
        "    switch (fn) {\n"
        "    case 0: r = x + y; break;\n"
        "    case 1: r = x * y; break;\n"
        "    case 2: r = x >> y; break;\n"
        "    case 3: r = x << y; break;\n"
        "    case 4: r = int(ux >> uy); break;\n"
        "    case 5: r = int(ux / uy); break;\n"
        "    case 6: r = int(ux % uy); break;\n"
        "    case 7: r = x / y; break;\n"
        "    case 8: r = x % y; break;\n"
        "    case 9: r = ~x; break;\n"
        "    case 10: r = (x & y) ^ (x | 0x100); break;\n"
        "    case 11: r = int(f[i]); break;\n"
        "    case 12: r = int(uint(f[i])); break;\n"
        "    case 13: r = int(ux - uy); break;\n"
        "    case 14: for (int k = 0; k < x; k++) { if (k == y) break; if ((k & 1) == 0) continue; r += k; } break;\n"
        "    }\n"
        "    o = ivec4(r, 0, 0, 0);\n"
        "}\n";
    static const struct { int fn; int32_t x, y; float f; int32_t want; const char *what; } cases[] = {
        { 0, INT32_MAX, 1, 0, INT32_MIN, "INT_MAX + 1" },
        { 1, 65536, 65536, 0, 0, "65536 * 65536" },
        { 1, 0x10001, 0x10001, 0, 0x20001, "0x10001 * 0x10001" },
        { 1, -3, 0x40000001, 0, 0x3FFFFFFD, "-3 * 0x40000001" },
        { 2, -16, 2, 0, -4, "-16 >> 2" },
        { 2, -1, 31, 0, -1, "-1 >> 31" },
        { 2, INT32_MIN, 4, 0, (int32_t)0xF8000000, "INT_MIN >> 4" },
        { 3, 1, 31, 0, INT32_MIN, "1 << 31" },
        { 4, INT32_MIN, 31, 0, 1, "0x80000000u >> 31" },
        { 5, -1, 3, 0, 0x55555555, "0xFFFFFFFFu / 3u" },
        { 6, -1, 7, 0, 3, "0xFFFFFFFFu % 7u" },
        { 7, 7, 2, 0, 3, "7 / 2" },
        { 8, 100, 7, 0, 2, "100 % 7" },
        { 9, 5, 0, 0, -6, "~5" },
        { 10, -1, 0xF0, 0, 0xF0 ^ -1, "(-1 & 0xF0) ^ (-1 | 0x100)" },
        { 11, 0, 0, -2.7f, -2, "int(-2.7)" },
        { 11, 0, 0, 2.9f, 2, "int(2.9)" },
        { 12, 0, 0, 3.9f, 3, "uint(3.9)" },
        { 13, 0, 1, 0, -1, "0u - 1u" },
        { 14, 10, 7, 0, 1 + 3 + 5, "loop with continue and break" },
    };
    GLuint prog = build(SMOOTH_VS, fs);
    MGLTestTarget t;
    Verts s = { .n = 0 };
    Mesh m;

    if (!prog || !mgl_target_create(&t, 16, 1, GL_RGBA32I, 0))
        return;

    fullQuad(&s, 0, 1, 0, 0, 0, 1);
    meshCreate(&m, &s);
    mgl_target_bind(&t);
    glUseProgram(prog);

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
    {
        GLint A[16] = { 0 }, B[16] = { 0 }, px[4] = { 0 };
        GLfloat F[16] = { 0 };

        A[0] = cases[i].x;
        B[0] = cases[i].y;
        F[0] = cases[i].f;
        glUniform1i(glGetUniformLocation(prog, "fn"), cases[i].fn);
        glUniform1iv(glGetUniformLocation(prog, "a"), 16, A);
        glUniform1iv(glGetUniformLocation(prog, "b"), 16, B);
        glUniform1fv(glGetUniformLocation(prog, "f"), 16, F);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, px);
        CHECK_MSG(px[0] == cases[i].want, "%s = %d (0x%x), want %d (0x%x)", cases[i].what, px[0],
                  (unsigned)px[0], cases[i].want, (unsigned)cases[i].want);
    }

    glUseProgram(0);
    meshDestroy(&m);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}
