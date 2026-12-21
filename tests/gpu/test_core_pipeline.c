/*
 * test_core_pipeline.c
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
 * Core GL 4.5 pipeline tests: instancing, transform feedback, clip distances,
 * tessellation, geometry shaders, stencil, blending and framebuffer outputs.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "mgl_test.h"
#include "harness.h"

#ifndef GL_PATCHES
#define GL_PATCHES 0x000E
#endif

static const char *FS_GREEN =
    "#version 450 core\n"
    "out vec4 o;\n"
    "void main() { o = vec4(0.0, 1.0, 0.0, 1.0); }\n";

static const char *VS_PASS4 =
    "#version 450 core\n"
    "layout(location = 0) in vec4 p;\n"
    "void main() { gl_Position = p; }\n";

// Links the given stages (NULL to leave one out); 0 on failure with the log filled.
static GLuint linkStages(const char *vs, const char *tcs, const char *tes, const char *gs,
                         const char *fs, const char *const *xfb, int nxfb, GLenum xfbMode,
                         char *log, int logSize)
{
    const char *src[5] = { vs, tcs, tes, gs, fs };
    static const GLenum stage[5] = { GL_VERTEX_SHADER, GL_TESS_CONTROL_SHADER,
                                     GL_TESS_EVALUATION_SHADER, GL_GEOMETRY_SHADER,
                                     GL_FRAGMENT_SHADER };
    GLuint prog = glCreateProgram();
    GLint ok = 0;

    log[0] = 0;

    for (int i = 0; i < 5; i++)
    {
        GLuint sh;

        if (!src[i])
            continue;

        sh = glCreateShader(stage[i]);
        glShaderSource(sh, 1, &src[i], NULL);
        glCompileShader(sh);
        glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);

        if (!ok)
        {
            int n = snprintf(log, logSize, "stage %d: ", i);
            glGetShaderInfoLog(sh, logSize - n, NULL, log + n);
            glDeleteShader(sh);
            glDeleteProgram(prog);
            return 0;
        }

        glAttachShader(prog, sh);
        glDeleteShader(sh);
    }

    if (nxfb)
        glTransformFeedbackVaryings(prog, nxfb, xfb, xfbMode);

    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);

    if (!ok)
    {
        glGetProgramInfoLog(prog, logSize, NULL, log);
        glDeleteProgram(prog);
        return 0;
    }

    return prog;
}

// A VAO with one float attribute of comps components at location 0.
static GLuint makeVao(const float *data, GLsizeiptr bytes, int comps, GLuint *vbo)
{
    GLuint vao;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, vbo);
    glBindBuffer(GL_ARRAY_BUFFER, *vbo);
    glBufferData(GL_ARRAY_BUFFER, bytes, data, GL_STATIC_DRAW);
    glVertexAttribPointer(0, comps, GL_FLOAT, GL_FALSE, 0, NULL);
    glEnableVertexAttribArray(0);

    return vao;
}

// Checks one RGBA8 pixel; a negative want channel is not checked.
static void checkPixel(const unsigned char *px, const MGLTestTarget *t, int x, int y,
                       int r, int g, int b, int a, int tol, const char *what)
{
    unsigned char p[4];
    const int want[4] = { r, g, b, a };
    int bad = 0;

    mgl_pixel_at(px, t, x, y, p);

    for (int c = 0; c < 4; c++)
        if (want[c] >= 0 && abs(p[c] - want[c]) > tol)
            bad = 1;

    CHECK_MSG(!bad, "%s at (%d,%d): got %d %d %d %d, want %d %d %d %d",
              what, x, y, p[0], p[1], p[2], p[3], r, g, b, a);
}

static int unorm8(float v)
{
    v = v < 0 ? 0 : (v > 1 ? 1 : v);
    return (int)lroundf(v * 255.0f);
}

// Draws with the program and returns GL_PRIMITIVES_GENERATED, with rasterizer discard on.
static GLuint countPrimitives(GLuint prog, GLenum mode, GLint first, GLsizei count)
{
    GLuint q, n = 0;

    glGenQueries(1, &q);
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginQuery(GL_PRIMITIVES_GENERATED, q);
    glDrawArrays(mode, first, count);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glDisable(GL_RASTERIZER_DISCARD);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &n);
    glDeleteQueries(1, &q);
    glUseProgram(0);

    return n;
}

/* ---------- instancing ---------- */

