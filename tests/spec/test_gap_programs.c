/*
 * test_gap_programs.c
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
 * More GLSL program API rules from chapter 7 of the GL 4.6 core spec: program
 * and shader lifetimes while in use or shared, uniform enumeration and
 * locations for arrays, matrices and structs, the uniform setters and their
 * errors, initializers, uniform block layout queries and block data read
 * through a buffer range, and vertex input queries.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"

#define NOT_FOUND (-12345)
#define UNUSED_NAME 4242u

static const char *VS_STRIP =
    "#version 460 core\n"
    "void main() {\n"
    "    const vec2 p[4] = vec2[4](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1));\n"
    "    gl_Position = vec4(p[gl_VertexID], 0.0, 1.0);\n"
    "}\n";

static const char *FS_GREEN =
    "#version 460 core\nlayout(location = 0) out vec4 o;\nvoid main() { o = vec4(0, 1, 0, 1); }\n";

static const char *FS_RED =
    "#version 460 core\nlayout(location = 0) out vec4 o;\nvoid main() { o = vec4(1, 0, 0, 1); }\n";

static const char *FS_UCOL =
    "#version 460 core\nuniform vec4 c;\nlayout(location = 0) out vec4 o;\nvoid main() { o = c; }\n";

static GLuint compileShader(GLenum type, const char *src)
{
    GLuint sh = glCreateShader(type);

    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    return sh;
}

// Links a and b; the shaders stay attached.
static GLuint linkWith(GLuint a, GLuint b)
{
    GLuint p = glCreateProgram();

    if (a)
        glAttachShader(p, a);
    if (b)
        glAttachShader(p, b);
    glLinkProgram(p);
    return p;
}

static GLuint build(const char *vs, const char *fs)
{
    char log[1024] = "";
    GLuint p = mgl_build_program(vs, fs, log, sizeof log);

    CHECK_MSG(p != 0, "link failed: %s", log);
    return p;
}

static GLint progi(GLuint p, GLenum pname)
{
    GLint v = NOT_FOUND;

    glGetProgramiv(p, pname, &v);
    return v;
}

static GLint shaderi(GLuint s, GLenum pname)
{
    GLint v = NOT_FOUND;

    glGetShaderiv(s, pname, &v);
    return v;
}

static GLint uniformi(GLuint p, const char *name, GLenum pname)
{
    GLuint idx = GL_INVALID_INDEX;
    GLint v = NOT_FOUND;

    glGetUniformIndices(p, 1, &name, &idx);
    if (idx != GL_INVALID_INDEX)
        glGetActiveUniformsiv(p, 1, &idx, pname, &v);
    return v;
}

static GLint blocki(GLuint p, const char *block, GLenum pname)
{
    GLuint idx = glGetUniformBlockIndex(p, block);
    GLint v = NOT_FOUND;

    if (idx != GL_INVALID_INDEX)
        glGetActiveUniformBlockiv(p, idx, pname, &v);
    return v;
}

// Draws a viewport-filling strip with the current program and returns the
// centre pixel of a 16x16 target.
static void drawCentre(unsigned char rgba[4])
{
    static const GLfloat clear[4] = { 0, 0, 0, 0 };
    MGLTestTarget t;
    GLuint vao = 0;
    unsigned char *px;

    memset(rgba, 0, 4);
    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    glClearBufferfv(GL_COLOR, 0, clear);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    px = mgl_read_rgba8(&t);
    if (px)
        mgl_pixel_at(px, &t, 8, 8, rgba);
    free(px);

    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

static int near4(const unsigned char *c, int r, int g, int b, int a)
{
    return abs(c[0] - r) <= 3 && abs(c[1] - g) <= 3 && abs(c[2] - b) <= 3 && abs(c[3] - a) <= 3;
}

#define CHECK_PX(c, r, g, b, a) \
    CHECK_MSG(near4(c, r, g, b, a), "pixel %d,%d,%d,%d, want %d,%d,%d,%d", \
              c[0], c[1], c[2], c[3], r, g, b, a)

#define CHECK_ERR(call, want) \
    do { mgl_drain_errors(); call; CHECK_MSG(glGetError() == (want), "%s: want 0x%x", #call, (unsigned)(want)); } while (0)

static int feq(float a, float b)
{
    return a - b < 0.001f && b - a < 0.001f;
}

/* ---------- 7.1-7.3 object lifetimes ---------- */

