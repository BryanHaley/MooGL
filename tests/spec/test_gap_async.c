/*
 * test_gap_async.c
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
 * Work whose results arrive later or get recorded: exact occlusion counts
 * under the per-fragment tests, many queries at once, timer and primitive
 * queries, conditional rendering, fences, transform feedback capture into
 * ranges and gaps, drawing from feedback, and which of these objects belong
 * to one context.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);

static const char *VS_POS =
    "#version 460 core\n"
    "layout(location = 0) in vec2 p;\n"
    "uniform float z;\n"
    "void main() { gl_Position = vec4(p, z, 1.0); }\n";

static const char *FS_GREEN =
    "#version 460 core\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = vec4(0.0, 1.0, 0.0, 1.0); }\n";

static const char *FS_DISCARD_ODD =
    "#version 460 core\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() {\n"
    "    if ((int(gl_FragCoord.x) & 1) == 1) discard;\n"
    "    o = vec4(0.0, 1.0, 0.0, 1.0);\n"
    "}\n";

static const char *VS_XFB_ID =
    "#version 460 core\n"
    "out float v;\n"
    "void main() { v = float(gl_VertexID); gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";

// vertices 0-5 cover the viewport, 6-11 its left half
static GLuint quads(GLuint *vbo)
{
    static const GLfloat v[24] = {
        -1, -1,  1, -1,  1, 1,  -1, -1,  1, 1,  -1, 1,
        -1, -1,  0, -1,  0, 1,  -1, -1,  0, 1,  -1, 1,
    };
    GLuint vao;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, vbo);
    glBindBuffer(GL_ARRAY_BUFFER, *vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return vao;
}

static void dropQuads(GLuint vao, GLuint vbo)
{
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
}

// runs one query of target around a triangle draw and returns its result
static GLuint drawCounted(GLenum target, GLint first, GLsizei count)
{
    GLuint q = 0, r = 0xdeadbeefu;

    glGenQueries(1, &q);
    glBeginQuery(target, q);
    glDrawArrays(GL_TRIANGLES, first, count);
    glEndQuery(target);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &r);
    glDeleteQueries(1, &q);
    return r;
}

static GLuint countPrimitives(GLenum mode, GLsizei count)
{
    GLuint q = 0, r = 0xdeadbeefu;

    glGenQueries(1, &q);
    glBeginQuery(GL_PRIMITIVES_GENERATED, q);
    glDrawArrays(mode, 0, count);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &r);
    glDeleteQueries(1, &q);
    return r;
}

// a vertex-only program; names may be NULL when the shader lays out its own capture
static GLuint xfbProgram(const char *vs, const char *const *names, int n, GLenum mode)
{
    GLuint sh = glCreateShader(GL_VERTEX_SHADER), p = glCreateProgram();
    GLint ok = 0;
    char log[1024] = "";

    glShaderSource(sh, 1, &vs, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        glGetShaderInfoLog(sh, sizeof log, NULL, log);
        CHECK_MSG(0, "vertex shader did not compile: %s", log);
        glDeleteShader(sh);
        glDeleteProgram(p);
        return 0;
    }

    glAttachShader(p, sh);
    if (n)
        glTransformFeedbackVaryings(p, n, names, mode);
    glLinkProgram(p);
    glDeleteShader(sh);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        CHECK_MSG(0, "feedback program did not link: %s", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

// a buffer of n bytes, all 0xAB
static GLuint markedBuffer(GLsizeiptr n)
{
    unsigned char fill[256];
    GLuint b = 0;

    memset(fill, 0xAB, sizeof fill);
    glCreateBuffers(1, &b);
    glNamedBufferData(b, n, fill, GL_DYNAMIC_COPY);
    return b;
}

static int untouched(const unsigned char *p, int from, int to)
{
    for (int i = from; i < to; i++)
        if (p[i] != 0xAB)
            return 0;
    return 1;
}

static float floatAt(const unsigned char *p, int off)
{
    float f;
    memcpy(&f, p + off, 4);
    return f;
}

static int32_t intAt(const unsigned char *p, int off)
{
    int32_t i;
    memcpy(&i, p + off, 4);
    return i;
}

/* ---------- 17.3.5 occlusion queries ---------- */