// Instanced attributes with a divisor, and the base instance offsetting them
GPU_TEST(core_pipeline, instanced_attributes_step_per_instance_from_the_base_instance)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "layout(location = 1) in vec2 offset;\n"
        "layout(location = 2) in vec4 color;\n"
        "out vec4 vc;\n"
        "void main() { vc = color; gl_Position = vec4(pos + offset, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 450 core\n"
        "in vec4 vc;\n"
        "out vec4 o;\n"
        "void main() { o = vc; }\n";
    static const float square[12] = { -0.25f,-0.25f, 0.25f,-0.25f, 0.25f,0.25f,
                                      -0.25f,-0.25f, 0.25f,0.25f, -0.25f,0.25f };
    static const float offsets[8] = { -0.5f,-0.5f, 0.5f,-0.5f, -0.5f,0.5f, 0.5f,0.5f };
    static const float colors[16] = { 1,0,0,1, 0,1,0,1, 0,0,1,1, 1,1,1,1 };
    char log[2048];
    MGLTestTarget t;
    GLuint prog, vao, vbo[3];
    unsigned char *px;

    prog = linkStages(VS, NULL, NULL, NULL, FS, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;
    if (!mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    vao = makeVao(square, sizeof square, 2, &vbo[0]);
    glGenBuffers(2, &vbo[1]);
    glBindBuffer(GL_ARRAY_BUFFER, vbo[1]);
    glBufferData(GL_ARRAY_BUFFER, sizeof offsets, offsets, GL_STATIC_DRAW);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    glEnableVertexAttribArray(1);
    glVertexAttribDivisor(1, 1);
    glBindBuffer(GL_ARRAY_BUFFER, vbo[2]);
    glBufferData(GL_ARRAY_BUFFER, sizeof colors, colors, GL_STATIC_DRAW);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 0, NULL);
    glEnableVertexAttribArray(2);
    glVertexAttribDivisor(2, 1);

    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, 4);

    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 8, 8, 255, 0, 0, 255, 3, "instance 0");
    checkPixel(px, &t, 24, 8, 0, 255, 0, 255, 3, "instance 1");
    checkPixel(px, &t, 8, 24, 0, 0, 255, 255, 3, "instance 2");
    checkPixel(px, &t, 24, 24, 255, 255, 255, 255, 3, "instance 3");
    checkPixel(px, &t, 16, 16, 0, 0, 0, 255, 3, "between the squares");
    free(px);

    // two instances from base instance 2 read elements 2 and 3
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArraysInstancedBaseInstance(GL_TRIANGLES, 0, 6, 2, 2);

    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 8, 8, 0, 0, 0, 255, 3, "base 2: element 0 unused");
    checkPixel(px, &t, 24, 8, 0, 0, 0, 255, 3, "base 2: element 1 unused");
    checkPixel(px, &t, 8, 24, 0, 0, 255, 255, 3, "base 2: element 2");
    checkPixel(px, &t, 24, 24, 255, 255, 255, 255, 3, "base 2: element 3");
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(3, vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- transform feedback ping-pong ---------- */

#define SM_W 4
#define SM_N (SM_W * SM_W)
#define SM_ITERS 10

// Ping-pongs a spring-mass system between two buffers read back as a texture buffer
GPU_TEST(core_pipeline, transform_feedback_ping_pong_runs_a_spring_mass_system)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec4 position_mass;\n"
        "layout(location = 1) in vec3 velocity;\n"
        "layout(location = 2) in ivec4 connection;\n"
        "uniform samplerBuffer tex_position;\n"
        "out vec4 tf_position_mass;\n"
        "out vec3 tf_velocity;\n"
        "const float t = 0.07;\n"
        "const float k = 7.1;\n"
        "const vec3 gravity = vec3(0.0, -0.08, 0.0);\n"
        "const float c = 2.8;\n"
        "const float rest_length = 0.88;\n"
        "void main() {\n"
        "    vec3 p = position_mass.xyz;\n"
        "    float m = position_mass.w;\n"
        "    vec3 u = velocity;\n"
        "    vec3 F = gravity * m - c * u;\n"
        "    bool fixed_node = true;\n"
        "    for (int i = 0; i < 4; i++) {\n"
        "        if (connection[i] != -1) {\n"
        "            vec3 q = texelFetch(tex_position, connection[i]).xyz;\n"
        "            vec3 d = q - p;\n"
        "            float x = length(d);\n"
        "            F += -k * (rest_length - x) * normalize(d);\n"
        "            fixed_node = false;\n"
        "        }\n"
        "    }\n"
        "    if (fixed_node) F = vec3(0.0);\n"
        "    vec3 a = F / m;\n"
        "    vec3 s = u * t + 0.5 * a * t * t;\n"
        "    vec3 v = u + a * t;\n"
        "    s = clamp(s, vec3(-25.0), vec3(25.0));\n"
        "    tf_position_mass = vec4(p + s, m);\n"
        "    tf_velocity = v;\n"
        "}\n";
    static const char *const xfb[2] = { "tf_position_mass", "tf_velocity" };
    float pos[2][SM_N][4], vel[2][SM_N][3], got[SM_N][4];
    GLint conn[SM_N][4];
    char log[2048];
    GLuint prog, vao[2], pbuf[2], vbuf[2], cbuf, tex[2];
    int cur = 0, bad = 0;

    prog = linkStages(VS, NULL, NULL, NULL, NULL, xfb, 2, GL_SEPARATE_ATTRIBS, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    // top row fixed, the rest joined to their four neighbours
    for (int j = 0; j < SM_W; j++)
        for (int i = 0; i < SM_W; i++)
        {
            int n = j * SM_W + i;

            pos[0][n][0] = (float)i - 1.5f;
            pos[0][n][1] = 1.5f - (float)j;
            pos[0][n][2] = 0.1f * (float)((i * 3 + j) % 4);
            pos[0][n][3] = 1.0f + 0.25f * (float)(n % 3);
            vel[0][n][0] = vel[0][n][1] = vel[0][n][2] = 0.0f;

            for (int c = 0; c < 4; c++)
                conn[n][c] = -1;

            if (j == 0)
                continue;

            if (i > 0) conn[n][0] = n - 1;
            if (i < SM_W - 1) conn[n][1] = n + 1;
            conn[n][2] = n - SM_W;
            if (j < SM_W - 1) conn[n][3] = n + SM_W;
        }

    glGenBuffers(2, pbuf);
    glGenBuffers(2, vbuf);
    glGenBuffers(1, &cbuf);
    glGenTextures(2, tex);
    glGenVertexArrays(2, vao);

    glBindBuffer(GL_ARRAY_BUFFER, cbuf);
    glBufferData(GL_ARRAY_BUFFER, sizeof conn, conn, GL_STATIC_DRAW);

    for (int b = 0; b < 2; b++)
    {
        glBindBuffer(GL_ARRAY_BUFFER, pbuf[b]);
        glBufferData(GL_ARRAY_BUFFER, sizeof pos[0], b == 0 ? pos[0] : NULL, GL_DYNAMIC_COPY);
        glBindBuffer(GL_ARRAY_BUFFER, vbuf[b]);
        glBufferData(GL_ARRAY_BUFFER, sizeof vel[0], b == 0 ? vel[0] : NULL, GL_DYNAMIC_COPY);

        glBindVertexArray(vao[b]);
        glBindBuffer(GL_ARRAY_BUFFER, pbuf[b]);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, NULL);
        glEnableVertexAttribArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, vbuf[b]);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, NULL);
        glEnableVertexAttribArray(1);
        glBindBuffer(GL_ARRAY_BUFFER, cbuf);
        glVertexAttribIPointer(2, 4, GL_INT, 0, NULL);
        glEnableVertexAttribArray(2);

        glBindTexture(GL_TEXTURE_BUFFER, tex[b]);
        glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, pbuf[b]);
    }

    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "tex_position"), 0);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_RASTERIZER_DISCARD);

    for (int it = 0; it < SM_ITERS; it++)
    {
        glBindVertexArray(vao[it & 1]);
        glBindTexture(GL_TEXTURE_BUFFER, tex[it & 1]);
        glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, pbuf[(it + 1) & 1]);
        glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 1, vbuf[(it + 1) & 1]);
        glBeginTransformFeedback(GL_POINTS);
        glDrawArrays(GL_POINTS, 0, SM_N);
        glEndTransformFeedback();
    }

    glDisable(GL_RASTERIZER_DISCARD);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // the same steps on the CPU
    for (int it = 0; it < SM_ITERS; it++)
    {
        int nx = cur ^ 1;

        for (int n = 0; n < SM_N; n++)
        {
            const float *p = pos[cur][n], *u = vel[cur][n];
            float m = p[3], F[3], a[3];
            int fixed_node = 1;

            for (int c = 0; c < 3; c++)
                F[c] = (c == 1 ? -0.08f : 0.0f) * m - 2.8f * u[c];

            for (int i = 0; i < 4; i++)
            {
                const float *q;
                float d[3], x;

                if (conn[n][i] == -1)
                    continue;

                q = pos[cur][conn[n][i]];
                for (int c = 0; c < 3; c++) d[c] = q[c] - p[c];
                x = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                for (int c = 0; c < 3; c++) F[c] += -7.1f * (0.88f - x) * (d[c] / x);
                fixed_node = 0;
            }

            for (int c = 0; c < 3; c++)
            {
                float s;

                a[c] = fixed_node ? 0.0f : F[c] / m;
                s = u[c] * 0.07f + 0.5f * a[c] * 0.07f * 0.07f;
                s = s < -25.0f ? -25.0f : (s > 25.0f ? 25.0f : s);
                pos[nx][n][c] = p[c] + s;
                vel[nx][n][c] = u[c] + a[c] * 0.07f;
            }
            pos[nx][n][3] = m;
        }
        cur = nx;
    }

    glBindBuffer(GL_ARRAY_BUFFER, pbuf[SM_ITERS & 1]);
    glGetBufferSubData(GL_ARRAY_BUFFER, 0, sizeof got, got);

    for (int n = 0; n < SM_N; n++)
        for (int c = 0; c < 4; c++)
            if (fabsf(got[n][c] - pos[cur][n][c]) > 1e-3f && bad++ < 4)
                CHECK_MSG(0, "node %d component %d: got %f, want %f", n, c, got[n][c], pos[cur][n][c]);

    // the free nodes really moved
    CHECK(fabsf(pos[cur][SM_N - 1][1] - (-1.5f)) > 0.01f);

    glUseProgram(0);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 1, 0);
    glDeleteVertexArrays(2, vao);
    glDeleteTextures(2, tex);
    glDeleteBuffers(2, pbuf);
    glDeleteBuffers(2, vbuf);
    glDeleteBuffers(1, &cbuf);
    glDeleteProgram(prog);
}

/* ---------- clip distances ---------- */

#define CLIP_CELLS 32

