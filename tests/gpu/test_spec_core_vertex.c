/*
 * test_spec_core_vertex.c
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
 * Rules from chapters 10 and 11 of the GL 4.6 core spec that other tests do
 * not already check: how each primitive mode uses its vertices, current
 * attribute values, vertex array state and errors, primitive restart,
 * indirect draws, conditional rendering, attribute locations, transform
 * feedback varyings, draw-time validation, tessellation levels and spacing,
 * and geometry shader ordering and limits.
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "mgl_test.h"
#include "harness.h"

static const char *VS_POS =
    "#version 450 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";

static const char *VS_NONE =
    "#version 450 core\n"
    "void main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";

static const char *FS_GREEN =
    "#version 450 core\n"
    "out vec4 o;\n"
    "void main() { o = vec4(0.0, 1.0, 0.0, 1.0); }\n";

static const char *FS_COLOR =
    "#version 450 core\n"
    "in vec4 c;\n"
    "out vec4 o;\n"
    "void main() { o = c; }\n";

static const char *TES_TRI_PASS =
    "#version 450 core\n"
    "layout(triangles) in;\n"
    "void main() {\n"
    "    gl_Position = gl_TessCoord.x * gl_in[0].gl_Position + gl_TessCoord.y * gl_in[1].gl_Position\n"
    "                + gl_TessCoord.z * gl_in[2].gl_Position;\n"
    "}\n";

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

// A VAO with n vec2 positions at location 0.
static GLuint makeVao(const float *xy, int n, GLuint *vbo)
{
    GLuint vao;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, vbo);
    glBindBuffer(GL_ARRAY_BUFFER, *vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * 2 * sizeof(float)), xy, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    return vao;
}

static void freeVao(GLuint vao, GLuint vbo)
{
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
}

// GL_PRIMITIVES_GENERATED for one glDrawArrays with the bound program and VAO
static GLuint countPrims(GLenum mode, GLint first, GLsizei count)
{
    GLuint q, n = 0xDEAD;

    glGenQueries(1, &q);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginQuery(GL_PRIMITIVES_GENERATED, q);
    glDrawArrays(mode, first, count);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glDisable(GL_RASTERIZER_DISCARD);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &n);
    glDeleteQueries(1, &q);

    return n;
}

static void pixelAt(const MGLTestTarget *t, int x, int y, unsigned char out[4])
{
    unsigned char *px = mgl_read_rgba8(t);

    mgl_pixel_at(px, t, x, y, out);
    free(px);
}

static int near8(const unsigned char p[4], int r, int g, int b, int a)
{
    return abs(p[0] - r) <= 3 && abs(p[1] - g) <= 3 && abs(p[2] - b) <= 3 && abs(p[3] - a) <= 3;
}

static int isGreen(const unsigned char p[4])
{
    return p[0] < 20 && p[1] > 235 && p[2] < 20;
}

static int isBlack(const unsigned char p[4])
{
    return p[0] < 20 && p[1] < 20 && p[2] < 20;
}

/* ---------- 10.1 primitive types ---------- */