// GL 4.6 core 17.3.5: only fragments still alive after the depth test count
GPU_TEST(gap_async, samples_passed_skips_fragments_failing_scissor_stencil_depth_or_discard)
{
    MGLTestTarget t;
    GLuint prog, dprog, vao, vbo;
    GLint zloc;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    dprog = mgl_build_program(VS_POS, FS_DISCARD_ODD, log, sizeof log);
    if (!prog || !dprog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 1))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        glDeleteProgram(dprog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    zloc = glGetUniformLocation(prog, "z");
    glClearDepth(1.0);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 4, 16);
    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 0, 6), 64u);

    // stencil 1 on the left half, outside any query
    glScissor(0, 0, 8, 16);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    glScissor(0, 0, 16, 16);
    glStencilFunc(GL_EQUAL, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 0, 6), 128u);
    glDisable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0, 0xFFFFFFFFu);

    // the left half is nearer, so a full quad behind it passes only on the right
    glEnable(GL_DEPTH_TEST);
    glUniform1f(zloc, -0.5f);
    glDrawArrays(GL_TRIANGLES, 6, 6);
    glUniform1f(zloc, 0.0f);
    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 0, 6), 128u);
    glDisable(GL_DEPTH_TEST);

    glUseProgram(dprog);
    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 0, 6), 128u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glDeleteProgram(dprog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// Masks and a draw buffer of NONE stop writes, not fragments.
GPU_TEST(gap_async, samples_passed_counts_fragments_with_every_write_turned_off)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 1))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glStencilMask(0);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDrawBuffer(GL_NONE);

    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 0, 6), 256u);
    CHECK_EQ_UINT(drawCounted(GL_ANY_SAMPLES_PASSED, 0, 6), GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glDepthFunc(GL_LESS);
    glDisable(GL_DEPTH_TEST);
    glStencilMask(0xFFFFFFFFu);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 17.3.5: with SAMPLE_BUFFERS one, each covered sample counts
GPU_TEST(gap_async, samples_passed_counts_each_sample_of_a_multisampled_target)
{
    GLuint prog, vao, vbo, rb = 0, fb = 0;
    GLint sb = 0, samples = 0;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    CHECK_MSG(prog, "link: %s", log);
    if (!prog)
        return;

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, 16, 16);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, 16, 16);
    glGetIntegerv(GL_SAMPLE_BUFFERS, &sb);
    glGetIntegerv(GL_SAMPLES, &samples);
    CHECK_EQ_INT(sb, 1);
    CHECK_MSG(samples >= 4, "GL_SAMPLES %d", samples);

    vao = quads(&vbo);
    glUseProgram(prog);
    glClear(GL_COLOR_BUFFER_BIT);

    // every pixel is fully covered, so both counting choices agree
    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 0, 6), 256u * (GLuint)samples);
    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 6, 6), 128u * (GLuint)samples);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    dropQuads(vao, vbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
    glDeleteRenderbuffers(1, &rb);
    glDeleteProgram(prog);
}

// GL 4.6 core 17.3.3, 17.3.4: with no depth or stencil buffer those tests always pass
GPU_TEST(gap_async, depth_and_stencil_tests_pass_without_depth_or_stencil_buffers)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    unsigned char *px, c[4] = { 0 };
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_NEVER);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_NEVER, 1, 0xFF);
    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 0, 6), 256u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    if (px)
        mgl_pixel_at(px, &t, 8, 8, c);
    free(px);
    CHECK_MSG(c[0] == 0 && c[1] == 255, "centre %d,%d,%d", c[0], c[1], c[2]);

    glDisable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0, 0xFFFFFFFFu);
    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glClearColor(0, 0, 0, 0);
    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

GPU_TEST(gap_async, any_samples_passed_is_false_when_every_fragment_fails_depth)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 1))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    glClearDepth(0.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glClearDepth(1.0);

    glEnable(GL_DEPTH_TEST);
    CHECK_EQ_UINT(drawCounted(GL_ANY_SAMPLES_PASSED, 0, 6), GL_FALSE);
    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 0, 6), 0u);
    glDisable(GL_DEPTH_TEST);

    CHECK_EQ_UINT(drawCounted(GL_ANY_SAMPLES_PASSED_CONSERVATIVE, 6, 6), GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 4.2.3: once a query is available, every earlier one of its
// type is too. 2.3.3: Finish completes all earlier work.
GPU_TEST(gap_async, many_queries_in_flight_keep_their_own_counts_and_finish_in_order)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo, q[8] = { 0 }, r, avail;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    glClear(GL_COLOR_BUFFER_BIT);
    glGenQueries(8, q);

    glEnable(GL_SCISSOR_TEST);
    for (int i = 0; i < 8; i++)
    {
        glScissor(0, 0, (i + 1) * 2, 16);
        glBeginQuery(GL_SAMPLES_PASSED, q[i]);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glEndQuery(GL_SAMPLES_PASSED);
    }
    glDisable(GL_SCISSOR_TEST);
    glScissor(0, 0, 16, 16);

    r = 0;
    glGetQueryObjectuiv(q[7], GL_QUERY_RESULT, &r);
    CHECK_EQ_UINT(r, 256u);

    for (int i = 0; i < 7; i++)
    {
        avail = 0;
        r = 0;
        glGetQueryObjectuiv(q[i], GL_QUERY_RESULT_AVAILABLE, &avail);
        CHECK_MSG(avail == GL_TRUE, "query %d not available after a later one was", i);
        glGetQueryObjectuiv(q[i], GL_QUERY_RESULT, &r);
        CHECK_MSG(r == (GLuint)(i + 1) * 32u, "query %d counted %u, want %u", i, r, (i + 1) * 32);
    }

    glBeginQuery(GL_SAMPLES_PASSED, q[0]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_SAMPLES_PASSED);
    glFinish();
    avail = 0;
    glGetQueryObjectuiv(q[0], GL_QUERY_RESULT_AVAILABLE, &avail);
    CHECK_MSG(avail == GL_TRUE, "a query is not available after glFinish");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteQueries(8, q);
    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 4.2.3: NO_WAIT writes only a finished result, and asking early
// does not change the result
GPU_TEST(gap_async, a_no_wait_read_writes_only_a_finished_result_and_keeps_the_count)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo, q[4] = { 0 }, r;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    glGenQueries(4, q);

    for (int i = 0; i < 4; i++)
    {
        glBeginQuery(GL_SAMPLES_PASSED, q[i]);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glEndQuery(GL_SAMPLES_PASSED);
    }

    for (int i = 0; i < 4; i++)
    {
        r = 0xdeadbeefu;
        glGetQueryObjectuiv(q[i], GL_QUERY_RESULT_NO_WAIT, &r);
        CHECK_MSG(r == 0xdeadbeefu || r == 256u, "query %d: no-wait wrote %u", i, r);
    }

    for (int i = 0; i < 4; i++)
    {
        r = 0;
        glGetQueryObjectuiv(q[i], GL_QUERY_RESULT, &r);
        CHECK_MSG(r == 256u, "query %d counted %u after an early no-wait read, want 256", i, r);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteQueries(4, q);
    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 4.2.2, 5.1.3: the name goes at once, the query lives until it ends
GPU_TEST(gap_async, deleting_an_active_query_frees_its_name_and_leaves_counting_working)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo, q = 0;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);

    glGenQueries(1, &q);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDeleteQueries(1, &q);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK(!glIsQuery(q));
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // whether this ends the deleted query or errors is not spelled out
    glEndQuery(GL_SAMPLES_PASSED);
    mgl_drain_errors();

    CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 6, 6), 128u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 4.2.2, 4.3: one query per target can run at once; a time