// A plane distance and a sphere distance clip one mesh; each enable counts on its own
REAL_GPU_TEST(core_pipeline, two_clip_distances_cut_by_a_plane_and_a_sphere)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 p;\n"
        "const vec4 clip_plane = vec4(1.0, 1.0, 0.0, 0.5);\n"
        "const vec4 clip_sphere = vec4(0.3, 0.3, 0.0, 0.4);\n"
        "void main() {\n"
        "    vec4 position = vec4(p, 0.0, 1.0);\n"
        "    gl_ClipDistance[0] = dot(position, clip_plane);\n"
        "    gl_ClipDistance[1] = length(position.xyz / position.w - clip_sphere.xyz) - clip_sphere.w;\n"
        "    gl_Position = position;\n"
        "}\n";
    float *grid = malloc(sizeof(float) * CLIP_CELLS * CLIP_CELLS * 12);
    char log[2048];
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    int k = 0;

    for (int j = 0; j < CLIP_CELLS; j++)
        for (int i = 0; i < CLIP_CELLS; i++)
        {
            float x0 = -1.0f + 2.0f * i / CLIP_CELLS, x1 = -1.0f + 2.0f * (i + 1) / CLIP_CELLS;
            float y0 = -1.0f + 2.0f * j / CLIP_CELLS, y1 = -1.0f + 2.0f * (j + 1) / CLIP_CELLS;
            float q[12] = { x0,y0, x1,y0, x1,y1, x0,y0, x1,y1, x0,y1 };

            memcpy(grid + k, q, sizeof q);
            k += 12;
        }

    prog = linkStages(VS, NULL, NULL, NULL, FS_GREEN, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog || !mgl_target_create(&t, 64, 64, GL_RGBA8, 0))
    {
        free(grid);
        if (prog) glDeleteProgram(prog);
        return;
    }

    vao = makeVao(grid, sizeof(float) * k, 2, &vbo);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);

    for (int pass = 0; pass < 2; pass++)
    {
        unsigned char *px;
        int bad = 0;

        glEnable(GL_CLIP_DISTANCE0);
        if (pass == 0) glEnable(GL_CLIP_DISTANCE1);
        else glDisable(GL_CLIP_DISTANCE1);

        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, k / 2);
        px = mgl_read_rgba8(&t);

        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++)
            {
                float nx = (x + 0.5f) / 32.0f - 1.0f, ny = (y + 0.5f) / 32.0f - 1.0f;
                float d0 = nx + ny + 0.5f;
                float d1 = sqrtf((nx - 0.3f) * (nx - 0.3f) + (ny - 0.3f) * (ny - 0.3f)) - 0.4f;
                int in;
                unsigned char p[4];

                // skip pixels close to an edge
                if (fabsf(d0) < 0.1f || (pass == 0 && fabsf(d1) < 0.1f))
                    continue;

                in = d0 > 0 && (pass == 1 || d1 > 0);
                mgl_pixel_at(px, &t, x, y, p);

                if ((p[1] > 128) != in && bad++ < 4)
                    CHECK_MSG(0, "%s: pixel (%d,%d) green %d, want %s", pass ? "plane only" : "plane and sphere",
                              x, y, p[1], in ? "drawn" : "clipped");
            }
        CHECK_MSG(bad == 0, "%s: %d pixels wrong", pass ? "plane only" : "plane and sphere", bad);
        free(px);
    }

    glDisable(GL_CLIP_DISTANCE0);
    glDisable(GL_CLIP_DISTANCE1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
    free(grid);
}

/* ---------- tessellation ---------- */