// GL 4.6 core 7.3: a program deleted while in use stays usable until replaced.
GPU_TEST(gap_programs, a_program_deleted_while_in_use_keeps_drawing_and_taking_uniforms)
{
    GLuint p = build(VS_STRIP, FS_UCOL);
    GLint loc, cur = 0;
    unsigned char c[4];

    if (!p)
        return;
    loc = glGetUniformLocation(p, "c");
    glUseProgram(p);
    glUniform4f(loc, 0, 1, 0, 1);
    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK(glIsProgram(p));
    CHECK_EQ_INT(progi(p, GL_DELETE_STATUS), GL_TRUE);
    glGetIntegerv(GL_CURRENT_PROGRAM, &cur);
    CHECK_EQ_INT(cur, (GLint)p);

    drawCentre(c);
    CHECK_PX(c, 0, 255, 0, 255);

    glUniform4f(loc, 0, 0, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    drawCentre(c);
    CHECK_PX(c, 0, 0, 255, 255);

    glUseProgram(0);
    CHECK(!glIsProgram(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.1, 7.3: one shader object may be attached to several programs;
// a deleted shader lives until the last program lets it go.
GPU_TEST(gap_programs, one_shader_serves_two_programs_and_dies_with_the_last)
{
    GLuint vs = compileShader(GL_VERTEX_SHADER, VS_STRIP);
    GLuint fg = compileShader(GL_FRAGMENT_SHADER, FS_GREEN);
    GLuint fr = compileShader(GL_FRAGMENT_SHADER, FS_RED);
    GLuint p1 = linkWith(vs, fg), p2 = linkWith(vs, fr);
    unsigned char c[4];

    CHECK_EQ_INT(progi(p1, GL_LINK_STATUS), GL_TRUE);
    CHECK_EQ_INT(progi(p2, GL_LINK_STATUS), GL_TRUE);
    glDeleteShader(vs);
    CHECK(glIsShader(vs));
    CHECK_EQ_INT(shaderi(vs, GL_DELETE_STATUS), GL_TRUE);

    glUseProgram(p1);
    drawCentre(c);
    CHECK_PX(c, 0, 255, 0, 255);
    glUseProgram(p2);
    drawCentre(c);
    CHECK_PX(c, 255, 0, 0, 255);
    glUseProgram(0);

    // the flagged shader is still attached, so a relink still works
    glLinkProgram(p1);
    CHECK_EQ_INT(progi(p1, GL_LINK_STATUS), GL_TRUE);

    glDeleteProgram(p1);
    CHECK(glIsShader(vs));
    glDeleteProgram(p2);
    CHECK(!glIsShader(vs));

    glDeleteShader(fg);
    glDeleteShader(fr);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.3: a successful relink of the current program takes effect at once.
GPU_TEST(gap_programs, relinking_the_current_program_changes_the_next_draw)
{
    GLuint vs = compileShader(GL_VERTEX_SHADER, VS_STRIP);
    GLuint fg = compileShader(GL_FRAGMENT_SHADER, FS_GREEN);
    GLuint fr = compileShader(GL_FRAGMENT_SHADER, FS_RED);
    GLuint p = linkWith(vs, fg);
    unsigned char c[4];

    glUseProgram(p);
    drawCentre(c);
    CHECK_PX(c, 0, 255, 0, 255);

    glDetachShader(p, fg);
    glAttachShader(p, fr);
    glLinkProgram(p);
    CHECK_EQ_INT(progi(p, GL_LINK_STATUS), GL_TRUE);
    drawCentre(c);
    CHECK_PX(c, 255, 0, 0, 255);

    glUseProgram(0);
    glDeleteProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fg);
    glDeleteShader(fr);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.3, 7.6, 7.6.2, 11.1.3.11: program-name errors of UseProgram,
// ValidateProgram, GetUniformLocation and UniformBlockBinding.
GPU_TEST(gap_programs, program_calls_refuse_bad_names_shaders_and_unlinked_programs)
{
    GLuint sh = glCreateShader(GL_FRAGMENT_SHADER);
    GLuint unlinked = glCreateProgram();
    GLint cur = -1, loc = 0;

    if (glIsProgram(UNUSED_NAME) || glIsShader(UNUSED_NAME))
        SKIP("test name already in use");

    CHECK_ERR(glUseProgram(UNUSED_NAME), GL_INVALID_VALUE);
    CHECK_ERR(glUseProgram(sh), GL_INVALID_OPERATION);
    CHECK_ERR(glUseProgram(unlinked), GL_INVALID_OPERATION);
    glGetIntegerv(GL_CURRENT_PROGRAM, &cur);
    CHECK_EQ_INT(cur, 0);

    CHECK_ERR(glValidateProgram(UNUSED_NAME), GL_INVALID_VALUE);
    CHECK_ERR(glValidateProgram(sh), GL_INVALID_OPERATION);
    CHECK_ERR(glValidateProgram(unlinked), GL_NO_ERROR);
    CHECK_EQ_INT(progi(unlinked, GL_VALIDATE_STATUS), GL_FALSE);

    CHECK_ERR(loc = glGetUniformLocation(unlinked, "c"), GL_INVALID_OPERATION);
    CHECK_EQ_INT(loc, -1);
    CHECK_ERR(glGetUniformLocation(sh, "c"), GL_INVALID_OPERATION);
    CHECK_ERR(glGetUniformLocation(UNUSED_NAME, "c"), GL_INVALID_VALUE);

    CHECK_ERR(glUniformBlockBinding(sh, 0, 0), GL_INVALID_OPERATION);
    CHECK_ERR(glUniformBlockBinding(UNUSED_NAME, 0, 0), GL_INVALID_VALUE);

    glDeleteShader(sh);
    glDeleteProgram(unlinked);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 7.3.1, 7.6 active uniforms and locations ---------- */

static const char *FS_AGG =
    "#version 460 core\n"
    "struct T { vec4 v; };\n"
    "struct S { vec2 a; float f[3]; T t[2]; };\n"
    "uniform mat3 m[2];\n"
    "uniform S s[2];\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() {\n"
    "    float x = m[0][0][0] + m[1][2][2];\n"
    "    x += s[0].a.x + s[0].f[0] + s[0].f[1] + s[0].f[2] + s[0].t[0].v.x + s[0].t[1].v.y;\n"
    "    x += s[1].a.x + s[1].f[0] + s[1].f[1] + s[1].f[2] + s[1].t[0].v.x + s[1].t[1].v.y;\n"
    "    o = vec4(x, 0.0, 0.0, 1.0);\n"
    "}\n";

// GL 4.6 core 7.3.1.1, 7.6: arrays of basic types are one active uniform named
// with "[0]"; struct members are listed one by one, per array element.
GPU_TEST(gap_programs, active_uniforms_name_arrays_matrices_and_struct_members)
{
    static const struct { const char *name; GLenum type; GLint size; } want[] = {
        { "m[0]", GL_FLOAT_MAT3, 2 },
        { "s[0].a", GL_FLOAT_VEC2, 1 },
        { "s[1].a", GL_FLOAT_VEC2, 1 },
        { "s[0].f[0]", GL_FLOAT, 3 },
        { "s[1].f[0]", GL_FLOAT, 3 },
        { "s[0].t[1].v", GL_FLOAT_VEC4, 1 },
        { "s[1].t[0].v", GL_FLOAT_VEC4, 1 },
    };
    GLuint p = build(VS_STRIP, FS_AGG);
    GLint n, i;
    size_t w;

    if (!p)
        return;
    n = progi(p, GL_ACTIVE_UNIFORMS);
    CHECK_EQ_INT(n, 9);
    CHECK_EQ_INT(progi(p, GL_ACTIVE_UNIFORM_MAX_LENGTH), (GLint)strlen("s[0].t[0].v") + 1);

    for (w = 0; w < sizeof want / sizeof want[0]; w++) {
        int found = 0;
        char seen[512] = "";

        for (i = 0; i < n; i++) {
            char name[64] = "";
            GLint size = 0;
            GLenum type = 0;

            glGetActiveUniform(p, (GLuint)i, sizeof name, NULL, &size, &type, name);
            strncat(seen, name, sizeof seen - strlen(seen) - 2);
            strcat(seen, " ");
            if (strcmp(name, want[w].name) == 0) {
                found = 1;
                CHECK_MSG(type == want[w].type, "%s type 0x%x", name, type);
                CHECK_MSG(size == want[w].size, "%s size %d, want %d", name, size, want[w].size);
            }
        }
        CHECK_MSG(found, "%s is not listed (have: %s)", want[w].name, seen);
    }
    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.3.1.1, 7.6.1: every array element and struct member has a
// location; writes with a count fill consecutive elements.
GPU_TEST(gap_programs, every_element_and_member_has_a_location_that_takes_writes)
{
    static const char *none[] = { "m[2]", "s[1].f[3]", "s[2].a", "s.a", "s[0]", "s[1].t[1]",
                                  "s[0].t[2].v", "gl_FragCoord", "nothing" };
    GLuint p = build(VS_STRIP, FS_AGG);
    GLfloat mats[18], got[9], two[2] = { 5, 6 }, v4[4];
    GLint m0, m1, f0, f1, f2, tv;
    unsigned char c[4];
    size_t i;

    if (!p)
        return;
    m0 = glGetUniformLocation(p, "m[0]");
    m1 = glGetUniformLocation(p, "m[1]");
    f0 = glGetUniformLocation(p, "s[1].f[0]");
    f1 = glGetUniformLocation(p, "s[1].f[1]");
    f2 = glGetUniformLocation(p, "s[1].f[2]");
    tv = glGetUniformLocation(p, "s[1].t[1].v");
    CHECK(m0 >= 0 && m1 >= 0 && m0 != m1);
    CHECK_EQ_INT(glGetUniformLocation(p, "m"), m0);
    CHECK_EQ_INT(glGetUniformLocation(p, "s[1].f"), f0);
    CHECK(f0 >= 0 && f1 >= 0 && f2 >= 0 && f0 != f1 && f1 != f2 && f0 != f2);
    CHECK(tv >= 0);
    for (i = 0; i < sizeof none / sizeof none[0]; i++)
        CHECK_MSG(glGetUniformLocation(p, none[i]) == -1, "%s has a location", none[i]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    if (m0 < 0 || m1 < 0 || f0 < 0 || f1 < 0 || f2 < 0 || tv < 0) {
        glDeleteProgram(p);
        return;
    }

    for (i = 0; i < 18; i++)
        mats[i] = (GLfloat)i * 0.01f;
    mats[17] = 0.25f;
    glUseProgram(p);
    glUniformMatrix3fv(m0, 2, GL_FALSE, mats);
    glGetUniformfv(p, m1, got);
    for (i = 0; i < 9; i++)
        CHECK_MSG(feq(got[i], mats[9 + i]), "m[1][%d] = %f", (int)i, got[i]);

    glUniform1fv(f1, 2, two);
    glGetUniformfv(p, f2, got);
    CHECK(feq(got[0], 6.0f));
    glGetUniformfv(p, f0, got);
    CHECK(feq(got[0], 0.0f));

    glUniform4f(tv, 0.0f, 0.25f, 0.0f, 0.0f);
    glGetUniformfv(p, tv, v4);
    CHECK(feq(v4[1], 0.25f));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // shader adds m[0][0][0] (0), m[1][2][2], s[1].f[2] and s[1].t[1].v.y
    two[0] = 0.0f;
    two[1] = 0.25f;
    glUniform1fv(f1, 2, two);
    drawCentre(c);
    CHECK_PX(c, 191, 0, 0, 255);

    glUseProgram(0);
    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 7.6.1 the setters ---------- */

// GL 4.6 core 7.6.1: bools take int, uint and float setters (0 is false);
// a double setter is refused.
GPU_TEST(gap_programs, bools_take_int_uint_and_float_setters_and_reach_the_shader)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform bool b1;\n"
        "uniform bvec2 b2;\n"
        "uniform bool ba[3];\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() {\n"
        "    o = vec4(b1 ? 1.0 : 0.0, (!b2.x && b2.y) ? 1.0 : 0.0,\n"
        "             (!ba[0] && ba[1] && !ba[2]) ? 1.0 : 0.0, 1.0);\n"
        "}\n";
    static const GLfloat fa[3] = { 0.0f, -1.5f, 0.0f };
    GLuint p = build(VS_STRIP, fs);
    GLint lb1, lb2, lba, iv[2] = { 0, 0 };
    GLfloat fv[2] = { -1, -1 };
    GLuint uv[1] = { 0 };
    unsigned char c[4];

    if (!p)
        return;
    lb1 = glGetUniformLocation(p, "b1");
    lb2 = glGetUniformLocation(p, "b2");
    lba = glGetUniformLocation(p, "ba");
    glUseProgram(p);
    glUniform1f(lb1, 0.25f);
    glUniform2ui(lb2, 0u, 9u);
    glUniform1fv(lba, 3, fa);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetUniformiv(p, lb1, iv);
    CHECK_EQ_INT(iv[0], 1);
    glGetUniformfv(p, lb2, fv);
    CHECK(feq(fv[0], 0.0f) && feq(fv[1], 1.0f));
    glGetUniformuiv(p, glGetUniformLocation(p, "ba[1]"), uv);
    CHECK_EQ_UINT(uv[0], 1u);

    drawCentre(c);
    CHECK_PX(c, 255, 255, 255, 255);

    CHECK_ERR(glUniform1d(lb1, 0.0), GL_INVALID_OPERATION);
    glGetUniformiv(p, lb1, iv);
    CHECK_EQ_INT(iv[0], 1);

    glUseProgram(0);
    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.6.1: samplers and images take only Uniform1i{v}, with a unit
// below the limit; a refused write leaves the value.
GPU_TEST(gap_programs, samplers_and_images_take_only_in_range_uniform1i)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform sampler2D s;\n"
        "layout(rgba8) uniform readonly image2D img;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = texture(s, vec2(0.5)) + imageLoad(img, ivec2(0)); }\n";
    GLuint p = build(VS_STRIP, fs);
    GLint ls, li, maxUnits = 0, maxImages = 0, v = -1;

    if (!p)
        return;
    glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &maxUnits);
    glGetIntegerv(GL_MAX_IMAGE_UNITS, &maxImages);
    ls = glGetUniformLocation(p, "s");
    li = glGetUniformLocation(p, "img");
    glUseProgram(p);
    glUniform1i(ls, 3);
    glUniform1i(li, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_ERR(glUniform1f(ls, 1.0f), GL_INVALID_OPERATION);
    CHECK_ERR(glUniform1ui(ls, 1u), GL_INVALID_OPERATION);
    CHECK_ERR(glUniform1i(ls, -1), GL_INVALID_VALUE);
    CHECK_ERR(glUniform1i(ls, maxUnits), GL_INVALID_VALUE);
    CHECK_ERR(glProgramUniform1i(p, ls, maxUnits), GL_INVALID_VALUE);
    glGetUniformiv(p, ls, &v);
    CHECK_EQ_INT(v, 3);

    CHECK_ERR(glUniform1f(li, 0.0f), GL_INVALID_OPERATION);
    CHECK_ERR(glUniform1i(li, maxImages), GL_INVALID_VALUE);
    glGetUniformiv(p, li, &v);
    CHECK_EQ_INT(v, 1);

    glUseProgram(0);
    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.6.1, 7.14: writes and reads need a location the program has.
GPU_TEST(gap_programs, uniform_reads_and_writes_need_a_location_the_program_has)
{
    GLuint p = build(VS_STRIP, FS_UCOL);
    GLuint unlinked = glCreateProgram();
    GLuint sh = glCreateShader(GL_VERTEX_SHADER);
    GLfloat buf[16];
    GLint loc;

    if (!p)
        return;
    loc = glGetUniformLocation(p, "c");
    CHECK(loc >= 0 && loc != 1000);
    glUseProgram(p);
    CHECK_ERR(glUniform4f(1000, 0, 0, 0, 0), GL_INVALID_OPERATION);
    CHECK_ERR(glUniform4f(loc + 1, 0, 0, 0, 0), GL_INVALID_OPERATION);
    CHECK_ERR(glProgramUniform4f(p, 1000, 0, 0, 0, 0), GL_INVALID_OPERATION);
    CHECK_ERR(glGetUniformfv(p, -1, buf), GL_INVALID_OPERATION);
    CHECK_ERR(glGetUniformfv(p, 1000, buf), GL_INVALID_OPERATION);
    CHECK_ERR(glGetUniformfv(unlinked, 0, buf), GL_INVALID_OPERATION);
    CHECK_ERR(glGetUniformfv(sh, 0, buf), GL_INVALID_OPERATION);
    if (!glIsProgram(UNUSED_NAME) && !glIsShader(UNUSED_NAME))
        CHECK_ERR(glGetUniformfv(UNUSED_NAME, 0, buf), GL_INVALID_VALUE);

    glUseProgram(0);
    glDeleteProgram(p);
    glDeleteProgram(unlinked);
    glDeleteShader(sh);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.6.1, 7.14: a transposed write to a non-square matrix array
// reaches every element and reads back column by column.
GPU_TEST(gap_programs, a_transposed_matrix_array_write_reaches_each_element)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform mat2x3 ma[2];\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = vec4(ma[1][1][2], ma[1][0][1], ma[0][1][0], 1.0); }\n";
    // two 3-row, 2-column matrices, row by row
    static const GLfloat rows[12] = { 0, 0.5f, 0, 0, 0, 0,
                                      0, 0, 0.25f, 0, 0, 1.0f };
    static const GLfloat want1[6] = { 0, 0.25f, 0, 0, 0, 1.0f };
    GLuint p = build(VS_STRIP, fs);
    GLfloat got[6];
    unsigned char c[4];
    int i;

    if (!p)
        return;
    glUseProgram(p);
    glUniformMatrix2x3fv(glGetUniformLocation(p, "ma"), 2, GL_TRUE, rows);
    glGetUniformfv(p, glGetUniformLocation(p, "ma[1]"), got);
    for (i = 0; i < 6; i++)
        CHECK_MSG(feq(got[i], want1[i]), "ma[1] value %d is %f, want %f", i, got[i], want1[i]);

    drawCentre(c);
    CHECK_PX(c, 255, 64, 128, 255);

    glUseProgram(0);
    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.6; GLSL 4.60 4.3.5: initializers set arrays, matrices, ints and
// bools at link.
GPU_TEST(gap_programs, initializers_set_arrays_matrices_ints_and_bools_at_link)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform float arr[3] = float[3](0.25, 0.5, 0.75);\n"
        "uniform mat2 m = mat2(1.0, 2.0, 3.0, 4.0);\n"
        "uniform ivec2 iv = ivec2(-3, 7);\n"
        "uniform bool bt = true;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() {\n"
        "    o = vec4(arr[0], arr[2] * arr[1] * 2.0, m[1][0] / 4.0,\n"
        "             (iv.x == -3 && iv.y == 7 && bt) ? 1.0 : 0.0);\n"
        "}\n";
    GLuint p = build(VS_STRIP, fs);
    GLfloat f[4];
    GLint i[2];
    unsigned char c[4];

    if (!p)
        return;
    glGetUniformfv(p, glGetUniformLocation(p, "arr[1]"), f);
    CHECK(feq(f[0], 0.5f));
    glGetUniformfv(p, glGetUniformLocation(p, "arr[2]"), f);
    CHECK(feq(f[0], 0.75f));
    glGetUniformfv(p, glGetUniformLocation(p, "m"), f);
    CHECK_MSG(feq(f[0], 1) && feq(f[1], 2) && feq(f[2], 3) && feq(f[3], 4),
              "m = %f %f %f %f", f[0], f[1], f[2], f[3]);
    glGetUniformiv(p, glGetUniformLocation(p, "iv"), i);
    CHECK(i[0] == -3 && i[1] == 7);
    glGetUniformiv(p, glGetUniformLocation(p, "bt"), i);
    CHECK_EQ_INT(i[0], 1);

    glUseProgram(p);
    drawCentre(c);
    CHECK_PX(c, 64, 191, 191, 255);

    glUseProgram(0);
    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GLSL 4.60 4.3.5: a uniform shared by two stages must agree in type and in
// its initializer, or the link fails.
GPU_TEST(gap_programs, a_uniform_that_differs_between_stages_fails_the_link)
{
    static const char *vsf =
        "#version 460 core\nuniform float k;\n"
        "void main() { gl_Position = vec4(k, 0.0, 0.0, 1.0); }\n";
    static const char *fsi =
        "#version 460 core\nuniform int k;\nlayout(location = 0) out vec4 o;\n"
        "void main() { o = vec4(float(k)); }\n";
    static const char *vs1 =
        "#version 460 core\nuniform float k = 1.0;\n"
        "void main() { gl_Position = vec4(k, 0.0, 0.0, 1.0); }\n";
    static const char *fs2 =
        "#version 460 core\nuniform float k = 2.0;\nlayout(location = 0) out vec4 o;\n"
        "void main() { o = vec4(k); }\n";
    GLuint v = compileShader(GL_VERTEX_SHADER, vsf), f = compileShader(GL_FRAGMENT_SHADER, fsi);
    GLuint p = linkWith(v, f);

    CHECK_MSG(progi(p, GL_LINK_STATUS) == GL_FALSE, "float k and int k linked");
    CHECK(progi(p, GL_INFO_LOG_LENGTH) > 1);
    glDeleteProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);

    v = compileShader(GL_VERTEX_SHADER, vs1);
    f = compileShader(GL_FRAGMENT_SHADER, fs2);
    p = linkWith(v, f);
    CHECK_MSG(progi(p, GL_LINK_STATUS) == GL_FALSE, "k = 1.0 and k = 2.0 linked");
    glDeleteProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 7.6.2 uniform blocks ---------- */

// GL 4.6 core 7.6.2.2, 7.6.2.3: member layout queries (row major, strides,
// offsets) and which stages use each block.
GPU_TEST(gap_programs, block_queries_report_majorness_strides_and_stage_use)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(std140, row_major) uniform B {\n"
        "    mat2x3 rm;\n"
        "    layout(column_major) mat3x2 cm;\n"
        "    vec3 v;\n"
        "    float f[2];\n"
        "};\n"
        "void main() {\n"
        "    const vec2 p[4] = vec2[4](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1));\n"
        "    gl_Position = vec4(p[gl_VertexID], rm[0][0] * 0.0, 1.0);\n"
        "}\n";
    static const char *fs =
        "#version 460 core\n"
        "layout(std140, row_major) uniform B {\n"
        "    mat2x3 rm;\n"
        "    layout(column_major) mat3x2 cm;\n"
        "    vec3 v;\n"
        "    float f[2];\n"
        "};\n"
        "layout(std140) uniform FOnly { vec4 fo; };\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = vec4(v.x + cm[0][0] + f[1], 0.0, 0.0, 1.0) + fo; }\n";
    static const struct { const char *name; GLint rowMajor, mstride, astride, offset; } want[] = {
        { "rm", 1, 16, 0, 0 },
        { "cm", 0, 16, 0, 48 },
        { "v", 0, 0, 0, 96 },
        { "f[0]", 0, 0, 16, 112 },
    };
    GLuint p = build(vs, fs);
    size_t i;

    if (!p)
        return;
    for (i = 0; i < sizeof want / sizeof want[0]; i++) {
        const char *n = want[i].name;

        CHECK_MSG(uniformi(p, n, GL_UNIFORM_IS_ROW_MAJOR) == want[i].rowMajor, "%s row major %d",
                  n, uniformi(p, n, GL_UNIFORM_IS_ROW_MAJOR));
        CHECK_MSG(uniformi(p, n, GL_UNIFORM_MATRIX_STRIDE) == want[i].mstride, "%s matrix stride %d",
                  n, uniformi(p, n, GL_UNIFORM_MATRIX_STRIDE));
        CHECK_MSG(uniformi(p, n, GL_UNIFORM_ARRAY_STRIDE) == want[i].astride, "%s array stride %d",
                  n, uniformi(p, n, GL_UNIFORM_ARRAY_STRIDE));
        CHECK_MSG(uniformi(p, n, GL_UNIFORM_OFFSET) == want[i].offset, "%s offset %d",
                  n, uniformi(p, n, GL_UNIFORM_OFFSET));
        CHECK_EQ_INT(uniformi(p, n, GL_UNIFORM_BLOCK_INDEX), (GLint)glGetUniformBlockIndex(p, "B"));
        CHECK_MSG(glGetUniformLocation(p, n) == -1, "block member %s has a location", n);
    }
    CHECK_EQ_INT(uniformi(p, "f[0]", GL_UNIFORM_SIZE), 2);
    CHECK_EQ_INT(progi(p, GL_ACTIVE_UNIFORMS), 5);

    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_DATA_SIZE), 144);
    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS), 4);
    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_REFERENCED_BY_VERTEX_SHADER), 1);
    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_REFERENCED_BY_FRAGMENT_SHADER), 1);
    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_REFERENCED_BY_GEOMETRY_SHADER), 0);
    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_REFERENCED_BY_TESS_CONTROL_SHADER), 0);
    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_REFERENCED_BY_COMPUTE_SHADER), 0);
    CHECK_EQ_INT(blocki(p, "FOnly", GL_UNIFORM_BLOCK_REFERENCED_BY_VERTEX_SHADER), 0);
    CHECK_EQ_INT(blocki(p, "FOnly", GL_UNIFORM_BLOCK_REFERENCED_BY_FRAGMENT_SHADER), 1);
    CHECK_EQ_INT(blocki(p, "FOnly", GL_UNIFORM_BLOCK_DATA_SIZE), 16);

    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.6: every member of a std140 or shared block is active, and so