// elapsed query fits between timestamps taken around it
GPU_TEST(gap_async, queries_of_different_targets_count_at_the_same_time)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo, q[5] = { 0 }, sp = 0, pg = 0;
    GLuint64 t0 = 0, t1 = 0, el = 0;
    GLint cur = 0;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    glGenQueries(5, q);

    glQueryCounter(q[0], GL_TIMESTAMP);
    glBeginQuery(GL_SAMPLES_PASSED, q[1]);
    glBeginQuery(GL_PRIMITIVES_GENERATED, q[2]);
    glBeginQuery(GL_TIME_ELAPSED, q[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetQueryiv(GL_SAMPLES_PASSED, GL_CURRENT_QUERY, &cur);
    CHECK_EQ_INT(cur, (GLint)q[1]);
    glGetQueryiv(GL_PRIMITIVES_GENERATED, GL_CURRENT_QUERY, &cur);
    CHECK_EQ_INT(cur, (GLint)q[2]);
    glGetQueryiv(GL_TIME_ELAPSED, GL_CURRENT_QUERY, &cur);
    CHECK_EQ_INT(cur, (GLint)q[3]);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_TIME_ELAPSED);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glEndQuery(GL_SAMPLES_PASSED);
    glQueryCounter(q[4], GL_TIMESTAMP);

    glGetQueryObjectuiv(q[1], GL_QUERY_RESULT, &sp);
    glGetQueryObjectuiv(q[2], GL_QUERY_RESULT, &pg);
    glGetQueryObjectui64v(q[0], GL_QUERY_RESULT, &t0);
    glGetQueryObjectui64v(q[3], GL_QUERY_RESULT, &el);
    glGetQueryObjectui64v(q[4], GL_QUERY_RESULT, &t1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_EQ_UINT(sp, 256u);
    CHECK_EQ_UINT(pg, 2u);
    CHECK_MSG(t0 <= t1, "timestamps go back: %llu then %llu", (unsigned long long)t0, (unsigned long long)t1);
    CHECK_MSG(t0 <= t1 && el <= t1 - t0, "elapsed %llu ns is longer than the %llu ns between the timestamps",
              (unsigned long long)el, (unsigned long long)(t1 - t0));

    glGetQueryiv(GL_SAMPLES_PASSED, GL_CURRENT_QUERY, &cur);
    CHECK_EQ_INT(cur, 0);

    glDeleteQueries(5, q);
    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 4.2.3: a result written to a buffer takes exactly its type's
// size, and a value too large for the type comes back as the nearest one
GPU_TEST(gap_async, query_results_fill_exactly_their_size_and_saturate)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo, q = 0, ts = 0, b;
    unsigned char got[32];
    GLuint u32 = 0, vu = 0;
    GLuint64 u64 = 0, v64 = 0;
    GLint vi = 0, avail = 0;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);

    glGenQueries(1, &q);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_SAMPLES_PASSED);

    b = markedBuffer(32);
    glBindBuffer(GL_QUERY_BUFFER, b);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, (GLuint *)(uintptr_t)4);
    glGetQueryObjectui64v(q, GL_QUERY_RESULT, (GLuint64 *)(uintptr_t)16);
    glBindBuffer(GL_QUERY_BUFFER, 0);
    glGetQueryBufferObjectiv(q, b, GL_QUERY_RESULT_AVAILABLE, 28);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedBufferSubData(b, 0, 32, got);
    memcpy(&u32, got + 4, 4);
    memcpy(&u64, got + 16, 8);
    memcpy(&avail, got + 28, 4);
    CHECK_EQ_UINT(u32, 256u);
    CHECK_EQ_UINT(u64, 256u);
    CHECK_EQ_INT(avail, 1);
    CHECK_MSG(untouched(got, 0, 4) && untouched(got, 8, 16) && untouched(got, 24, 28),
              "bytes around the results changed");

    glGenQueries(1, &ts);
    glQueryCounter(ts, GL_TIMESTAMP);
    glGetQueryObjectui64v(ts, GL_QUERY_RESULT, &v64);
    glGetQueryObjectiv(ts, GL_QUERY_RESULT, &vi);
    glGetQueryObjectuiv(ts, GL_QUERY_RESULT, &vu);
    CHECK_EQ_INT(vi, v64 > (GLuint64)INT_MAX ? INT_MAX : (GLint)v64);
    CHECK_EQ_UINT(vu, v64 > (GLuint64)UINT_MAX ? UINT_MAX : (GLuint)v64);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteQueries(1, &ts);
    glDeleteQueries(1, &q);
    glDeleteBuffers(1, &b);
    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

/* ---------- 13.4 primitive queries ---------- */