// Quads, triangles and isolines with fixed levels make the counts the spec's rules give
REAL_GPU_TEST(core_pipeline, tessellated_primitive_counts_follow_the_levels)
{
    static const char *TCS4 =
        "#version 450 core\n"
        "layout(vertices = 4) out;\n"
        "uniform vec4 outer;\n"
        "uniform vec2 inner;\n"
        "void main() {\n"
        "    if (gl_InvocationID == 0) {\n"
        "        gl_TessLevelInner[0] = inner.x; gl_TessLevelInner[1] = inner.y;\n"
        "        gl_TessLevelOuter[0] = outer.x; gl_TessLevelOuter[1] = outer.y;\n"
        "        gl_TessLevelOuter[2] = outer.z; gl_TessLevelOuter[3] = outer.w;\n"
        "    }\n"
        "    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
        "}\n";
    static const char *TCS3 =
        "#version 450 core\n"
        "layout(vertices = 3) out;\n"
        "uniform vec4 outer;\n"
        "uniform vec2 inner;\n"
        "void main() {\n"
        "    if (gl_InvocationID == 0) {\n"
        "        gl_TessLevelInner[0] = inner.x;\n"
        "        gl_TessLevelOuter[0] = outer.x; gl_TessLevelOuter[1] = outer.y;\n"
        "        gl_TessLevelOuter[2] = outer.z;\n"
        "    }\n"
        "    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
        "}\n";
    static const char *TES_QUADS =
        "#version 450 core\n"
        "layout(quads) in;\n"
        "void main() {\n"
        "    vec4 p1 = mix(gl_in[0].gl_Position, gl_in[1].gl_Position, gl_TessCoord.x);\n"
        "    vec4 p2 = mix(gl_in[2].gl_Position, gl_in[3].gl_Position, gl_TessCoord.x);\n"
        "    gl_Position = mix(p1, p2, gl_TessCoord.y);\n"
        "}\n";
    static const char *TES_TRIS =
        "#version 450 core\n"
        "layout(triangles) in;\n"
        "void main() {\n"
        "    gl_Position = gl_TessCoord.x * gl_in[0].gl_Position + gl_TessCoord.y * gl_in[1].gl_Position\n"
        "                + gl_TessCoord.z * gl_in[2].gl_Position;\n"
        "}\n";
    static const char *TES_LINES =
        "#version 450 core\n"
        "layout(isolines) in;\n"
        "void main() {\n"
        "    vec4 p1 = mix(gl_in[0].gl_Position, gl_in[1].gl_Position, gl_TessCoord.x);\n"
        "    vec4 p2 = mix(gl_in[2].gl_Position, gl_in[3].gl_Position, gl_TessCoord.x);\n"
        "    gl_Position = mix(p1, p2, gl_TessCoord.y);\n"
        "}\n";
    // A triangulated patch with B boundary and I interior vertices has 2I + B - 2 triangles.
    // quads inner (9,7), outer (3,5,3,5): B = 16, I = 8 * 6 = 48 -> 110
    // triangles inner 5, outer 8: B = 24, I = 3 * 3 + 3 = 12 -> 46
    // isolines (5,5): 5 lines of 5 segments -> 25
    static const struct {
        const char *name;
        int verts;
        float outer[4], inner[2];
        GLuint want;
    } cases[3] = {
        { "quads", 4, { 3, 5, 3, 5 }, { 9, 7 }, 110 },
        { "triangles", 3, { 8, 8, 8, 0 }, { 5, 0 }, 46 },
        { "isolines", 4, { 5, 5, 0, 0 }, { 0, 0 }, 25 },
    };
    static const float patch[16] = { -1,-1,0,1, 1,-1,0,1, -1,1,0,1, 1,1,0,1 };
    const char *tcs[3] = { TCS4, TCS3, TCS4 }, *tes[3] = { TES_QUADS, TES_TRIS, TES_LINES };
    char log[2048];
    GLuint vao, vbo;

    vao = makeVao(patch, sizeof patch, 4, &vbo);

    for (int i = 0; i < 3; i++)
    {
        GLuint prog = linkStages(VS_PASS4, tcs[i], tes[i], NULL, FS_GREEN, NULL, 0, 0, log, sizeof log);
        GLuint n;

        CHECK_MSG(prog, "%s link: %s", cases[i].name, log);
        if (!prog) continue;

        glUseProgram(prog);
        glUniform4fv(glGetUniformLocation(prog, "outer"), 1, cases[i].outer);
        glUniform2fv(glGetUniformLocation(prog, "inner"), 1, cases[i].inner);
        glPatchParameteri(GL_PATCH_VERTICES, cases[i].verts);
        n = countPrimitives(prog, GL_PATCHES, 0, cases[i].verts);
        CHECK_MSG(n == cases[i].want, "%s: %u primitives generated, want %u", cases[i].name, n, cases[i].want);
        glDeleteProgram(prog);
    }

    glPatchParameteri(GL_PATCH_VERTICES, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
}

static void cubic(const float A[3], const float B[3], const float C[3], const float D[3],
                  float t, float out[3])
{
    for (int c = 0; c < 3; c++)
    {
        float e = A[c] + (B[c] - A[c]) * t, f = B[c] + (C[c] - B[c]) * t, g = C[c] + (D[c] - C[c]) * t;
        float h = e + (f - e) * t, i = f + (g - f) * t;

        out[c] = h + (i - h) * t;
    }
}

// A 16-point cubic Bezier patch evaluated in the evaluation stage matches the CPU
REAL_GPU_TEST(core_pipeline, bezier_patch_evaluates_to_the_cpu_surface)
{
    static const char *TCS =
        "#version 450 core\n"
        "layout(vertices = 16) out;\n"
        "void main() {\n"
        "    if (gl_InvocationID == 0) {\n"
        "        gl_TessLevelInner[0] = 4.0; gl_TessLevelInner[1] = 4.0;\n"
        "        gl_TessLevelOuter[0] = 4.0; gl_TessLevelOuter[1] = 4.0;\n"
        "        gl_TessLevelOuter[2] = 4.0; gl_TessLevelOuter[3] = 4.0;\n"
        "    }\n"
        "    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
        "}\n";
    static const char *TES =
        "#version 450 core\n"
        "layout(quads, equal_spacing, cw) in;\n"
        "out vec2 uv;\n"
        "vec4 quadratic_bezier(vec4 A, vec4 B, vec4 C, float t) {\n"
        "    return mix(mix(A, B, t), mix(B, C, t), t);\n"
        "}\n"
        "vec4 cubic_bezier(vec4 A, vec4 B, vec4 C, vec4 D, float t) {\n"
        "    return quadratic_bezier(mix(A, B, t), mix(B, C, t), mix(C, D, t), t);\n"
        "}\n"
        "vec4 evaluate_patch(vec2 at) {\n"
        "    vec4 P[4];\n"
        "    for (int i = 0; i < 4; i++)\n"
        "        P[i] = cubic_bezier(gl_in[i].gl_Position, gl_in[i + 4].gl_Position,\n"
        "                            gl_in[i + 8].gl_Position, gl_in[i + 12].gl_Position, at.y);\n"
        "    return cubic_bezier(P[0], P[1], P[2], P[3], at.x);\n"
        "}\n"
        "void main() { uv = gl_TessCoord.xy; gl_Position = evaluate_patch(gl_TessCoord.xy); }\n";
    static const char *const xfb[2] = { "gl_Position", "uv" };
    float cp[16][4], got[96][6];
    int seen[5][5] = { { 0 } }, bad = 0, missing = 0;
    char log[2048];
    GLuint prog, vao, vbo, tfb, q, written = 0;

    for (int i = 0; i < 16; i++)
    {
        cp[i][0] = (float)(i % 4) / 1.5f - 1.0f;
        cp[i][1] = (float)(i / 4) / 1.5f - 1.0f;
        cp[i][2] = 0.1f * (float)((i * 7) % 5) - 0.2f;
        cp[i][3] = 1.0f;
    }

    prog = linkStages(VS_PASS4, TCS, TES, NULL, FS_GREEN, xfb, 2, GL_INTERLEAVED_ATTRIBS, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    vao = makeVao(&cp[0][0], sizeof cp, 4, &vbo);
    glGenBuffers(1, &tfb);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, tfb);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, sizeof got, NULL, GL_STATIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, tfb);
    glGenQueries(1, &q);

    glUseProgram(prog);
    glPatchParameteri(GL_PATCH_VERTICES, 16);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q);
    glBeginTransformFeedback(GL_TRIANGLES);
    glDrawArrays(GL_PATCHES, 0, 16);
    glEndTransformFeedback();
    glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
    glDisable(GL_RASTERIZER_DISCARD);
    glPatchParameteri(GL_PATCH_VERTICES, 3);

    // levels 4 on a quad: B = 16, I = 9 -> 32 triangles
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &written);
    CHECK_EQ_UINT(written, 32);
    glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, sizeof got, got);

    for (int v = 0; v < 96; v++)
    {
        float u = got[v][4], w = got[v][5], P[4][3], want[3];
        int iu = (int)lroundf(u * 4), iw = (int)lroundf(w * 4);

        if (fabsf(u * 4 - iu) > 1e-4f || fabsf(w * 4 - iw) > 1e-4f || iu < 0 || iu > 4 || iw < 0 || iw > 4)
        {
            if (bad++ < 4) CHECK_MSG(0, "vertex %d: tess coord %f %f is not on the 4x4 grid", v, u, w);
            continue;
        }
        seen[iu][iw] = 1;

        for (int i = 0; i < 4; i++)
            cubic(cp[i], cp[i + 4], cp[i + 8], cp[i + 12], w, P[i]);
        cubic(P[0], P[1], P[2], P[3], u, want);

        if ((fabsf(got[v][0] - want[0]) > 1e-4f || fabsf(got[v][1] - want[1]) > 1e-4f ||
             fabsf(got[v][2] - want[2]) > 1e-4f || fabsf(got[v][3] - 1.0f) > 1e-4f) && bad++ < 4)
            CHECK_MSG(0, "vertex %d at (%g,%g): got %f %f %f %f, want %f %f %f 1", v, u, w,
                      got[v][0], got[v][1], got[v][2], got[v][3], want[0], want[1], want[2]);
    }

    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 5; j++)
            missing += !seen[i][j];
    CHECK_MSG(missing == 0, "%d of the 25 grid points never came out", missing);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glDeleteQueries(1, &q);
    glDeleteBuffers(1, &tfb);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

/* ---------- geometry shaders ---------- */

// A geometry shader that emits only triangles whose normal faces +z
GPU_TEST(core_pipeline, geometry_shader_drops_triangles_facing_away)
{
    static const char *GS =
        "#version 450 core\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 3) out;\n"
        "void main() {\n"
        "    vec3 ab = gl_in[1].gl_Position.xyz - gl_in[0].gl_Position.xyz;\n"
        "    vec3 ac = gl_in[2].gl_Position.xyz - gl_in[0].gl_Position.xyz;\n"
        "    vec3 normal = normalize(cross(ab, ac));\n"
        "    if (normal.z > 0.0) {\n"
        "        for (int i = 0; i < 3; i++) { gl_Position = gl_in[i].gl_Position; EmitVertex(); }\n"
        "        EndPrimitive();\n"
        "    }\n"
        "}\n";
    // one triangle per quadrant; bottom-left and top-right wind counter-clockwise
    static const float tris[4][12] = {
        { -0.9f,-0.9f,0,1, -0.1f,-0.9f,0,1, -0.5f,-0.1f,0,1 },
        {  0.1f,-0.9f,0,1,  0.5f,-0.1f,0,1,  0.9f,-0.9f,0,1 },
        { -0.9f, 0.1f,0,1, -0.5f, 0.9f,0,1, -0.1f, 0.1f,0,1 },
        {  0.1f, 0.1f,0,1,  0.9f, 0.1f,0,1,  0.5f, 0.9f,0,1 },
    };
    char log[2048];
    MGLTestTarget t;
    GLuint prog, vao, vbo, n;
    unsigned char *px;

    prog = linkStages(VS_PASS4, NULL, NULL, GS, FS_GREEN, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;
    if (!mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    vao = makeVao(&tris[0][0], sizeof tris, 4, &vbo);
    n = countPrimitives(prog, GL_TRIANGLES, 0, 12);
    CHECK_MSG(n == 2, "%u primitives generated, want 2", n);

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 12);

    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 8, 8, 0, 255, 0, 255, 3, "counter-clockwise, kept");
    checkPixel(px, &t, 24, 8, 0, 0, 0, 255, 3, "clockwise, dropped");
    checkPixel(px, &t, 8, 24, 0, 0, 0, 255, 3, "clockwise, dropped");
    checkPixel(px, &t, 24, 24, 0, 255, 0, 255, 3, "counter-clockwise, kept");
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

static GLuint captureGeometry(GLuint prog, GLenum xfbMode, GLenum drawMode, GLsizei count,
                              float *out, GLsizeiptr bytes, GLuint *generated)
{
    GLuint tfb, q[2], written = 0;

    glGenBuffers(1, &tfb);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, tfb);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, bytes, NULL, GL_STATIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, tfb);
    glGenQueries(2, q);

    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q[0]);
    glBeginQuery(GL_PRIMITIVES_GENERATED, q[1]);
    glBeginTransformFeedback(xfbMode);
    glDrawArrays(drawMode, 0, count);
    glEndTransformFeedback();
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
    glDisable(GL_RASTERIZER_DISCARD);
    glUseProgram(0);

    glGetQueryObjectuiv(q[0], GL_QUERY_RESULT, &written);
    glGetQueryObjectuiv(q[1], GL_QUERY_RESULT, generated);
    glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, bytes, out);

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glDeleteQueries(2, q);
    glDeleteBuffers(1, &tfb);

    return written;
}

