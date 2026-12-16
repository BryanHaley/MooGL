/*
 * test_gap_vertex_data.c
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
 * Buffer contents and vertex input as draws see them: attribute formats and
 * their conversions, default components, strides and offsets, input locations
 * and components, instancing with divisors and base instance, base vertex,
 * range and multi draws, 32-bit indices, restart index comparison, maps,
 * copies and clears read by later draws, and vertex array object switching.
 * Attribute values are read back with transform feedback; draw commands are
 * checked by drawing one-pixel points.
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <math.h>

#include "mgl_test.h"
#include "harness.h"

static const char *FS_WHITE =
    "#version 450 core\n"
    "out vec4 o;\n"
    "void main() { o = vec4(1.0); }\n";

static const char *FS_COLOR =
    "#version 450 core\n"
    "in vec4 c;\n"
    "out vec4 o;\n"
    "void main() { o = c; }\n";

// p is a pixel position in a 16x16 target
static const char *VS_POINT =
    "#version 450 core\n"
    "layout(location = 0) in vec2 p;\n"
    "void main() { gl_Position = vec4((p + 0.5) / 8.0 - 1.0, 0.0, 1.0); }\n";

static GLuint compileOne(GLenum type, const char *src, char *log, int log_size)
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

// glTransformFeedbackVaryings has to come before the link.
static GLuint captureProgram(const char *vs, const char *const *names, int count)
{
    char log[2048] = "";
    GLuint v = compileOne(GL_VERTEX_SHADER, vs, log, sizeof log);
    GLuint f = compileOne(GL_FRAGMENT_SHADER, FS_WHITE, log, sizeof log);
    GLuint prog;
    GLint ok = 0;

    if (!v || !f)
    {
        CHECK_MSG(0, "capture shader did not compile: %s", log);
        if (v) glDeleteShader(v);
        if (f) glDeleteShader(f);
        return 0;
    }

    prog = glCreateProgram();
    glAttachShader(prog, v);
    glAttachShader(prog, f);
    glTransformFeedbackVaryings(prog, count, names, GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(prog);
    glDeleteShader(v);
    glDeleteShader(f);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        glGetProgramInfoLog(prog, sizeof log, NULL, log);
        CHECK_MSG(0, "capture program did not link: %s", log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

static GLuint g_cap;

static void captureBegin(GLuint prog, GLsizeiptr bytes)
{
    unsigned char *fill = malloc((size_t)bytes);

    memset(fill, 0xAB, (size_t)bytes);
    glUseProgram(prog);
    glGenBuffers(1, &g_cap);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, g_cap);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, bytes, fill, GL_DYNAMIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, g_cap);
    free(fill);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
}

// Reads the capture back through a read map, with no finish in between.
static void captureEnd(void *out, GLsizeiptr bytes)
{
    void *p;

    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    p = glMapBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, bytes, GL_MAP_READ_BIT);
    CHECK_MSG(p != NULL, "could not map the capture buffer");
    if (p)
        memcpy(out, p, (size_t)bytes);
    else
        memset(out, 0xAB, (size_t)bytes);
    glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 0);
    glDeleteBuffers(1, &g_cap);
    g_cap = 0;
    glUseProgram(0);
}

static GLuint newVao(void)
{
    GLuint vao = 0;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    return vao;
}

static GLuint newBuffer(GLenum target, GLsizeiptr size, const void *data)
{
    GLuint b = 0;

    glGenBuffers(1, &b);
    glBindBuffer(target, b);
    glBufferData(target, size, data, GL_STATIC_DRAW);
    return b;
}

static void dropVao(GLuint vao)
{
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

#define CHECK_VEC4(got, x, y, z, w, tol, what)                                          \
    CHECK_MSG(fabsf((got)[0] - (x)) <= (tol) && fabsf((got)[1] - (y)) <= (tol) &&       \
              fabsf((got)[2] - (z)) <= (tol) && fabsf((got)[3] - (w)) <= (tol),         \
              "%s: got (%g, %g, %g, %g), want (%g, %g, %g, %g)", what,                  \
              (got)[0], (got)[1], (got)[2], (got)[3],                                    \
              (double)(x), (double)(y), (double)(z), (double)(w))

#define CHECK_IVEC4(got, x, y, z, w, what)                                                \
    CHECK_MSG((got)[0] == (x) && (got)[1] == (y) && (got)[2] == (z) && (got)[3] == (w),   \
              "%s: got (%lld, %lld, %lld, %lld), want (%lld, %lld, %lld, %lld)", what,     \
              (long long)(got)[0], (long long)(got)[1], (long long)(got)[2],               \
              (long long)(got)[3], (long long)(x), (long long)(y), (long long)(z),         \
              (long long)(w))

/* ---------- pixel helpers for draw command tests ---------- */

static GLuint g_point_prog;

static int pointsBegin(MGLTestTarget *t)
{
    char log[2048] = "";

    g_point_prog = mgl_build_program(VS_POINT, FS_WHITE, log, sizeof log);
    CHECK_MSG(g_point_prog != 0, "point program did not link: %s", log);
    if (!g_point_prog || !mgl_target_create(t, 16, 16, GL_RGBA8, 0))
    {
        if (g_point_prog) glDeleteProgram(g_point_prog);
        CHECK_MSG(0, "no 16x16 target");
        return 0;
    }
    mgl_target_bind(t);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(g_point_prog);
    return 1;
}