// GL 4.6 core 13.4: generated counts with or without recording; written
// counts only recorded primitives. 13.3.2: strips and fans split into
// separate primitives, incomplete ones dropped.
GPU_TEST(gap_async, primitives_generated_counts_everything_and_written_only_what_is_recorded)
{
    static const char *names[] = { "v" };
    static const GLushort idx[8] = { 0, 1, 2, 3, 0xFFFF, 4, 5, 6 };
    GLuint prog, vao = 0, buf, ebo = 0, q[3] = { 0 }, pg = 0, pw = 0, sp = 0xdeadbeefu;

    prog = xfbProgram(VS_XFB_ID, names, 1, GL_INTERLEAVED_ATTRIBS);
    if (!prog)
        return;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    buf = markedBuffer(256);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);
    glGenQueries(3, q);

    glBeginQuery(GL_PRIMITIVES_GENERATED, q[0]);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q[1]);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 2);
    glPauseTransformFeedback();
    glDrawArrays(GL_POINTS, 0, 3);
    glResumeTransformFeedback();
    glDrawArrays(GL_POINTS, 0, 1);
    glEndTransformFeedback();
    glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glGetQueryObjectuiv(q[0], GL_QUERY_RESULT, &pg);
    glGetQueryObjectuiv(q[1], GL_QUERY_RESULT, &pw);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(pg == 6, "generated %u, want 6", pg);
    CHECK_MSG(pw == 3, "written %u, want 3 (paused draws are not recorded)", pw);

    CHECK_EQ_UINT(countPrimitives(GL_TRIANGLE_STRIP, 6), 4u);
    CHECK_EQ_UINT(countPrimitives(GL_TRIANGLE_FAN, 5), 3u);
    CHECK_EQ_UINT(countPrimitives(GL_LINE_LOOP, 4), 4u);
    CHECK_EQ_UINT(countPrimitives(GL_LINE_STRIP, 4), 3u);
    CHECK_EQ_UINT(countPrimitives(GL_LINES, 5), 2u);
    CHECK_EQ_UINT(countPrimitives(GL_TRIANGLES, 7), 2u);

    // restart splits the strip into 2 + 1 triangles; with discard on, no samples pass
    glGenBuffers(1, &ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glBeginQuery(GL_PRIMITIVES_GENERATED, q[0]);
    glBeginQuery(GL_SAMPLES_PASSED, q[2]);
    glDrawElements(GL_TRIANGLE_STRIP, 8, GL_UNSIGNED_SHORT, 0);
    glEndQuery(GL_SAMPLES_PASSED);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glDisable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glGetQueryObjectuiv(q[0], GL_QUERY_RESULT, &pg);
    glGetQueryObjectuiv(q[2], GL_QUERY_RESULT, &sp);
    CHECK_EQ_UINT(pg, 3u);
    CHECK_EQ_UINT(sp, 0u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_RASTERIZER_DISCARD);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteQueries(3, q);
    glDeleteBuffers(1, &ebo);
    glDeleteBuffers(1, &buf);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
}

/* ---------- 10.9 conditional rendering ---------- */

