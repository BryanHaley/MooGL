/*
 * test_core_basics.c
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
 * Core GL 4.5 basics drawn end to end: shader stages, buffers, uniform and
 * storage blocks, textures, images, atomics and program objects.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stddef.h>

#include "mgl_test.h"
#include "harness.h"

static GLuint compileShader(GLenum type, const char *src, char *log, int log_size)
{
    GLuint sh = glCreateShader(type);
    GLint ok = 0;

    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);

    if (!ok)
    {
        if (log && log_size)
            glGetShaderInfoLog(sh, log_size, NULL, log);

        glDeleteShader(sh);
        return 0;
    }

    return sh;
}

// Any source may be NULL; 0 means a stage failed to compile or link.
static GLuint linkStages(const char *vs, const char *tcs, const char *tes, const char *gs,
                         const char *fs, char *log, int log_size)
{
    const char *src[5] = { vs, tcs, tes, gs, fs };
    static const GLenum type[5] = { GL_VERTEX_SHADER, GL_TESS_CONTROL_SHADER,
                                    GL_TESS_EVALUATION_SHADER, GL_GEOMETRY_SHADER,
                                    GL_FRAGMENT_SHADER };
    GLuint prog = glCreateProgram(), sh[5] = { 0 };
    GLint ok = 0;

    if (log && log_size)
        log[0] = 0;

    for (int i = 0; i < 5; i++)
    {
        if (!src[i])
            continue;

        sh[i] = compileShader(type[i], src[i], log, log_size);

        if (!sh[i])
        {
            for (int j = 0; j < i; j++)
                if (sh[j]) glDeleteShader(sh[j]);

            glDeleteProgram(prog);
            return 0;
        }

        glAttachShader(prog, sh[i]);
    }

    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);

    if (!ok && log && log_size)
        glGetProgramInfoLog(prog, log_size, NULL, log);

    for (int i = 0; i < 5; i++)
        if (sh[i]) glDeleteShader(sh[i]);

    if (!ok)
    {
        glDeleteProgram(prog);
        return 0;
    }

    return prog;
}

static int byteOf(float v)
{
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;

    return (int)lrintf(v * 255.0f);
}

// Checks one pixel against a float colour, +-3 of 255.
static void checkPixel(const unsigned char *px, const MGLTestTarget *t, int x, int y,
                       float r, float g, float b, float a, const char *what)
{
    unsigned char c[4];
    int want[4] = { byteOf(r), byteOf(g), byteOf(b), byteOf(a) };
    int ok = 1;

    mgl_pixel_at(px, t, x, y, c);

    for (int i = 0; i < 4; i++)
        if (abs((int)c[i] - want[i]) > 3)
            ok = 0;

    CHECK_MSG(ok, "%s: pixel (%d,%d) is %d,%d,%d,%d, want %d,%d,%d,%d", what, x, y,
              c[0], c[1], c[2], c[3], want[0], want[1], want[2], want[3]);
}

static const char *FS_WHITE =
    "#version 450 core\n"
    "out vec4 color;\n"
    "void main(void) { color = vec4(1.0); }\n";

// Four vertices from gl_VertexID covering the viewport as a strip.
static const char *VS_STRIP =
    "#version 450 core\n"
    "void main(void) {\n"
    "    const vec2 p[4] = vec2[4](vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0), vec2(1.0, 1.0));\n"
    "    gl_Position = vec4(p[gl_VertexID], 0.0, 1.0);\n"
    "}\n";

/* ---------- a point drawn with glPointSize ---------- */