static void pointsEnd(MGLTestTarget *t)
{
    glUseProgram(0);
    glDeleteProgram(g_point_prog);
    g_point_prog = 0;
    mgl_target_destroy(t);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// Bit x of want says whether pixel (x, y) should be lit.
static void checkRow(const MGLTestTarget *t, const unsigned char *px, int y, unsigned want,
                     const char *what)
{
    unsigned got = 0;
    unsigned char c[4];

    for (int x = 0; x < 16; x++)
    {
        mgl_pixel_at(px, t, x, y, c);
        if (c[1] > 128)
            got |= 1u << x;
    }
    CHECK_MSG(got == want, "%s: row %d lit 0x%04x, want 0x%04x", what, y, got, want);
}

static void readRow(const MGLTestTarget *t, int y, unsigned want, const char *what)
{
    unsigned char *px = mgl_read_rgba8(t);

    CHECK(px != NULL);
    if (px)
        checkRow(t, px, y, want, what);
    free(px);
}

/* ---------- attribute formats (10.3.5, 2.3.5) ---------- */

static const char *VS_FOUR_VEC4 =
    "#version 450 core\n"
    "layout(location = 0) in vec4 a0;\n"
    "layout(location = 1) in vec4 a1;\n"
    "layout(location = 2) in vec4 a2;\n"
    "layout(location = 3) in vec4 a3;\n"
    "out vec4 v0; out vec4 v1; out vec4 v2; out vec4 v3;\n"
    "void main() { v0 = a0; v1 = a1; v2 = a2; v3 = a3; gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";

static const char *const FOUR_NAMES[] = { "v0", "v1", "v2", "v3" };

// GL 4.6 core 2.3.5.1 equation 2.2: f = max(c / (2^(b-1) - 1), -1)
GPU_TEST(gap_vertex_data, signed_normalized_minimums_clamp_to_minus_one)
{
    unsigned char data[32];
    GLbyte b[4] = { -128, -127, 127, 0 };
    GLshort s[4] = { -32768, -32767, 32767, 0 };
    GLint i[4] = { INT32_MIN, -INT32_MAX, INT32_MAX, 0 };
    GLuint packed = 0x200u | (0x201u << 10) | (0x1FFu << 20) | (2u << 30);
    GLuint prog, vao, vbo;
    float got[16];

    memcpy(data + 0, b, 4);
    memcpy(data + 4, s, 8);
    memcpy(data + 12, i, 16);
    memcpy(data + 28, &packed, 4);

    if (!(prog = captureProgram(VS_FOUR_VEC4, FOUR_NAMES, 4))) return;
    vao = newVao();
    vbo = newBuffer(GL_ARRAY_BUFFER, sizeof data, data);
    glVertexAttribPointer(0, 4, GL_BYTE, GL_TRUE, 0, (void *)0);
    glVertexAttribPointer(1, 4, GL_SHORT, GL_TRUE, 0, (void *)4);
    glVertexAttribPointer(2, 4, GL_INT, GL_TRUE, 0, (void *)12);
    glVertexAttribPointer(3, 4, GL_INT_2_10_10_10_REV, GL_TRUE, 0, (void *)28);
    for (int k = 0; k < 4; k++) glEnableVertexAttribArray(k);

    captureBegin(prog, sizeof got);
    glDrawArrays(GL_POINTS, 0, 1);
    captureEnd(got, sizeof got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_VEC4(got + 0, -1.0f, -1.0f, 1.0f, 0.0f, 1e-6f, "normalized bytes");
    CHECK_VEC4(got + 4, -1.0f, -1.0f, 1.0f, 0.0f, 1e-6f, "normalized shorts");
    CHECK_VEC4(got + 8, -1.0f, -1.0f, 1.0f, 0.0f, 1e-6f, "normalized ints");
    CHECK_VEC4(got + 12, -1.0f, -1.0f, 1.0f, -1.0f, 1e-6f, "normalized INT_2_10_10_10_REV");

    dropVao(vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

// GL 4.6 core 10.3.2: the normalized flag is ignored for half, fixed and float-packed types
GPU_TEST(gap_vertex_data, half_fixed_and_11_11_10_arrays_convert_and_ignore_normalized)
{
    unsigned char data[48];
    GLushort h4[4] = { 0x3E00, 0xC000, 0x7BFF, 0x3400 };   // 1.5, -2, 65504, 0.25
    GLushort h2[2] = { 0x3C00, 0xB800 };                   // 1, -0.5
    GLint fx3[3] = { 0x18000, (GLint)0xFFFF0000u, 0x4000 }; // 1.5, -1, 0.25
    // x = 1.0 and y = 2.5 as 11-bit floats, z = 0.5 as a 10-bit float
    GLuint uf = 0x3C0u | (0x410u << 11) | (0x1C0u << 22);
    GLuint prog, vao, vbo;
    float got[16];

    memset(data, 0, sizeof data);
    memcpy(data + 0, h4, 8);
    memcpy(data + 8, h2, 4);
    memcpy(data + 12, fx3, 12);
    memcpy(data + 24, &uf, 4);

    if (!(prog = captureProgram(VS_FOUR_VEC4, FOUR_NAMES, 4))) return;
    vao = newVao();
    vbo = newBuffer(GL_ARRAY_BUFFER, sizeof data, data);
    glVertexAttribPointer(0, 4, GL_HALF_FLOAT, GL_TRUE, 0, (void *)0);
    glVertexAttribPointer(1, 2, GL_HALF_FLOAT, GL_TRUE, 0, (void *)8);
    glVertexAttribPointer(2, 3, GL_FIXED, GL_TRUE, 0, (void *)12);
    glVertexAttribPointer(3, 3, GL_UNSIGNED_INT_10F_11F_11F_REV, GL_TRUE, 0, (void *)24);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    for (int k = 0; k < 4; k++) glEnableVertexAttribArray(k);

    captureBegin(prog, sizeof got);
    glDrawArrays(GL_POINTS, 0, 1);
    captureEnd(got, sizeof got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_VEC4(got + 0, 1.5f, -2.0f, 65504.0f, 0.25f, 0.0f, "half x4");
    CHECK_VEC4(got + 4, 1.0f, -0.5f, 0.0f, 1.0f, 0.0f, "half x2");
    CHECK_VEC4(got + 8, 1.5f, -1.0f, 0.25f, 1.0f, 0.0f, "fixed x3");
    CHECK_VEC4(got + 12, 1.0f, 2.5f, 0.5f, 1.0f, 0.0f, "UNSIGNED_INT_10F_11F_11F_REV");

    dropVao(vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

// GL 4.6 core 10.3.5: missing y, z, w come from the array as 0, 0, 1, not the current value
GPU_TEST(gap_vertex_data, short_arrays_fill_missing_components_with_zero_zero_one)
{
    static const char *vs =
        "#version 450 core\n"
        "layout(location = 0) in vec4 a0;\n"
        "layout(location = 1) in vec4 a1;\n"
        "layout(location = 2) in vec4 a2;\n"
        "layout(location = 3) in ivec4 a3;\n"
        "layout(location = 4) in dvec4 a4;\n"
        "out vec4 v0; out vec4 v1; out vec4 v2; out vec4 v3; out vec4 v4;\n"
        "void main() { v0 = a0; v1 = a1; v2 = a2; v3 = vec4(a3); v4 = vec4(a4);\n"
        "              gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    static const char *const names[] = { "v0", "v1", "v2", "v3", "v4" };
    unsigned char data[32];
    GLfloat f = 7.0f;
    GLubyte ub[2] = { 255, 0 };
    GLshort s[3] = { -3, 4, 5 };
    GLint iv[2] = { -9, 10 };
    GLdouble d = 2.5;
    GLuint prog, vao, vbo;
    float got[20];

    memset(data, 0, sizeof data);
    memcpy(data + 0, &f, 4);
    memcpy(data + 4, ub, 2);
    memcpy(data + 8, s, 6);
    memcpy(data + 16, iv, 8);
    memcpy(data + 24, &d, 8);

    if (!(prog = captureProgram(vs, names, 5))) return;
    vao = newVao();
    for (int k = 0; k < 3; k++) glVertexAttrib4f(k, 9.0f, 9.0f, 9.0f, 9.0f);
    glVertexAttribI4i(3, 9, 9, 9, 9);
    glVertexAttribL4d(4, 9.0, 9.0, 9.0, 9.0);

    vbo = newBuffer(GL_ARRAY_BUFFER, sizeof data, data);
    glVertexAttribPointer(0, 1, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glVertexAttribPointer(1, 2, GL_UNSIGNED_BYTE, GL_TRUE, 0, (void *)4);
    glVertexAttribPointer(2, 3, GL_SHORT, GL_FALSE, 0, (void *)8);
    glVertexAttribIPointer(3, 2, GL_INT, 0, (void *)16);
    glVertexAttribLPointer(4, 1, GL_DOUBLE, 0, (void *)24);
    for (int k = 0; k < 5; k++) glEnableVertexAttribArray(k);

    captureBegin(prog, sizeof got);
    glDrawArrays(GL_POINTS, 0, 1);
    captureEnd(got, sizeof got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_VEC4(got + 0, 7.0f, 0.0f, 0.0f, 1.0f, 0.0f, "float size 1");
    CHECK_VEC4(got + 4, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, "normalized ubyte size 2");
    CHECK_VEC4(got + 8, -3.0f, 4.0f, 5.0f, 1.0f, 0.0f, "short size 3");
    CHECK_VEC4(got + 12, -9.0f, 10.0f, 0.0f, 1.0f, 0.0f, "integer int size 2");
    CHECK_VEC4(got + 16, 2.5f, 0.0f, 0.0f, 1.0f, 0.0f, "double size 1");

    for (int k = 0; k < 3; k++) glVertexAttrib4f(k, 0.0f, 0.0f, 0.0f, 1.0f);
    glVertexAttribI4i(3, 0, 0, 0, 1);
    glVertexAttribL4d(4, 0.0, 0.0, 0.0, 1.0);
    dropVao(vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

// GL 4.6 core 10.3.2 table 10.3: integer inputs keep the value, signed types sign-extend
GPU_TEST(gap_vertex_data, integer_inputs_sign_extend_signed_and_zero_extend_unsigned)
{
    static const char *vs =
        "#version 450 core\n"
        "layout(location = 0) in ivec4 a0;\n"
        "layout(location = 1) in ivec4 a1;\n"
        "layout(location = 2) in ivec4 a2;\n"
        "layout(location = 3) in uvec4 a3;\n"
        "flat out ivec4 v0; flat out ivec4 v1; flat out ivec4 v2; flat out uvec4 v3;\n"
        "void main() { v0 = a0; v1 = a1; v2 = a2; v3 = a3; gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    unsigned char data[28];
    GLbyte b[4] = { -56, 127, -128, 1 };
    GLubyte ub[4] = { 200, 255, 0, 1 };
    GLshort s[2] = { -32768, 32767 };
    GLuint u[4] = { 0xFFFFFFFFu, 0x80000000u, 7u, 0u };
    GLuint prog, vao, vbo;
    GLint got[16];

    memcpy(data + 0, b, 4);
    memcpy(data + 4, ub, 4);
    memcpy(data + 8, s, 4);
    memcpy(data + 12, u, 16);

    if (!(prog = captureProgram(vs, FOUR_NAMES, 4))) return;
    vao = newVao();
    vbo = newBuffer(GL_ARRAY_BUFFER, sizeof data, data);
    glVertexAttribIPointer(0, 4, GL_BYTE, 0, (void *)0);
    glVertexAttribIPointer(1, 4, GL_UNSIGNED_BYTE, 0, (void *)4);
    glVertexAttribIPointer(2, 2, GL_SHORT, 0, (void *)8);
    glVertexAttribIPointer(3, 4, GL_UNSIGNED_INT, 0, (void *)12);
    for (int k = 0; k < 4; k++) glEnableVertexAttribArray(k);

    captureBegin(prog, sizeof got);
    glDrawArrays(GL_POINTS, 0, 1);
    captureEnd(got, sizeof got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_IVEC4(got + 0, -56, 127, -128, 1, "byte into ivec4");
    CHECK_IVEC4(got + 4, 200, 255, 0, 1, "ubyte into ivec4");
    CHECK_IVEC4(got + 8, -32768, 32767, 0, 1, "short size 2 into ivec4");
    CHECK_IVEC4((GLuint *)got + 12, 0xFFFFFFFFu, 0x80000000u, 7u, 0u, "uint into uvec4");

    dropVao(vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

/* ---------- input locations and components (11.1.1) ---------- */

// GL 4.6 core 11.1.1 table 11.1: component qualifiers pick parts of one attribute
GPU_TEST(gap_vertex_data, component_qualifiers_split_one_attribute_between_inputs)
{
    static const char *vs =
        "#version 450 core\n"
        "layout(location = 0) in vec2 a;\n"
        "layout(location = 0, component = 2) in vec2 b;\n"
        "layout(location = 1, component = 1) in float c;\n"
        "layout(location = 1, component = 2) in vec2 d;\n"
        "out vec4 v0; out vec4 v1;\n"
        "void main() { v0 = vec4(a, b); v1 = vec4(c, d, 0.0); gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    static const GLfloat data[6] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f };
    GLuint prog, vao, vbo;
    float got[8];

    if (!(prog = captureProgram(vs, FOUR_NAMES, 2))) return;
    vao = newVao();
    vbo = newBuffer(GL_ARRAY_BUFFER, sizeof data, data);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, (void *)16);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);

    captureBegin(prog, sizeof got);
    glDrawArrays(GL_POINTS, 0, 1);
    captureEnd(got, sizeof got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_VEC4(got + 0, 1.0f, 2.0f, 3.0f, 4.0f, 0.0f, "xy and zw of attribute 0");
    // attribute 1 has size 2, so its z and w are 0 and 1
    CHECK_VEC4(got + 4, 6.0f, 0.0f, 1.0f, 0.0f, 0.0f, "y and zw of attribute 1");

    dropVao(vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

// GLSL 4.60 4.4.1: a dvec4 vertex input uses one location
GPU_TEST(gap_vertex_data, a_dvec4_input_takes_one_location_and_keeps_double_precision)
{
    static const char *vs =
        "#version 450 core\n"
        "layout(location = 0) in dvec4 d;\n"
        "layout(location = 1) in vec4 f;\n"
        "out vec4 v0; out vec4 v1;\n"
        "void main() {\n"
        "    v0 = vec4(float((d.x - 1.0LF) * 1099511627776.0LF), vec3(d.yzw));\n"
        "    v1 = f;\n"
        "    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n"
        "}\n";
    GLdouble dv[4] = { 1.0 + ldexp(1.0, -40), 2.0, 3.0, 4.0 };
    GLfloat fv[4] = { 5.0f, 6.0f, 7.0f, 8.0f };
    GLuint prog, vao, vbo[2];
    GLint loc0, loc1;
    float got[8];

    if (!(prog = captureProgram(vs, FOUR_NAMES, 2))) return;
    loc0 = glGetAttribLocation(prog, "d");
    loc1 = glGetAttribLocation(prog, "f");
    CHECK_EQ_INT(loc0, 0);
    CHECK_EQ_INT(loc1, 1);

    vao = newVao();
    vbo[0] = newBuffer(GL_ARRAY_BUFFER, sizeof dv, dv);
    glVertexAttribLPointer(0, 4, GL_DOUBLE, 0, (void *)0);
    vbo[1] = newBuffer(GL_ARRAY_BUFFER, sizeof fv, fv);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);

    captureBegin(prog, sizeof got);
    glDrawArrays(GL_POINTS, 0, 1);
    captureEnd(got, sizeof got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_VEC4(got + 0, 1.0f, 2.0f, 3.0f, 4.0f, 0.0f, "dvec4 at location 0");
    CHECK_VEC4(got + 4, 5.0f, 6.0f, 7.0f, 8.0f, 0.0f, "vec4 at location 1");

    dropVao(vao);
    glDeleteBuffers(2, vbo);
    glDeleteProgram(prog);
}

/* ---------- instancing (10.4) ---------- */

// GL 4.6 core 10.4: instanced element = floor(instance / divisor) + baseinstance;
// basevertex moves only per-vertex arrays and is part of gl_VertexID
GPU_TEST(gap_vertex_data, divisors_base_instance_and_base_vertex_pick_the_right_elements)
{
    static const char *vs =
        "#version 450 core\n"
        "layout(location = 0) in float a0;\n"
        "layout(location = 1) in float a1;\n"
        "layout(location = 2) in float a2;\n"
        "out vec4 v; out vec4 w;\n"
        "void main() { v = vec4(a0, a1, a2, 0.0); w = vec4(gl_InstanceID, gl_VertexID, 0.0, 0.0);\n"
        "              gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    static const char *const names[] = { "v", "w" };
    GLfloat per_vertex[4] = { 0.0f, 10.0f, 20.0f, 30.0f };
    GLfloat inst[16];
    GLushort idx[2] = { 0, 1 };
    GLuint prog, vao, vbo[2], ebo;
    float got[8 * 8];
    char what[64];

    for (int k = 0; k < 8; k++)
    {
        inst[k] = 100.0f + k;
        inst[8 + k] = 200.0f + k;
    }

    if (!(prog = captureProgram(vs, names, 2))) return;
    vao = newVao();
    vbo[0] = newBuffer(GL_ARRAY_BUFFER, sizeof per_vertex, per_vertex);
    glVertexAttribPointer(0, 1, GL_FLOAT, GL_FALSE, 0, (void *)0);
    vbo[1] = newBuffer(GL_ARRAY_BUFFER, sizeof inst, inst);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 0, (void *)32);
    glVertexAttribDivisor(1, 2);
    glVertexAttribDivisor(2, 1);
    for (int k = 0; k < 3; k++) glEnableVertexAttribArray(k);
    ebo = newBuffer(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx);

    captureBegin(prog, sizeof got);
    glDrawArraysInstancedBaseInstance(GL_POINTS, 1, 2, 4, 3);
    captureEnd(got, sizeof got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int k = 0; k < 4; k++)
        for (int j = 1; j <= 2; j++)
        {
            const float *g = got + ((k * 2) + (j - 1)) * 8;
            snprintf(what, sizeof what, "arrays: instance %d vertex %d", k, j);
            CHECK_VEC4(g, 10.0f * j, 100.0f + k / 2 + 3, 200.0f + k + 3, 0.0f, 0.0f, what);
            CHECK_VEC4(g + 4, (float)k, (float)j, 0.0f, 0.0f, 0.0f, what);
        }

    captureBegin(prog, 4 * 8 * sizeof(float));
    glDrawElementsInstancedBaseVertexBaseInstance(GL_POINTS, 2, GL_UNSIGNED_SHORT, (void *)0, 2, 2, 1);
    captureEnd(got, 4 * 8 * sizeof(float));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 2; i++)
        {
            const float *g = got + ((k * 2) + i) * 8;
            snprintf(what, sizeof what, "elements: instance %d index %d", k, i);
            CHECK_VEC4(g, 10.0f * (i + 2), 100.0f + k / 2 + 1, 200.0f + k + 1, 0.0f, 0.0f, what);
            CHECK_VEC4(g + 4, (float)k, (float)(i + 2), 0.0f, 0.0f, 0.0f, what);
        }

    dropVao(vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glDeleteBuffers(2, vbo);
    glDeleteBuffers(1, &ebo);
    glDeleteProgram(prog);
}

// GL 4.6 core 11.1.1: a mat4 input reads columns from four consecutive attributes
GPU_TEST(gap_vertex_data, an_instanced_mat4_input_reads_four_consecutive_arrays)
{
    static const char *vs =
        "#version 450 core\n"
        "layout(location = 1) in mat4 m;\n"
        "out vec4 v0; out vec4 v1; out vec4 v2; out vec4 v3;\n"
        "void main() { v0 = m[0]; v1 = m[1]; v2 = m[2]; v3 = m[3]; gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    GLfloat data[32];
    GLuint prog, vao, vbo;
    float got[32];
    char what[64];

    for (int k = 0; k < 2; k++)
        for (int c = 0; c < 4; c++)
            for (int r = 0; r < 4; r++)
                data[k * 16 + c * 4 + r] = (float)(100 * k + 10 * c + r);

    if (!(prog = captureProgram(vs, FOUR_NAMES, 4))) return;
    vao = newVao();
    vbo = newBuffer(GL_ARRAY_BUFFER, sizeof data, data);
    for (int c = 0; c < 4; c++)
    {
        glVertexAttribPointer(1 + c, 4, GL_FLOAT, GL_FALSE, 64, (void *)(uintptr_t)(16 * c));
        glVertexAttribDivisor(1 + c, 1);
        glEnableVertexAttribArray(1 + c);
    }

    captureBegin(prog, sizeof got);
    glDrawArraysInstanced(GL_POINTS, 0, 1, 2);
    captureEnd(got, sizeof got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int k = 0; k < 2; k++)
        for (int c = 0; c < 4; c++)
        {
            float b = (float)(100 * k + 10 * c);
            snprintf(what, sizeof what, "instance %d column %d", k, c);
            CHECK_VEC4(got + k * 16 + c * 4, b, b + 1, b + 2, b + 3, 0.0f, what);
        }

    dropVao(vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

/* ---------- strides and offsets (10.3.2, 10.3.9) ---------- */

// GL 4.6 core 10.3.2: pointer stride 0 means tightly packed; offset = binding offset + relative offset
GPU_TEST(gap_vertex_data, zero_pointer_stride_packs_tightly_and_offsets_add_up)
{
    static const char *vs =
        "#version 450 core\n"
        "layout(location = 0) in vec4 a0;\n"
        "layout(location = 1) in float a1;\n"
        "out vec4 v0; out vec4 v1;\n"
        "void main() { v0 = a0; v1 = vec4(a1); gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    GLfloat tight[9] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    GLfloat seq[16];
    GLuint prog, vao, vbo[2];
    GLint stride = -1, bstride = -1;
    float got[24];
    char what[32];

    for (int k = 0; k < 16; k++) seq[k] = (float)k;

    if (!(prog = captureProgram(vs, FOUR_NAMES, 2))) return;
    vao = newVao();
    vbo[0] = newBuffer(GL_ARRAY_BUFFER, sizeof tight, tight);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glEnableVertexAttribArray(0);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
    glGetIntegeri_v(GL_VERTEX_BINDING_STRIDE, 0, &bstride);
    CHECK_EQ_INT(stride, 0);
    CHECK_EQ_INT(bstride, 12);

    vbo[1] = newBuffer(GL_ARRAY_BUFFER, sizeof seq, seq);
    glVertexAttribFormat(1, 1, GL_FLOAT, GL_FALSE, 8);
    glVertexAttribBinding(1, 1);
    glBindVertexBuffer(1, vbo[1], 4, 16);
    glEnableVertexAttribArray(1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    captureBegin(prog, sizeof got);
    glDrawArrays(GL_POINTS, 0, 3);
    captureEnd(got, sizeof got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 3; i++)
    {
        snprintf(what, sizeof what, "tight vertex %d", i);
        CHECK_VEC4(got + i * 8, 3.0f * i + 1, 3.0f * i + 2, 3.0f * i + 3, 1.0f, 0.0f, what);
        // first element at 4 + 8 = byte 12, then every 16 bytes
        snprintf(what, sizeof what, "offset vertex %d", i);
        CHECK_VEC4(got + i * 8 + 4, 3.0f + 4 * i, 3.0f + 4 * i, 3.0f + 4 * i, 3.0f + 4 * i, 0.0f, what);
    }

    dropVao(vao);
    glDeleteBuffers(2, vbo);
    glDeleteProgram(prog);
}

// GL 4.6 core 10.3.2: strides of 3 and 6 bytes and a 2-byte offset are legal for these types
GPU_TEST(gap_vertex_data, odd_strides_and_two_byte_offsets_read_the_right_bytes)
{
    static const char *vs =
        "#version 450 core\n"
        "layout(location = 0) in uvec4 a0;\n"
        "layout(location = 1) in vec4 a1;\n"
        "flat out uvec4 v0; out vec4 v1;\n"
        "void main() { v0 = a0; v1 = a1; gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    GLubyte bytes[12];
    GLshort shorts[13];
    GLuint prog, vao, vbo[2];
    unsigned char raw[4 * 32];
    char what[32];

    // Metal wants 4-byte vertex strides, so a wrong path may trip validation
    if (!mgl_run_in_child("gap_vertex_data.odd_strides_and_two_byte_offsets_read_the_right_bytes",
                          mgl_metal_validation_env))
        return;

    for (int k = 0; k < 12; k++) bytes[k] = (GLubyte)(k + 1);
    for (int k = 0; k < 13; k++) shorts[k] = (GLshort)(k - 1);

    if (!(prog = captureProgram(vs, FOUR_NAMES, 2))) return;
    vao = newVao();
    vbo[0] = newBuffer(GL_ARRAY_BUFFER, sizeof bytes, bytes);
    glVertexAttribIPointer(0, 3, GL_UNSIGNED_BYTE, 0, (void *)0);
    vbo[1] = newBuffer(GL_ARRAY_BUFFER, sizeof shorts, shorts);
    glVertexAttribPointer(1, 3, GL_SHORT, GL_FALSE, 0, (void *)2);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);

    captureBegin(prog, sizeof raw);
    glDrawArrays(GL_POINTS, 0, 4);
    captureEnd(raw, sizeof raw);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 4; i++)
    {
        GLuint u[4];
        float f[4];

        memcpy(u, raw + i * 32, 16);
        memcpy(f, raw + i * 32 + 16, 16);
        snprintf(what, sizeof what, "ubyte3 vertex %d", i);
        CHECK_IVEC4(u, 3u * i + 1, 3u * i + 2, 3u * i + 3, 1u, what);
        snprintf(what, sizeof what, "short3 vertex %d", i);
        CHECK_VEC4(f, 3.0f * i, 3.0f * i + 1, 3.0f * i + 2, 1.0f, 0.0f, what);
    }

    dropVao(vao);
    glDeleteBuffers(2, vbo);
    glDeleteProgram(prog);
}

/* ---------- generic attribute 0 and VAO state (10.2, 10.3.1) ---------- */

// GL 4.6 core 10.2: in core, attribute 0 has a current value like any other
GPU_TEST(gap_vertex_data, a_disabled_attribute_zero_reads_its_current_value)
{
    static const char *vs =
        "#version 450 core\n"
        "layout(location = 0) in vec4 col;\n"
        "layout(location = 1) in vec2 p;\n"
        "out vec4 c;\n"
        "void main() { c = col; gl_Position = vec4((p + 0.5) / 8.0 - 1.0, 0.0, 1.0); }\n";
    static const GLfloat pos[2] = { 4.0f, 4.0f };
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    unsigned char *px, c[4];
    char log[1024];

    prog = mgl_build_program(vs, FS_COLOR, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not link: %s", log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        if (prog) glDeleteProgram(prog);
        return;
    }
    mgl_target_bind(&t);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);

    vao = newVao();
    vbo = newBuffer(GL_ARRAY_BUFFER, sizeof pos, pos);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glEnableVertexAttribArray(1);
    glDisableVertexAttribArray(0);
    glVertexAttrib4f(0, 0.0f, 0.0f, 1.0f, 1.0f);
    glDrawArrays(GL_POINTS, 0, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 4, 4, c);
        CHECK_MSG(c[0] < 10 && c[1] < 10 && c[2] > 245 && c[3] > 245,
                  "pixel (4,4) is (%d,%d,%d,%d), want blue from attribute 0", c[0], c[1], c[2], c[3]);
    }
    free(px);

    glVertexAttrib4f(0, 0.0f, 0.0f, 0.0f, 1.0f);
    glUseProgram(0);
    dropVao(vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 10.3.1: the element buffer is vertex array state, ARRAY_BUFFER is not
GPU_TEST(gap_vertex_data, switching_vertex_arrays_swaps_element_buffers_but_not_array_buffer)
{
    GLfloat pos[16];
    GLushort ia = 1, ib = 6;
    MGLTestTarget t;
    GLuint vao[2], vbo, ebo[2], other;
    GLint got = -1;

    for (int i = 0; i < 8; i++)
    {
        pos[i * 2] = (float)i;
        pos[i * 2 + 1] = 3.0f;
    }
    if (!pointsBegin(&t)) return;

    glGenVertexArrays(2, vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(2, ebo);
    glGenBuffers(1, &other);

    for (int k = 0; k < 2; k++)
    {
        glBindVertexArray(vao[k]);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        if (k == 0) glBufferData(GL_ARRAY_BUFFER, sizeof pos, pos, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (void *)0);
        glEnableVertexAttribArray(0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo[k]);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, 2, k ? &ib : &ia, GL_STATIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, other);

    glBindVertexArray(vao[0]);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &got);
    CHECK_EQ_INT(got, ebo[0]);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &got);
    CHECK_EQ_INT(got, other);
    glDrawElements(GL_POINTS, 1, GL_UNSIGNED_SHORT, (void *)0);

    glBindVertexArray(vao[1]);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &got);
    CHECK_EQ_INT(got, ebo[1]);
    glDrawElements(GL_POINTS, 1, GL_UNSIGNED_SHORT, (void *)0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    readRow(&t, 3, (1u << 1) | (1u << 6), "one point per vertex array");

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteVertexArrays(2, vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(2, ebo);
    glDeleteBuffers(1, &other);
    pointsEnd(&t);
}

/* ---------- draw commands (10.4, 10.3.6) ---------- */

static GLuint gridVbo(int count)
{
    GLfloat *pos = malloc(sizeof(GLfloat) * 2 * (size_t)count);
    GLuint b;

    for (int i = 0; i < count; i++)
    {
        pos[i * 2] = (float)(i % 16);
        pos[i * 2 + 1] = (float)(i / 16);
    }
    b = newBuffer(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(GLfloat) * 2 * count, pos);
    free(pos);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glEnableVertexAttribArray(0);
    return b;
}

// GL 4.6 core 10.4: DrawRangeElements draws the listed indices; basevertex adds after the fetch
GPU_TEST(gap_vertex_data, range_draws_with_and_without_base_vertex_draw_the_listed_vertices)
{
    static const GLushort idx[6] = { 5, 2, 7, 0, 1, 3 };
    MGLTestTarget t;
    GLuint vao, vbo, ebo;
    GLint most_i = 0, most_v = 0;

    glGetIntegerv(GL_MAX_ELEMENTS_INDICES, &most_i);
    glGetIntegerv(GL_MAX_ELEMENTS_VERTICES, &most_v);
    CHECK_MSG(most_i > 0 && most_v > 0, "MAX_ELEMENTS_INDICES %d, MAX_ELEMENTS_VERTICES %d",
              most_i, most_v);

    if (!pointsBegin(&t)) return;
    vao = newVao();
    vbo = gridVbo(16);
    ebo = newBuffer(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx);

    glDrawRangeElements(GL_POINTS, 2, 7, 3, GL_UNSIGNED_SHORT, (void *)0);
    glDrawRangeElementsBaseVertex(GL_POINTS, 0, 3, 3, GL_UNSIGNED_SHORT, (void *)6, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    readRow(&t, 0, (1u << 2) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 9) | (1u << 11),
            "range draws");

    dropVao(vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ebo);
    pointsEnd(&t);
}

// GL 4.6 core 10.4: multi draws run each listed draw, an empty one draws nothing
GPU_TEST(gap_vertex_data, multi_draws_run_every_listed_draw_with_its_own_base_vertex)
{
    static const GLushort idx[6] = { 19, 20, 26, 0, 1, 0 };
    const GLint first[3] = { 1, 6, 0 };
    const GLsizei count[3] = { 2, 3, 0 };
    const GLsizei ecount[2] = { 2, 1 };
    const void *off_a[2] = { (void *)0, (void *)4 };
    const void *off_b[2] = { (void *)6, (void *)10 };
    const GLint base[2] = { 37, 44 };
    MGLTestTarget t;
    GLuint vao, vbo, ebo;
    unsigned char *px;

    if (!pointsBegin(&t)) return;
    vao = newVao();
    vbo = gridVbo(48);
    ebo = newBuffer(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx);

    glMultiDrawArrays(GL_POINTS, first, count, 3);
    glMultiDrawElements(GL_POINTS, ecount, GL_UNSIGNED_SHORT, off_a, 2);
    glMultiDrawElementsBaseVertex(GL_POINTS, ecount, GL_UNSIGNED_SHORT, off_b, 2, base);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        checkRow(&t, px, 0, (1u << 1) | (1u << 2) | (1u << 6) | (1u << 7) | (1u << 8),
                 "MultiDrawArrays");
        checkRow(&t, px, 1, (1u << 3) | (1u << 4) | (1u << 10), "MultiDrawElements");
        checkRow(&t, px, 2, (1u << 5) | (1u << 6) | (1u << 12), "MultiDrawElementsBaseVertex");
    }
    free(px);

    dropVao(vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ebo);
    pointsEnd(&t);
}

// GL 4.6 core 10.4: UNSIGNED_INT indices and index + basevertex are not cut to 16 bits
GPU_TEST(gap_vertex_data, indices_and_base_vertices_past_65535_reach_their_vertices)
{
    enum { N = 70016 };
    GLubyte *pos = calloc(N, 4);
    unsigned char idx[12];
    GLuint ui[2] = { 70000, 70002 };
    GLushort us = 5;
    MGLTestTarget t;
    GLuint vao, vbo, ebo;
    unsigned char *px, c[4];

    // vertices a 16-bit wrap would hit sit at x 11, 12 and 13
    pos[70000 * 4] = 3;  pos[70000 * 4 + 1] = 1;
    pos[70002 * 4] = 5;  pos[70002 * 4 + 1] = 1;
    pos[70005 * 4] = 7;  pos[70005 * 4 + 1] = 1;
    pos[4464 * 4] = 11;  pos[4464 * 4 + 1] = 1;
    pos[4466 * 4] = 12;  pos[4466 * 4 + 1] = 1;
    pos[4469 * 4] = 13;  pos[4469 * 4 + 1] = 1;
    memcpy(idx, ui, 8);
    memcpy(idx + 8, &us, 2);

    if (!pointsBegin(&t)) { free(pos); return; }
    vao = newVao();
    vbo = newBuffer(GL_ARRAY_BUFFER, (GLsizeiptr)N * 4, pos);
    free(pos);
    glVertexAttribPointer(0, 2, GL_UNSIGNED_BYTE, GL_FALSE, 4, (void *)0);
    glEnableVertexAttribArray(0);
    ebo = newBuffer(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx);

    glDrawElements(GL_POINTS, 2, GL_UNSIGNED_INT, (void *)0);
    glDrawElementsBaseVertex(GL_POINTS, 1, GL_UNSIGNED_SHORT, (void *)8, 70000);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        checkRow(&t, px, 1, (1u << 3) | (1u << 5) | (1u << 7), "large indices");
        mgl_pixel_at(px, &t, 0, 0, c);
        CHECK_MSG(c[1] < 128, "pixel (0,0) lit: an unused vertex was drawn");
    }
    free(px);

    dropVao(vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ebo);
    pointsEnd(&t);
}

// GL 4.6 core 10.3.6: the custom restart index is compared with the index value as is
GPU_TEST(gap_vertex_data, the_custom_restart_index_is_not_cut_to_the_index_type)
{
    GLubyte ub[3] = { 255, 3, 4 };
    GLushort us[3] = { 5, 6, 0 };
    GLushort fixed[3] = { 255, 0xFFFF, 7 };
    unsigned char idx[16];
    MGLTestTarget t;
    GLuint vao, vbo, ebo;
    unsigned char *px;

    memset(idx, 0, sizeof idx);
    memcpy(idx, ub, 3);
    memcpy(idx + 4, us, 4);
    memcpy(idx + 8, fixed, 6);

    if (!pointsBegin(&t)) return;
    vao = newVao();
    vbo = gridVbo(256);
    ebo = newBuffer(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx);
    glEnable(GL_PRIMITIVE_RESTART);

    // 0xFFFF never equals a ubyte index, so 255 is drawn
    glPrimitiveRestartIndex(0xFFFF);
    glDrawElements(GL_POINTS, 3, GL_UNSIGNED_BYTE, (void *)0);
    px = mgl_read_rgba8(&t);
    if (px)
    {
        checkRow(&t, px, 15, 1u << 15, "ubyte 255 with restart index 0xFFFF");
        checkRow(&t, px, 0, (1u << 3) | (1u << 4), "ubyte 3 and 4 with restart index 0xFFFF");
    }
    free(px);

    glClear(GL_COLOR_BUFFER_BIT);
    glPrimitiveRestartIndex(3);
    glDrawElements(GL_POINTS, 3, GL_UNSIGNED_BYTE, (void *)0);
    readRow(&t, 0, 1u << 4, "ubyte 3 with restart index 3");

    glClear(GL_COLOR_BUFFER_BIT);
    glPrimitiveRestartIndex(0x10005);
    glDrawElements(GL_POINTS, 2, GL_UNSIGNED_SHORT, (void *)4);
    readRow(&t, 0, (1u << 5) | (1u << 6), "ushort 5 with restart index 0x10005");

    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_PRIMITIVE_RESTART);
    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glDrawElements(GL_POINTS, 3, GL_UNSIGNED_SHORT, (void *)8);
    px = mgl_read_rgba8(&t);
    if (px)
    {
        checkRow(&t, px, 15, 1u << 15, "ushort 255 with the fixed index");
        checkRow(&t, px, 0, 1u << 7, "ushort 7 with the fixed index");
    }
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glPrimitiveRestartIndex(0);
    dropVao(vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ebo);
    pointsEnd(&t);
}

/* ---------- buffer contents seen by draws (6.2, 6.3, 6.5, 6.6) ---------- */

// GL 4.6 core 6.3: unsynchronized and invalidating write maps after a draw reach the next draw
GPU_TEST(gap_vertex_data, write_maps_after_a_draw_reach_the_next_draw)
{
    GLfloat p[2] = { 1.0f, 0.0f };
    MGLTestTarget t;
    GLuint vao, vbo;
    GLfloat *m;

    if (!pointsBegin(&t)) return;
    vao = newVao();
    vbo = newBuffer(GL_ARRAY_BUFFER, sizeof p, p);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glEnableVertexAttribArray(0);
    glDrawArrays(GL_POINTS, 0, 1);

    m = glMapBufferRange(GL_ARRAY_BUFFER, 0, 8, GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    CHECK(m != NULL);
    if (m) { m[0] = 5.0f; m[1] = 0.0f; }
    CHECK(glUnmapBuffer(GL_ARRAY_BUFFER) == GL_TRUE);
    glDrawArrays(GL_POINTS, 0, 1);

    m = glMapBufferRange(GL_ARRAY_BUFFER, 0, 8, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    CHECK(m != NULL);
    if (m) { m[0] = 9.0f; m[1] = 0.0f; }
    CHECK(glUnmapBuffer(GL_ARRAY_BUFFER) == GL_TRUE);
    glDrawArrays(GL_POINTS, 0, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        unsigned char *px = mgl_read_rgba8(&t), c[4];
        CHECK(px != NULL);
        if (px)
        {
            mgl_pixel_at(px, &t, 5, 0, c);
            CHECK_MSG(c[1] > 128, "the draw after the unsynchronized map missed pixel 5");
            mgl_pixel_at(px, &t, 9, 0, c);
            CHECK_MSG(c[1] > 128, "the draw after the invalidating map missed pixel 9");
        }
        free(px);
    }

    dropVao(vao);
    glDeleteBuffers(1, &vbo);
    pointsEnd(&t);
}

// GL 4.6 core 6.3: MapBuffer maps the whole store with flags from access
GPU_TEST(gap_vertex_data, map_buffer_maps_everything_and_reports_its_access)
{
    static const struct { GLenum access; GLint flags; } cases[3] = {
        { GL_READ_ONLY, GL_MAP_READ_BIT },
        { GL_WRITE_ONLY, GL_MAP_WRITE_BIT },
        { GL_READ_WRITE, GL_MAP_READ_BIT | GL_MAP_WRITE_BIT },
    };
    unsigned char data[16], back[16];
    GLuint b;

    for (int i = 0; i < 16; i++) data[i] = (unsigned char)(i + 1);
    b = newBuffer(GL_COPY_WRITE_BUFFER, sizeof data, data);

    for (int k = 0; k < 3; k++)
    {
        GLint access = 0, flags = 0, length = 0, offset = -1;
        unsigned char *p = glMapBuffer(GL_COPY_WRITE_BUFFER, cases[k].access);

        CHECK_MSG(p != NULL, "MapBuffer 0x%x returned NULL", cases[k].access);
        glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_BUFFER_ACCESS, &access);
        glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_BUFFER_ACCESS_FLAGS, &flags);
        glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_LENGTH, &length);
        glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_OFFSET, &offset);
        CHECK_EQ_UINT(access, cases[k].access);
        CHECK_EQ_UINT(flags, cases[k].flags);
        CHECK_EQ_INT(length, 16);
        CHECK_EQ_INT(offset, 0);

        if (p && cases[k].access == GL_READ_ONLY)
            CHECK_MSG(memcmp(p, data, 16) == 0, "READ_ONLY map does not show the data");
        if (p && cases[k].access == GL_WRITE_ONLY)
            p[15] = 0xEE;
        if (p && cases[k].access == GL_READ_WRITE)
        {
            CHECK_MSG(p[15] == 0xEE && p[0] == 1, "READ_WRITE map does not show the earlier write");
            p[0] = 0xDD;
        }
        CHECK(glUnmapBuffer(GL_COPY_WRITE_BUFFER) == GL_TRUE);
    }

    glGetBufferSubData(GL_COPY_WRITE_BUFFER, 0, 16, back);
    CHECK_MSG(back[0] == 0xDD && back[15] == 0xEE && back[7] == 8, "writes through MapBuffer lost");

    CHECK(glMapBuffer(GL_COPY_WRITE_BUFFER, GL_MAP_READ_BIT) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.5, 6.6: copies and clears land between the draws around them
GPU_TEST(gap_vertex_data, copies_and_clears_reach_vertex_and_index_buffers_in_order)
{
    GLfloat a[2] = { 3.0f, 0.0f }, b[2] = { 9.0f, 0.0f }, twelve[2] = { 12.0f, 0.0f };
    GLushort zero = 0, two = 2;
    MGLTestTarget t;
    GLuint vao[2], vbo[3], ebo, grid;
    unsigned char *px;

    if (!pointsBegin(&t)) return;

    vao[0] = newVao();
    vbo[0] = newBuffer(GL_ARRAY_BUFFER, sizeof a, a);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glEnableVertexAttribArray(0);
    vbo[1] = newBuffer(GL_COPY_READ_BUFFER, sizeof b, b);

    glDrawArrays(GL_POINTS, 0, 1);
    glBindBuffer(GL_COPY_WRITE_BUFFER, vbo[0]);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 8);
    glDrawArrays(GL_POINTS, 0, 1);
    glClearBufferSubData(GL_ARRAY_BUFFER, GL_RG32F, 0, 8, GL_RG, GL_FLOAT, twelve);
    glDrawArrays(GL_POINTS, 0, 1);

    vao[1] = newVao();
    grid = gridVbo(48);
    ebo = newBuffer(GL_ELEMENT_ARRAY_BUFFER, 2, &zero);
    vbo[2] = grid;
    glClearBufferData(GL_ELEMENT_ARRAY_BUFFER, GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT, &two);
    glDrawElements(GL_POINTS, 1, GL_UNSIGNED_SHORT, (void *)0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        checkRow(&t, px, 0, (1u << 2) | (1u << 3) | (1u << 9) | (1u << 12),
                 "draw, copy, draw, clear, draw, cleared-index draw");
    }
    free(px);

    glBindVertexArray(0);
    glDeleteVertexArrays(2, vao);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(3, vbo);
    glDeleteBuffers(1, &ebo);
    pointsEnd(&t);
}