GPU_TEST(gap_async, conditional_render_does_not_nest_and_holds_its_query)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo, q = 0, te = 0;
    GLint cur = 0;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    glGenQueries(1, &q);
    glGenQueries(1, &te);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_SAMPLES_PASSED);
    glBeginQuery(GL_TIME_ELAPSED, te);
    glEndQuery(GL_TIME_ELAPSED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBeginConditionalRender(q, GL_QUERY_WAIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBeginConditionalRender(q, GL_QUERY_WAIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // GL 4.6 core 4.2.2: the conditional render query cannot be begun
    glBeginQuery(GL_SAMPLES_PASSED, q);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetQueryiv(GL_SAMPLES_PASSED, GL_CURRENT_QUERY, &cur);
    CHECK_EQ_INT(cur, 0);
    if (cur)
        glEndQuery(GL_SAMPLES_PASSED);

    glEndConditionalRender();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glEndConditionalRender();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glBeginConditionalRender(q, GL_TRIANGLES);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glEndConditionalRender();
    mgl_drain_errors();

    glBeginConditionalRender(te, GL_QUERY_WAIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glEndConditionalRender();
    mgl_drain_errors();

    glDeleteQueries(1, &q);
    glDeleteQueries(1, &te);
    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 2.4, 10.9: only draws, clears, blits and dispatches are
// dropped; texture and buffer commands still run
GPU_TEST(gap_async, conditional_render_still_runs_texture_and_buffer_commands)
{
    static const unsigned char blue[4] = { 0, 0, 255, 255 };
    static const unsigned char black[4] = { 0, 0, 0, 255 };
    static const GLuint data[4] = { 11, 22, 33, 44 };
    MGLTestTarget t;
    GLuint prog, vao, vbo, q = 0, tex[2] = { 0 }, a = 0, b = 0;
    GLuint got[4] = { 0 };
    unsigned char px[64], *fb, c[4] = { 0 };
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(0, 0, 0, 0);

    glCreateTextures(GL_TEXTURE_2D, 2, tex);
    glTextureStorage2D(tex[0], 1, GL_RGBA8, 4, 4);
    glTextureStorage2D(tex[1], 1, GL_RGBA8, 4, 4);
    glClearTexImage(tex[0], 0, GL_RGBA, GL_UNSIGNED_BYTE, black);
    glClearTexImage(tex[1], 0, GL_RGBA, GL_UNSIGNED_BYTE, black);
    glCreateBuffers(1, &a);
    glCreateBuffers(1, &b);
    glNamedBufferData(a, 16, NULL, GL_DYNAMIC_COPY);
    glNamedBufferData(b, 16, NULL, GL_DYNAMIC_COPY);

    glGenQueries(1, &q);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    glEndQuery(GL_SAMPLES_PASSED);

    glBeginConditionalRender(q, GL_QUERY_WAIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glClearTexImage(tex[0], 0, GL_RGBA, GL_UNSIGNED_BYTE, blue);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 4, 4);
    glBindTexture(GL_TEXTURE_2D, 0);
    glNamedBufferSubData(a, 0, 16, data);
    glCopyNamedBufferSubData(a, b, 0, 0, 16);
    glEndConditionalRender();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    fb = mgl_read_rgba8(&t);
    if (fb)
        mgl_pixel_at(fb, &t, 8, 8, c);
    free(fb);
    CHECK_MSG(c[0] == 255 && c[1] == 0, "the draw was not dropped: %d,%d,%d", c[0], c[1], c[2]);

    glGetTextureImage(tex[0], 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof px, px);
    CHECK_MSG(px[0] == 0 && px[2] == 255 && px[60] == 0 && px[62] == 255,
              "glClearTexImage was dropped: %d,%d,%d", px[0], px[1], px[2]);
    glGetTextureImage(tex[1], 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof px, px);
    CHECK_MSG(px[0] == 255 && px[1] == 0 && px[2] == 0, "glCopyTexSubImage2D was dropped: %d,%d,%d",
              px[0], px[1], px[2]);
    glGetNamedBufferSubData(b, 0, 16, got);
    CHECK_MSG(got[0] == 11 && got[3] == 44, "buffer writes were dropped: %u %u", got[0], got[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteQueries(1, &q);
    glDeleteTextures(2, tex);
    glDeleteBuffers(1, &a);
    glDeleteBuffers(1, &b);
    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

/* ---------- 13.3 transform feedback ---------- */

// GL 4.6 core 13.3.2: separate mode writes each output from the start of
// its own range and nothing outside it
GPU_TEST(gap_async, separate_outputs_land_in_their_own_ranges_and_nowhere_else)
{
    static const char *vs =
        "#version 460 core\n"
        "out float a;\n"
        "flat out int b;\n"
        "void main() { a = float(gl_VertexID + 1); b = -(gl_VertexID + 1); gl_Position = vec4(0.0); }\n";
    static const char *names[] = { "a", "b" };
    GLuint prog, vao = 0, b0, b1;
    unsigned char g0[64], g1[64];
    GLint64 start = -1, size = -1;

    prog = xfbProgram(vs, names, 2, GL_SEPARATE_ATTRIBS);
    if (!prog)
        return;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    b0 = markedBuffer(64);
    b1 = markedBuffer(64);
    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, b0, 8, 16);
    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 1, b1, 32, 12);
    glGetInteger64i_v(GL_TRANSFORM_FEEDBACK_BUFFER_START, 1, &start);
    glGetInteger64i_v(GL_TRANSFORM_FEEDBACK_BUFFER_SIZE, 1, &size);
    CHECK_EQ_INT(start, 32);
    CHECK_EQ_INT(size, 12);

    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 3);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedBufferSubData(b0, 0, 64, g0);
    glGetNamedBufferSubData(b1, 0, 64, g1);
    CHECK_MSG(floatAt(g0, 8) == 1.0f && floatAt(g0, 12) == 2.0f && floatAt(g0, 16) == 3.0f,
              "range 0 got %g %g %g", floatAt(g0, 8), floatAt(g0, 12), floatAt(g0, 16));
    CHECK_MSG(intAt(g1, 32) == -1 && intAt(g1, 36) == -2 && intAt(g1, 40) == -3,
              "range 1 got %d %d %d", intAt(g1, 32), intAt(g1, 36), intAt(g1, 40));
    CHECK_MSG(untouched(g0, 0, 8) && untouched(g0, 20, 64), "buffer 0 changed outside its range");
    CHECK_MSG(untouched(g1, 0, 32) && untouched(g1, 44, 64), "buffer 1 changed outside its range");

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 1, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &b0);
    glDeleteBuffers(1, &b1);
    glDeleteProgram(prog);
}

// GL 4.6 core 13.3.2: components in order, matrices as columns
GPU_TEST(gap_async, integer_unsigned_and_matrix_outputs_are_recorded_bit_exact)
{
    static const char *vs =
        "#version 460 core\n"
        "flat out int i;\n"
        "flat out uint u;\n"
        "out mat2x3 m;\n"
        "flat out ivec2 iv;\n"
        "void main() {\n"
        "    i = -7 - gl_VertexID;\n"
        "    u = 0xFFFFFFF0u + uint(gl_VertexID);\n"
        "    m = mat2x3(float(gl_VertexID + 1), 2.0, 3.0, 4.0, 5.0, 6.0);\n"
        "    iv = ivec2(gl_VertexID, -0x40000000);\n"
        "    gl_Position = vec4(0.0);\n"
        "}\n";
    static const char *names[] = { "i", "u", "m", "iv" };
    GLuint prog, vao = 0, b;
    unsigned char g[96];

    prog = xfbProgram(vs, names, 4, GL_INTERLEAVED_ATTRIBS);
    if (!prog)
        return;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    b = markedBuffer(96);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, b);
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 2);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedBufferSubData(b, 0, 96, g);
    for (int v = 0; v < 2; v++)
    {
        int o = v * 40;
        static const float rest[5] = { 2, 3, 4, 5, 6 };

        CHECK_MSG(intAt(g, o) == -7 - v, "vertex %d int %d", v, intAt(g, o));
        CHECK_MSG((uint32_t)intAt(g, o + 4) == 0xFFFFFFF0u + (uint32_t)v, "vertex %d uint 0x%x",
                  v, (uint32_t)intAt(g, o + 4));
        CHECK_MSG(floatAt(g, o + 8) == (float)(v + 1), "vertex %d m[0][0] %g", v, floatAt(g, o + 8));
        for (int k = 0; k < 5; k++)
            CHECK_MSG(floatAt(g, o + 12 + 4 * k) == rest[k], "vertex %d matrix float %d is %g",
                      v, k + 1, floatAt(g, o + 12 + 4 * k));
        CHECK_MSG(intAt(g, o + 32) == v && intAt(g, o + 36) == -0x40000000, "vertex %d ivec2 %d %d",
                  v, intAt(g, o + 32), intAt(g, o + 36));
    }
    CHECK_MSG(untouched(g, 80, 96), "recorded past two vertices");

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &b);
    glDeleteProgram(prog);
}