// GL 4.6 core 10.1: leftover vertices that cannot make a whole primitive are ignored
GPU_TEST(spec_core_vertex, modes_drop_vertices_that_do_not_make_a_whole_primitive)
{
    static const struct { GLenum mode; GLsizei n; GLuint want; } cases[] = {
        { GL_LINES, 5, 2 },
        { GL_LINE_STRIP, 1, 0 },
        { GL_LINE_LOOP, 3, 3 },
        { GL_TRIANGLES, 5, 1 },
        { GL_TRIANGLE_STRIP, 2, 0 },
        { GL_TRIANGLE_FAN, 5, 3 },
        { GL_LINES_ADJACENCY, 7, 1 },
        { GL_LINE_STRIP_ADJACENCY, 3, 0 },
        { GL_LINE_STRIP_ADJACENCY, 5, 2 },
        { GL_TRIANGLES_ADJACENCY, 11, 1 },
        { GL_TRIANGLE_STRIP_ADJACENCY, 9, 2 },
        { GL_TRIANGLE_STRIP_ADJACENCY, 5, 0 },
    };
    float xy[24];
    char log[1024];
    GLuint vbo, vao, prog = linkStages(VS_POS, NULL, NULL, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    for (int i = 0; i < 12; i++)
    {
        xy[2 * i] = (float)(i % 3) * 0.5f - 0.5f;
        xy[2 * i + 1] = (float)(i % 4) * 0.4f - 0.6f;
    }

    vao = makeVao(xy, 12, &vbo);
    glUseProgram(prog);

    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++)
    {
        GLuint n = countPrims(cases[c].mode, 0, cases[c].n);

        CHECK_MSG(n == cases[c].want, "mode 0x%x with %d vertices: %u primitives, want %u",
                  cases[c].mode, (int)cases[c].n, n, cases[c].want);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    freeVao(vao, vbo);
    glDeleteProgram(prog);
}

// GL 4.6 core 10.1.11-10.1.14: with no geometry shader the adjacent vertices are not drawn
GPU_TEST(spec_core_vertex, adjacency_modes_without_a_geometry_shader_draw_only_the_main_primitive)
{
    // main triangle is vertices 1, 3, 5 (lower left); 2, 4, 6 would cover the right side
    static const float tri[12] = { -1, -1,  1, 1,  0, -1,  1, -1,  -1, 1,  0, 1 };
    // main segment is vertex 2 to 3 along row 16; 1 and 4 are off to the side
    static const float line[8] = { 0.53125f, -0.96875f,  -0.96875f, 0.03125f,
                                   0.96875f, 0.03125f,  0.53125f, 0.96875f };
    static const struct { GLenum mode; int is_line; GLsizei n; } cases[4] = {
        { GL_TRIANGLES_ADJACENCY, 0, 6 },
        { GL_TRIANGLE_STRIP_ADJACENCY, 0, 6 },
        { GL_LINES_ADJACENCY, 1, 4 },
        { GL_LINE_STRIP_ADJACENCY, 1, 4 },
    };
    MGLTestTarget t;
    char log[1024];
    GLuint vbo[2], vao[2], prog = linkStages(VS_POS, NULL, NULL, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) { glDeleteProgram(prog); return; }

    vao[0] = makeVao(tri, 6, &vbo[0]);
    vao[1] = makeVao(line, 4, &vbo[1]);
    mgl_target_bind(&t);
    glUseProgram(prog);

    for (int c = 0; c < 4; c++)
    {
        unsigned char *px;
        unsigned char p[4];

        glClear(GL_COLOR_BUFFER_BIT);
        glBindVertexArray(vao[cases[c].is_line]);
        glDrawArrays(cases[c].mode, 0, cases[c].n);
        px = mgl_read_rgba8(&t);

        if (!cases[c].is_line)
        {
            mgl_pixel_at(px, &t, 4, 4, p);
            CHECK_MSG(isGreen(p), "mode 0x%x: main triangle missing", cases[c].mode);
            mgl_pixel_at(px, &t, 28, 20, p);
            CHECK_MSG(isBlack(p), "mode 0x%x: adjacent vertices were drawn", cases[c].mode);
        }
        else
        {
            int hit = 0;

            for (int y = 15; y <= 17; y++)
            {
                mgl_pixel_at(px, &t, 16, y, p);
                hit |= isGreen(p);
            }

            CHECK_MSG(hit, "mode 0x%x: main segment missing", cases[c].mode);

            for (int y = 7; y <= 9; y++)
                for (int x = 11; x <= 13; x++)
                {
                    mgl_pixel_at(px, &t, x, y, p);
                    CHECK_MSG(isBlack(p), "mode 0x%x: segment to adjacent vertex 1 drawn at %d,%d",
                              cases[c].mode, x, y);
                }

            mgl_pixel_at(px, &t, 28, 24, p);
            CHECK_MSG(isBlack(p), "mode 0x%x: segment to adjacent vertex 4 drawn", cases[c].mode);
        }

        free(px);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    freeVao(vao[0], vbo[0]);
    freeVao(vao[1], vbo[1]);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 10.1.15: a short last patch is dropped, and the patch size is capped
GPU_TEST(spec_core_vertex, patches_drop_a_short_last_patch_and_patch_size_is_capped)
{
    static const float ones4[4] = { 1, 1, 1, 1 }, ones2[2] = { 1, 1 };
    float xy[14] = { 0 };
    char log[1024];
    GLint max = 0, v = 0;
    GLuint vbo, vao, prog = linkStages(VS_POS, NULL, TES_TRI_PASS, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    vao = makeVao(xy, 7, &vbo);
    glUseProgram(prog);
    glPatchParameterfv(GL_PATCH_DEFAULT_OUTER_LEVEL, ones4);
    glPatchParameterfv(GL_PATCH_DEFAULT_INNER_LEVEL, ones2);
    glPatchParameteri(GL_PATCH_VERTICES, 3);
    CHECK_EQ_UINT(countPrims(GL_PATCHES, 0, 7), 2);

    glGetIntegerv(GL_MAX_PATCH_VERTICES, &max);
    glPatchParameteri(GL_PATCH_VERTICES, max + 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetIntegerv(GL_PATCH_VERTICES, &v);
    CHECK_EQ_INT(v, 3);

    glPatchParameteri(GL_PATCH_VERTICES, 3);
    glUseProgram(0);
    freeVao(vao, vbo);
    glDeleteProgram(prog);
}

/* ---------- 10.2 current vertex attribute values ---------- */

static const char *VS_ATTR1 =
    "#version 450 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "layout(location = 1) in vec4 a;\n"
    "out vec4 c;\n"
    "void main() { c = a; gl_Position = vec4(pos, 0.0, 1.0); }\n";

// Draws the full quad with prog and returns the pixel at 8,8 of a 16x16 target.
static void drawQuadPixel(GLuint prog, GLuint vao, unsigned char out[4])
{
    MGLTestTarget t;

    out[0] = out[1] = out[2] = out[3] = 0x7F;
    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 0)) return;

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUseProgram(0);
    pixelAt(&t, 8, 8, out);
    mgl_target_destroy(&t);
}

// GL 4.6 core 10.2.1, 10.3.5, 10.4: missing components read as 0, 0, 1, and an
// enabled array leaves the current value alone
GPU_TEST(spec_core_vertex, current_values_fill_missing_components_and_survive_array_draws)
{
    static const float ones[6] = { 0.4f, 0.4f, 0.4f, 0.4f, 0.4f, 0.4f };
    char log[1024];
    unsigned char p[4];
    float cur[4] = { 0 };
    GLuint qvbo, abuf, vao, prog = linkStages(VS_ATTR1, NULL, NULL, NULL, FS_COLOR, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    vao = mgl_fullscreen_quad(&qvbo);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glVertexAttrib2f(1, 0.2f, 0.6f);
    drawQuadPixel(prog, vao, p);
    CHECK_MSG(near8(p, 51, 153, 0, 255), "glVertexAttrib2f gave %d %d %d %d, want 51 153 0 255",
              p[0], p[1], p[2], p[3]);

    glGenBuffers(1, &abuf);
    glBindBuffer(GL_ARRAY_BUFFER, abuf);
    glBufferData(GL_ARRAY_BUFFER, sizeof ones, ones, GL_STATIC_DRAW);
    glBindVertexArray(vao);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 0, NULL);
    glEnableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    drawQuadPixel(prog, vao, p);
    CHECK_MSG(near8(p, 102, 0, 0, 255), "a size 1 array gave %d %d %d %d, want 102 0 0 255",
              p[0], p[1], p[2], p[3]);

    glGetVertexAttribfv(1, GL_CURRENT_VERTEX_ATTRIB, cur);
    CHECK_MSG(cur[0] == 0.2f && cur[1] == 0.6f && cur[2] == 0.0f && cur[3] == 1.0f,
              "current value after an array draw: %g %g %g %g", cur[0], cur[1], cur[2], cur[3]);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glVertexAttrib4f(1, 0, 0, 0, 1);
    freeVao(vao, qvbo);
    glDeleteBuffers(1, &abuf);
    glDeleteProgram(prog);
}

// GL 4.6 core 10.2.1, 11.1.1: a mat2 input takes its columns from two current values
GPU_TEST(spec_core_vertex, a_matrix_input_reads_consecutive_current_values)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "layout(location = 2) in mat2 m;\n"
        "out vec4 c;\n"
        "void main() { c = vec4(m[0], m[1]); gl_Position = vec4(pos, 0.0, 1.0); }\n";
    char log[1024];
    unsigned char p[4];
    GLuint qvbo, vao, prog = linkStages(VS, NULL, NULL, NULL, FS_COLOR, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    vao = mgl_fullscreen_quad(&qvbo);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttrib2f(2, 0.2f, 0.4f);
    glVertexAttrib2f(3, 0.6f, 0.8f);
    drawQuadPixel(prog, vao, p);
    CHECK_MSG(near8(p, 51, 102, 153, 204), "got %d %d %d %d, want 51 102 153 204", p[0], p[1], p[2], p[3]);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glVertexAttrib4f(2, 0, 0, 0, 1);
    glVertexAttrib4f(3, 0, 0, 0, 1);
    freeVao(vao, qvbo);
    glDeleteProgram(prog);
}

// GL 4.6 core 10.2.1: the four-component packed call refuses the three-component float type
GPU_TEST(spec_core_vertex, vertex_attrib_p4_refuses_the_packed_float_type)
{
    // 1.0 in each of the 11, 11 and 10 bit floats
    const GLuint packed = (0x1E0u << 22) | (0x3C0u << 11) | 0x3C0u;
    float f[4] = { 0 };

    glVertexAttribP4ui(3, GL_UNSIGNED_INT_10F_11F_11F_REV, GL_FALSE, packed);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glVertexAttribP4uiv(3, GL_UNSIGNED_INT_10F_11F_11F_REV, GL_FALSE, &packed);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glVertexAttrib4f(3, 0, 0, 0, 0);
    glVertexAttribP3ui(3, GL_UNSIGNED_INT_10F_11F_11F_REV, GL_FALSE, packed);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetVertexAttribfv(3, GL_CURRENT_VERTEX_ATTRIB, f);
    CHECK_MSG(f[0] == 1.0f && f[1] == 1.0f && f[2] == 1.0f && f[3] == 1.0f,
              "P3ui gave %g %g %g %g", f[0], f[1], f[2], f[3]);

    glVertexAttrib4f(3, 0, 0, 0, 1);
}

// GL 4.6 core 10.5: GetVertexAttribiv converts the current float value to integers
GPU_TEST(spec_core_vertex, get_vertex_attrib_iv_converts_the_current_value)
{
    GLuint vao;
    GLint v[4] = { 0 };

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glVertexAttrib4f(1, 2.0f, -3.0f, 0.0f, 7.0f);
    glGetVertexAttribiv(1, GL_CURRENT_VERTEX_ATTRIB, v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(v[0] == 2 && v[1] == -3 && v[2] == 0 && v[3] == 7, "got %d %d %d %d", v[0], v[1], v[2], v[3]);

    glVertexAttrib4f(1, 0, 0, 0, 1);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
}

/* ---------- 10.3 vertex arrays ---------- */

// GL 4.6 core 10.3.1: a generated name is an array object only once bound, and
// deleting the bound one unbinds it
GPU_TEST(spec_core_vertex, vertex_array_names_need_a_bind_and_deleting_the_bound_one_unbinds)
{
    GLuint vao = 0;
    GLint bound = -1;

    glGenVertexArrays(1, &vao);
    CHECK(glIsVertexArray(vao) == GL_FALSE);
    glBindVertexArray(vao);
    CHECK(glIsVertexArray(vao) == GL_TRUE);

    glDeleteVertexArrays(1, &vao);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &bound);
    CHECK_EQ_INT(bound, 0);
    CHECK(glIsVertexArray(vao) == GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindVertexArray(vao);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindVertexArray(0);
}

// GL 4.6 core 10.3.2: BGRA and packed types only go with certain sizes and flags
GPU_TEST(spec_core_vertex, attrib_format_rejects_bad_bgra_and_packed_combinations)
{
    GLuint vao;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);

    glVertexAttribFormat(0, GL_BGRA, GL_FLOAT, GL_TRUE, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glVertexAttribFormat(0, GL_BGRA, GL_UNSIGNED_BYTE, GL_FALSE, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glVertexAttribFormat(0, 3, GL_INT_2_10_10_10_REV, GL_TRUE, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glVertexAttribFormat(0, 4, GL_UNSIGNED_INT_10F_11F_11F_REV, GL_FALSE, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glVertexAttribIFormat(0, 3, GL_UNSIGNED_INT_10F_11F_11F_REV, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glVertexAttribIFormat(0, GL_BGRA, GL_UNSIGNED_BYTE, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glVertexAttribFormat(0, GL_BGRA, GL_UNSIGNED_INT_2_10_10_10_REV, GL_TRUE, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glVertexAttribFormat(0, 3, GL_UNSIGNED_INT_10F_11F_11F_REV, GL_FALSE, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
}

// GL 4.6 core 10.3.2: with size BGRA the first value comes from the third byte in memory
GPU_TEST(spec_core_vertex, bgra_size_takes_red_from_the_third_byte)
{
    GLubyte bytes[6][4];
    char log[1024];
    unsigned char p[4];
    GLuint qvbo, abuf, vao, prog = linkStages(VS_ATTR1, NULL, NULL, NULL, FS_COLOR, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    for (int i = 0; i < 6; i++)
    {
        bytes[i][0] = 255;
        bytes[i][1] = 128;
        bytes[i][2] = 0;
        bytes[i][3] = 255;
    }

    vao = mgl_fullscreen_quad(&qvbo);
    glGenBuffers(1, &abuf);
    glBindBuffer(GL_ARRAY_BUFFER, abuf);
    glBufferData(GL_ARRAY_BUFFER, sizeof bytes, bytes, GL_STATIC_DRAW);
    glVertexAttribPointer(1, GL_BGRA, GL_UNSIGNED_BYTE, GL_TRUE, 0, NULL);
    glEnableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    drawQuadPixel(prog, vao, p);
    CHECK_MSG(near8(p, 0, 128, 255, 255), "got %d %d %d %d, want 0 128 255 255", p[0], p[1], p[2], p[3]);

    freeVao(vao, qvbo);
    glDeleteBuffers(1, &abuf);
    glDeleteProgram(prog);
}

// GL 4.6 core 10.3.2: BindVertexBuffer wants a live buffer name and sane offset and stride
GPU_TEST(spec_core_vertex, bind_vertex_buffer_rejects_dead_names_and_bad_numbers)
{
    GLuint vao, buf, dead;
    GLint max_stride = 0, got = -1;

    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_STRIDE, &max_stride);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glCreateBuffers(1, &buf);
    glCreateBuffers(1, &dead);
    glDeleteBuffers(1, &dead);

    glBindVertexBuffer(0, 424242, 0, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindVertexBuffer(0, dead, 0, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindVertexBuffer(0, buf, -4, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindVertexBuffer(0, buf, 0, -4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindVertexBuffer(0, buf, 0, max_stride + 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glGetIntegeri_v(GL_VERTEX_BINDING_BUFFER, 0, &got);
    CHECK_EQ_INT(got, 0);

    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &buf);
}

// GL 4.6 core 10.3.2: NULL buffers reset bindings to defaults, and a bad entry
// leaves only its own binding unchanged
GPU_TEST(spec_core_vertex, bind_vertex_buffers_resets_on_null_and_fails_per_binding)
{
    GLuint vao, buf;
    GLuint bufs[2];
    GLintptr offs[2] = { 8, 8 };
    GLsizei strides[2] = { 32, 32 };
    GLint b = -1, s = -1;
    GLint64 o = -1;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glCreateBuffers(1, &buf);
    bufs[0] = bufs[1] = buf;

    glBindVertexBuffers(0, 2, bufs, offs, strides);
    glBindVertexBuffers(0, 2, NULL, offs, strides);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (GLuint i = 0; i < 2; i++)
    {
        glGetIntegeri_v(GL_VERTEX_BINDING_BUFFER, i, &b);
        glGetIntegeri_v(GL_VERTEX_BINDING_STRIDE, i, &s);
        glGetInteger64i_v(GL_VERTEX_BINDING_OFFSET, i, &o);
        CHECK_MSG(b == 0 && s == 16 && o == 0, "binding %u after NULL: buffer %d stride %d offset %lld",
                  i, b, s, (long long)o);
    }

    bufs[1] = 424243;
    offs[0] = offs[1] = 4;
    strides[0] = strides[1] = 8;
    glBindVertexBuffers(0, 2, bufs, offs, strides);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGetIntegeri_v(GL_VERTEX_BINDING_BUFFER, 0, &b);
    glGetIntegeri_v(GL_VERTEX_BINDING_STRIDE, 0, &s);
    CHECK_MSG(b == (GLint)buf && s == 8, "the good binding: buffer %d stride %d", b, s);
    glGetIntegeri_v(GL_VERTEX_BINDING_BUFFER, 1, &b);
    glGetIntegeri_v(GL_VERTEX_BINDING_STRIDE, 1, &s);
    CHECK_MSG(b == 0 && s == 16, "the bad binding changed: buffer %d stride %d", b, s);

    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &buf);
}

// GL 4.6 core 10.3.2: VertexAttribPointer sets the format, binds the attribute
// to its own binding and attaches the array buffer with the effective stride
GPU_TEST(spec_core_vertex, vertex_attrib_pointer_sets_format_binding_and_buffer_together)
{
    GLuint vao, buf;
    GLint v = -1;
    GLint64 o = -1;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, (const void *)16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGenBuffers(1, &buf);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glBufferData(GL_ARRAY_BUFFER, 64, NULL, GL_STATIC_DRAW);
    glVertexAttribBinding(2, 5);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, (const void *)8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetVertexAttribiv(2, GL_VERTEX_ATTRIB_BINDING, &v);
    CHECK_EQ_INT(v, 2);
    glGetVertexAttribiv(2, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_VERTEX_BINDING_STRIDE, 2, &v);
    CHECK_EQ_INT(v, 12);
    glGetInteger64i_v(GL_VERTEX_BINDING_OFFSET, 2, &o);
    CHECK_EQ_INT(o, 8);
    glGetIntegeri_v(GL_VERTEX_BINDING_BUFFER, 2, &v);
    CHECK_EQ_UINT((GLuint)v, buf);
    glGetVertexAttribiv(2, GL_VERTEX_ATTRIB_RELATIVE_OFFSET, &v);
    CHECK_EQ_INT(v, 0);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &buf);
}

// GL 4.6 core 10.3.4: VertexAttribDivisor also points the attribute at its own binding
GPU_TEST(spec_core_vertex, vertex_attrib_divisor_also_resets_the_attribute_binding)
{
    GLuint vao;
    GLint v = -1;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glVertexAttribBinding(1, 4);
    glVertexBindingDivisor(4, 7);
    glVertexAttribDivisor(1, 2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetVertexAttribiv(1, GL_VERTEX_ATTRIB_BINDING, &v);
    CHECK_EQ_INT(v, 1);
    glGetIntegeri_v(GL_VERTEX_BINDING_DIVISOR, 1, &v);
    CHECK_EQ_INT(v, 2);
    glGetIntegeri_v(GL_VERTEX_BINDING_DIVISOR, 4, &v);
    CHECK_EQ_INT(v, 7);

    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
}

/* ---------- 10.3.6 primitive restart ---------- */

static const float QUAD_STRIP[8] = { -1, -1,  1, -1,  -1, 1,  1, 1 };

// Draws indexed with the bound program and returns 1 if both corners are green.
static int stripCovers(const MGLTestTarget *t, GLsizei n, const GLushort *idx, GLint base_vertex,
                       GLuint ibo)
{
    unsigned char *px;
    unsigned char a[4], b[4];

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, n * (GLsizeiptr)sizeof(GLushort), idx, GL_STATIC_DRAW);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawElementsBaseVertex(GL_TRIANGLE_STRIP, n, GL_UNSIGNED_SHORT, NULL, base_vertex);
    px = mgl_read_rgba8(t);
    mgl_pixel_at(px, t, 2, 2, a);
    mgl_pixel_at(px, t, 13, 13, b);
    free(px);

    return isGreen(a) && isGreen(b);
}

// GL 4.6 core 10.3.6: with both enables on, the fixed index is used and the custom one is not
GPU_TEST(spec_core_vertex, fixed_index_restart_wins_over_the_custom_index)
{
    static const GLushort idx[4] = { 0, 1, 2, 3 };
    MGLTestTarget t;
    char log[1024];
    GLuint vbo, ibo, vao, prog = linkStages(VS_POS, NULL, NULL, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0)) { glDeleteProgram(prog); return; }

    vao = makeVao(QUAD_STRIP, 4, &vbo);
    glGenBuffers(1, &ibo);
    mgl_target_bind(&t);
    glUseProgram(prog);

    glEnable(GL_PRIMITIVE_RESTART);
    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glPrimitiveRestartIndex(1);
    CHECK_MSG(stripCovers(&t, 4, idx, 0, ibo), "index 1 restarted the strip although the fixed index was on");

    glDisable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    CHECK_MSG(!stripCovers(&t, 4, idx, 0, ibo), "the custom index alone did not restart");

    glDisable(GL_PRIMITIVE_RESTART);
    glPrimitiveRestartIndex(0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    freeVao(vao, vbo);
    glDeleteBuffers(1, &ibo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 10.3.6: restart compares the index before the base vertex is added
GPU_TEST(spec_core_vertex, restart_is_compared_before_the_base_vertex_is_added)
{
    static const float xy[12] = { 5, 5,  5, 5,  -1, -1,  1, -1,  -1, 1,  1, 1 };
    static const GLushort idx[4] = { 0, 1, 2, 3 };
    MGLTestTarget t;
    char log[1024];
    GLuint vbo, ibo, vao, prog = linkStages(VS_POS, NULL, NULL, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0)) { glDeleteProgram(prog); return; }

    vao = makeVao(xy, 6, &vbo);
    glGenBuffers(1, &ibo);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glEnable(GL_PRIMITIVE_RESTART);

    // stored 3 plus base 2 is 5, but no stored index is 5
    glPrimitiveRestartIndex(5);
    CHECK_MSG(stripCovers(&t, 4, idx, 2, ibo), "restart matched an index after adding the base vertex");

    glPrimitiveRestartIndex(1);
    CHECK_MSG(!stripCovers(&t, 4, idx, 2, ibo), "restart did not match the index as stored");

    glDisable(GL_PRIMITIVE_RESTART);
    glPrimitiveRestartIndex(0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    freeVao(vao, vbo);
    glDeleteBuffers(1, &ibo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 10.3.6, 10.4: MAX_ELEMENT_INDEX is 2^32 - 1 and restart support for patches is reported
GPU_TEST(spec_core_vertex, max_element_index_and_patch_restart_support_are_reported)
{
    GLint64 v = 0;
    GLboolean b = 0x7F;

    glGetInteger64v(GL_MAX_ELEMENT_INDEX, &v);
    CHECK_EQ_UINT((unsigned long long)v, 0xFFFFFFFFull);
    glGetBooleanv(GL_PRIMITIVE_RESTART_FOR_PATCHES_SUPPORTED, &b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK(b == GL_TRUE || b == GL_FALSE);
}

/* ---------- 10.4 drawing commands ---------- */

// GL 4.6 core 10.4: indexed indirect draws need an element buffer, and the
// count read must fit in the parameter buffer
GPU_TEST(spec_core_vertex, indirect_draws_need_an_element_buffer_and_an_in_range_count)
{
    static const GLuint cmd[5] = { 3, 1, 0, 0, 0 };
    static const GLuint count = 1;
    char log[1024];
    GLuint ind, param, vao, prog = linkStages(VS_POS, NULL, NULL, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(prog);
    glGenBuffers(1, &ind);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, ind);
    glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof cmd, cmd, GL_STATIC_DRAW);

    glDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, NULL, 1, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGenBuffers(1, &param);
    glBindBuffer(GL_PARAMETER_BUFFER, param);
    glBufferData(GL_PARAMETER_BUFFER, sizeof count, &count, GL_STATIC_DRAW);
    glMultiDrawArraysIndirectCount(GL_TRIANGLES, NULL, 4, 1, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glMultiDrawArraysIndirectCount(GL_TRIANGLES, NULL, 0, 1, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_PARAMETER_BUFFER, 0);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &ind);
    glDeleteBuffers(1, &param);
    glDeleteProgram(prog);
}

// GL 4.6 core 10.4: multi-draw indirect commands are stride bytes apart, not packed
GPU_TEST(spec_core_vertex, multi_draw_indirect_steps_by_the_given_stride)
{
    // left half, then right half, two triangles each
    static const float xy[24] = {
        -1, -1,  0, -1,  0, 1,   -1, -1,  0, 1,  -1, 1,
         0, -1,  1, -1,  1, 1,    0, -1,  1, 1,   0, 1,
    };
    static const GLushort idx[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
    // array commands 32 bytes apart with a zero command between
    static const GLuint acmd[12] = { 6, 1, 0, 0,  0, 0, 0, 0,  6, 1, 6, 0 };
    // element commands 40 bytes apart
    static const GLuint ecmd[15] = { 6, 1, 0, 0, 0,  0, 0, 0, 0, 0,  6, 1, 6, 0, 0 };
    MGLTestTarget t;
    char log[1024];
    unsigned char *px;
    unsigned char l[4], r[4];
    GLuint vbo, ibo, ind, vao, prog = linkStages(VS_POS, NULL, NULL, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0)) { glDeleteProgram(prog); return; }

    vao = makeVao(xy, 12, &vbo);
    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
    glGenBuffers(1, &ind);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, ind);
    mgl_target_bind(&t);
    glUseProgram(prog);

    for (int e = 0; e < 2; e++)
    {
        glClear(GL_COLOR_BUFFER_BIT);

        if (!e)
        {
            glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof acmd, acmd, GL_STATIC_DRAW);
            glMultiDrawArraysIndirect(GL_TRIANGLES, NULL, 2, 32);
        }
        else
        {
            glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof ecmd, ecmd, GL_STATIC_DRAW);
            glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, NULL, 2, 40);
        }

        px = mgl_read_rgba8(&t);
        mgl_pixel_at(px, &t, 3, 8, l);
        mgl_pixel_at(px, &t, 12, 8, r);
        free(px);
        CHECK_MSG(isGreen(l) && isGreen(r), "%s: left %s, right %s", e ? "elements" : "arrays",
                  isGreen(l) ? "drawn" : "missing", isGreen(r) ? "drawn" : "missing");
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glUseProgram(0);
    freeVao(vao, vbo);
    glDeleteBuffers(1, &ibo);
    glDeleteBuffers(1, &ind);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 10.5 vertex array queries ---------- */

// GL 4.6 core 10.5: the DSA vertex array queries check their pname and index
GPU_TEST(spec_core_vertex, vertex_array_queries_check_pname_and_index)
{
    GLuint vao, buf;
    GLint v = -1, max_bindings = 0;
    GLint64 o = -1;

    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_BINDINGS, &max_bindings);
    glCreateVertexArrays(1, &vao);
    glCreateBuffers(1, &buf);

    glGetVertexArrayiv(vao, GL_VERTEX_ATTRIB_ARRAY_SIZE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetVertexArrayiv(424244, GL_ELEMENT_ARRAY_BUFFER_BINDING, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetVertexArrayIndexediv(vao, (GLuint)max_bindings, GL_VERTEX_BINDING_STRIDE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetVertexArrayIndexed64iv(vao, 0, GL_VERTEX_BINDING_STRIDE, &o);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glGetVertexArrayIndexediv(vao, 3, GL_VERTEX_BINDING_STRIDE, &v);
    CHECK_EQ_INT(v, 16);
    glVertexArrayVertexBuffer(vao, 3, buf, 24, 8);
    glGetVertexArrayIndexed64iv(vao, 3, GL_VERTEX_BINDING_OFFSET, &o);
    CHECK_EQ_INT(o, 24);
    glGetVertexArrayIndexediv(vao, 3, GL_VERTEX_BINDING_BUFFER, &v);
    CHECK_EQ_UINT((GLuint)v, buf);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &buf);
}

/* ---------- 10.9 conditional rendering ---------- */

// GL 4.6 core 10.9: only occlusion-type queries that are not running can drive conditional rendering
GPU_TEST(spec_core_vertex, conditional_render_needs_an_ended_occlusion_query)
{
    GLuint q[2];

    glGenQueries(2, q);
    glBeginQuery(GL_PRIMITIVES_GENERATED, q[0]);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    mgl_drain_errors();

    glBeginConditionalRender(q[0], GL_QUERY_WAIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glEndConditionalRender();
    mgl_drain_errors();

    glBeginQuery(GL_SAMPLES_PASSED, q[1]);
    glBeginConditionalRender(q[1], GL_QUERY_WAIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glEndConditionalRender();
    glEndQuery(GL_SAMPLES_PASSED);
    mgl_drain_errors();

    glBeginConditionalRender(424245, GL_QUERY_WAIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glEndConditionalRender();
    mgl_drain_errors();

    glDeleteQueries(2, q);
}

// GL 4.6 core 10.9: by-region modes discard on zero, and an any-samples query drives them too
GPU_TEST(spec_core_vertex, conditional_render_by_region_and_any_samples)
{
    static const struct { int which; GLenum mode; int drawn; } cases[] = {
        { 0, GL_QUERY_BY_REGION_WAIT, 0 },
        { 1, GL_QUERY_BY_REGION_WAIT, 1 },
        { 1, GL_QUERY_WAIT, 1 },
        { 1, GL_QUERY_BY_REGION_WAIT_INVERTED, 0 },
        { 0, GL_QUERY_BY_REGION_WAIT_INVERTED, 1 },
    };
    MGLTestTarget t;
    char log[1024];
    unsigned char p[4];
    GLuint q[2], vbo, vao, prog = linkStages(VS_POS, NULL, NULL, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0)) { glDeleteProgram(prog); return; }

    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glGenQueries(2, q);

    // q[0] passes nothing, q[1] passes the whole quad
    glBeginQuery(GL_SAMPLES_PASSED, q[0]);
    glEndQuery(GL_SAMPLES_PASSED);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, q[1]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_ANY_SAMPLES_PASSED);

    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++)
    {
        glClear(GL_COLOR_BUFFER_BIT);
        glBeginConditionalRender(q[cases[c].which], cases[c].mode);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glEndConditionalRender();
        pixelAt(&t, 8, 8, p);
        CHECK_MSG(isGreen(p) == cases[c].drawn, "case %d (mode 0x%x): drawn %d, want %d",
                  (int)c, cases[c].mode, isGreen(p), cases[c].drawn);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    freeVao(vao, vbo);
    glDeleteQueries(2, q);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 11.1 vertex shaders ---------- */

static const char *VS_AB =
    "#version 450 core\n"
    "in vec4 a;\n"
    "layout(location = 3) in vec4 b;\n"
    "void main() { gl_Position = a + b; }\n";

// GL 4.6 core 11.1.1: a bound location applies from the next link, and a layout location wins
GPU_TEST(spec_core_vertex, bind_attrib_location_applies_at_the_next_link_and_loses_to_layout)
{
    char log[1024];
    GLuint sh, prog = linkStages(VS_AB, NULL, NULL, NULL, FS_GREEN, log, sizeof log);
    GLint before;

    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    before = glGetAttribLocation(prog, "a");
    glBindAttribLocation(prog, 7, "a");
    glBindAttribLocation(prog, 6, "b");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(glGetAttribLocation(prog, "a"), before);

    glLinkProgram(prog);
    CHECK_EQ_INT(glGetAttribLocation(prog, "a"), 7);
    CHECK_EQ_INT(glGetAttribLocation(prog, "b"), 3);

    sh = glCreateShader(GL_VERTEX_SHADER);
    glBindAttribLocation(sh, 0, "a");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteShader(sh);
    glDeleteProgram(prog);
}

// GL 4.6 core 11.1.1: attribute queries need a linked program with a vertex shader
GPU_TEST(spec_core_vertex, attribute_queries_need_a_linked_vertex_program)
{
    static const char *CS =
        "#version 450 core\n"
        "layout(local_size_x = 1) in;\n"
        "void main() { }\n";
    char log[1024], name[32];
    GLuint empty = glCreateProgram(), sh = glCreateShader(GL_VERTEX_SHADER);
    GLuint cs = mgl_build_compute_program(CS, log, sizeof log);
    GLsizei len;
    GLint size;
    GLenum type;

    CHECK_EQ_INT(glGetAttribLocation(empty, "a"), -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(glGetAttribLocation(sh, "a"), -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    CHECK_MSG(cs, "compute link: %s", log);
    if (cs)
    {
        CHECK_EQ_INT(glGetAttribLocation(cs, "a"), -1);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        glGetActiveAttrib(cs, 0, sizeof name, &len, &size, &type, name);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    }

    glDeleteProgram(cs);
    glDeleteShader(sh);
    glDeleteProgram(empty);
}

// GL 4.6 core 11.1.1: GetActiveAttrib lists built-in inputs such as gl_VertexID
GPU_TEST(spec_core_vertex, get_active_attrib_lists_built_in_vertex_inputs)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec4 a;\n"
        "void main() { gl_Position = a + vec4(float(gl_VertexID)); }\n";
    char log[1024], name[64];
    GLuint prog = linkStages(VS, NULL, NULL, NULL, FS_GREEN, log, sizeof log);
    GLint count = 0, size = 0;
    GLsizei len = 0;
    GLenum type = 0;
    int found = 0;

    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    glGetProgramiv(prog, GL_ACTIVE_ATTRIBUTES, &count);

    for (GLint i = 0; i < count; i++)
    {
        name[0] = 0;
        glGetActiveAttrib(prog, (GLuint)i, sizeof name, &len, &size, &type, name);

        if (!strcmp(name, "gl_VertexID"))
        {
            found = 1;
            CHECK_EQ_UINT(type, GL_INT);
        }
    }

    CHECK_MSG(found, "gl_VertexID is not listed among %d active attributes", count);

    glGetActiveAttrib(prog, 0, -1, &len, &size, &type, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteProgram(prog);
}

// GL 4.6 core 11.1.1: a matrix input needs room for all its columns below MAX_VERTEX_ATTRIBS
GPU_TEST(spec_core_vertex, a_matrix_input_past_the_last_location_does_not_link)
{
    char vs[256], log[1024];
    GLint max = 0;
    GLuint prog;

    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &max);

    snprintf(vs, sizeof vs,
             "#version 450 core\nlayout(location = %d) in mat4 m;\n"
             "void main() { gl_Position = m[0] + m[3]; }\n", max - 4);
    prog = linkStages(vs, NULL, NULL, NULL, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog, "a mat4 at the last four locations should link: %s", log);
    glDeleteProgram(prog);

    snprintf(vs, sizeof vs,
             "#version 450 core\nlayout(location = %d) in mat4 m;\n"
             "void main() { gl_Position = m[0] + m[3]; }\n", max - 2);
    prog = linkStages(vs, NULL, NULL, NULL, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog == 0, "a mat4 two locations from the end linked");
    glDeleteProgram(prog);
    mgl_drain_errors();
}

static const char *VS_TWO_OUT =
    "#version 450 core\n"
    "out float v0;\n"
    "out float v1;\n"
    "void main() { v0 = 1.0; v1 = 2.0; gl_Position = vec4(0.0); }\n";

// GL 4.6 core 11.1.2.1: TransformFeedbackVaryings limits and special names
GPU_TEST(spec_core_vertex, transform_feedback_varyings_check_limits_and_special_names)
{
    static const char *next[3] = { "v0", "gl_NextBuffer", "v1" };
    static const char *skip[2] = { "v0", "gl_SkipComponents1" };
    const char *many[65];
    char log[1024];
    GLint max_sep = 0, max_bufs = 0;
    GLuint prog = linkStages(VS_TWO_OUT, NULL, NULL, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS, &max_sep);
    glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_BUFFERS, &max_bufs);

    if (max_sep < 64)
    {
        for (int i = 0; i <= max_sep; i++)
            many[i] = "v0";
        glTransformFeedbackVaryings(prog, max_sep + 1, many, GL_SEPARATE_ATTRIBS);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    }

    glTransformFeedbackVaryings(prog, 3, next, GL_SEPARATE_ATTRIBS);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glTransformFeedbackVaryings(prog, 2, skip, GL_SEPARATE_ATTRIBS);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    if (max_bufs < 64)
    {
        many[0] = "v0";
        for (int i = 1; i <= max_bufs; i++)
            many[i] = "gl_NextBuffer";
        glTransformFeedbackVaryings(prog, max_bufs + 1, many, GL_INTERLEAVED_ATTRIBS);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    }

    glDeleteProgram(prog);
}

// Links VS_TWO_OUT with the given varyings and returns the link status.
static GLint linkWithVaryings(const char *const *names, GLsizei n, GLuint *out)
{
    GLuint vs = compileShader(GL_VERTEX_SHADER, VS_TWO_OUT, NULL, 0);
    GLuint prog = glCreateProgram();
    GLint ok = 0;

    glAttachShader(prog, vs);
    glTransformFeedbackVaryings(prog, n, names, GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    glDeleteShader(vs);

    if (out)
        *out = prog;
    else
        glDeleteProgram(prog);

    return ok;
}

// GL 4.6 core 11.1.2.1: unknown or repeated varyings fail the link, and special
// names read back with type NONE
GPU_TEST(spec_core_vertex, transform_feedback_varyings_link_rules_and_special_name_queries)
{
    static const char *dup[2] = { "v0", "v0" };
    static const char *unknown[1] = { "nothere" };
    static const char *special[4] = { "v0", "gl_SkipComponents3", "gl_NextBuffer", "v1" };
    char name[64];
    GLsizei len = 0, size = -1;
    GLenum type = 0;
    GLuint prog = 0;

    CHECK_MSG(!linkWithVaryings(dup, 2, NULL), "a repeated varying linked");
    CHECK_MSG(!linkWithVaryings(unknown, 1, NULL), "an unknown varying linked");

    CHECK_MSG(linkWithVaryings(special, 4, &prog), "special names did not link");
    glGetTransformFeedbackVarying(prog, 1, sizeof name, &len, &size, &type, name);
    CHECK_MSG(type == GL_NONE && size == 3, "gl_SkipComponents3: type 0x%x size %d", type, size);
    glGetTransformFeedbackVarying(prog, 2, sizeof name, &len, &size, &type, name);
    CHECK_MSG(type == GL_NONE && size == 0, "gl_NextBuffer: type 0x%x size %d", type, size);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(prog);
}

// GL 4.6 core 11.1.2.1: overlapping xfb_offset outputs or a too small xfb_stride do not link
GPU_TEST(spec_core_vertex, overlapping_or_overflowing_xfb_layouts_do_not_link)
{
    static const char *overlap =
        "#version 450 core\n"
        "layout(xfb_buffer = 0, xfb_offset = 0) out vec4 a;\n"
        "layout(xfb_buffer = 0, xfb_offset = 8) out vec4 b;\n"
        "void main() { a = vec4(1.0); b = vec4(2.0); gl_Position = vec4(0.0); }\n";
    static const char *small =
        "#version 450 core\n"
        "layout(xfb_buffer = 0, xfb_stride = 8) out;\n"
        "layout(xfb_buffer = 0, xfb_offset = 0) out vec4 a;\n"
        "void main() { a = vec4(1.0); gl_Position = vec4(0.0); }\n";
    static const char *fine =
        "#version 450 core\n"
        "layout(xfb_buffer = 0, xfb_offset = 0) out vec4 a;\n"
        "layout(xfb_buffer = 0, xfb_offset = 16) out vec4 b;\n"
        "void main() { a = vec4(1.0); b = vec4(2.0); gl_Position = vec4(0.0); }\n";
    char log[1024];
    GLuint prog;

    prog = linkStages(overlap, NULL, NULL, NULL, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog == 0, "overlapping xfb outputs linked");
    glDeleteProgram(prog);

    prog = linkStages(small, NULL, NULL, NULL, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog == 0, "an output larger than xfb_stride linked");
    glDeleteProgram(prog);

    prog = linkStages(fine, NULL, NULL, NULL, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog != 0, "a valid xfb layout did not link: %s", log);
    glDeleteProgram(prog);
    mgl_drain_errors();
}

/* ---------- 11.1.3.11 validation ---------- */

// GL 4.6 core 11.1.3.11: two sampler types on one unit fail the draw and validation
GPU_TEST(spec_core_vertex, two_sampler_types_on_one_unit_fail_to_draw)
{
    static const char *FS =
        "#version 450 core\n"
        "uniform sampler2D s2;\n"
        "uniform sampler3D s3;\n"
        "out vec4 o;\n"
        "void main() { o = texture(s2, vec2(0.5)) + texture(s3, vec3(0.5)); }\n";
    MGLTestTarget t;
    char log[1024];
    GLint status = -1;
    GLuint vbo, vao, prog = linkStages(VS_POS, NULL, NULL, NULL, FS, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0)) { glDeleteProgram(prog); return; }

    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "s2"), 0);
    glUniform1i(glGetUniformLocation(prog, "s3"), 0);
    mgl_drain_errors();

    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glValidateProgram(prog);
    glGetProgramiv(prog, GL_VALIDATE_STATUS, &status);
    CHECK_EQ_INT(status, GL_FALSE);

    glUniform1i(glGetUniformLocation(prog, "s3"), 1);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glValidateProgram(prog);
    glGetProgramiv(prog, GL_VALIDATE_STATUS, &status);
    CHECK_EQ_INT(status, GL_TRUE);

    glUseProgram(0);
    freeVao(vao, vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 11.1.3.11: an empty pipeline cannot draw, and validating an unknown pipeline is an error
GPU_TEST(spec_core_vertex, an_empty_pipeline_cannot_draw)
{
    GLuint pipe, vao;

    glGenProgramPipelines(1, &pipe);
    glGenVertexArrays(1, &vao);
    glUseProgram(0);
    glBindProgramPipeline(pipe);
    glBindVertexArray(vao);
    mgl_drain_errors();

    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glValidateProgramPipeline(424246);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glBindVertexArray(0);
    glBindProgramPipeline(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgramPipelines(1, &pipe);
}

/* ---------- 11.2 tessellation ---------- */

static const char *TCS_IDENT3 =
    "#version 450 core\n"
    "layout(vertices = 3) out;\n"
    "void main() {\n"
    "    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
    "    gl_TessLevelOuter[0] = 1.0; gl_TessLevelOuter[1] = 1.0; gl_TessLevelOuter[2] = 1.0;\n"
    "    gl_TessLevelInner[0] = 1.0;\n"
    "}\n";

// GL 4.6 core 11.2: PATCHES needs an evaluation stage, and tessellation needs PATCHES
GPU_TEST(spec_core_vertex, tessellation_and_patches_must_come_together)
{
    char log[1024];
    GLuint vao;
    GLuint plain = linkStages(VS_NONE, NULL, NULL, NULL, FS_GREEN, log, sizeof log);
    GLuint full = linkStages(VS_NONE, TCS_IDENT3, TES_TRI_PASS, NULL, FS_GREEN, log, sizeof log);
    GLuint eval = linkStages(VS_NONE, NULL, TES_TRI_PASS, NULL, FS_GREEN, log, sizeof log);

    CHECK_MSG(plain && full && eval, "link: %s", log);
    if (!plain || !full || !eval) { glDeleteProgram(plain); glDeleteProgram(full); glDeleteProgram(eval); return; }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glPatchParameteri(GL_PATCH_VERTICES, 3);
    glEnable(GL_RASTERIZER_DISCARD);
    mgl_drain_errors();

    glUseProgram(plain);
    glDrawArrays(GL_PATCHES, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glUseProgram(full);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glDrawArrays(GL_PATCHES, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(eval);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDisable(GL_RASTERIZER_DISCARD);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(plain);
    glDeleteProgram(full);
    glDeleteProgram(eval);
}

// GL 4.6 core 11.2.1: the control stage must declare a valid output patch size
GPU_TEST(spec_core_vertex, a_control_stage_needs_a_valid_output_patch_size)
{
    static const char *NO_SIZE =
        "#version 450 core\n"
        "void main() {\n"
        "    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
        "    gl_TessLevelOuter[0] = 1.0;\n"
        "}\n";
    char tcs[512], log[1024];
    GLint max = 0;
    GLuint prog;

    prog = linkStages(VS_NONE, NO_SIZE, TES_TRI_PASS, NULL, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog == 0, "a control stage with no vertices layout linked");
    glDeleteProgram(prog);

    glGetIntegerv(GL_MAX_PATCH_VERTICES, &max);
    snprintf(tcs, sizeof tcs,
             "#version 450 core\nlayout(vertices = %d) out;\n"
             "void main() { gl_TessLevelOuter[0] = 1.0; }\n", max + 1);
    prog = linkStages(VS_NONE, tcs, TES_TRI_PASS, NULL, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog == 0, "a control stage with vertices = MAX_PATCH_VERTICES + 1 linked");
    glDeleteProgram(prog);
    mgl_drain_errors();
}

// GL 4.6 core 11.2.2: a relevant outer level of zero discards the patch, a negative inner one does not
GPU_TEST(spec_core_vertex, a_zero_outer_level_discards_only_when_it_is_used)
{
    static const char *TES_QUADS =
        "#version 450 core\n"
        "layout(quads) in;\n"
        "void main() { gl_Position = vec4(gl_TessCoord.xy, 0.0, 1.0); }\n";
    static const float ones4[4] = { 1, 1, 1, 1 }, ones2[2] = { 1, 1 };
    static const struct { int quads; float outer[4], inner[2]; GLuint want; } cases[] = {
        { 0, { 0, 1, 1, 1 }, { 1, 1 }, 0 },
        { 0, { 1, 1, 1, 0 }, { 1, 1 }, 1 },
        { 0, { 1, 1, 1, 1 }, { -1, -1 }, 1 },
        { 1, { 1, 1, 1, 0 }, { 1, 1 }, 0 },
        { 1, { 1, 1, 1, 1 }, { -2, -2 }, 2 },
    };
    char log[1024];
    GLuint vao, prog[2];

    prog[0] = linkStages(VS_NONE, NULL, TES_TRI_PASS, NULL, FS_GREEN, log, sizeof log);
    prog[1] = linkStages(VS_NONE, NULL, TES_QUADS, NULL, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog[0] && prog[1], "link: %s", log);
    if (!prog[0] || !prog[1]) { glDeleteProgram(prog[0]); glDeleteProgram(prog[1]); return; }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);

    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++)
    {
        GLuint n;

        glUseProgram(prog[cases[c].quads]);
        glPatchParameteri(GL_PATCH_VERTICES, cases[c].quads ? 4 : 3);
        glPatchParameterfv(GL_PATCH_DEFAULT_OUTER_LEVEL, cases[c].outer);
        glPatchParameterfv(GL_PATCH_DEFAULT_INNER_LEVEL, cases[c].inner);
        n = countPrims(GL_PATCHES, 0, cases[c].quads ? 4 : 3);
        CHECK_MSG(n == cases[c].want, "case %d: %u primitives, want %u", (int)c, n, cases[c].want);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glPatchParameterfv(GL_PATCH_DEFAULT_OUTER_LEVEL, ones4);
    glPatchParameterfv(GL_PATCH_DEFAULT_INNER_LEVEL, ones2);
    glPatchParameteri(GL_PATCH_VERTICES, 3);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog[0]);
    glDeleteProgram(prog[1]);
}

// GL 4.6 core 11.2.2, 11.2.2.3: each spacing clamps and rounds the level its own way;
// the number of isolines always uses equal spacing
GPU_TEST(spec_core_vertex, spacing_modes_round_levels_as_the_spec_says)
{
    static const char *TCS =
        "#version 450 core\n"
        "layout(vertices = 1) out;\n"
        "uniform vec2 lv;\n"
        "void main() {\n"
        "    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
        "    gl_TessLevelOuter[0] = lv.x; gl_TessLevelOuter[1] = lv.y;\n"
        "    gl_TessLevelOuter[2] = 1.0; gl_TessLevelOuter[3] = 1.0;\n"
        "    gl_TessLevelInner[0] = 1.0; gl_TessLevelInner[1] = 1.0;\n"
        "}\n";
    static const char *spacing[3] = { "equal_spacing", "fractional_even_spacing", "fractional_odd_spacing" };
    // lines: ceil(2.5) = 3 every time; segments per line by spacing
    static const struct { float lv[2]; GLuint want[3]; } cases[] = {
        { { 2.5f, 2.3f }, { 9, 12, 9 } },
        { { 2.5f, 3.5f }, { 12, 12, 15 } },
        { { 1.0f, 0.4f }, { 1, 2, 1 } },
    };
    char tes[512], log[1024];
    GLuint vao;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glPatchParameteri(GL_PATCH_VERTICES, 1);

    for (int s = 0; s < 3; s++)
    {
        GLuint prog;

        snprintf(tes, sizeof tes,
                 "#version 450 core\nlayout(isolines, %s) in;\n"
                 "void main() { gl_Position = vec4(gl_TessCoord.xy, 0.0, 1.0); }\n", spacing[s]);
        prog = linkStages(VS_NONE, TCS, tes, NULL, FS_GREEN, log, sizeof log);
        CHECK_MSG(prog, "%s link: %s", spacing[s], log);
        if (!prog) continue;

        glUseProgram(prog);

        for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++)
        {
            GLuint n;

            glUniform2fv(glGetUniformLocation(prog, "lv"), 1, cases[c].lv);
            n = countPrims(GL_PATCHES, 0, 1);
            CHECK_MSG(n == cases[c].want[s], "%s, levels %g %g: %u segments, want %u", spacing[s],
                      cases[c].lv[0], cases[c].lv[1], n, cases[c].want[s]);
        }

        glUseProgram(0);
        glDeleteProgram(prog);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glPatchParameteri(GL_PATCH_VERTICES, 3);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
}

// GL 4.6 core 11.2.2: generated triangles wind as cw or ccw asks, ccw by default
GPU_TEST(spec_core_vertex, generated_triangles_follow_the_cw_and_ccw_layout)
{
    static const char *order[3] = { "", ", ccw", ", cw" };
    static const int drawn[3] = { 1, 1, 0 };
    static const float ones4[4] = { 1, 1, 1, 1 }, ones2[2] = { 1, 1 };
    MGLTestTarget t;
    char tes[512], log[1024];
    unsigned char p[4];
    GLuint vao;

    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 0)) { CHECK(0); return; }

    mgl_target_bind(&t);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glPatchParameteri(GL_PATCH_VERTICES, 4);
    glPatchParameterfv(GL_PATCH_DEFAULT_OUTER_LEVEL, ones4);
    glPatchParameterfv(GL_PATCH_DEFAULT_INNER_LEVEL, ones2);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    for (int o = 0; o < 3; o++)
    {
        GLuint prog;

        snprintf(tes, sizeof tes,
                 "#version 450 core\nlayout(quads%s) in;\n"
                 "void main() { gl_Position = vec4(gl_TessCoord.xy * 2.0 - 1.0, 0.0, 1.0); }\n", order[o]);
        prog = linkStages(VS_NONE, NULL, tes, NULL, FS_GREEN, log, sizeof log);
        CHECK_MSG(prog, "link: %s", log);
        if (!prog) continue;

        glUseProgram(prog);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_PATCHES, 0, 4);
        pixelAt(&t, 8, 8, p);
        CHECK_MSG(isGreen(p) == drawn[o], "layout(quads%s): front facing %d, want %d", order[o],
                  isGreen(p), drawn[o]);
        glUseProgram(0);
        glDeleteProgram(prog);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDisable(GL_CULL_FACE);
    glPatchParameteri(GL_PATCH_VERTICES, 3);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

/* ---------- 11.3 geometry shaders ---------- */

// GL 4.6 core 11.3.4.2: instanced geometry output arrives by invocation, then by input primitive
GPU_TEST(spec_core_vertex, geometry_invocations_hand_over_output_in_order)
{
    static const char *GS =
        "#version 450 core\n"
        "layout(points, invocations = 3) in;\n"
        "layout(triangle_strip, max_vertices = 4) out;\n"
        "out vec4 c;\n"
        "void main() {\n"
        "    vec4 col = vec4(float(gl_PrimitiveIDIn), float(gl_InvocationID) * 0.5, 0.0, 1.0);\n"
        "    c = col; gl_Position = vec4(-1.0, -1.0, 0.0, 1.0); EmitVertex();\n"
        "    c = col; gl_Position = vec4( 1.0, -1.0, 0.0, 1.0); EmitVertex();\n"
        "    c = col; gl_Position = vec4(-1.0,  1.0, 0.0, 1.0); EmitVertex();\n"
        "    c = col; gl_Position = vec4( 1.0,  1.0, 0.0, 1.0); EmitVertex();\n"
        "}\n";
    static const char *FS =
        "#version 450 core\n"
        "in vec4 c;\n"
        "out vec4 o;\n"
        "void main() { o = c; }\n";
    MGLTestTarget t;
    char log[1024];
    unsigned char p[4];
    GLuint vao, prog = linkStages(VS_NONE, NULL, NULL, GS, FS, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0)) { glDeleteProgram(prog); return; }

    mgl_target_bind(&t);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(prog);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 0, 2);
    pixelAt(&t, 8, 8, p);
    CHECK_MSG(near8(p, 255, 255, 0, 255), "last output came from primitive %d invocation %d (%d %d %d)",
              p[0] > 127, (p[1] + 64) / 128, p[0], p[1], p[2]);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 11.3.4.4: gl_PrimitiveIDIn keeps counting across a primitive restart
GPU_TEST(spec_core_vertex, geometry_primitive_id_keeps_counting_across_a_restart)
{
    static const char *GS =
        "#version 450 core\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 3) out;\n"
        "out vec4 c;\n"
        "void main() {\n"
        "    vec4 col = gl_PrimitiveIDIn == 0 ? vec4(1, 0, 0, 1) : gl_PrimitiveIDIn == 1 ? vec4(0, 1, 0, 1)\n"
        "                                                                       : vec4(0, 0, 1, 1);\n"
        "    for (int i = 0; i < 3; i++) { c = col; gl_Position = gl_in[i].gl_Position; EmitVertex(); }\n"
        "}\n";
    static const char *FS =
        "#version 450 core\n"
        "in vec4 c;\n"
        "out vec4 o;\n"
        "void main() { o = c; }\n";
    static const float xy[12] = { -1, -1,  0, -1,  -1, 1,   1, -1,  1, 1,  0, 1 };
    static const GLushort idx[7] = { 0, 1, 2, 0xFFFF, 3, 4, 5 };
    MGLTestTarget t;
    char log[1024];
    unsigned char *px;
    unsigned char l[4], r[4];
    GLuint vbo, ibo, vao, prog = linkStages(VS_POS, NULL, NULL, GS, FS, log, sizeof log);

    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) { glDeleteProgram(prog); return; }

    vao = makeVao(xy, 6, &vbo);
    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawElements(GL_TRIANGLE_STRIP, 7, GL_UNSIGNED_SHORT, NULL);
    glDisable(GL_PRIMITIVE_RESTART_FIXED_INDEX);

    px = mgl_read_rgba8(&t);
    mgl_pixel_at(px, &t, 4, 4, l);
    mgl_pixel_at(px, &t, 28, 28, r);
    free(px);
    CHECK_MSG(near8(l, 255, 0, 0, 255), "first triangle: %d %d %d, want id 0 (red)", l[0], l[1], l[2]);
    CHECK_MSG(near8(r, 0, 255, 0, 255), "triangle after the restart: %d %d %d, want id 1 (green)",
              r[0], r[1], r[2]);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    freeVao(vao, vbo);
    glDeleteBuffers(1, &ibo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 11.3.4.3, 11.3.4.4: streams need points output, and input arrays
// must match the input primitive
GPU_TEST(spec_core_vertex, geometry_streams_need_points_and_inputs_match_the_primitive)
{
    static const char *STREAM_LINES =
        "#version 450 core\n"
        "layout(points) in;\n"
        "layout(line_strip, max_vertices = 2) out;\n"
        "layout(stream = 1) out vec4 s;\n"
        "void main() { s = vec4(1.0); EmitStreamVertex(1); s = vec4(2.0); EmitStreamVertex(1); }\n";
    static const char *STREAM_POINTS =
        "#version 450 core\n"
        "layout(points) in;\n"
        "layout(points, max_vertices = 2) out;\n"
        "layout(stream = 1) out vec4 s;\n"
        "void main() { s = vec4(1.0); EmitStreamVertex(1); }\n";
    static const char *VS_V =
        "#version 450 core\n"
        "out vec4 v;\n"
        "void main() { v = vec4(1.0); gl_Position = vec4(0.0); }\n";
    static const char *WRONG_SIZE =
        "#version 450 core\n"
        "layout(triangles) in;\n"
        "layout(points, max_vertices = 1) out;\n"
        "in vec4 v[2];\n"
        "void main() { gl_Position = v[0] + v[1]; EmitVertex(); }\n";
    char log[1024];
    GLuint prog;

    prog = linkStages(VS_NONE, NULL, NULL, STREAM_LINES, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog == 0, "a stream geometry shader with line_strip output linked");
    glDeleteProgram(prog);

    prog = linkStages(VS_NONE, NULL, NULL, STREAM_POINTS, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog != 0, "a stream geometry shader with points output did not link: %s", log);
    glDeleteProgram(prog);

    prog = linkStages(VS_V, NULL, NULL, WRONG_SIZE, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog == 0, "a two-element input array with triangles linked");
    glDeleteProgram(prog);
    mgl_drain_errors();
}

// GL 4.6 core 11.3.4.6: the layer and viewport provoking vertex queries name a convention
GPU_TEST(spec_core_vertex, layer_and_viewport_provoking_vertex_queries_name_a_convention)
{
    static const GLenum pnames[2] = { GL_LAYER_PROVOKING_VERTEX, GL_VIEWPORT_INDEX_PROVOKING_VERTEX };

    for (int i = 0; i < 2; i++)
    {
        GLint v = -1;

        glGetIntegerv(pnames[i], &v);
        CHECK_MSG(v == GL_PROVOKING_VERTEX || v == GL_FIRST_VERTEX_CONVENTION ||
                  v == GL_LAST_VERTEX_CONVENTION || v == GL_UNDEFINED_VERTEX,
                  "pname 0x%x gave 0x%x", pnames[i], v);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}