// glClearBufferfv colour, then one 40-pixel point at the centre
GPU_TEST(core_basics, point_size_covers_a_square_of_that_many_pixels)
{
    static const char *vs =
        "#version 450 core\n"
        "void main(void) { gl_Position = vec4(0.0, 0.0, 0.5, 1.0); }\n";
    static const GLfloat clear[4] = { 0.2f, 0.4f, 0.6f, 1.0f };
    MGLTestTarget t;
    GLuint prog, vao;
    unsigned char *px;
    int covered = 0;
    char log[1024];

    prog = linkStages(vs, NULL, NULL, NULL, FS_WHITE, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    if (!mgl_target_create(&t, 64, 64, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    mgl_target_bind(&t);
    glCreateVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(prog);
    glClearBufferfv(GL_COLOR, 0, clear);
    glPointSize(40.0f);
    glDrawArrays(GL_POINTS, 0, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // the point spans window x and y from 32 - 20 to 32 + 20
    px = mgl_read_rgba8(&t);

    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
        {
            unsigned char c[4];

            mgl_pixel_at(px, &t, x, y, c);
            if (c[0] == 255 && c[1] == 255 && c[2] == 255)
                covered++;
        }

    CHECK_EQ_INT(covered, 40 * 40);
    checkPixel(px, &t, 12, 12, 1, 1, 1, 1, "inside corner");
    checkPixel(px, &t, 51, 51, 1, 1, 1, 1, "inside corner");
    checkPixel(px, &t, 11, 32, 0.2f, 0.4f, 0.6f, 1, "left of the point");
    checkPixel(px, &t, 32, 52, 0.2f, 0.4f, 0.6f, 1, "above the point");
    free(px);

    glPointSize(1.0f);
    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

/* ---------- a triangle with no vertex buffers ---------- */

// positions from a constant array by gl_VertexID, moved by glVertexAttrib4fv on a disabled attribute
GPU_TEST(core_basics, attributeless_triangle_moves_by_a_constant_attribute)
{
    static const char *vs =
        "#version 450 core\n"
        "layout (location = 0) in vec4 offset;\n"
        "void main(void) {\n"
        "    const vec4 vertices[3] = vec4[3](vec4(0.25, -0.25, 0.5, 1.0),\n"
        "                                     vec4(-0.25, -0.25, 0.5, 1.0),\n"
        "                                     vec4(0.25, 0.25, 0.5, 1.0));\n"
        "    gl_Position = vertices[gl_VertexID] + offset;\n"
        "}\n";
    static const GLfloat bg[4] = { 0.0f, 0.2f, 0.0f, 1.0f };
    static const GLfloat none[4] = { 0, 0, 0, 0 };
    static const GLfloat moved[4] = { -0.5f, 0.5f, 0, 0 };
    MGLTestTarget t;
    GLuint prog, vao;
    unsigned char *px;
    char log[1024];

    prog = linkStages(vs, NULL, NULL, NULL, FS_WHITE, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    if (!mgl_target_create(&t, 64, 64, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    mgl_target_bind(&t);
    glCreateVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(prog);

    // the triangle covers window x 24..40, y 24..40, below its x = y diagonal
    glClearBufferfv(GL_COLOR, 0, bg);
    glVertexAttrib4fv(0, none);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 37, 27, 1, 1, 1, 1, "triangle in place");
    checkPixel(px, &t, 27, 37, 0, 0.2f, 0, 1, "above its diagonal");
    checkPixel(px, &t, 21, 43, 0, 0.2f, 0, 1, "where the moved one goes");
    free(px);

    // offset (-0.5, 0.5) is 16 pixels left and up
    glClearBufferfv(GL_COLOR, 0, bg);
    glVertexAttrib4fv(0, moved);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 37 - 16, 27 + 16, 1, 1, 1, 1, "moved triangle");
    checkPixel(px, &t, 37, 27, 0, 0.2f, 0, 1, "old place");
    free(px);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

/* ---------- stage interface ---------- */

// Barycentric weights of window point (x, y) in triangle a, b, c.
static void barycentric(const float a[2], const float b[2], const float c[2],
                        float x, float y, float w[3])
{
    float d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);

    w[0] = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / d;
    w[1] = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / d;
    w[2] = 1.0f - w[0] - w[1];
}

// block VS_OUT matched by its block name (instances vs_out and fs_in), per-vertex colours interpolated
GPU_TEST(core_basics, interface_block_matches_by_name_and_interpolates)
{
    static const char *vs =
        "#version 450 core\n"
        "out VS_OUT { vec4 color; } vs_out;\n"
        "void main(void) {\n"
        "    const vec4 vertices[3] = vec4[3](vec4(0.25, -0.25, 0.5, 1.0),\n"
        "                                     vec4(-0.25, -0.25, 0.5, 1.0),\n"
        "                                     vec4(0.25, 0.25, 0.5, 1.0));\n"
        "    const vec4 colors[3] = vec4[3](vec4(1.0, 0.0, 0.0, 1.0),\n"
        "                                   vec4(0.0, 1.0, 0.0, 1.0),\n"
        "                                   vec4(0.0, 0.0, 1.0, 1.0));\n"
        "    gl_Position = vertices[gl_VertexID];\n"
        "    vs_out.color = colors[gl_VertexID];\n"
        "}\n";
    static const char *fs =
        "#version 450 core\n"
        "in VS_OUT { vec4 color; } fs_in;\n"
        "out vec4 color;\n"
        "void main(void) { color = fs_in.color; }\n";
    // the vertices in window coordinates of a 64x64 viewport
    static const float a[2] = { 40, 24 }, b[2] = { 24, 24 }, c[2] = { 40, 40 };
    static const int probe[3][2] = { { 36, 28 }, { 38, 25 }, { 30, 26 } };
    MGLTestTarget t;
    GLuint prog, vao;
    unsigned char *px;
    char log[1024];

    prog = linkStages(vs, NULL, NULL, NULL, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    if (!mgl_target_create(&t, 64, 64, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    mgl_target_bind(&t);
    glCreateVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);

    for (int i = 0; i < 3; i++)
    {
        float w[3];

        barycentric(a, b, c, probe[i][0] + 0.5f, probe[i][1] + 0.5f, w);
        checkPixel(px, &t, probe[i][0], probe[i][1], w[0], w[1], w[2], 1, "interpolated colour");
    }

    checkPixel(px, &t, 10, 10, 0, 0, 0, 1, "outside");
    free(px);

    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

// colour computed from gl_FragCoord
GPU_TEST(core_basics, colour_from_frag_coord_follows_the_pixel_centre)
{
    static const char *fs =
        "#version 450 core\n"
        "out vec4 color;\n"
        "void main(void) {\n"
        "    color = vec4(sin(gl_FragCoord.x * 0.25) * 0.5 + 0.5,\n"
        "                 cos(gl_FragCoord.y * 0.25) * 0.5 + 0.5,\n"
        "                 sin(gl_FragCoord.x * 0.15) * cos(gl_FragCoord.y * 0.15),\n"
        "                 1.0);\n"
        "}\n";
    static const int probe[5][2] = { { 0, 0 }, { 5, 9 }, { 17, 3 }, { 30, 22 }, { 12, 31 } };
    MGLTestTarget t;
    GLuint prog, vao;
    unsigned char *px;
    char log[1024];

    prog = linkStages(VS_STRIP, NULL, NULL, NULL, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    if (!mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    mgl_target_bind(&t);
    glCreateVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);

    for (int i = 0; i < 5; i++)
    {
        float x = probe[i][0] + 0.5f, y = probe[i][1] + 0.5f;

        checkPixel(px, &t, probe[i][0], probe[i][1],
                   sinf(x * 0.25f) * 0.5f + 0.5f, cosf(y * 0.25f) * 0.5f + 0.5f,
                   sinf(x * 0.15f) * cosf(y * 0.15f), 1, "gl_FragCoord colour");
    }

    free(px);

    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

/* ---------- tessellation and geometry ---------- */

// level-5 triangle patch, then a geometry shader turning each triangle into 3 points
REAL_GPU_TEST(core_basics, tessellated_triangle_becomes_points_in_the_geometry_stage)
{
    static const char *vs =
        "#version 450 core\n"
        "void main(void) {\n"
        "    const vec4 vertices[3] = vec4[3](vec4(0.25, -0.25, 0.5, 1.0),\n"
        "                                     vec4(-0.25, -0.25, 0.5, 1.0),\n"
        "                                     vec4(0.25, 0.25, 0.5, 1.0));\n"
        "    gl_Position = vertices[gl_VertexID];\n"
        "}\n";
    static const char *tcs =
        "#version 450 core\n"
        "layout (vertices = 3) out;\n"
        "void main(void) {\n"
        "    if (gl_InvocationID == 0) {\n"
        "        gl_TessLevelInner[0] = 5.0;\n"
        "        gl_TessLevelOuter[0] = 5.0;\n"
        "        gl_TessLevelOuter[1] = 5.0;\n"
        "        gl_TessLevelOuter[2] = 5.0;\n"
        "    }\n"
        "    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
        "}\n";
    static const char *tes =
        "#version 450 core\n"
        "layout (triangles, equal_spacing, cw) in;\n"
        "void main(void) {\n"
        "    gl_Position = gl_TessCoord.x * gl_in[0].gl_Position +\n"
        "                  gl_TessCoord.y * gl_in[1].gl_Position +\n"
        "                  gl_TessCoord.z * gl_in[2].gl_Position;\n"
        "}\n";
    static const char *gs =
        "#version 450 core\n"
        "layout (triangles) in;\n"
        "layout (points, max_vertices = 3) out;\n"
        "void main(void) {\n"
        "    for (int i = 0; i < gl_in.length(); i++) {\n"
        "        gl_Position = gl_in[i].gl_Position;\n"
        "        EmitVertex();\n"
        "    }\n"
        "}\n";
    MGLTestTarget t;
    GLuint prog, vao, q;
    GLuint generated = 0;
    char log[1024];

    prog = linkStages(vs, tcs, tes, gs, FS_WHITE, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    if (!mgl_target_create(&t, 64, 64, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    mgl_target_bind(&t);
    glCreateVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(prog);
    glPatchParameteri(GL_PATCH_VERTICES, 3);
    glCreateQueries(GL_PRIMITIVES_GENERATED, 1, &q);

    glBeginQuery(GL_PRIMITIVES_GENERATED, q);
    glDrawArrays(GL_PATCHES, 0, 3);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &generated);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // Rings of 5, 3 and 1 segments per edge: 3*(5+3) + 3*(3+1) + 1 = 37 triangles.
    CHECK_EQ_UINT(generated, 37 * 3);

    glUseProgram(0);
    glDeleteQueries(1, &q);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

/* ---------- vertex buffers ---------- */

// the same quads fed from two separate buffers and from one interleaved buffer
REAL_GPU_TEST(core_basics, separate_and_interleaved_attributes_draw_the_same)
{
    static const char *vs =
        "#version 450 core\n"
        "layout (location = 0) in vec3 position;\n"
        "layout (location = 1) in vec3 color;\n"
        "out vec3 vs_color;\n"
        "void main(void) { gl_Position = vec4(position, 1.0); vs_color = color; }\n";
    static const char *fs =
        "#version 450 core\n"
        "in vec3 vs_color;\n"
        "out vec4 color;\n"
        "void main(void) { color = vec4(vs_color, 1.0); }\n";
    // left half of the viewport
    static const GLfloat positions[6][3] = {
        { -1, -1, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { -1, -1, 0 }, { 0, 1, 0 }, { -1, 1, 0 },
    };
    static const GLfloat colors[6][3] = {
        { 1, 0.5f, 0 }, { 1, 0.5f, 0 }, { 1, 0.5f, 0 }, { 1, 0.5f, 0 }, { 1, 0.5f, 0 }, { 1, 0.5f, 0 },
    };
    typedef struct { float x, y, z, r, g, b; } vertex;
    // right half of the viewport
    static const vertex inter[6] = {
        { 0, -1, 0, 0, 0.25f, 1 }, { 1, -1, 0, 0, 0.25f, 1 }, { 1, 1, 0, 0, 0.25f, 1 },
        { 0, -1, 0, 0, 0.25f, 1 }, { 1, 1, 0, 0, 0.25f, 1 }, { 0, 1, 0, 0, 0.25f, 1 },
    };
    MGLTestTarget t;
    GLuint prog, vao[2], buf[3];
    void *ptr;
    unsigned char *px;
    char log[1024];

    prog = linkStages(vs, NULL, NULL, NULL, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    if (!mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    glCreateVertexArrays(2, vao);
    glCreateBuffers(3, buf);

    // separate: one buffer per attribute, each on its own binding
    glNamedBufferStorage(buf[0], sizeof positions, positions, 0);
    glVertexArrayVertexBuffer(vao[0], 0, buf[0], 0, 3 * sizeof(GLfloat));
    glVertexArrayAttribFormat(vao[0], 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(vao[0], 0, 0);
    glEnableVertexArrayAttrib(vao[0], 0);
    glNamedBufferStorage(buf[1], sizeof colors, colors, 0);
    glVertexArrayVertexBuffer(vao[0], 1, buf[1], 0, 3 * sizeof(GLfloat));
    glVertexArrayAttribFormat(vao[0], 1, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(vao[0], 1, 1);
    glEnableVertexArrayAttrib(vao[0], 1);

    // interleaved: one buffer, filled half by a mapping and half by a sub-data upload
    glNamedBufferStorage(buf[2], sizeof inter, NULL, GL_DYNAMIC_STORAGE_BIT | GL_MAP_WRITE_BIT);
    ptr = glMapNamedBuffer(buf[2], GL_WRITE_ONLY);
    CHECK(ptr != NULL);
    if (ptr) memcpy(ptr, inter, 3 * sizeof(vertex));
    CHECK(glUnmapNamedBuffer(buf[2]) == GL_TRUE);
    glNamedBufferSubData(buf[2], 3 * sizeof(vertex), 3 * sizeof(vertex), &inter[3]);
    glVertexArrayAttribBinding(vao[1], 0, 0);
    glVertexArrayAttribFormat(vao[1], 0, 3, GL_FLOAT, GL_FALSE, offsetof(vertex, x));
    glEnableVertexArrayAttrib(vao[1], 0);
    glVertexArrayAttribBinding(vao[1], 1, 0);
    glVertexArrayAttribFormat(vao[1], 1, 3, GL_FLOAT, GL_FALSE, offsetof(vertex, r));
    glEnableVertexArrayAttrib(vao[1], 1);
    glVertexArrayVertexBuffer(vao[1], 0, buf[2], 0, sizeof(vertex));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glBindVertexArray(vao[0]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(vao[1]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 4, 4, 1, 0.5f, 0, 1, "separate attributes");
    checkPixel(px, &t, 12, 27, 1, 0.5f, 0, 1, "separate attributes");
    checkPixel(px, &t, 20, 4, 0, 0.25f, 1, 1, "interleaved attributes");
    checkPixel(px, &t, 27, 27, 0, 0.25f, 1, 1, "interleaved attributes");
    free(px);

    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(2, vao);
    glDeleteBuffers(3, buf);
    mgl_target_destroy(&t);
}

/* ---------- uniform blocks ---------- */

// std140 offsets and strides as queried, offset qualifiers, binding qualifier, and the values reaching the shader
GPU_TEST(core_basics, std140_block_offsets_match_the_rules_and_reach_the_shader)
{
    static const char *fs =
        "#version 450 core\n"
        "layout (std140, binding = 2) uniform TransformBlock {\n"
        "    float scale;\n"
        "    vec3 translation;\n"
        "    float rotation[3];\n"
        "    mat4 projection_matrix;\n"
        "} transform;\n"
        "layout (std140, binding = 3) uniform ManuallyLaidOutBlock {\n"
        "    layout (offset = 8) vec2 bar;\n"
        "    layout (offset = 32) vec4 foo;\n"
        "    layout (offset = 48) vec3 baz;\n"
        "} myBlock;\n"
        "out vec4 color;\n"
        "void main(void) {\n"
        "    color = vec4(transform.scale / 4.0 + myBlock.foo.x,\n"
        "                 transform.translation.y / 4.0 + myBlock.bar.y,\n"
        "                 transform.rotation[2] / 100.0 + myBlock.baz.z,\n"
        "                 transform.projection_matrix[1][2] / 10.0);\n"
        "}\n";
    static const GLchar *names[7] = {
        "TransformBlock.scale", "TransformBlock.translation", "TransformBlock.rotation",
        "TransformBlock.projection_matrix", "ManuallyLaidOutBlock.bar",
        "ManuallyLaidOutBlock.foo", "ManuallyLaidOutBlock.baz",
    };
    // std140: vec3 aligns to 16, float[] elements to 16, mat4 columns are vec4s
    static const GLint want_offset[7] = { 0, 16, 32, 80, 8, 32, 48 };
    static const GLfloat rotations[3] = { 30.0f, 40.0f, 60.0f };
    static const GLfloat matrix[16] = { 1, 2, 3, 4, 9, 8, 7, 6, 2, 4, 6, 8, 1, 3, 5, 7 };
    GLuint idx[7], vao, vbo = 0, ubo[2], prog;
    GLint off[7], astride[7], mstride[7], binding = -1;
    unsigned char block[144], manual[64];
    MGLTestTarget t;
    unsigned char *px;
    char log[1024];

    prog = linkStages("#version 450 core\n"
                      "layout (location = 0) in vec2 p;\n"
                      "void main(void) { gl_Position = vec4(p, 0.0, 1.0); }\n",
                      NULL, NULL, NULL, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    glGetUniformIndices(prog, 7, names, idx);
    for (int i = 0; i < 7; i++)
        CHECK_MSG(idx[i] != GL_INVALID_INDEX, "%s has no index", names[i]);

    if (idx[0] == GL_INVALID_INDEX || idx[1] == GL_INVALID_INDEX || idx[2] == GL_INVALID_INDEX ||
        idx[3] == GL_INVALID_INDEX || idx[4] == GL_INVALID_INDEX || idx[5] == GL_INVALID_INDEX ||
        idx[6] == GL_INVALID_INDEX)
    {
        glDeleteProgram(prog);
        return;
    }

    glGetActiveUniformsiv(prog, 7, idx, GL_UNIFORM_OFFSET, off);
    glGetActiveUniformsiv(prog, 7, idx, GL_UNIFORM_ARRAY_STRIDE, astride);
    glGetActiveUniformsiv(prog, 7, idx, GL_UNIFORM_MATRIX_STRIDE, mstride);

    for (int i = 0; i < 7; i++)
        CHECK_MSG(off[i] == want_offset[i], "%s at offset %d, want %d", names[i], off[i], want_offset[i]);

    CHECK_EQ_INT(astride[2], 16);
    CHECK_EQ_INT(mstride[3], 16);
    CHECK_EQ_INT(astride[0], 0);
    CHECK_EQ_INT(mstride[0], 0);

    glGetActiveUniformBlockiv(prog, glGetUniformBlockIndex(prog, "TransformBlock"),
                              GL_UNIFORM_BLOCK_BINDING, &binding);
    CHECK_EQ_INT(binding, 2);

    // fill at the std140 offsets, not the queried ones
    memset(block, 0, sizeof block);
    *(float *)(block + 0) = 3.0f;
    ((float *)(block + 16))[0] = 1.0f;
    ((float *)(block + 16))[1] = 2.0f;
    ((float *)(block + 16))[2] = 3.0f;
    for (int n = 0; n < 3; n++)
        *(float *)(block + 32 + 16 * n) = rotations[n];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            *(float *)(block + 80 + 16 * i + 4 * j) = matrix[i * 4 + j];

    memset(manual, 0, sizeof manual);
    ((float *)(manual + 8))[1] = 0.2f;
    ((float *)(manual + 32))[0] = 0.1f;
    ((float *)(manual + 48))[2] = 0.3f;

    glCreateBuffers(2, ubo);
    glNamedBufferStorage(ubo[0], sizeof block, block, 0);
    glNamedBufferStorage(ubo[1], sizeof manual, manual, 0);
    glBindBufferBase(GL_UNIFORM_BUFFER, 2, ubo[0]);
    glBindBufferBase(GL_UNIFORM_BUFFER, 3, ubo[1]);

    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        glDeleteProgram(prog);
        glDeleteBuffers(2, ubo);
        SKIP("no target");
    }

    mgl_target_bind(&t);
    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // scale 3/4 + 0.1, translation.y 2/4 + 0.2, rotation[2] 60/100 + 0.3, column 1 row 2 is 7/10
    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 8, 8, 0.85f, 0.7f, 0.9f, 0.7f, "values from the blocks");
    free(px);

    glBindBufferBase(GL_UNIFORM_BUFFER, 2, 0);
    glBindBufferBase(GL_UNIFORM_BUFFER, 3, 0);
    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteBuffers(2, ubo);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

/* ---------- transforms and depth ---------- */

// a cube drawn back face last: with the depth test the near face still shows
GPU_TEST(core_basics, perspective_cube_shows_its_near_face_with_depth_test)
{
    static const char *vs =
        "#version 450 core\n"
        "in vec4 position;\n"
        "out VS_OUT { vec4 color; } vs_out;\n"
        "uniform mat4 mv_matrix;\n"
        "uniform mat4 proj_matrix;\n"
        "void main(void) {\n"
        "    gl_Position = proj_matrix * mv_matrix * position;\n"
        "    vs_out.color = position * 2.0 + vec4(0.5, 0.5, 0.5, 0.0);\n"
        "}\n";
    static const char *fs =
        "#version 450 core\n"
        "out vec4 color;\n"
        "in VS_OUT { vec4 color; } fs_in;\n"
        "void main(void) { color = fs_in.color; }\n";
    static const GLfloat green[4] = { 0.0f, 0.25f, 0.0f, 1.0f };
    const float s = 0.25f, n = 0.1f, fa = 1000.0f;
    const float f = 1.0f / tanf(25.0f * 3.14159265f / 180.0f);
    // +z face first, -z face last, the four sides between
    const GLfloat face[6][4][3] = {
        { { -s, -s, s }, { s, -s, s }, { s, s, s }, { -s, s, s } },
        { { s, -s, -s }, { s, s, -s }, { s, s, s }, { s, -s, s } },
        { { -s, -s, -s }, { -s, -s, s }, { -s, s, s }, { -s, s, -s } },
        { { -s, s, -s }, { -s, s, s }, { s, s, s }, { s, s, -s } },
        { { -s, -s, -s }, { s, -s, -s }, { s, -s, s }, { -s, -s, s } },
        { { -s, -s, -s }, { -s, s, -s }, { s, s, -s }, { s, -s, -s } },
    };
    const GLfloat mv[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -4, 1 };
    const GLfloat proj[16] = { f, 0, 0, 0, 0, f, 0, 0, 0, 0, (n + fa) / (n - fa), -1,
                               0, 0, 2 * n * fa / (n - fa), 0 };
    static const int probe[3][2] = { { 31, 31 }, { 30, 33 }, { 33, 29 } };
    GLfloat verts[36][3];
    GLuint prog, vao, buf;
    GLint loc;
    MGLTestTarget t;
    unsigned char *px;
    char log[1024];

    for (int i = 0, k = 0; i < 6; i++)
    {
        static const int tri[6] = { 0, 1, 2, 0, 2, 3 };

        for (int j = 0; j < 6; j++, k++)
            memcpy(verts[k], face[i][tri[j]], sizeof verts[k]);
    }

    prog = linkStages(vs, NULL, NULL, NULL, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    if (!mgl_target_create(&t, 64, 64, GL_RGBA8, 1)) { glDeleteProgram(prog); SKIP("no target"); }

    loc = glGetAttribLocation(prog, "position");
    CHECK(loc >= 0);

    glCreateVertexArrays(1, &vao);
    glCreateBuffers(1, &buf);
    glNamedBufferStorage(buf, sizeof verts, verts, 0);
    glVertexArrayVertexBuffer(vao, 0, buf, 0, 3 * sizeof(GLfloat));
    glVertexArrayAttribFormat(vao, (GLuint)loc, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(vao, (GLuint)loc, 0);
    glEnableVertexArrayAttrib(vao, (GLuint)loc);

    mgl_target_bind(&t);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glClearBufferfv(GL_COLOR, 0, green);
    glClearBufferfi(GL_DEPTH_STENCIL, 0, 1.0f, 0);
    glUseProgram(prog);
    glUniformMatrix4fv(glGetUniformLocation(prog, "mv_matrix"), 1, GL_FALSE, mv);
    glUniformMatrix4fv(glGetUniformLocation(prog, "proj_matrix"), 1, GL_FALSE, proj);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // the near face is the plane z = 0.25 at eye depth 3.75, blue 2 * 0.25 + 0.5 = 1
    px = mgl_read_rgba8(&t);

    for (int i = 0; i < 3; i++)
    {
        float x = ((probe[i][0] + 0.5f) / 32.0f - 1.0f) * 3.75f / f;
        float y = ((probe[i][1] + 0.5f) / 32.0f - 1.0f) * 3.75f / f;

        checkPixel(px, &t, probe[i][0], probe[i][1], 2 * x + 0.5f, 2 * y + 0.5f, 1, 1, "near face");
    }

    checkPixel(px, &t, 2, 2, 0, 0.25f, 0, 1, "background");
    free(px);

    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &buf);
    mgl_target_destroy(&t);
}

/* ---------- atomic counters ---------- */

// a fragment counter counts a 16x8 rectangle, then the counter buffer is read as a uniform block
GPU_TEST(core_basics, atomic_counter_counts_covered_pixels_and_feeds_a_uniform_block)
{
    static const char *vs =
        "#version 450 core\n"
        "layout (location = 0) in vec2 p;\n"
        "uniform vec2 scale;\n"
        "void main(void) { gl_Position = vec4(p * scale, 0.0, 1.0); }\n";
    static const char *fs_count =
        "#version 450 core\n"
        "layout (binding = 0, offset = 0) uniform atomic_uint area;\n"
        "void main(void) { atomicCounterIncrement(area); }\n";
    static const char *fs_use =
        "#version 450 core\n"
        "layout (binding = 0) uniform area_block { uint counter_value; };\n"
        "out vec4 color;\n"
        "uniform float max_area;\n"
        "void main(void) {\n"
        "    float brightness = clamp(float(counter_value) / max_area, 0.0, 1.0);\n"
        "    color = vec4(brightness, brightness, brightness, 1.0);\n"
        "}\n";
    const GLuint zero = 0;
    GLuint count_prog, use_prog, vao, vbo = 0, buf, got = 0;
    MGLTestTarget t;
    unsigned char *px;
    char log[1024];

    count_prog = linkStages(vs, NULL, NULL, NULL, fs_count, log, sizeof log);
    CHECK_MSG(count_prog != 0, "counting program did not link: %s", log);
    use_prog = linkStages(vs, NULL, NULL, NULL, fs_use, log, sizeof log);
    CHECK_MSG(use_prog != 0, "uniform block program did not link: %s", log);

    if (!count_prog || !use_prog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0))
    {
        glDeleteProgram(count_prog);
        glDeleteProgram(use_prog);
        return;
    }

    glCreateBuffers(1, &buf);
    glNamedBufferStorage(buf, 16 * sizeof(GLuint), NULL, GL_DYNAMIC_STORAGE_BIT);
    glClearNamedBufferSubData(buf, GL_R32UI, 0, sizeof(GLuint), GL_RED_INTEGER, GL_UNSIGNED_INT, &zero);
    glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 0, buf);

    mgl_target_bind(&t);
    vao = mgl_fullscreen_quad(&vbo);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    // x from -0.5 to 0.5 and y from -0.25 to 0.25 of a 32x32 viewport: 16 by 8 pixels
    glUseProgram(count_prog);
    glUniform2f(glGetUniformLocation(count_prog, "scale"), 0.5f, 0.25f);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glMemoryBarrier(GL_UNIFORM_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, buf);
    glUseProgram(use_prog);
    glUniform2f(glGetUniformLocation(use_prog, "scale"), 1.0f, 1.0f);
    glUniform1f(glGetUniformLocation(use_prog, "max_area"), 256.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedBufferSubData(buf, 0, sizeof got, &got);
    CHECK_EQ_UINT(got, 16 * 8);

    // 128 / 256
    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 3, 3, 0.5f, 0.5f, 0.5f, 1, "brightness from the counter");
    free(px);

    glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 0, 0);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, 0);
    glUseProgram(0);
    glDeleteProgram(count_prog);
    glDeleteProgram(use_prog);
    glDeleteBuffers(1, &buf);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

/* ---------- textures ---------- */

// float texture from glTextureStorage2D and glTextureSubImage2D, read by texelFetch and by a scaled repeating texture()
GPU_TEST(core_basics, float_texture_reads_by_texel_fetch_and_repeating_coordinates)
{
    static const char *vs =
        "#version 450 core\n"
        "layout (location = 0) in vec2 p;\n"
        "out VS_OUT { vec2 tc; } vs_out;\n"
        "void main(void) { gl_Position = vec4(p, 0.0, 1.0); vs_out.tc = p * 0.5 + 0.5; }\n";
    static const char *fs_fetch =
        "#version 450 core\n"
        "uniform sampler2D s;\n"
        "out vec4 color;\n"
        "void main(void) { color = texelFetch(s, ivec2(gl_FragCoord.xy), 0); }\n";
    static const char *fs_repeat =
        "#version 450 core\n"
        "layout (binding = 0) uniform sampler2D tex_object;\n"
        "in VS_OUT { vec2 tc; } fs_in;\n"
        "out vec4 color;\n"
        "void main(void) { color = texture(tex_object, fs_in.tc * vec2(3.0, 1.0)); }\n";
    float data[8 * 8 * 4];
    GLuint fetch_prog, repeat_prog, tex, vao, vbo = 0;
    MGLTestTarget t;
    unsigned char *px;
    char log[1024];

    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++)
        {
            float *d = &data[(y * 8 + x) * 4];

            d[0] = x / 7.0f;
            d[1] = y / 7.0f;
            d[2] = 0.25f;
            d[3] = 1.0f;
        }

    fetch_prog = linkStages(vs, NULL, NULL, NULL, fs_fetch, log, sizeof log);
    CHECK_MSG(fetch_prog != 0, "texelFetch program did not link: %s", log);
    repeat_prog = linkStages(vs, NULL, NULL, NULL, fs_repeat, log, sizeof log);
    CHECK_MSG(repeat_prog != 0, "texture() program did not link: %s", log);

    if (!fetch_prog || !repeat_prog || !mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
    {
        glDeleteProgram(fetch_prog);
        glDeleteProgram(repeat_prog);
        return;
    }

    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_RGBA32F, 8, 8);
    glTextureSubImage2D(tex, 0, 0, 0, 8, 8, GL_RGBA, GL_FLOAT, data);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTextureUnit(0, tex);

    mgl_target_bind(&t);
    vao = mgl_fullscreen_quad(&vbo);

    glUseProgram(fetch_prog);
    glUniform1i(glGetUniformLocation(fetch_prog, "s"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    px = mgl_read_rgba8(&t);

    for (int y = 0; y < 8; y += 3)
        for (int x = 0; x < 8; x += 2)
            checkPixel(px, &t, x, y, x / 7.0f, y / 7.0f, 0.25f, 1, "texelFetch");

    free(px);

    // s = (x + 0.5) / 8 * 3 wraps, so texel column is floor((x + 0.5) * 3) mod 8
    glUseProgram(repeat_prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    px = mgl_read_rgba8(&t);

    for (int y = 1; y < 8; y += 3)
        for (int x = 0; x < 8; x++)
        {
            int col = (int)floorf((x + 0.5f) * 3.0f) % 8;

            checkPixel(px, &t, x, y, col / 7.0f, y / 7.0f, 0.25f, 1, "repeating texture()");
        }

    free(px);

    glUseProgram(0);
    glBindTextureUnit(0, 0);
    glDeleteProgram(fetch_prog);
    glDeleteProgram(repeat_prog);
    glDeleteTextures(1, &tex);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

// array texture layer picked per draw by an integer constant attribute, quads placed from a uniform block
REAL_GPU_TEST(core_basics, array_texture_layer_follows_a_constant_integer_attribute)
{
    static const char *vs =
        "#version 450 core\n"
        "layout (location = 0) in int alien_index;\n"
        "out VS_OUT { flat int alien; vec2 tc; } vs_out;\n"
        "struct droplet_t { float x_offset; float y_offset; float orientation; float unused; };\n"
        "layout (std140, binding = 0) uniform droplets { droplet_t droplet[4]; };\n"
        "void main(void) {\n"
        "    const vec2 position[4] = vec2[4](vec2(-0.5, -0.5), vec2(0.5, -0.5),\n"
        "                                     vec2(-0.5, 0.5), vec2(0.5, 0.5));\n"
        "    vs_out.tc = position[gl_VertexID].xy + vec2(0.5);\n"
        "    float co = cos(droplet[alien_index].orientation);\n"
        "    float so = sin(droplet[alien_index].orientation);\n"
        "    mat2 rot = mat2(vec2(co, so), vec2(-so, co));\n"
        "    vec2 pos = 0.25 * rot * position[gl_VertexID];\n"
        "    gl_Position = vec4(pos.x + droplet[alien_index].x_offset,\n"
        "                       pos.y + droplet[alien_index].y_offset, 0.5, 1.0);\n"
        "    vs_out.alien = alien_index % 4;\n"
        "}\n";
    static const char *fs =
        "#version 450 core\n"
        "layout (location = 0) out vec4 color;\n"
        "in VS_OUT { flat int alien; vec2 tc; } fs_in;\n"
        "layout (binding = 0) uniform sampler2DArray tex_aliens;\n"
        "void main(void) { color = texture(tex_aliens, vec3(fs_in.tc, float(fs_in.alien))); }\n";
    static const unsigned char layer_colour[4][4] = {
        { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 }, { 255, 255, 0, 255 },
    };
    static const float where[4][2] = { { -0.5f, -0.5f }, { 0.5f, -0.5f }, { -0.5f, 0.5f }, { 0.5f, 0.5f } };
    static const GLfloat black[4] = { 0, 0, 0, 0 };
    GLuint prog, tex, ubo, vao;
    GLfloat *droplet;
    MGLTestTarget t;
    unsigned char *px;
    char log[1024];

    prog = linkStages(vs, NULL, NULL, NULL, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    if (!mgl_target_create(&t, 64, 64, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &tex);
    glTextureStorage3D(tex, 1, GL_RGBA8, 2, 2, 4);

    for (int i = 0; i < 4; i++)
    {
        unsigned char img[2 * 2 * 4];

        for (int j = 0; j < 4; j++)
            memcpy(&img[j * 4], layer_colour[i], 4);

        glTextureSubImage3D(tex, 0, 0, 0, i, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, img);
    }

    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTextureUnit(0, tex);

    glCreateBuffers(1, &ubo);
    glNamedBufferData(ubo, 4 * 4 * sizeof(GLfloat), NULL, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, ubo);
    droplet = (GLfloat *)glMapBufferRange(GL_UNIFORM_BUFFER, 0, 4 * 4 * sizeof(GLfloat),
                                          GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    CHECK(droplet != NULL);

    if (droplet)
    {
        for (int i = 0; i < 4; i++)
        {
            droplet[i * 4 + 0] = where[i][0];
            droplet[i * 4 + 1] = where[i][1];
            droplet[i * 4 + 2] = 0.0f;
            droplet[i * 4 + 3] = 0.0f;
        }

        glUnmapBuffer(GL_UNIFORM_BUFFER);
    }

    mgl_target_bind(&t);
    glCreateVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glClearBufferfv(GL_COLOR, 0, black);
    glUseProgram(prog);

    for (int alien_index = 0; alien_index < 4; alien_index++)
    {
        glVertexAttribI1i(0, alien_index);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // quad i is centred at where[i], 8 pixels wide
    px = mgl_read_rgba8(&t);

    for (int i = 0; i < 4; i++)
    {
        int x = (int)((where[i][0] + 1.0f) * 32.0f), y = (int)((where[i][1] + 1.0f) * 32.0f);

        checkPixel(px, &t, x, y, layer_colour[i][0] / 255.0f, layer_colour[i][1] / 255.0f,
                   layer_colour[i][2] / 255.0f, 1, "layer of this draw");
        checkPixel(px, &t, x + 6, y, 0, 0, 0, 0, "beside the quad");
    }

    free(px);

    glVertexAttribI4i(0, 0, 0, 0, 1);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, 0);
    glBindTextureUnit(0, 0);
    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteTextures(1, &tex);
    glDeleteBuffers(1, &ubo);
    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

/* ---------- images ---------- */

// a fragment shader copies an rgba32ui image to another with every bit inverted
GPU_TEST(core_basics, fragment_shader_copies_an_image_inverted)
{
    static const char *fs =
        "#version 450 core\n"
        "layout (binding = 0, rgba32ui) readonly uniform uimage2D image_in;\n"
        "layout (binding = 1) uniform writeonly uimage2D image_out;\n"
        "void main(void) {\n"
        "    ivec2 P = ivec2(gl_FragCoord.xy);\n"
        "    uvec4 data = imageLoad(image_in, P);\n"
        "    imageStore(image_out, P, ~data);\n"
        "}\n";
    GLuint in[8 * 8 * 4], out[8 * 8 * 4];
    GLuint prog, tex[2], vao;
    MGLTestTarget t;
    int bad = 0;
    char log[1024];

    for (int i = 0; i < 8 * 8 * 4; i++)
        in[i] = 0x01020304u * (GLuint)(i + 1) ^ 0xA5A5A5A5u;

    prog = linkStages(VS_STRIP, NULL, NULL, NULL, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    glCreateTextures(GL_TEXTURE_2D, 2, tex);
    glTextureStorage2D(tex[0], 1, GL_RGBA32UI, 8, 8);
    glTextureStorage2D(tex[1], 1, GL_RGBA32UI, 8, 8);
    glTextureSubImage2D(tex[0], 0, 0, 0, 8, 8, GL_RGBA_INTEGER, GL_UNSIGNED_INT, in);
    glBindImageTexture(0, tex[0], 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32UI);
    glBindImageTexture(1, tex[1], 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32UI);

    mgl_target_bind(&t);
    glCreateVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
    memset(out, 0, sizeof out);
    glGetTextureImage(tex[1], 0, GL_RGBA_INTEGER, GL_UNSIGNED_INT, sizeof out, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 8 * 8 * 4; i++)
        if (out[i] != ~in[i])
        {
            if (bad++ < 4)
                CHECK_MSG(0, "texel %d channel %d is 0x%08x, want 0x%08x", i / 4, i % 4, out[i], ~in[i]);
        }

    CHECK_EQ_INT(bad, 0);

    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32UI);
    glBindImageTexture(1, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32UI);
    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteTextures(2, tex);
    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

// per-pixel linked lists: atomic counter, imageAtomicExchange head pointers, nodes in a storage buffer
GPU_TEST(core_basics, per_pixel_linked_lists_hold_every_overlapping_fragment)
{
    static const char *vs =
        "#version 450 core\n"
        "layout (location = 0) in vec2 p;\n"
        "uniform vec4 rect;\n"
        "uniform vec4 tint;\n"
        "out VS_OUT { vec4 color; } vs_out;\n"
        "void main(void) {\n"
        "    gl_Position = vec4(mix(rect.xy, rect.zw, p * 0.5 + 0.5), 0.0, 1.0);\n"
        "    vs_out.color = tint;\n"
        "}\n";
    static const char *fs_fill =
        "#version 450 core\n"
        "layout (binding = 0, offset = 0) uniform atomic_uint fill_counter;\n"
        "layout (binding = 0, r32ui) coherent uniform uimage2D head_pointer;\n"
        "struct list_item { vec4 color; float depth; int facing; uint next; };\n"
        "layout (binding = 0, std430) buffer list_item_block { list_item item[]; };\n"
        "in VS_OUT { vec4 color; } fs_in;\n"
        "void main(void) {\n"
        "    ivec2 P = ivec2(gl_FragCoord.xy);\n"
        "    uint index = atomicCounterIncrement(fill_counter);\n"
        "    uint old_head = imageAtomicExchange(head_pointer, P, index);\n"
        "    item[index].color = fs_in.color;\n"
        "    item[index].depth = gl_FragCoord.z;\n"
        "    item[index].facing = gl_FrontFacing ? 1 : 0;\n"
        "    item[index].next = old_head;\n"
        "}\n";
    static const char *fs_resolve =
        "#version 450 core\n"
        "layout (binding = 0, r32ui) coherent uniform uimage2D head_pointer;\n"
        "struct list_item { vec4 color; float depth; int facing; uint next; };\n"
        "layout (binding = 0, std430) buffer list_item_block { list_item item[]; };\n"
        "layout (location = 0) out vec4 color;\n"
        "const uint max_fragments = 10;\n"
        "void main(void) {\n"
        "    uint frag_count = 0;\n"
        "    float green = 0.0, back = 0.0;\n"
        "    uint index = imageLoad(head_pointer, ivec2(gl_FragCoord.xy)).x;\n"
        "    while (index != 0xFFFFFFFF && frag_count < max_fragments) {\n"
        "        list_item this_item = item[index];\n"
        "        green += this_item.color.g;\n"
        "        if (this_item.facing == 0) back += 0.25;\n"
        "        index = this_item.next;\n"
        "        frag_count++;\n"
        "    }\n"
        "    color = vec4(float(frag_count) / 4.0, green, back, 1.0);\n"
        "}\n";
    // full screen, left half, and bottom half drawn back-facing
    static const GLfloat rects[3][4] = { { -1, -1, 1, 1 }, { -1, -1, 0, 1 }, { 1, -1, -1, 0 } };
    static const GLfloat greens[3] = { 0.1f, 0.2f, 0.4f };
    const GLuint zero = 0, empty = 0xFFFFFFFFu;
    GLuint fill_prog, resolve_prog, head, counter, nodes, vao, vbo = 0, count = 0;
    MGLTestTarget t;
    unsigned char *px;
    char log[1024];

    fill_prog = linkStages(vs, NULL, NULL, NULL, fs_fill, log, sizeof log);
    CHECK_MSG(fill_prog != 0, "fill program did not link: %s", log);
    resolve_prog = linkStages(vs, NULL, NULL, NULL, fs_resolve, log, sizeof log);
    CHECK_MSG(resolve_prog != 0, "resolve program did not link: %s", log);

    if (!fill_prog || !resolve_prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        glDeleteProgram(fill_prog);
        glDeleteProgram(resolve_prog);
        return;
    }

    glCreateTextures(GL_TEXTURE_2D, 1, &head);
    glTextureStorage2D(head, 1, GL_R32UI, 16, 16);
    glClearTexImage(head, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, &empty);
    glBindImageTexture(0, head, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32UI);

    glCreateBuffers(1, &counter);
    glNamedBufferStorage(counter, sizeof zero, &zero, 0);
    glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 0, counter);

    // three layers at most per pixel, 32 bytes per std430 node
    glCreateBuffers(1, &nodes);
    glNamedBufferStorage(nodes, 16 * 16 * 3 * 32, NULL, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, nodes);

    mgl_target_bind(&t);
    vao = mgl_fullscreen_quad(&vbo);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(fill_prog);
    for (int i = 0; i < 3; i++)
    {
        glUniform4fv(glGetUniformLocation(fill_prog, "rect"), 1, rects[i]);
        glUniform4f(glGetUniformLocation(fill_prog, "tint"), 0, greens[i], 0, 1);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT |
                    GL_BUFFER_UPDATE_BARRIER_BIT);

    glUseProgram(resolve_prog);
    glUniform4fv(glGetUniformLocation(resolve_prog, "rect"), 1, rects[0]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedBufferSubData(counter, 0, sizeof count, &count);
    CHECK_EQ_UINT(count, 256 + 128 + 128);

    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 3, 3, 0.75f, 0.7f, 0.25f, 1, "full, left and bottom");
    checkPixel(px, &t, 3, 12, 0.5f, 0.3f, 0.0f, 1, "full and left");
    checkPixel(px, &t, 12, 3, 0.5f, 0.5f, 0.25f, 1, "full and bottom");
    checkPixel(px, &t, 12, 12, 0.25f, 0.1f, 0.0f, 1, "full only");
    free(px);

    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32UI);
    glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glUseProgram(0);
    glDeleteProgram(fill_prog);
    glDeleteProgram(resolve_prog);
    glDeleteTextures(1, &head);
    glDeleteBuffers(1, &counter);
    glDeleteBuffers(1, &nodes);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

/* ---------- program objects ---------- */

// a compile error and an undefined function both fail with a log
GPU_TEST(core_basics, compile_and_link_failures_leave_a_log)
{
    static const char *bad =
        "#version 450 core\n"
        "layout (location = 0) out vec4 color;\n"
        "void main(void) { color = vec4(undeclared_thing, 1.0); }\n";
    static const char *external =
        "#version 450 core\n"
        "layout (location = 0) out vec4 color;\n"
        "vec3 myFunction();\n"
        "void main(void) { color = vec4(myFunction(), 1.0); }\n";
    GLuint sh, vs, fs, prog;
    GLint status = -1, len = -1;
    GLsizei got = -1;
    char log[1024];

    sh = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(sh, 1, &bad, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &status);
    glGetShaderiv(sh, GL_INFO_LOG_LENGTH, &len);
    log[0] = 0;
    glGetShaderInfoLog(sh, sizeof log, &got, log);
    CHECK_EQ_INT(status, GL_FALSE);
    CHECK_MSG(len > 1, "compile log length is %d", len);
    // the length counts the terminating null
    CHECK_MSG(len > (GLint)sizeof log || got == len - 1, "log length %d, wrote %d", len, (int)got);
    CHECK_EQ_INT((GLint)strlen(log), got);
    glDeleteShader(sh);

    vs = compileShader(GL_VERTEX_SHADER, VS_STRIP, NULL, 0);
    fs = compileShader(GL_FRAGMENT_SHADER, external, log, sizeof log);
    CHECK_MSG(fs != 0, "a declared but undefined function should compile: %s", log);
    if (!vs || !fs) { glDeleteShader(vs); glDeleteShader(fs); return; }

    prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    status = -1;
    len = -1;
    glGetProgramiv(prog, GL_LINK_STATUS, &status);
    glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
    CHECK_EQ_INT(status, GL_FALSE);
    CHECK_MSG(len > 1, "link log length is %d", len);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
}

static GLuint separableProgram(GLenum type, const char *src, char *log, int log_size)
{
    GLuint sh = compileShader(type, src, log, log_size), prog;
    GLint ok = 0;

    if (!sh)
        return 0;

    prog = glCreateProgram();
    glAttachShader(prog, sh);
    glProgramParameteri(prog, GL_PROGRAM_SEPARABLE, GL_TRUE);
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    glDetachShader(prog, sh);
    glDeleteShader(sh);

    if (!ok)
    {
        glGetProgramInfoLog(prog, log_size, NULL, log);
        glDeleteProgram(prog);
        return 0;
    }

    return prog;
}

// one vertex program and two fragment programs swapped in a pipeline
GPU_TEST(core_basics, pipeline_swaps_its_fragment_program)
{
    static const char *vs =
        "#version 450 core\n"
        "out gl_PerVertex { vec4 gl_Position; };\n"
        "out VS_OUT { vec4 color; } vs_out;\n"
        "void main(void) {\n"
        "    const vec2 p[4] = vec2[4](vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0), vec2(1.0, 1.0));\n"
        "    gl_Position = vec4(p[gl_VertexID], 0.0, 1.0);\n"
        "    vs_out.color = vec4(0.0, 0.5, 0.0, 1.0);\n"
        "}\n";
    static const char *fs_a =
        "#version 450 core\n"
        "in VS_OUT { vec4 color; } fs_in;\n"
        "layout (location = 0) out vec4 color;\n"
        "void main(void) { color = fs_in.color + vec4(1.0, 0.0, 0.0, 0.0); }\n";
    static const char *fs_b =
        "#version 450 core\n"
        "in VS_OUT { vec4 color; } fs_in;\n"
        "layout (location = 0) out vec4 color;\n"
        "void main(void) { color = fs_in.color + vec4(0.0, 0.0, 1.0, 0.0); }\n";
    GLuint vp, fa, fb, pipe, vao;
    MGLTestTarget t;
    unsigned char *px;
    char log[1024] = "";

    vp = separableProgram(GL_VERTEX_SHADER, vs, log, sizeof log);
    CHECK_MSG(vp != 0, "vertex program: %s", log);
    fa = separableProgram(GL_FRAGMENT_SHADER, fs_a, log, sizeof log);
    CHECK_MSG(fa != 0, "fragment program a: %s", log);
    fb = separableProgram(GL_FRAGMENT_SHADER, fs_b, log, sizeof log);
    CHECK_MSG(fb != 0, "fragment program b: %s", log);

    if (!vp || !fa || !fb || !mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
    {
        glDeleteProgram(vp);
        glDeleteProgram(fa);
        glDeleteProgram(fb);
        return;
    }

    glCreateProgramPipelines(1, &pipe);
    glUseProgramStages(pipe, GL_VERTEX_SHADER_BIT, vp);
    glUseProgramStages(pipe, GL_FRAGMENT_SHADER_BIT, fa);
    glBindProgramPipeline(pipe);

    mgl_target_bind(&t);
    glCreateVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 4, 4, 1, 0.5f, 0, 1, "first fragment program");
    free(px);

    glUseProgramStages(pipe, GL_FRAGMENT_SHADER_BIT, fb);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 4, 4, 0, 0.5f, 1, 1, "second fragment program");
    free(px);

    glBindProgramPipeline(0);
    glDeleteProgramPipelines(1, &pipe);
    glDeleteProgram(vp);
    glDeleteProgram(fa);
    glDeleteProgram(fb);
    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

// fragment outputs listed through the program interface: name, type, location
GPU_TEST(core_basics, program_outputs_report_name_type_and_location)
{
    static const char *fs =
        "#version 450 core\n"
        "out vec4 color;\n"
        "layout (location = 2) out ivec2 data;\n"
        "out float extra;\n"
        "void main(void) { color = vec4(1.0); data = ivec2(1, 2); extra = 0.5; }\n";
    static const char *want_name[3] = { "color", "data", "extra" };
    static const GLenum want_type[3] = { GL_FLOAT_VEC4, GL_INT_VEC2, GL_FLOAT };
    static const GLenum props[2] = { GL_TYPE, GL_LOCATION };
    GLint outputs = -1, maxlen = -1, loc[3] = { -1, -1, -1 };
    int seen[3] = { 0, 0, 0 };
    GLuint prog;
    char log[1024];

    prog = linkStages(VS_STRIP, NULL, NULL, NULL, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog) return;

    glGetProgramInterfaceiv(prog, GL_PROGRAM_OUTPUT, GL_ACTIVE_RESOURCES, &outputs);
    glGetProgramInterfaceiv(prog, GL_PROGRAM_OUTPUT, GL_MAX_NAME_LENGTH, &maxlen);
    CHECK_EQ_INT(outputs, 3);
    CHECK_EQ_INT(maxlen, 6);

    for (GLint i = 0; i < outputs && i < 3; i++)
    {
        GLint params[2] = { -1, -1 };
        GLchar name[64] = "";
        int k;

        glGetProgramResourceName(prog, GL_PROGRAM_OUTPUT, (GLuint)i, sizeof name, NULL, name);
        glGetProgramResourceiv(prog, GL_PROGRAM_OUTPUT, (GLuint)i, 2, props, 2, NULL, params);

        for (k = 0; k < 3; k++)
            if (!strcmp(name, want_name[k]))
                break;

        CHECK_MSG(k < 3, "output %d is named '%s'", (int)i, name);
        if (k == 3) continue;

        seen[k]++;
        loc[k] = params[1];
        CHECK_MSG((GLenum)params[0] == want_type[k], "%s has type 0x%x, want 0x%x",
                  name, params[0], want_type[k]);
    }

    for (int k = 0; k < 3; k++)
        CHECK_MSG(seen[k] == 1, "%s listed %d times", want_name[k], seen[k]);

    // the two without a location get free ones
    CHECK_EQ_INT(loc[1], 2);
    CHECK_MSG(loc[0] >= 0 && loc[2] >= 0 && loc[0] != 2 && loc[2] != 2 && loc[0] != loc[2],
              "color at %d and extra at %d", loc[0], loc[2]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(prog);
}

// a program loaded from glGetProgramBinary draws like the original
GPU_TEST(core_basics, program_binary_loads_into_a_new_program)
{
    static const char *fs =
        "#version 450 core\n"
        "uniform vec4 tint;\n"
        "out vec4 color;\n"
        "void main(void) { color = tint; }\n";
    GLint formats = 0, size = 0, status = 0;
    GLenum format = GL_NONE;
    GLuint prog, copy, vao;
    MGLTestTarget t;
    unsigned char *bin, *px;
    char log[1024];

    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
    if (formats == 0)
        SKIP("no program binary formats");

    prog = glCreateProgram();
    {
        GLuint vs = compileShader(GL_VERTEX_SHADER, VS_STRIP, log, sizeof log);
        GLuint f = compileShader(GL_FRAGMENT_SHADER, fs, log, sizeof log);

        CHECK_MSG(vs && f, "shaders did not compile: %s", log);
        if (!vs || !f) { glDeleteShader(vs); glDeleteShader(f); glDeleteProgram(prog); return; }

        glAttachShader(prog, vs);
        glAttachShader(prog, f);
        glProgramParameteri(prog, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
        glLinkProgram(prog);
        glDeleteShader(vs);
        glDeleteShader(f);
    }

    glGetProgramiv(prog, GL_LINK_STATUS, &status);
    CHECK(status == GL_TRUE);
    glGetProgramiv(prog, GL_PROGRAM_BINARY_LENGTH, &size);
    CHECK(size > 0);
    if (!status || size <= 0) { glDeleteProgram(prog); return; }

    bin = (unsigned char *)malloc((size_t)size);
    glGetProgramBinary(prog, size, NULL, &format, bin);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    copy = glCreateProgram();
    glProgramBinary(copy, format, bin, size);
    free(bin);
    status = 0;
    glGetProgramiv(copy, GL_LINK_STATUS, &status);
    CHECK_EQ_INT(status, GL_TRUE);

    if (status && mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
    {
        mgl_target_bind(&t);
        glCreateVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glUseProgram(copy);
        glUniform4f(glGetUniformLocation(copy, "tint"), 0.25f, 0.5f, 0.75f, 1.0f);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        px = mgl_read_rgba8(&t);
        checkPixel(px, &t, 4, 4, 0.25f, 0.5f, 0.75f, 1, "program from binary");
        free(px);
        glUseProgram(0);
        glDeleteVertexArrays(1, &vao);
        mgl_target_destroy(&t);
    }

    glDeleteProgram(prog);
    glDeleteProgram(copy);
}