// GL 4.6 core 11.1.2.1: varyings may name struct members and members of
// struct array elements
GPU_TEST(gap_async, struct_members_are_recorded_by_name)
{
    static const char *vs =
        "#version 460 core\n"
        "struct S { float a; vec2 b; };\n"
        "out S s;\n"
        "out S arr[2];\n"
        "void main() {\n"
        "    s.a = 1.0; s.b = vec2(2.0, 3.0);\n"
        "    arr[0].a = 4.0; arr[0].b = vec2(5.0, 6.0);\n"
        "    arr[1].a = 7.0 + float(gl_VertexID); arr[1].b = vec2(8.0, 9.0);\n"
        "    gl_Position = vec4(0.0);\n"
        "}\n";
    static const char *names[] = { "arr[1].b", "s.a", "arr[1].a" };
    GLuint prog, vao = 0, b;
    unsigned char g[64];
    char name[32] = "";
    GLsizei len = 0, size = 0;
    GLenum type = 0;

    prog = xfbProgram(vs, names, 3, GL_INTERLEAVED_ATTRIBS);
    if (!prog)
        return;

    glGetTransformFeedbackVarying(prog, 0, sizeof name, &len, &size, &type, name);
    CHECK_STR_EQ(name, "arr[1].b");
    CHECK_EQ_UINT(type, GL_FLOAT_VEC2);
    CHECK_EQ_INT(size, 1);

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    b = markedBuffer(64);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, b);
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 2);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedBufferSubData(b, 0, 64, g);
    for (int v = 0; v < 2; v++)
    {
        int o = v * 16;
        CHECK_MSG(floatAt(g, o) == 8.0f && floatAt(g, o + 4) == 9.0f && floatAt(g, o + 8) == 1.0f &&
                  floatAt(g, o + 12) == 7.0f + (float)v,
                  "vertex %d recorded %g %g %g %g", v, floatAt(g, o), floatAt(g, o + 4),
                  floatAt(g, o + 8), floatAt(g, o + 12));
    }

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &b);
    glDeleteProgram(prog);
}

// GL 4.6 core 13.3.2: each begin writes from the start of the range again;
// a resume appends right after the last vertex written
GPU_TEST(gap_async, begin_restarts_at_the_range_start_and_resume_appends)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(location = 0) in float x;\n"
        "out float v;\n"
        "void main() { v = x; gl_Position = vec4(0.0); }\n";
    static const char *names[] = { "v" };
    static const GLfloat xs[5] = { 1, 2, 9, 3, 7 };
    GLuint prog, vao = 0, vbo = 0, b;
    unsigned char g[32];

    prog = xfbProgram(vs, names, 1, GL_INTERLEAVED_ATTRIBS);
    if (!prog)
        return;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof xs, xs, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 1, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    b = markedBuffer(32);
    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, b, 8, 24);
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);

    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 2);
    glPauseTransformFeedback();
    glDrawArrays(GL_POINTS, 2, 1);
    glResumeTransformFeedback();
    glDrawArrays(GL_POINTS, 3, 1);
    glEndTransformFeedback();

    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 4, 1);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedBufferSubData(b, 0, 32, g);
    CHECK_MSG(floatAt(g, 8) == 7.0f, "the second begin wrote at %g, not at the range start", floatAt(g, 8));
    CHECK_MSG(floatAt(g, 12) == 2.0f, "second vertex %g", floatAt(g, 12));
    CHECK_MSG(floatAt(g, 16) == 3.0f, "the vertex after the resume is %g, want 3", floatAt(g, 16));
    CHECK_MSG(untouched(g, 0, 8) && untouched(g, 20, 32), "bytes outside the recording changed");

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &b);
    glDeleteProgram(prog);
}