// One triangle in, four out: corners pulled in and edge midpoints pushed out
GPU_TEST(core_pipeline, geometry_shader_splits_a_triangle_into_four)
{
    static const char *GS =
        "#version 450 core\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 12) out;\n"
        "const float stretch = 0.7;\n"
        "void make_face(vec3 a, vec3 b, vec3 c) {\n"
        "    gl_Position = vec4(a, 1.0); EmitVertex();\n"
        "    gl_Position = vec4(b, 1.0); EmitVertex();\n"
        "    gl_Position = vec4(c, 1.0); EmitVertex();\n"
        "    EndPrimitive();\n"
        "}\n"
        "void main() {\n"
        "    vec3 a = gl_in[0].gl_Position.xyz;\n"
        "    vec3 b = gl_in[1].gl_Position.xyz;\n"
        "    vec3 c = gl_in[2].gl_Position.xyz;\n"
        "    vec3 d = (a + b) * stretch;\n"
        "    vec3 e = (b + c) * stretch;\n"
        "    vec3 f = (c + a) * stretch;\n"
        "    a *= (2.0 - stretch);\n"
        "    b *= (2.0 - stretch);\n"
        "    c *= (2.0 - stretch);\n"
        "    make_face(a, d, f);\n"
        "    make_face(d, b, e);\n"
        "    make_face(e, c, f);\n"
        "    make_face(d, e, f);\n"
        "}\n";
    static const char *const xfb[1] = { "gl_Position" };
    static const float tri[3][4] = { { -0.5f,-0.4f,0.2f,1 }, { 0.6f,-0.3f,-0.1f,1 }, { 0.1f,0.7f,0.3f,1 } };
    float got[12][4], P[6][3];
    // a, b, c, d, e, f as indices into P
    static const int order[12] = { 0,3,5, 3,1,4, 4,2,5, 3,4,5 };
    char log[2048];
    GLuint prog, vao, vbo, gen = 0, written;
    int bad = 0;

    prog = linkStages(VS_PASS4, NULL, NULL, GS, FS_GREEN, xfb, 1, GL_INTERLEAVED_ATTRIBS, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    for (int c = 0; c < 3; c++)
    {
        P[0][c] = tri[0][c] * 1.3f;
        P[1][c] = tri[1][c] * 1.3f;
        P[2][c] = tri[2][c] * 1.3f;
        P[3][c] = (tri[0][c] + tri[1][c]) * 0.7f;
        P[4][c] = (tri[1][c] + tri[2][c]) * 0.7f;
        P[5][c] = (tri[2][c] + tri[0][c]) * 0.7f;
    }

    vao = makeVao(&tri[0][0], sizeof tri, 4, &vbo);
    written = captureGeometry(prog, GL_TRIANGLES, GL_TRIANGLES, 3, &got[0][0], sizeof got, &gen);
    CHECK_EQ_UINT(written, 4);
    CHECK_EQ_UINT(gen, 4);

    for (int v = 0; v < 12; v++)
    {
        const float *w = P[order[v]];

        if ((fabsf(got[v][0] - w[0]) > 1e-5f || fabsf(got[v][1] - w[1]) > 1e-5f ||
             fabsf(got[v][2] - w[2]) > 1e-5f || got[v][3] != 1.0f) && bad++ < 4)
            CHECK_MSG(0, "vertex %d: got %f %f %f %f, want %f %f %f 1", v,
                      got[v][0], got[v][1], got[v][2], got[v][3], w[0], w[1], w[2]);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

// Triangles in, line strips out: a line along each vertex normal and one along the face normal
GPU_TEST(core_pipeline, geometry_shader_draws_normals_as_lines)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec4 p;\n"
        "layout(location = 1) in vec3 n;\n"
        "out VS_OUT { vec3 normal; } vs_out;\n"
        "void main() { vs_out.normal = n; gl_Position = p; }\n";
    static const char *GS =
        "#version 450 core\n"
        "layout(triangles) in;\n"
        "layout(line_strip, max_vertices = 8) out;\n"
        "in VS_OUT { vec3 normal; } gs_in[];\n"
        "const float normal_length = 0.5;\n"
        "void main() {\n"
        "    for (int i = 0; i < 3; i++) {\n"
        "        gl_Position = gl_in[i].gl_Position; EmitVertex();\n"
        "        gl_Position = gl_in[i].gl_Position + vec4(gs_in[i].normal * normal_length, 0.0); EmitVertex();\n"
        "        EndPrimitive();\n"
        "    }\n"
        "    vec3 ab = gl_in[1].gl_Position.xyz - gl_in[0].gl_Position.xyz;\n"
        "    vec3 ac = gl_in[2].gl_Position.xyz - gl_in[0].gl_Position.xyz;\n"
        "    vec3 face_normal = normalize(cross(ab, ac));\n"
        "    vec4 tri_centroid = (gl_in[0].gl_Position + gl_in[1].gl_Position + gl_in[2].gl_Position) / 3.0;\n"
        "    gl_Position = tri_centroid; EmitVertex();\n"
        "    gl_Position = tri_centroid + vec4(face_normal * normal_length, 0.0); EmitVertex();\n"
        "    EndPrimitive();\n"
        "}\n";
    static const char *const xfb[1] = { "gl_Position" };
    // two triangles, position xyzw then normal xyz
    static const float verts[6][7] = {
        { 0.0f,0.0f,0.0f,1,   0.0f,0.6f,0.8f },
        { 0.5f,0.0f,0.0f,1,   1.0f,0.0f,0.0f },
        { 0.0f,0.0f,0.5f,1,   0.0f,-1.0f,0.0f },
        { -0.4f,0.2f,0.1f,1,  0.0f,0.0f,1.0f },
        { 0.2f,-0.4f,0.1f,1,  0.6f,0.0f,0.8f },
        { 0.2f,0.4f,-0.3f,1,  0.0f,1.0f,0.0f },
    };
    float got[16][4], want[16][4];
    char log[2048];
    GLuint prog, vao, vbo, gen = 0, written;
    int bad = 0;

    prog = linkStages(VS, NULL, NULL, GS, FS_GREEN, xfb, 1, GL_INTERLEAVED_ATTRIBS, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;

    for (int tri = 0; tri < 2; tri++)
    {
        const float (*v)[7] = &verts[tri * 3];
        float (*w)[4] = &want[tri * 8];
        float ab[3], ac[3], fn[3], len;

        for (int i = 0; i < 3; i++)
            for (int c = 0; c < 4; c++)
            {
                w[i * 2][c] = v[i][c];
                w[i * 2 + 1][c] = v[i][c] + (c < 3 ? v[i][4 + c] * 0.5f : 0.0f);
            }

        for (int c = 0; c < 3; c++) { ab[c] = v[1][c] - v[0][c]; ac[c] = v[2][c] - v[0][c]; }
        fn[0] = ab[1] * ac[2] - ab[2] * ac[1];
        fn[1] = ab[2] * ac[0] - ab[0] * ac[2];
        fn[2] = ab[0] * ac[1] - ab[1] * ac[0];
        len = sqrtf(fn[0] * fn[0] + fn[1] * fn[1] + fn[2] * fn[2]);

        for (int c = 0; c < 4; c++)
        {
            float centroid = (v[0][c] + v[1][c] + v[2][c]) / 3.0f;

            w[6][c] = centroid;
            w[7][c] = centroid + (c < 3 ? fn[c] / len * 0.5f : 0.0f);
        }
    }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof verts[0], NULL);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof verts[0], (void *)(4 * sizeof(float)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);

    written = captureGeometry(prog, GL_LINES, GL_TRIANGLES, 6, &got[0][0], sizeof got, &gen);
    CHECK_EQ_UINT(written, 8);
    CHECK_EQ_UINT(gen, 8);

    for (int v = 0; v < 16; v++)
        if ((fabsf(got[v][0] - want[v][0]) > 1e-5f || fabsf(got[v][1] - want[v][1]) > 1e-5f ||
             fabsf(got[v][2] - want[v][2]) > 1e-5f || fabsf(got[v][3] - want[v][3]) > 1e-5f) && bad++ < 4)
            CHECK_MSG(0, "line vertex %d: got %f %f %f %f, want %f %f %f %f", v,
                      got[v][0], got[v][1], got[v][2], got[v][3], want[v][0], want[v][1], want[v][2], want[v][3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

// Lines with adjacency as quads: four flat corner colours mixed by a quad parameter
GPU_TEST(core_pipeline, lines_adjacency_draws_a_bilinear_quad)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec4 p;\n"
        "layout(location = 1) in vec4 c;\n"
        "out VS_OUT { vec4 color; } vs_out;\n"
        "void main() { vs_out.color = c; gl_Position = p; }\n";
    // flat outputs are written only on the provoking (last) vertex of each triangle
    static const char *GS =
        "#version 450 core\n"
        "layout(lines_adjacency) in;\n"
        "layout(triangle_strip, max_vertices = 6) out;\n"
        "in VS_OUT { vec4 color; } gs_in[4];\n"
        "out GS_OUT { flat vec4 color[4]; vec2 uv; } gs_out;\n"
        "void corners() {\n"
        "    gs_out.color[0] = gs_in[0].color; gs_out.color[1] = gs_in[1].color;\n"
        "    gs_out.color[2] = gs_in[3].color; gs_out.color[3] = gs_in[2].color;\n"
        "}\n"
        "void main() {\n"
        "    gl_Position = gl_in[0].gl_Position; gs_out.uv = vec2(0.0, 0.0); EmitVertex();\n"
        "    gl_Position = gl_in[1].gl_Position; gs_out.uv = vec2(1.0, 0.0); EmitVertex();\n"
        "    gl_Position = gl_in[2].gl_Position; gs_out.uv = vec2(1.0, 1.0); corners(); EmitVertex();\n"
        "    EndPrimitive();\n"
        "    gl_Position = gl_in[0].gl_Position; gs_out.uv = vec2(0.0, 0.0); EmitVertex();\n"
        "    gl_Position = gl_in[2].gl_Position; gs_out.uv = vec2(1.0, 1.0); EmitVertex();\n"
        "    gl_Position = gl_in[3].gl_Position; gs_out.uv = vec2(0.0, 1.0); corners(); EmitVertex();\n"
        "    EndPrimitive();\n"
        "}\n";
    static const char *FS =
        "#version 450 core\n"
        "in GS_OUT { flat vec4 color[4]; vec2 uv; } fs_in;\n"
        "out vec4 color;\n"
        "void main() {\n"
        "    vec4 c1 = mix(fs_in.color[0], fs_in.color[1], fs_in.uv.x);\n"
        "    vec4 c2 = mix(fs_in.color[2], fs_in.color[3], fs_in.uv.x);\n"
        "    color = mix(c1, c2, fs_in.uv.y);\n"
        "}\n";
    // corners counter-clockwise from bottom-left: red, green, blue, black
    static const float verts[4][8] = {
        { -1,-1,0,1, 1,0,0,1 }, { 1,-1,0,1, 0,1,0,1 }, { 1,1,0,1, 0,0,1,1 }, { -1,1,0,1, 0,0,0,1 },
    };
    static const int probes[6][2] = { { 16,16 }, { 4,4 }, { 27,5 }, { 6,26 }, { 25,20 }, { 10,18 } };
    char log[2048];
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    unsigned char *px;

    prog = linkStages(VS, NULL, NULL, GS, FS, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;
    if (!mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof verts[0], NULL);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof verts[0], (void *)(4 * sizeof(float)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);

    mgl_target_bind(&t);
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glDrawArrays(GL_LINES_ADJACENCY, 0, 4);

    px = mgl_read_rgba8(&t);
    for (int i = 0; i < 6; i++)
    {
        float u = (probes[i][0] + 0.5f) / 32.0f, v = (probes[i][1] + 0.5f) / 32.0f;
        // bilinear of red, green (bottom) and black, blue (top)
        float r = (1 - u) * (1 - v), g = u * (1 - v), b = u * v;

        checkPixel(px, &t, probes[i][0], probes[i][1], unorm8(r), unorm8(g), unorm8(b), 255, 3, "bilinear quad");
    }
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glClearColor(0, 0, 0, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- stencil ---------- */

// Front-only stencil state marks a border; back faces keep the old value; depth fails zero it
GPU_TEST(core_pipeline, separate_front_and_back_stencil_marks_a_border)
{
    // x strips of 8 pixels: A front border, B front border behind a nearer quad,
    // C back-facing border, D untouched
    static const float verts[] = {
        // near quad over B at z -0.5
        -0.5f,-1,-0.5f,1,  0,-1,-0.5f,1,  0,1,-0.5f,1,  -0.5f,-1,-0.5f,1,  0,1,-0.5f,1,  -0.5f,1,-0.5f,1,
        // counter-clockwise border over A and B at z 0
        -1,-1,0,1,  0,-1,0,1,  0,1,0,1,  -1,-1,0,1,  0,1,0,1,  -1,1,0,1,
        // clockwise border over C at z 0
        0,-1,0,1,  0,1,0,1,  0.5f,1,0,1,  0,-1,0,1,  0.5f,1,0,1,  0.5f,-1,0,1,
        // the scene, full screen
        -1,-1,0,1,  1,-1,0,1,  1,1,0,1,  -1,-1,0,1,  1,1,0,1,  -1,1,0,1,
    };
    static const int strip[4] = { 4, 12, 20, 28 };
    static const int wantStencil[4] = { 1, 0, 3, 3 };
    char log[2048];
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    unsigned char *px, st[32 * 32];

    prog = linkStages(VS_PASS4, NULL, NULL, NULL, FS_GREEN, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;
    if (!mgl_target_create(&t, 32, 32, GL_RGBA8, 1)) { glDeleteProgram(prog); SKIP("no target"); }

    vao = makeVao(verts, sizeof verts, 4, &vbo);
    mgl_target_bind(&t);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glClearDepth(1.0);
    glClearStencil(3);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_STENCIL_TEST);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glStencilFuncSeparate(GL_FRONT, GL_ALWAYS, 1, 0xff);
    glStencilOpSeparate(GL_FRONT, GL_KEEP, GL_ZERO, GL_REPLACE);
    glDrawArrays(GL_TRIANGLES, 6, 12);

    // passes only where 1 > stencil
    glStencilFuncSeparate(GL_FRONT_AND_BACK, GL_GREATER, 1, 0xff);
    glStencilOpSeparate(GL_FRONT, GL_KEEP, GL_KEEP, GL_KEEP);
    glDisable(GL_DEPTH_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDrawArrays(GL_TRIANGLES, 18, 6);

    glReadPixels(0, 0, 32, 32, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, st);
    px = mgl_read_rgba8(&t);
    for (int i = 0; i < 4; i++)
    {
        CHECK_MSG(st[16 * 32 + strip[i]] == wantStencil[i], "strip %d: stencil %d, want %d",
                  i, st[16 * 32 + strip[i]], wantStencil[i]);
        checkPixel(px, &t, strip[i], 16, 0, wantStencil[i] == 0 ? 255 : 0, 0, 255, 3, "scene through the stencil");
    }
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0, 0xff);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glClearStencil(0);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- blending ---------- */

static const GLenum blendFuncs[19] = {
    GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR,
    GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA,
    GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_COLOR, GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA,
    GL_SRC_ALPHA_SATURATE, GL_SRC1_COLOR, GL_ONE_MINUS_SRC1_COLOR, GL_SRC1_ALPHA, GL_ONE_MINUS_SRC1_ALPHA,
};

static float blendFactor(GLenum f, int ch, const float s0[4], const float s1[4],
                         const float d[4], const float k[4])
{
    switch (f)
    {
        case GL_ZERO: return 0;
        case GL_ONE: return 1;
        case GL_SRC_COLOR: return s0[ch];
        case GL_ONE_MINUS_SRC_COLOR: return 1 - s0[ch];
        case GL_DST_COLOR: return d[ch];
        case GL_ONE_MINUS_DST_COLOR: return 1 - d[ch];
        case GL_SRC_ALPHA: return s0[3];
        case GL_ONE_MINUS_SRC_ALPHA: return 1 - s0[3];
        case GL_DST_ALPHA: return d[3];
        case GL_ONE_MINUS_DST_ALPHA: return 1 - d[3];
        case GL_CONSTANT_COLOR: return k[ch];
        case GL_ONE_MINUS_CONSTANT_COLOR: return 1 - k[ch];
        case GL_CONSTANT_ALPHA: return k[3];
        case GL_ONE_MINUS_CONSTANT_ALPHA: return 1 - k[3];
        case GL_SRC_ALPHA_SATURATE: return ch == 3 ? 1 : fminf(s0[3], 1 - d[3]);
        case GL_SRC1_COLOR: return s1[ch];
        case GL_ONE_MINUS_SRC1_COLOR: return 1 - s1[ch];
        case GL_SRC1_ALPHA: return s1[3];
        case GL_ONE_MINUS_SRC1_ALPHA: return 1 - s1[3];
    }
    return -1;
}

// Every source factor against every destination factor, dual-source ones included
REAL_GPU_TEST(core_pipeline, every_blend_factor_pair_blends_as_the_table_says)
{
    static const char *FS =
        "#version 450 core\n"
        "layout(location = 0, index = 0) out vec4 color0;\n"
        "layout(location = 0, index = 1) out vec4 color1;\n"
        "void main() { color0 = vec4(0.8, 0.3, 0.5, 0.6); color1 = vec4(0.1, 0.9, 0.4, 0.25); }\n";
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    // RGBA8-exact clear: 153, 102, 51, 204
    static const float dst[4] = { 0.6f, 0.4f, 0.2f, 0.8f };
    static const float s0[4] = { 0.8f, 0.3f, 0.5f, 0.6f }, s1[4] = { 0.1f, 0.9f, 0.4f, 0.25f };
    static const float k[4] = { 0.2f, 0.5f, 0.7f, 0.5f };
    const int n = 19, cell = 4;
    char log[2048];
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    GLint dual = 0;
    unsigned char *px;
    int bad = 0;

    glGetIntegerv(GL_MAX_DUAL_SOURCE_DRAW_BUFFERS, &dual);
    CHECK_MSG(dual >= 1, "GL_MAX_DUAL_SOURCE_DRAW_BUFFERS is %d", dual);

    prog = linkStages(VS, NULL, NULL, NULL, FS, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;
    if (!mgl_target_create(&t, n * cell, n * cell, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glClearBufferfv(GL_COLOR, 0, dst);
    glUseProgram(prog);
    glEnable(GL_BLEND);
    glBlendColor(k[0], k[1], k[2], k[3]);

    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++)
        {
            glViewport(i * cell, j * cell, cell, cell);
            glBlendFunc(blendFuncs[i], blendFuncs[j]);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }

    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glBlendColor(0, 0, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++)
        {
            unsigned char p[4];
            int want[4], wrong = 0;

            for (int c = 0; c < 4; c++)
            {
                float sf = blendFactor(blendFuncs[i], c, s0, s1, dst, k);
                float df = blendFactor(blendFuncs[j], c, s0, s1, dst, k);

                want[c] = unorm8(s0[c] * sf + dst[c] * df);
            }

            mgl_pixel_at(px, &t, i * cell + cell / 2, j * cell + cell / 2, p);
            for (int c = 0; c < 4; c++)
                wrong |= abs(p[c] - want[c]) > 3;

            if (wrong && bad++ < 8)
                CHECK_MSG(0, "src 0x%x dst 0x%x: got %d %d %d %d, want %d %d %d %d",
                          blendFuncs[i], blendFuncs[j], p[0], p[1], p[2], p[3],
                          want[0], want[1], want[2], want[3]);
        }
    CHECK_MSG(bad == 0, "%d of %d factor pairs blended wrong", bad, n * n);
    free(px);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- framebuffer outputs ---------- */

// Per-sample values from gl_SampleID, resolved by a shader that takes the max, min and mean
REAL_GPU_TEST(core_pipeline, a_shader_resolve_reads_each_sample_of_a_multisample_texture)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS_SAMPLES =
        "#version 450 core\n"
        "out vec4 o;\n"
        "void main() { o = vec4(float(gl_SampleID + 1) * 0.25, 0.0, 0.0, 1.0); }\n";
    static const char *FS_RESOLVE =
        "#version 450 core\n"
        "uniform sampler2DMS input_image;\n"
        "out vec4 color;\n"
        "void main() {\n"
        "    ivec2 coord = ivec2(gl_FragCoord.xy);\n"
        "    vec4 hi = vec4(0.0), lo = vec4(1.0), sum = vec4(0.0);\n"
        "    for (int i = 0; i < 4; i++) {\n"
        "        vec4 s = texelFetch(input_image, coord, i);\n"
        "        hi = max(hi, s); lo = min(lo, s); sum += s;\n"
        "    }\n"
        "    color = vec4(hi.r, lo.r, sum.r * 0.25, 1.0);\n"
        "}\n";
    char log[2048];
    MGLTestTarget t;
    GLuint draw, resolve, ms, fbo, vao, vbo;
    GLint samples = 0;
    unsigned char *px;

    draw = linkStages(VS, NULL, NULL, NULL, FS_SAMPLES, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(draw, "link: %s", log);
    resolve = linkStages(VS, NULL, NULL, NULL, FS_RESOLVE, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(resolve, "link: %s", log);
    if (!draw || !resolve || !mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
    {
        glDeleteProgram(draw);
        glDeleteProgram(resolve);
        return;
    }

    glGenTextures(1, &ms);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, ms);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, 8, 8, GL_TRUE);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_MULTISAMPLE, 0, GL_TEXTURE_SAMPLES, &samples);
    CHECK_EQ_INT(samples, 4);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, ms, 0);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    vao = mgl_fullscreen_quad(&vbo);
    glViewport(0, 0, 8, 8);
    glUseProgram(draw);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    mgl_target_bind(&t);
    glUseProgram(resolve);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, ms);
    glUniform1i(glGetUniformLocation(resolve, "input_image"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // samples hold 0.25, 0.5, 0.75 and 1.0
    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 3, 4, 255, 64, 159, 255, 3, "max, min, mean");
    checkPixel(px, &t, 7, 0, 255, 64, 159, 255, 3, "max, min, mean");
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &ms);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(draw);
    glDeleteProgram(resolve);
    mgl_target_destroy(&t);
}

// Two half-float outputs keep values above one and a bright pass; exposure maps them to 8 bits
GPU_TEST(core_pipeline, hdr_targets_keep_bright_values_for_a_bright_pass_and_tone_map)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS_SCENE =
        "#version 450 core\n"
        "layout(location = 0) out vec4 color0;\n"
        "layout(location = 1) out vec4 color1;\n"
        "uniform vec3 scene;\n"
        "const float bloom_thresh_min = 0.8;\n"
        "const float bloom_thresh_max = 1.2;\n"
        "void main() {\n"
        "    vec3 color = scene;\n"
        "    color0 = vec4(color, 1.0);\n"
        "    float Y = dot(color, vec3(0.299, 0.587, 0.144));\n"
        "    color = color * 4.0 * smoothstep(bloom_thresh_min, bloom_thresh_max, Y);\n"
        "    color1 = vec4(color, 1.0);\n"
        "}\n";
    static const char *FS_TONE =
        "#version 450 core\n"
        "layout(binding = 0) uniform sampler2D hdr_image;\n"
        "uniform float exposure;\n"
        "out vec4 color;\n"
        "void main() {\n"
        "    vec4 c = texelFetch(hdr_image, ivec2(gl_FragCoord.xy), 0);\n"
        "    c.rgb = vec3(1.0) - exp(-c.rgb * exposure);\n"
        "    color = c;\n"
        "}\n";
    static const float halves[24] = { -1,-1, 0,-1, 0,1, -1,-1, 0,1, -1,1,
                                       0,-1, 1,-1, 1,1,  0,-1, 1,1,  0,1 };
    // left is bright (Y = 2.442), right is dim (Y = 0.31065)
    static const float bright[3] = { 4.0f, 2.0f, 0.5f }, dim[3] = { 0.5f, 0.25f, 0.125f };
    static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    char log[2048];
    MGLTestTarget t;
    GLuint scene, tone, tex[2], fbo, vao, vbo;
    float f[8 * 8 * 4];
    unsigned char *px;

    scene = linkStages(VS, NULL, NULL, NULL, FS_SCENE, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(scene, "link: %s", log);
    tone = linkStages(VS, NULL, NULL, NULL, FS_TONE, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(tone, "link: %s", log);
    if (!scene || !tone || !mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
    {
        glDeleteProgram(scene);
        glDeleteProgram(tone);
        return;
    }

    glGenTextures(2, tex);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    for (int i = 0; i < 2; i++)
    {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, 8, 8);
        glFramebufferTexture2D(GL_FRAMEBUFFER, bufs[i], GL_TEXTURE_2D, tex[i], 0);
    }
    glDrawBuffers(2, bufs);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    vao = makeVao(halves, sizeof halves, 2, &vbo);
    glViewport(0, 0, 8, 8);
    glUseProgram(scene);
    glUniform3fv(glGetUniformLocation(scene, "scene"), 1, bright);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUniform3fv(glGetUniformLocation(scene, "scene"), 1, dim);
    glDrawArrays(GL_TRIANGLES, 6, 6);

    for (int i = 0; i < 2; i++)
    {
        // bright pass is 4x the colour where Y passes the threshold, else 0
        const float *wl = i ? (const float[3]){ 16.0f, 8.0f, 2.0f } : bright;
        const float *wr = i ? (const float[3]){ 0, 0, 0 } : dim;

        glReadBuffer(bufs[i]);
        glReadPixels(0, 0, 8, 8, GL_RGBA, GL_FLOAT, f);
        CHECK_MSG(f[(4 * 8 + 1) * 4] == wl[0] && f[(4 * 8 + 1) * 4 + 1] == wl[1] && f[(4 * 8 + 1) * 4 + 2] == wl[2],
                  "output %d left: %g %g %g, want %g %g %g", i,
                  f[(4 * 8 + 1) * 4], f[(4 * 8 + 1) * 4 + 1], f[(4 * 8 + 1) * 4 + 2], wl[0], wl[1], wl[2]);
        CHECK_MSG(f[(4 * 8 + 6) * 4] == wr[0] && f[(4 * 8 + 6) * 4 + 1] == wr[1] && f[(4 * 8 + 6) * 4 + 2] == wr[2],
                  "output %d right: %g %g %g, want %g %g %g", i,
                  f[(4 * 8 + 6) * 4], f[(4 * 8 + 6) * 4 + 1], f[(4 * 8 + 6) * 4 + 2], wr[0], wr[1], wr[2]);
    }
    glReadBuffer(GL_COLOR_ATTACHMENT0);

    mgl_target_bind(&t);
    glUseProgram(tone);
    glUniform1f(glGetUniformLocation(tone, "exposure"), 0.5f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glDrawArrays(GL_TRIANGLES, 0, 12);

    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 1, 4, unorm8(1 - expf(-2.0f)), unorm8(1 - expf(-1.0f)), unorm8(1 - expf(-0.25f)), 255, 3,
               "bright side tone-mapped");
    checkPixel(px, &t, 6, 4, unorm8(1 - expf(-0.25f)), unorm8(1 - expf(-0.125f)), unorm8(1 - expf(-0.0625f)), 255, 3,
               "dim side tone-mapped");
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(scene);
    glDeleteProgram(tone);
    mgl_target_destroy(&t);
}

/* ---------- point sprites ---------- */

// Point size from the vertex shader, and round points cut out with gl_PointCoord
GPU_TEST(core_pipeline, program_point_size_and_point_coord_shape_round_points)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec3 p;\n"
        "void main() { gl_Position = vec4(p.xy, 0.0, 1.0); gl_PointSize = p.z; }\n";
    static const char *FS =
        "#version 450 core\n"
        "out vec4 color;\n"
        "void main() {\n"
        "    vec2 p = gl_PointCoord * 2.0 - vec2(1.0);\n"
        "    if (dot(p, p) > 1.0) discard;\n"
        "    color = vec4(gl_PointCoord, 0.0, 1.0);\n"
        "}\n";
    // a 16 pixel point centred on window (16,16), an 8 pixel one on (48,48)
    static const float pts[6] = { -0.5f,-0.5f,16.0f,  0.5f,0.5f,8.0f };
    char log[2048];
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    unsigned char *px;

    prog = linkStages(VS, NULL, NULL, NULL, FS, NULL, 0, 0, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog) return;
    if (!mgl_target_create(&t, 64, 64, GL_RGBA8, 0)) { glDeleteProgram(prog); SKIP("no target"); }

    vao = makeVao(pts, sizeof pts, 3, &vbo);
    mgl_target_bind(&t);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glEnable(GL_PROGRAM_POINT_SIZE);
    glDrawArrays(GL_POINTS, 0, 2);
    glDisable(GL_PROGRAM_POINT_SIZE);

    // s = (x + 0.5 - left) / size, t = 0.5 + (centre_y - (y + 0.5)) / size (upper-left origin)
    px = mgl_read_rgba8(&t);
    checkPixel(px, &t, 8, 15, unorm8(0.03125f), unorm8(0.53125f), 0, 255, 3, "big point, left edge");
    checkPixel(px, &t, 18, 20, unorm8(0.65625f), unorm8(0.21875f), 0, 255, 3, "big point, upper right");
    checkPixel(px, &t, 7, 16, 0, 0, 255, 255, 3, "left of the big point");
    checkPixel(px, &t, 8, 8, 0, 0, 255, 255, 3, "big point corner, discarded");
    checkPixel(px, &t, 23, 23, 0, 0, 255, 255, 3, "big point corner, discarded");
    checkPixel(px, &t, 44, 47, unorm8(0.0625f), unorm8(0.5625f), 0, 255, 3, "small point, left edge");
    checkPixel(px, &t, 51, 48, unorm8(0.9375f), unorm8(0.4375f), 0, 255, 3, "small point, right edge");
    checkPixel(px, &t, 43, 47, 0, 0, 255, 255, 3, "left of the small point");
    checkPixel(px, &t, 44, 44, 0, 0, 255, 255, 3, "small point corner, discarded");
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glClearColor(0, 0, 0, 0);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}