// is a block no shader reads.
GPU_TEST(gap_programs, std140_and_shared_blocks_keep_unused_members_and_blocks_active)
{
    static const char *fs =
        "#version 460 core\n"
        "layout(std140) uniform A { vec4 used; vec4 unusedA; float unusedB[2]; };\n"
        "layout(shared) uniform Sh { vec4 shUsed; mat4 shUnused; };\n"
        "layout(std140) uniform Never { vec4 never; };\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = used + shUsed; }\n";
    static const char *members[] = { "used", "unusedA", "unusedB[0]", "shUsed", "shUnused", "never" };
    GLuint p = build(VS_STRIP, fs);
    size_t i;

    if (!p)
        return;
    CHECK_EQ_INT(progi(p, GL_ACTIVE_UNIFORM_BLOCKS), 3);
    CHECK(glGetUniformBlockIndex(p, "Never") != GL_INVALID_INDEX);
    for (i = 0; i < sizeof members / sizeof members[0]; i++) {
        GLuint idx = GL_INVALID_INDEX;

        glGetUniformIndices(p, 1, &members[i], &idx);
        CHECK_MSG(idx != GL_INVALID_INDEX, "%s is not active", members[i]);
    }
    CHECK_EQ_INT(uniformi(p, "unusedB[0]", GL_UNIFORM_SIZE), 2);
    CHECK_EQ_INT(blocki(p, "A", GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS), 3);
    CHECK_EQ_INT(blocki(p, "Sh", GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS), 2);
    CHECK_EQ_INT(blocki(p, "Never", GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS), 1);
    CHECK_EQ_INT(blocki(p, "Never", GL_UNIFORM_BLOCK_DATA_SIZE), 16);
    CHECK_EQ_INT(blocki(p, "A", GL_UNIFORM_BLOCK_DATA_SIZE), 64);

    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GLSL 4.60 4.4.5: a shared block declared the same way has the same layout in
// every program, whatever each program reads.
GPU_TEST(gap_programs, a_shared_block_has_the_same_layout_in_two_programs)
{
    static const char *fsA =
        "#version 460 core\n"
        "layout(shared) uniform Sh { float a; vec3 b; vec2 c; mat2 d; };\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = vec4(a); }\n";
    static const char *fsC =
        "#version 460 core\n"
        "layout(shared) uniform Sh { float a; vec3 b; vec2 c; mat2 d; };\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = vec4(c, d[1]); }\n";
    static const char *names[] = { "a", "b", "c", "d" };
    GLuint p1 = build(VS_STRIP, fsA), p2 = build(VS_STRIP, fsC);
    int i;

    if (!p1 || !p2) {
        glDeleteProgram(p1);
        glDeleteProgram(p2);
        return;
    }
    CHECK_EQ_INT(blocki(p1, "Sh", GL_UNIFORM_BLOCK_DATA_SIZE), blocki(p2, "Sh", GL_UNIFORM_BLOCK_DATA_SIZE));
    for (i = 0; i < 4; i++) {
        GLint o1 = uniformi(p1, names[i], GL_UNIFORM_OFFSET), o2 = uniformi(p2, names[i], GL_UNIFORM_OFFSET);

        CHECK_MSG(o1 == o2 && o1 >= 0, "%s offset %d and %d", names[i], o1, o2);
    }
    CHECK_EQ_INT(uniformi(p1, "d", GL_UNIFORM_MATRIX_STRIDE), uniformi(p2, "d", GL_UNIFORM_MATRIX_STRIDE));

    glDeleteProgram(p1);
    glDeleteProgram(p2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.6.2: UniformBlockBinding checks the block index and the binding.
GPU_TEST(gap_programs, uniform_block_binding_checks_the_index_and_the_binding)
{
    static const char *fs =
        "#version 460 core\n"
        "layout(std140, binding = 2) uniform B { vec4 c; };\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = c; }\n";
    GLuint p = build(VS_STRIP, fs);
    GLint maxBindings = 0;

    if (!p)
        return;
    glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &maxBindings);
    CHECK_ERR(glUniformBlockBinding(p, 1, 0), GL_INVALID_VALUE);
    CHECK_ERR(glUniformBlockBinding(p, GL_INVALID_INDEX, 0), GL_INVALID_VALUE);
    CHECK_ERR(glUniformBlockBinding(p, 0, (GLuint)maxBindings), GL_INVALID_VALUE);
    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_BINDING), 2);
    CHECK_ERR(glUniformBlockBinding(p, 0, (GLuint)maxBindings - 1), GL_NO_ERROR);
    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_BINDING), maxBindings - 1);

    glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.6.2.2, 6.1.1: an array of structs in a std140 block is laid