// GL 4.6 core 13.3.2: storage in the stride with no output is unmodified
GPU_TEST(gap_async, bytes_of_the_stride_no_output_covers_are_left_alone)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(xfb_buffer = 0, xfb_stride = 16) out;\n"
        "layout(xfb_offset = 4) out float a;\n"
        "layout(xfb_offset = 12) out float b;\n"
        "void main() { a = float(gl_VertexID) + 1.0; b = -a; gl_Position = vec4(0.0); }\n";
    GLuint prog, vao = 0, buf;
    unsigned char g[48];

    prog = xfbProgram(vs, NULL, 0, GL_INTERLEAVED_ATTRIBS);
    if (!prog)
        return;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    buf = markedBuffer(48);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 2);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedBufferSubData(buf, 0, 48, g);
    CHECK_MSG(floatAt(g, 4) == 1.0f && floatAt(g, 12) == -1.0f && floatAt(g, 20) == 2.0f &&
              floatAt(g, 28) == -2.0f, "recorded %g %g %g %g", floatAt(g, 4), floatAt(g, 12),
              floatAt(g, 20), floatAt(g, 28));
    CHECK_MSG(untouched(g, 0, 4) && untouched(g, 8, 12) && untouched(g, 16, 20) &&
              untouched(g, 24, 28) && untouched(g, 32, 48), "the gaps in the stride were overwritten");

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &buf);
    glDeleteProgram(prog);
}

// GL 4.6 core 13.3.3: drawing an object that is recording again is no
// error and uses the count from its last end
GPU_TEST(gap_async, drawing_a_feedback_object_that_records_again_uses_its_last_count)
{
    static const char *names[] = { "v" };
    static GLfloat pts[10];
    MGLTestTarget t;
    GLuint xprog, dprog, empty = 0, pvao = 0, pvbo = 0, xfb = 0, buf;
    char log[512] = "";

    for (int i = 0; i < 5; i++)
    {
        pts[2 * i] = (2.0f * (2 * i + 1.5f)) / 16.0f - 1.0f;
        pts[2 * i + 1] = (2.0f * 1.5f) / 16.0f - 1.0f;
    }

    xprog = xfbProgram(VS_XFB_ID, names, 1, GL_INTERLEAVED_ATTRIBS);
    dprog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!xprog || !dprog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(xprog);
        glDeleteProgram(dprog);
        return;
    }

    mgl_target_bind(&t);
    glClear(GL_COLOR_BUFFER_BIT);
    glGenVertexArrays(1, &empty);
    glGenVertexArrays(1, &pvao);
    glBindVertexArray(pvao);
    glGenBuffers(1, &pvbo);
    glBindBuffer(GL_ARRAY_BUFFER, pvbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof pts, pts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glGenTransformFeedbacks(1, &xfb);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, xfb);
    buf = markedBuffer(256);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);

    glUseProgram(xprog);
    glBindVertexArray(empty);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 3);
    glEndTransformFeedback();

    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 1);
    glPauseTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLuint q = 0, n = 0xdeadbeefu;

        glUseProgram(dprog);
        glBindVertexArray(pvao);
        glGenQueries(1, &q);
        glBeginQuery(GL_SAMPLES_PASSED, q);
        glDrawTransformFeedback(GL_POINTS, xfb);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        glEndQuery(GL_SAMPLES_PASSED);
        glGetQueryObjectuiv(q, GL_QUERY_RESULT, &n);
        CHECK_MSG(n == 3, "drew %u points while recording again, want the 3 from the last end", n);

        glEnable(GL_RASTERIZER_DISCARD);
        glUseProgram(xprog);
        glBindVertexArray(empty);
        glResumeTransformFeedback();
        glEndTransformFeedback();
        glDisable(GL_RASTERIZER_DISCARD);

        glUseProgram(dprog);
        glBindVertexArray(pvao);
        glBeginQuery(GL_SAMPLES_PASSED, q);
        glDrawTransformFeedback(GL_POINTS, xfb);
        glEndQuery(GL_SAMPLES_PASSED);
        glGetQueryObjectuiv(q, GL_QUERY_RESULT, &n);
        CHECK_MSG(n == 1, "drew %u points after the second end, want 1", n);
        glDeleteQueries(1, &q);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);
    glDeleteTransformFeedbacks(1, &xfb);
    glDeleteBuffers(1, &buf);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &empty);
    glDeleteVertexArrays(1, &pvao);
    glDeleteBuffers(1, &pvbo);
    glDeleteProgram(xprog);
    glDeleteProgram(dprog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 5.1.2, 5.1.3: deleting a buffer detaches it from a bound feedback
// object but not from an unbound one, which keeps recording into it
GPU_TEST(gap_async, a_deleted_buffer_stays_with_a_feedback_object_that_is_not_bound)
{
    static const char *names[] = { "v" };
    GLuint prog, vao = 0, x1 = 0, x2 = 0, b1 = 0, b2 = 0, q = 0, pw = 0xdeadbeefu;
    GLint v = -1;

    prog = xfbProgram(VS_XFB_ID, names, 1, GL_INTERLEAVED_ATTRIBS);
    if (!prog)
        return;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glCreateTransformFeedbacks(1, &x1);
    glCreateTransformFeedbacks(1, &x2);

    b1 = markedBuffer(64);
    glTransformFeedbackBufferBase(x1, 0, b1);
    glDeleteBuffers(1, &b1);
    CHECK(!glIsBuffer(b1));

    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, x1);
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);
    glGenQueries(1, &q);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q);
    glBeginTransformFeedback(GL_POINTS);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDrawArrays(GL_POINTS, 0, 2);
    glEndTransformFeedback();
    glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &pw);
    CHECK_MSG(pw == 2, "recorded %u points into the deleted but attached buffer, want 2", pw);
    mgl_drain_errors();

    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, x2);
    b2 = markedBuffer(64);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, b2);
    glDeleteBuffers(1, &b2);
    glGetIntegeri_v(GL_TRANSFORM_FEEDBACK_BUFFER_BINDING, 0, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegerv(GL_TRANSFORM_FEEDBACK_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    glBeginTransformFeedback(GL_POINTS);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    {
        GLint active = 0;
        glGetIntegerv(GL_TRANSFORM_FEEDBACK_ACTIVE, &active);
        if (active)
            glEndTransformFeedback();
    }
    glDisable(GL_RASTERIZER_DISCARD);

    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);
    glDeleteTransformFeedbacks(1, &x1);
    glDeleteTransformFeedbacks(1, &x2);
    glDeleteQueries(1, &q);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_drain_errors();
}

/* ---------- 4.1 sync objects ---------- */

// GL 4.6 core 4.1.2: a zero timeout only tests; 5.1.3: a sync someone waits
// on outlives its name
GPU_TEST(gap_async, zero_timeout_waits_only_test_and_a_waited_on_fence_can_be_deleted)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    GLsync f, g;
    GLenum r;
    GLint status = 0;
    unsigned char *px, c[4] = { 0 };
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = quads(&vbo);
    glUseProgram(prog);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    f = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    r = glClientWaitSync(f, 0, 0);
    CHECK_MSG(r == GL_ALREADY_SIGNALED || r == GL_TIMEOUT_EXPIRED, "zero timeout returned 0x%x", r);
    r = glClientWaitSync(f, GL_SYNC_FLUSH_COMMANDS_BIT, 2000000000ull);
    CHECK_MSG(r == GL_ALREADY_SIGNALED || r == GL_CONDITION_SATISFIED, "wait returned 0x%x", r);
    glGetSynciv(f, GL_SYNC_STATUS, 1, NULL, &status);
    CHECK_EQ_INT(status, GL_SIGNALED);
    glDeleteSync(f);

    glClear(GL_COLOR_BUFFER_BIT);
    g = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glWaitSync(g, 0, GL_TIMEOUT_IGNORED);
    glDeleteSync(g);
    CHECK(!glIsSync(g));
    glDrawArrays(GL_TRIANGLES, 6, 6);
    glFinish();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    if (px)
        mgl_pixel_at(px, &t, 4, 8, c);
    free(px);
    CHECK_MSG(c[1] == 255, "the draw after the deleted fence wait is missing: %d,%d,%d", c[0], c[1], c[2]);

    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

/* ---------- chapter 5 contexts ---------- */

static GLMContext newSharedContext(GLMContext share)
{
    GLMContext was = MGLgetCurrentContext();
    GLMContext c = createGLMContextShared(GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_DEPTH_COMPONENT, GL_FLOAT,
                                          GL_STENCIL_INDEX8, GL_UNSIGNED_BYTE, share);

    if (c)
    {
        MGLsetCurrentContext(c);
        CppCreateMGLRendererHeadless(c);
    }

    MGLsetCurrentContext(was);
    return c;
}

// GL 4.6 core 5: query, feedback and pipeline objects are not shared, and
// a query running in one context does not count another context's draws
GPU_TEST(gap_async, each_context_counts_only_its_own_draws_and_keeps_its_own_queries)
{
    GLMContext a = MGLgetCurrentContext(), b;
    MGLTestTarget ta, tb;
    GLuint prog, vao, vbo, qa = 0, xa = 0, pa = 0, r = 0;
    GLint cur = -1;
    char log[512] = "";

    prog = mgl_build_program(VS_POS, FS_GREEN, log, sizeof log);
    if (!prog || !mgl_target_create(&ta, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        glDeleteProgram(prog);
        return;
    }

    b = newSharedContext(a);
    CHECK(b != NULL);
    if (!b)
    {
        glDeleteProgram(prog);
        mgl_target_destroy(&ta);
        return;
    }

    mgl_target_bind(&ta);
    vao = quads(&vbo);
    glUseProgram(prog);
    glGenQueries(1, &qa);
    glCreateTransformFeedbacks(1, &xa);
    glCreateProgramPipelines(1, &pa);
    glBeginQuery(GL_SAMPLES_PASSED, qa);
    glDrawArrays(GL_TRIANGLES, 6, 6);

    MGLsetCurrentContext(b);
    CHECK(!glIsQuery(qa));
    CHECK(!glIsTransformFeedback(xa));
    CHECK(!glIsProgramPipeline(pa));
    glGetQueryiv(GL_SAMPLES_PASSED, GL_CURRENT_QUERY, &cur);
    CHECK_EQ_INT(cur, 0);

    if (mgl_target_create(&tb, 16, 16, GL_RGBA8, 0))
    {
        GLuint bvao, bvbo;

        mgl_target_bind(&tb);
        bvao = quads(&bvbo);
        glUseProgram(prog);
        CHECK_EQ_UINT(drawCounted(GL_SAMPLES_PASSED, 0, 6), 256u);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glFlush();
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        glUseProgram(0);
        dropQuads(bvao, bvbo);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        mgl_target_destroy(&tb);
    }
    else
        CHECK_MSG(0, "no target in the second context");

    MGLsetCurrentContext(a);
    glDrawArrays(GL_TRIANGLES, 6, 6);
    glEndQuery(GL_SAMPLES_PASSED);
    glGetQueryObjectuiv(qa, GL_QUERY_RESULT, &r);
    CHECK_MSG(r == 256, "the query counted %u, want the 2 x 128 drawn in its own context", r);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    destroyGLMContext(b);
    MGLsetCurrentContext(a);

    glDeleteQueries(1, &qa);
    glDeleteTransformFeedbacks(1, &xa);
    glDeleteProgramPipelines(1, &pa);
    glUseProgram(0);
    dropQuads(vao, vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&ta);
}