// out by the rules and read from a buffer range at an offset.
GPU_TEST(gap_programs, an_array_of_structs_in_a_block_reads_from_a_buffer_range)
{
    static const char *fs =
        "#version 460 core\n"
        "struct S { vec2 a; float b; };\n"
        "layout(std140) uniform B { S s[2]; vec4 tail; };\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = vec4(s[1].b, s[0].a.y, tail.z, 1.0); }\n";
    static const struct { const char *name; GLint offset; } want[] = {
        { "s[0].a", 0 }, { "s[0].b", 8 }, { "s[1].a", 16 }, { "s[1].b", 24 }, { "tail", 32 },
    };
    GLuint p = build(VS_STRIP, fs), buf = 0, bi;
    GLint align = 0;
    GLfloat *data;
    size_t i, nfloats;
    unsigned char c[4];

    if (!p)
        return;
    for (i = 0; i < sizeof want / sizeof want[0]; i++)
        CHECK_MSG(uniformi(p, want[i].name, GL_UNIFORM_OFFSET) == want[i].offset, "%s offset %d",
                  want[i].name, uniformi(p, want[i].name, GL_UNIFORM_OFFSET));
    CHECK_EQ_INT(blocki(p, "B", GL_UNIFORM_BLOCK_DATA_SIZE), 48);

    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &align);
    if (align < 16)
        align = 16;
    nfloats = (size_t)(align + 48) / 4;
    data = calloc(nfloats, sizeof *data);
    if (!data) {
        glDeleteProgram(p);
        return;
    }
    // junk before the range, so reading from offset 0 shows up
    for (i = 0; i < (size_t)align / 4; i++)
        data[i] = 0.9f;
    data[align / 4 + 6] = 1.0f;   // s[1].b
    data[align / 4 + 1] = 0.5f;   // s[0].a.y
    data[align / 4 + 10] = 0.25f; // tail.z

    glGenBuffers(1, &buf);
    glBindBuffer(GL_UNIFORM_BUFFER, buf);
    glBufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)(nfloats * 4), data, GL_STATIC_DRAW);
    glBindBufferRange(GL_UNIFORM_BUFFER, 3, buf, align, 48);
    bi = glGetUniformBlockIndex(p, "B");
    glUniformBlockBinding(p, bi, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(p);
    drawCentre(c);
    CHECK_PX(c, 255, 128, 64, 255);

    glUseProgram(0);
    glBindBufferBase(GL_UNIFORM_BUFFER, 3, 0);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glDeleteBuffers(1, &buf);
    glDeleteProgram(p);
    free(data);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 11.1.1 vertex inputs ---------- */

// GL 4.6 core 11.1.1, 7.3.1.1: a matrix input is one active attribute, an
// array input is named with "[0]", and each element has its own location.
GPU_TEST(gap_programs, matrix_and_array_inputs_are_listed_and_located_by_element)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(location = 0) in mat3 m;\n"
        "layout(location = 3) in vec2 arr[2];\n"
        "layout(location = 5) in vec4 p;\n"
        "out vec4 col;\n"
        "void main() {\n"
        "    const vec2 q[4] = vec2[4](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1));\n"
        "    gl_Position = vec4(q[gl_VertexID], 0.0, 1.0);\n"
        "    col = vec4(arr[1], m[2][2], 1.0) + 0.0 * (p + vec4(m[0][0] + arr[0].x));\n"
        "}\n";
    static const char *fs =
        "#version 460 core\nin vec4 col;\nlayout(location = 0) out vec4 o;\nvoid main() { o = col; }\n";
    static const struct { const char *name; GLenum type; GLint size; } want[] = {
        { "m", GL_FLOAT_MAT3, 1 }, { "arr[0]", GL_FLOAT_VEC2, 2 }, { "p", GL_FLOAT_VEC4, 1 },
    };
    GLuint pr = build(vs, fs);
    GLint n, i, user = 0;
    size_t w;
    unsigned char c[4];

    if (!pr)
        return;
    n = progi(pr, GL_ACTIVE_ATTRIBUTES);
    for (w = 0; w < sizeof want / sizeof want[0]; w++) {
        int found = 0;
        char seen[512] = "";

        for (i = 0; i < n; i++) {
            char name[64] = "";
            GLint size = 0;
            GLenum type = 0;

            glGetActiveAttrib(pr, (GLuint)i, sizeof name, NULL, &size, &type, name);
            strncat(seen, name, sizeof seen - strlen(seen) - 2);
            strcat(seen, " ");
            if (w == 0 && strncmp(name, "gl_", 3) != 0)
                user++;
            if (strcmp(name, want[w].name) == 0) {
                found = 1;
                CHECK_MSG(type == want[w].type, "%s type 0x%x", name, type);
                CHECK_MSG(size == want[w].size, "%s size %d, want %d", name, size, want[w].size);
            }
        }
        CHECK_MSG(found, "%s is not listed (have: %s)", want[w].name, seen);
    }
    CHECK_EQ_INT(user, 3);

    CHECK_EQ_INT(glGetAttribLocation(pr, "m"), 0);
    CHECK_EQ_INT(glGetAttribLocation(pr, "arr"), 3);
    CHECK_EQ_INT(glGetAttribLocation(pr, "arr[0]"), 3);
    CHECK_EQ_INT(glGetAttribLocation(pr, "arr[1]"), 4);
    CHECK_EQ_INT(glGetAttribLocation(pr, "arr[2]"), -1);
    CHECK_EQ_INT(glGetAttribLocation(pr, "p"), 5);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // m's third column is location 2
    glVertexAttrib2f(4, 1.0f, 0.5f);
    glVertexAttrib3f(2, 0.0f, 0.0f, 0.25f);
    glUseProgram(pr);
    drawCentre(c);
    CHECK_PX(c, 255, 128, 64, 255);

    glUseProgram(0);
    glVertexAttrib4f(4, 0, 0, 0, 1);
    glVertexAttrib4f(2, 0, 0, 0, 1);
    glDeleteProgram(pr);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 7.1 shader source ---------- */

// GL 4.6 core 7.1, 7.14: ShaderSource joins the strings, honouring each
// length (negative means null-terminated).
GPU_TEST(gap_programs, shader_source_joins_strings_by_their_lengths)
{
    static const char *s0 = "#version 460 core\nlayout(location = 0) out vec4 o;\n";
    static const char *s1 = "void main() { o = vec4(0, 1, 0, 1); }\nGARBAGE";
    static const char *s2 = "\n";
    const char *strs[3] = { s0, s1, s2 };
    GLint lens[3] = { -1, (GLint)strlen(s1) - 7, -1 };
    char want[256], got[256] = "";
    GLuint vs = compileShader(GL_VERTEX_SHADER, VS_STRIP), fs = glCreateShader(GL_FRAGMENT_SHADER), p;
    GLsizei len = -1;
    unsigned char c[4];

    snprintf(want, sizeof want, "%s%.*s%s", s0, lens[1], s1, s2);
    glShaderSource(fs, 3, strs, lens);
    CHECK_EQ_INT(shaderi(fs, GL_SHADER_SOURCE_LENGTH), (GLint)strlen(want) + 1);
    glGetShaderSource(fs, sizeof got, &len, got);
    CHECK_EQ_INT(len, (GLint)strlen(want));
    CHECK_STR_EQ(got, want);

    glCompileShader(fs);
    CHECK_EQ_INT(shaderi(fs, GL_COMPILE_STATUS), GL_TRUE);
    p = linkWith(vs, fs);
    CHECK_EQ_INT(progi(p, GL_LINK_STATUS), GL_TRUE);
    glUseProgram(p);
    drawCentre(c);
    CHECK_PX(c, 0, 255, 0, 255);

    glUseProgram(0);
    glDeleteProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GLSL 4.60 4.1.4: double arithmetic keeps double precision however long the shader.
GPU_TEST(gap_programs, a_shader_with_hundreds_of_double_operations_keeps_double_precision)
{
    static const char *cs =
        "#version 450 core\n"
        "layout(local_size_x = 32) in;\n"
        "layout(std430, binding = 0) buffer B { dvec4 d[32]; dvec4 sum[32]; };\n"
        "#define S(k) acc = acc * dvec4(1.0 + 1.0e-9 * double(k)) + d[(id + uint(k)) & 31u];\n"
        "#define S8(k) S(k) S(k + 1) S(k + 2) S(k + 3) S(k + 4) S(k + 5) S(k + 6) S(k + 7)\n"
        "#define S64(k) S8(k) S8(k + 8) S8(k + 16) S8(k + 24) S8(k + 32) S8(k + 40) S8(k + 48) S8(k + 56)\n"
        "void main() {\n"
        "    uint id = gl_LocalInvocationID.x;\n"
        "    dvec4 acc = dvec4(0.0);\n"
        "    S64(0) S64(64) S64(128) S64(192)\n"
        "    sum[id] = acc;\n"
        "}\n";
    double data[64 * 4], *got;
    GLuint sh, prog, buf;
    GLint ok = 0;
    int bad = 0;

    for (int i = 0; i < 32 * 4; i++)
        data[i] = 1.0 + (double)i * 1.0e-12;
    memset(data + 32 * 4, 0, 32 * 4 * sizeof(double));

    sh = compileShader(GL_COMPUTE_SHADER, cs);
    prog = linkWith(sh, 0);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    CHECK_MSG(ok, "compute program did not link");
    if (!ok)
        return;

    glGenBuffers(1, &buf);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof data, data, GL_DYNAMIC_READ);
    glUseProgram(prog);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    got = glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 32 * 4 * sizeof(double), 32 * 4 * sizeof(double), GL_MAP_READ_BIT);
    CHECK_MSG(got != NULL, "could not map the result");

    for (int id = 0; got && id < 32; id++)
        for (int c = 0; c < 4; c++)
        {
            double acc = 0.0;

            for (int k = 0; k < 256; k++)
                acc = acc * (1.0 + 1.0e-9 * (double)k) + data[((id + k) & 31) * 4 + c];
            if (got[id * 4 + c] != got[id * 4 + c] || (got[id * 4 + c] - acc) / acc > 1e-13 ||
                (acc - got[id * 4 + c]) / acc > 1e-13)
                bad++;
        }
    CHECK_EQ_INT(bad, 0);

    glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
    glUseProgram(0);
    glDeleteBuffers(1, &buf);
    glDeleteProgram(prog);
    glDeleteShader(sh);
}
