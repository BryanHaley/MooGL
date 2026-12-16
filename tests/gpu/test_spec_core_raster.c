/*
 * test_spec_core_raster.c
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
 * Rules from GL 4.6 core chapters 13, 14, 15 and 19 that other tests leave
 * out: transform feedback locks, overflow and replay, depth clamp, clip
 * distances, viewport and depth range mapping, point, line and polygon
 * rasterization, polygon offset, scissor per viewport, early fragment tests,
 * fragment built-ins and outputs, and compute dispatch.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);

static const char *QUAD_VS =
    "#version 460 core\n"
    "uniform float z;\n"
    "const vec2 P[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));\n"
    "void main() { gl_Position = vec4(P[gl_VertexID], z, 1.0); }\n";

static const char *GREEN_FS =
    "#version 460 core\n"
    "out vec4 o;\n"
    "void main() { o = vec4(0, 1, 0, 1); }\n";

static GLuint compileStage(GLenum type, const char *src, char *log, int log_size)
{
    GLuint sh = glCreateShader(type);
    GLint ok = 0;

    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);

    if (!ok)
    {
        glGetShaderInfoLog(sh, log_size, NULL, log);
        glDeleteShader(sh);
        return 0;
    }

    return sh;
}

// gs and varying may be NULL; 0 if a stage fails
static GLuint linkWith(const char *vs, const char *gs, const char *fs, const char *varying)
{
    const char *src[3] = { vs, gs, fs };
    static const GLenum type[3] = { GL_VERTEX_SHADER, GL_GEOMETRY_SHADER, GL_FRAGMENT_SHADER };
    GLuint prog = glCreateProgram();
    char log[2048] = "";
    GLint ok = 0;

    for (int i = 0; i < 3; i++)
    {
        GLuint sh;

        if (!src[i])
            continue;

        sh = compileStage(type[i], src[i], log, sizeof log);
        if (!sh)
        {
            CHECK_MSG(0, "compile: %s", log);
            glDeleteProgram(prog);
            return 0;
        }

        glAttachShader(prog, sh);
        glDeleteShader(sh);
    }

    if (varying)
        glTransformFeedbackVaryings(prog, 1, &varying, GL_INTERLEAVED_ATTRIBS);

    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);

    if (!ok)
    {
        glGetProgramInfoLog(prog, sizeof log, NULL, log);
        CHECK_MSG(0, "link: %s", log);
        glDeleteProgram(prog);
        return 0;
    }

    return prog;
}

static GLuint buildProg(const char *vs, const char *fs)
{
    return linkWith(vs, NULL, fs, NULL);
}

static void readPixel(int x, int y, unsigned char px[4])
{
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
}

static float readDepth(int x, int y)
{
    float d = -1.0f;

    glReadPixels(x, y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
    return d;
}

static GLuint emptyVao(void)
{
    GLuint vao;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    return vao;
}

// RGBA8 colour plus a depth texture of the given format, bound with its viewport
typedef struct { GLuint fbo, color, depth; int size; } DepthTarget;

static int depthTargetCreate(DepthTarget *t, GLenum depth_format, int size)
{
    t->size = size;
    glGenTextures(1, &t->color);
    glBindTexture(GL_TEXTURE_2D, t->color);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, size, size);
    glGenTextures(1, &t->depth);
    glBindTexture(GL_TEXTURE_2D, t->depth);
    glTexStorage2D(GL_TEXTURE_2D, 1, depth_format, size, size);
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

// n RGBA8 colour attachments, all drawn
typedef struct { GLuint fbo, tex[3]; int n; } ColorTargets;

static void colorTargetsCreate(ColorTargets *t, int n)
{
    static const GLenum bufs[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };

    t->n = n;
    glGenFramebuffers(1, &t->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    glGenTextures(n, t->tex);

    for (int i = 0; i < n; i++)
    {
        glBindTexture(GL_TEXTURE_2D, t->tex[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 8, 8);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, t->tex[i], 0);
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    glDrawBuffers(n, bufs);
    glViewport(0, 0, 8, 8);
}

static void colorTargetRead(const ColorTargets *t, int i, unsigned char px[4])
{
    glReadBuffer(GL_COLOR_ATTACHMENT0 + i);
    readPixel(4, 4, px);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
}

static void colorTargetsDestroy(ColorTargets *t)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &t->fbo);
    glDeleteTextures(t->n, t->tex);
}

static GLuint queryResult(GLuint q)
{
    GLuint v = 0xDEAD;

    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &v);
    return v;
}

/* ---------- 13.3 transform feedback ---------- */

static const char *XFB_VS =
    "#version 460 core\n"
    "out float v;\n"
    "void main() { v = float(gl_VertexID); gl_Position = vec4(0, 0, 0, 1); gl_PointSize = 1.0; }\n";

static GLuint floatBuffer(GLenum target, int count, float fill)
{
    float data[16];
    GLuint b;

    for (int i = 0; i < count; i++)
        data[i] = fill;

    glGenBuffers(1, &b);
    glBindBuffer(target, b);
    glBufferData(target, count * (GLsizeiptr)sizeof(float), data, GL_DYNAMIC_COPY);
    return b;
}

// GL 4.6 core 13.3.1, 13.3.2
GPU_TEST(spec_core_raster, recording_locks_the_program_and_the_feedback_object)
{
    GLuint prog = linkWith(XFB_VS, NULL, GREEN_FS, "v");
    GLuint other = buildProg(QUAD_VS, GREEN_FS);
    GLuint xfb[2], buf, vao;
    GLint v = 0;

    if (!prog || !other)
        return;

    glGenTransformFeedbacks(2, xfb);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, xfb[0]);
    buf = floatBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 16, 0.0f);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
    vao = emptyVao();
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);

    glBeginTransformFeedback(GL_POINTS);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(other);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetIntegerv(GL_CURRENT_PROGRAM, &v);
    CHECK_EQ_INT(v, (GLint)prog);

    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, xfb[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetIntegerv(GL_TRANSFORM_FEEDBACK_BINDING, &v);
    CHECK_EQ_INT(v, (GLint)xfb[0]);

    glDeleteTransformFeedbacks(1, &xfb[0]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(glIsTransformFeedback(xfb[0]), GL_TRUE);

    // a paused object may be swapped out
    glPauseTransformFeedback();
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, xfb[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, xfb[0]);
    glResumeTransformFeedback();
    glEndTransformFeedback();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_RASTERIZER_DISCARD);
    glUseProgram(0);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 0);
    glDeleteTransformFeedbacks(2, xfb);
    glDeleteBuffers(1, &buf);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    glDeleteProgram(other);
}

// GL 4.6 core 13.3.2, table 13.1
GPU_TEST(spec_core_raster, draws_must_match_the_recording_mode_unless_paused)
{
    GLuint prog = linkWith(XFB_VS, NULL, GREEN_FS, "v");
    GLuint xfb, buf, vao;

    if (!prog)
        return;

    glGenTransformFeedbacks(1, &xfb);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, xfb);
    buf = floatBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 16, 0.0f);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
    vao = emptyVao();
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);

    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glDrawArrays(GL_POINTS, 0, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glPauseTransformFeedback();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glResumeTransformFeedback();
    glEndTransformFeedback();

    glBeginTransformFeedback(GL_TRIANGLES);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDrawArrays(GL_LINES, 0, 2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glEndTransformFeedback();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDisable(GL_RASTERIZER_DISCARD);
    glUseProgram(0);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 0);
    glDeleteTransformFeedbacks(1, &xfb);
    glDeleteBuffers(1, &buf);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
}

typedef struct { GLuint generated, written, overflow, stream_overflow; float data[8]; } XfbRun;

static void recordTriangles(GLuint prog, int buffer_floats, int vertices, XfbRun *r)
{
    GLuint xfb, buf, vao, q[4];

    glGenTransformFeedbacks(1, &xfb);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, xfb);
    buf = floatBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, buffer_floats, -1.0f);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
    vao = emptyVao();
    glGenQueries(4, q);
    glUseProgram(prog);
    glEnable(GL_RASTERIZER_DISCARD);

    glBeginQuery(GL_PRIMITIVES_GENERATED, q[0]);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q[1]);
    glBeginQuery(GL_TRANSFORM_FEEDBACK_OVERFLOW, q[2]);
    glBeginQueryIndexed(GL_TRANSFORM_FEEDBACK_STREAM_OVERFLOW, 0, q[3]);
    glBeginTransformFeedback(GL_TRIANGLES);
    glDrawArrays(GL_TRIANGLES, 0, vertices);
    glEndTransformFeedback();
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
    glEndQuery(GL_TRANSFORM_FEEDBACK_OVERFLOW);
    glEndQueryIndexed(GL_TRANSFORM_FEEDBACK_STREAM_OVERFLOW, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    r->generated = queryResult(q[0]);
    r->written = queryResult(q[1]);
    r->overflow = queryResult(q[2]);
    r->stream_overflow = queryResult(q[3]);
    memset(r->data, 0, sizeof r->data);
    glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buffer_floats * (GLsizeiptr)sizeof(float), r->data);

    glDisable(GL_RASTERIZER_DISCARD);
    glUseProgram(0);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 0);
    glDeleteQueries(4, q);
    glDeleteTransformFeedbacks(1, &xfb);
    glDeleteBuffers(1, &buf);
    glDeleteVertexArrays(1, &vao);
}

// GL 4.6 core 13.3.2, 13.4, 13.5
GPU_TEST(spec_core_raster, a_triangle_that_does_not_fit_is_not_recorded_and_overflows)
{
    GLuint prog = linkWith(XFB_VS, NULL, GREEN_FS, "v");
    XfbRun r;

    if (!prog)
        return;

    // room for 4 vertices: the first triangle fits, the second does not
    recordTriangles(prog, 4, 6, &r);
    CHECK_EQ_UINT(r.generated, 2);
    CHECK_EQ_UINT(r.written, 1);
    CHECK_EQ_UINT(r.overflow, GL_TRUE);
    CHECK_EQ_UINT(r.stream_overflow, GL_TRUE);
    CHECK_MSG(r.data[0] == 0.0f && r.data[1] == 1.0f && r.data[2] == 2.0f && r.data[3] == -1.0f,
              "buffer holds %g %g %g %g", r.data[0], r.data[1], r.data[2], r.data[3]);

    // 5 vertices make one whole triangle; the two left over are not recorded
    recordTriangles(prog, 8, 5, &r);
    CHECK_EQ_UINT(r.generated, 1);
    CHECK_EQ_UINT(r.written, 1);
    CHECK_EQ_UINT(r.overflow, GL_FALSE);
    CHECK_EQ_UINT(r.stream_overflow, GL_FALSE);
    CHECK_MSG(r.data[2] == 2.0f && r.data[3] == -1.0f && r.data[4] == -1.0f,
              "buffer holds %g %g %g past the triangle", r.data[2], r.data[3], r.data[4]);

    glDeleteProgram(prog);
}

// GL 4.6 core 13.3.3
GPU_TEST(spec_core_raster, feedback_replays_draw_each_instance_of_the_recording)
{
    static const char *rec_vs =
        "#version 460 core\n"
        "out vec4 pos;\n"
        "const vec2 P[3] = vec2[](vec2(-1, -1), vec2(3, -1), vec2(-1, 3));\n"
        "void main() { pos = vec4(P[gl_VertexID], 0, 1); gl_Position = pos; }\n";
    static const char *play_vs =
        "#version 460 core\n"
        "layout(location = 0) in vec4 p;\n"
        "void main() { gl_Position = p; }\n";
    GLuint rec = linkWith(rec_vs, NULL, GREEN_FS, "pos");
    GLuint play = buildProg(play_vs, GREEN_FS);
    GLuint xfb, buf, vao, pvao, q;
    GLint streams = 0;
    MGLTestTarget t;
    unsigned char px[4];

    if (!rec || !play || !mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        return;

    glGenTransformFeedbacks(1, &xfb);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, xfb);
    buf = floatBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 12, 0.0f);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
    vao = emptyVao();
    glUseProgram(rec);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_TRIANGLES);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);

    glGenVertexArrays(1, &pvao);
    glBindVertexArray(pvao);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, NULL);
    glEnableVertexAttribArray(0);
    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(play);
    glGenQueries(1, &q);

    glBeginQuery(GL_PRIMITIVES_GENERATED, q);
    glDrawTransformFeedbackInstanced(GL_TRIANGLES, xfb, 3);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_UINT(queryResult(q), 3);
    readPixel(4, 4, px);
    CHECK_MSG(px[1] == 255, "replay left green %d", px[1]);

    glBeginQuery(GL_PRIMITIVES_GENERATED, q);
    glDrawTransformFeedbackStreamInstanced(GL_TRIANGLES, xfb, 0, 2);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    CHECK_EQ_UINT(queryResult(q), 2);

    glGetIntegerv(GL_MAX_VERTEX_STREAMS, &streams);
    glDrawTransformFeedbackStream(GL_TRIANGLES, xfb, (GLuint)streams);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glUseProgram(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 0);
    glDeleteQueries(1, &q);
    glDeleteTransformFeedbacks(1, &xfb);
    glDeleteBuffers(1, &buf);
    glDeleteVertexArrays(1, &vao);
    glDeleteVertexArrays(1, &pvao);
    glDeleteProgram(rec);
    glDeleteProgram(play);
    mgl_target_destroy(&t);
}

/* ---------- defaults and setters ---------- */

static GLint getInt(GLenum pname)
{
    GLint v = -12345;

    glGetIntegerv(pname, &v);
    return v;
}

static GLfloat getFloat(GLenum pname)
{
    GLfloat v = -12345.0f;

    glGetFloatv(pname, &v);
    return v;
}

// GL 4.6 core 13.6, 13.7, 14.1, 14.3, 14.4, 14.5, 14.6, 14.9, table 23.x
GPU_TEST(spec_core_raster, a_new_context_starts_with_the_spec_raster_state)
{
    GLMContext was = MGLgetCurrentContext();
    GLMContext c = createGLMContext(GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_DEPTH_COMPONENT, GL_FLOAT,
                                    GL_STENCIL_INDEX8, GL_UNSIGNED_BYTE);
    GLint mode[2] = { 0, 0 }, n = 0;
    GLdouble range[2] = { -1, -1 };
    GLboolean b;

    CHECK(c != NULL);
    if (!c)
        return;

    MGLsetCurrentContext(c);
    CppCreateMGLRendererHeadless(c);

    CHECK_EQ_INT(glIsEnabled(GL_CULL_FACE), GL_FALSE);
    CHECK_EQ_INT(getInt(GL_CULL_FACE_MODE), GL_BACK);
    CHECK_EQ_INT(getInt(GL_FRONT_FACE), GL_CCW);
    glGetIntegerv(GL_POLYGON_MODE, mode);
    CHECK_EQ_INT(mode[0], GL_FILL);
    CHECK_EQ_INT(getFloat(GL_LINE_WIDTH), 1);
    CHECK_EQ_INT(getFloat(GL_POINT_SIZE), 1);
    CHECK_EQ_INT(glIsEnabled(GL_LINE_SMOOTH), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_POLYGON_SMOOTH), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_POLYGON_OFFSET_POINT), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_POLYGON_OFFSET_LINE), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_POLYGON_OFFSET_FILL), GL_FALSE);
    CHECK_EQ_INT(getFloat(GL_POLYGON_OFFSET_FACTOR), 0);
    CHECK_EQ_INT(getFloat(GL_POLYGON_OFFSET_UNITS), 0);
    CHECK_EQ_INT(getFloat(GL_POLYGON_OFFSET_CLAMP), 0);
    CHECK_EQ_INT(glIsEnabled(GL_PROGRAM_POINT_SIZE), GL_FALSE);
    CHECK_EQ_INT(getInt(GL_POINT_SPRITE_COORD_ORIGIN), GL_UPPER_LEFT);
    CHECK_EQ_INT(getFloat(GL_POINT_FADE_THRESHOLD_SIZE), 1);
    CHECK_EQ_INT(getInt(GL_CLIP_ORIGIN), GL_LOWER_LEFT);
    CHECK_EQ_INT(getInt(GL_CLIP_DEPTH_MODE), GL_NEGATIVE_ONE_TO_ONE);
    CHECK_EQ_INT(glIsEnabled(GL_CLIP_DISTANCE0), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_DEPTH_CLAMP), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_RASTERIZER_DISCARD), GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_MULTISAMPLE), GL_TRUE);
    CHECK_EQ_INT(glIsEnabled(GL_SAMPLE_SHADING), GL_FALSE);
    CHECK_EQ_INT(getFloat(GL_MIN_SAMPLE_SHADING_VALUE), 0);
    CHECK_EQ_INT(glIsEnabled(GL_SAMPLE_COVERAGE), GL_FALSE);
    CHECK_EQ_INT(getFloat(GL_SAMPLE_COVERAGE_VALUE), 1);
    glGetBooleanv(GL_SAMPLE_COVERAGE_INVERT, &b);
    CHECK_EQ_INT(b, GL_FALSE);
    CHECK_EQ_INT(glIsEnabled(GL_SAMPLE_MASK), GL_FALSE);

    glGetIntegerv(GL_MAX_VIEWPORTS, &n);
    CHECK(n >= 16);
    CHECK_EQ_INT(glIsEnabledi(GL_SCISSOR_TEST, (GLuint)n - 1), GL_FALSE);
    glGetDoublei_v(GL_DEPTH_RANGE, (GLuint)n - 1, range);
    CHECK_MSG(range[0] == 0.0 && range[1] == 1.0, "last depth range %g %g", range[0], range[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    MGLsetCurrentContext(was);
    destroyGLMContext(c);
}

// GL 4.6 core 13.6, 13.7, 14.6.1, 14.6.4
GPU_TEST(spec_core_raster, raster_setters_reject_bad_enums_and_keep_their_state)
{
    GLint mode[2] = { 0, 0 };

    glProvokingVertex(GL_FIRST_VERTEX_CONVENTION);
    glProvokingVertex(GL_TRIANGLES);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    CHECK_EQ_INT(getInt(GL_PROVOKING_VERTEX), GL_FIRST_VERTEX_CONVENTION);
    glProvokingVertex(GL_LAST_VERTEX_CONVENTION);

    glFrontFace(GL_CW);
    glFrontFace(GL_FRONT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    CHECK_EQ_INT(getInt(GL_FRONT_FACE), GL_CW);
    glFrontFace(GL_CCW);

    glCullFace(GL_FRONT);
    glCullFace(GL_CW);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    CHECK_EQ_INT(getInt(GL_CULL_FACE_MODE), GL_FRONT);
    glCullFace(GL_BACK);

    glPolygonMode(GL_FRONT_AND_BACK, GL_TRIANGLES);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetIntegerv(GL_POLYGON_MODE, mode);
    CHECK_EQ_INT(mode[0], GL_FILL);

    glClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE);
    CHECK_EQ_INT(getInt(GL_CLIP_ORIGIN), GL_UPPER_LEFT);
    CHECK_EQ_INT(getInt(GL_CLIP_DEPTH_MODE), GL_ZERO_TO_ONE);
    glClipControl(GL_CCW, GL_NEGATIVE_ONE_TO_ONE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    CHECK_EQ_INT(getInt(GL_CLIP_ORIGIN), GL_UPPER_LEFT);
    CHECK_EQ_INT(getInt(GL_CLIP_DEPTH_MODE), GL_ZERO_TO_ONE);
    glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 13.7 clipping ---------- */

// GL 4.6 core 13.7, 17.3.4
GPU_TEST(spec_core_raster, depth_clamp_keeps_what_the_near_and_far_planes_cut)
{
    GLuint prog = buildProg(QUAD_VS, GREEN_FS), vao;
    MGLTestTarget t;
    unsigned char px[4];
    GLint z;

    if (!prog || !mgl_target_create(&t, 8, 8, GL_RGBA8, 1))
        return;

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    z = glGetUniformLocation(prog, "z");
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glClearColor(0, 0, 0, 1);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUniform1f(z, 1.5f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    readPixel(4, 4, px);
    CHECK_MSG(px[1] == 0, "past the far plane without clamping drew %d", px[1]);

    glEnable(GL_DEPTH_CLAMP);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    readPixel(4, 4, px);
    CHECK_MSG(px[1] == 255, "past the far plane with clamping drew %d", px[1]);
    CHECK_NEAR(readDepth(4, 4), 1.0, 1e-4);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUniform1f(z, -1.5f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    readPixel(4, 4, px);
    CHECK_MSG(px[1] == 255, "before the near plane with clamping drew %d", px[1]);
    CHECK_NEAR(readDepth(4, 4), 0.0, 1e-4);

    // clamped to the depth range, not to [0, 1]
    glDepthRange(0.2, 0.6);
    glUniform1f(z, 1.5f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_NEAR(readDepth(4, 4), 0.6, 1e-3);
    glDepthRange(0.0, 1.0);

    glDisable(GL_DEPTH_CLAMP);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 13.7: drawing with d and then -d covers each pixel exactly once
GPU_TEST(spec_core_raster, clip_distance_halves_cover_each_pixel_once)
{
    static const char *vs =
        "#version 460 core\n"
        "uniform float s;\n"
        "const vec2 P[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));\n"
        "void main() {\n"
        "    vec2 p = P[gl_VertexID];\n"
        "    gl_Position = vec4(p, 0, 1);\n"
        "    gl_ClipDistance[0] = s * (0.37 * p.x + 0.61 * p.y - 0.05);\n"
        "}\n";
    static const char *fs =
        "#version 460 core\n"
        "out vec4 o;\n"
        "void main() { o = vec4(0.4, 0, 0, 1); }\n";
    GLuint prog = buildProg(vs, fs), vao;
    MGLTestTarget t;
    unsigned char *px;
    int bad = 0, first = -1;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_CLIP_DISTANCE0);

    glUniform1f(glGetUniformLocation(prog, "s"), 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUniform1f(glGetUniformLocation(prog, "s"), -1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    px = mgl_read_rgba8(&t);
    for (int i = 0; px && i < 16 * 16; i++)
        if (abs(px[i * 4] - 102) > 2)
        {
            if (first < 0)
                first = i;
            bad++;
        }

    CHECK_MSG(px && bad == 0, "%d pixels not drawn exactly once, first at %d reads %d", bad, first,
              first >= 0 ? px[first * 4] : -1);
    free(px);

    glDisable(GL_CLIP_DISTANCE0);
    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 13.8 viewports and depth range ---------- */

// GL 4.6 core 13.8.1, 14.9.2
GPU_TEST(spec_core_raster, whole_viewport_scissor_and_depth_range_calls_set_every_index)
{
    GLint n = 0, box[4], keep_box[4];
    GLfloat vp[4], keep_vp[4];
    GLdouble dr[2];

    glGetIntegerv(GL_MAX_VIEWPORTS, &n);
    glGetFloati_v(GL_VIEWPORT, 0, keep_vp);
    glGetIntegeri_v(GL_SCISSOR_BOX, 0, keep_box);
    CHECK(n >= 16);

    glViewport(1, 2, 3, 4);
    glGetFloati_v(GL_VIEWPORT, (GLuint)n - 1, vp);
    CHECK_MSG(vp[0] == 1 && vp[1] == 2 && vp[2] == 3 && vp[3] == 4, "last viewport %g %g %g %g",
              vp[0], vp[1], vp[2], vp[3]);

    glScissor(5, 6, 7, 8);
    glGetIntegeri_v(GL_SCISSOR_BOX, (GLuint)n - 1, box);
    CHECK_MSG(box[0] == 5 && box[1] == 6 && box[2] == 7 && box[3] == 8, "last scissor %d %d %d %d",
              box[0], box[1], box[2], box[3]);

    glDepthRange(0.25, 0.5);
    glGetDoublei_v(GL_DEPTH_RANGE, (GLuint)n - 1, dr);
    CHECK_MSG(dr[0] == 0.25 && dr[1] == 0.5, "last depth range %g %g", dr[0], dr[1]);

    glEnable(GL_SCISSOR_TEST);
    CHECK_EQ_INT(glIsEnabledi(GL_SCISSOR_TEST, (GLuint)n - 1), GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    CHECK_EQ_INT(glIsEnabledi(GL_SCISSOR_TEST, (GLuint)n - 1), GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glEnablei(GL_SCISSOR_TEST, (GLuint)n);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glDisablei(GL_SCISSOR_TEST, (GLuint)n);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glIsEnabledi(GL_SCISSOR_TEST, (GLuint)n);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glViewport((GLint)keep_vp[0], (GLint)keep_vp[1], (GLsizei)keep_vp[2], (GLsizei)keep_vp[3]);
    glScissor(keep_box[0], keep_box[1], keep_box[2], keep_box[3]);
    glDepthRange(0.0, 1.0);
}

// GL 4.6 core 13.8.1
GPU_TEST(spec_core_raster, viewport_origin_is_clamped_to_the_bounds_range)
{
    GLfloat range[2] = { 0, 0 }, vp[4], keep[4];
    GLint bits = -1;

    glGetFloatv(GL_VIEWPORT_BOUNDS_RANGE, range);
    glGetIntegerv(GL_VIEWPORT_SUBPIXEL_BITS, &bits);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(range[0] <= -32768.0f && range[1] >= 32767.0f, "bounds range %g %g", range[0], range[1]);
    CHECK(bits >= 0);

    glGetFloati_v(GL_VIEWPORT, 1, keep);
    glViewportIndexedf(1, -1.0e9f, 1.0e9f, 4, 4);
    glGetFloati_v(GL_VIEWPORT, 1, vp);
    CHECK_MSG(vp[0] == range[0] && vp[1] == range[1], "origin %g %g, bounds %g %g", vp[0], vp[1], range[0],
              range[1]);
    glViewportIndexedfv(1, keep);
}

// GL 4.6 core 13.8.1: zw = (f - n) / 2 * zd + (n + f) / 2, or (f - n) * zd + n for ZERO_TO_ONE
GPU_TEST(spec_core_raster, depth_range_maps_window_depth_even_when_reversed)
{
    GLuint prog = buildProg(QUAD_VS, GREEN_FS), vao;
    MGLTestTarget t;

    if (!prog || !mgl_target_create(&t, 8, 8, GL_RGBA8, 1))
        return;

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    glUniform1f(glGetUniformLocation(prog, "z"), 0.25f);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);

    glDepthRange(0.8, 0.2);
    glDepthRangeIndexed(1, 0.9, 0.9);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_NEAR(readDepth(4, 4), 0.425, 2e-3);

    glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_NEAR(readDepth(4, 4), 0.65, 2e-3);
    glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);

    glDepthRange(0.0, 1.0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 14.1, 14.3 discard and multisampling ---------- */

// GL 4.6 core 14.1
GPU_TEST(spec_core_raster, rasterizer_discard_ignores_clear_buffer)
{
    static const GLfloat green[4] = { 0, 1, 0, 1 };
    MGLTestTarget t;
    unsigned char px[4];

    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_RASTERIZER_DISCARD);
    glClearBufferfv(GL_COLOR, 0, green);
    glDisable(GL_RASTERIZER_DISCARD);
    readPixel(4, 4, px);
    CHECK_MSG(px[0] == 255 && px[1] == 0, "discarded clear buffer left %d %d", px[0], px[1]);
    mgl_target_destroy(&t);
}

// GL 4.6 core 14.3.1, 15.2.2: with MULTISAMPLE off coverage is all or nothing and gl_SampleID is 0
GPU_TEST(spec_core_raster, multisample_off_gives_full_coverage_and_sample_zero)
{
    static const char *vs =
        "#version 460 core\n"
        "const vec2 P[3] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(-1, 1));\n"
        "void main() { gl_Position = vec4(P[gl_VertexID], 0, 1); }\n";
    static const char *fs_id =
        "#version 460 core\n"
        "out vec4 o;\n"
        "void main() { o = vec4(1, gl_SampleID == 0 ? 1.0 : 0.0, 1, 1); }\n";
    GLuint white = buildProg(vs, "#version 460 core\nout vec4 o;\nvoid main() { o = vec4(1); }\n");
    GLuint ids = buildProg(vs, fs_id);
    GLuint rbo, fbo, vao;
    MGLTestTarget res;
    unsigned char *px;
    int partial = 0, cut = 0, ids_past_zero = 0;

    if (!white || !ids || !mgl_target_create(&res, 16, 16, GL_RGBA8, 0))
        return;

    glGenRenderbuffers(1, &rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, rbo);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, 16, 16);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo);
    glViewport(0, 0, 16, 16);
    vao = emptyVao();

    // multisampled white, single-sample white, single-sample sample ids
    for (int pass = 0; pass < 3; pass++)
    {
        if (pass == 0) glEnable(GL_MULTISAMPLE); else glDisable(GL_MULTISAMPLE);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(pass < 2 ? white : ids);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, res.fbo);
        glBlitFramebuffer(0, 0, 16, 16, 0, 0, 16, 16, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, res.fbo);

        px = mgl_read_rgba8(&res);
        for (int i = 0; px && i < 16 * 16; i++)
        {
            int r = px[i * 4];

            if (pass == 0)
                partial += r > 10 && r < 245;
            else if (pass == 1)
                cut += r != 0 && r != 255;
            else
                ids_past_zero += r != 0 && px[i * 4 + 1] != 255;
        }
        free(px);
    }

    CHECK_MSG(partial > 0, "multisampled edge had no partly covered pixels");
    CHECK_MSG(cut == 0, "%d pixels partly covered while multisampling was off", cut);
    CHECK_MSG(ids_past_zero == 0, "%d pixels saw a sample id past 0 while multisampling was off", ids_past_zero);

    glEnable(GL_MULTISAMPLE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rbo);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(white);
    glDeleteProgram(ids);
    mgl_target_destroy(&res);
}

// GL 4.6 core 14.3.1.1, 14.9.3
GPU_TEST(spec_core_raster, sample_shading_and_coverage_values_are_clamped)
{
    GLboolean inv = GL_FALSE;

    glMinSampleShading(7.0f);
    CHECK_EQ_INT(getFloat(GL_MIN_SAMPLE_SHADING_VALUE), 1);
    glMinSampleShading(-2.0f);
    CHECK_EQ_INT(getFloat(GL_MIN_SAMPLE_SHADING_VALUE), 0);

    glSampleCoverage(5.0f, GL_TRUE);
    CHECK_EQ_INT(getFloat(GL_SAMPLE_COVERAGE_VALUE), 1);
    glGetBooleanv(GL_SAMPLE_COVERAGE_INVERT, &inv);
    CHECK_EQ_INT(inv, GL_TRUE);
    glSampleCoverage(-1.0f, GL_FALSE);
    CHECK_EQ_INT(getFloat(GL_SAMPLE_COVERAGE_VALUE), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glSampleCoverage(1.0f, GL_FALSE);
    glMinSampleShading(0.0f);
}

// GL 4.6 core 15.2.2
GPU_TEST(spec_core_raster, sample_built_ins_in_a_single_sample_target)
{
    static const char *fs =
        "#version 460 core\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    o = vec4(gl_SampleID == 0 ? 1.0 : 0.0, gl_SamplePosition == vec2(0.5) ? 1.0 : 0.0,\n"
        "             gl_SampleMaskIn[0] == 1 ? 1.0 : 0.0, gl_NumSamples == 1 ? 1.0 : 0.0);\n"
        "}\n";
    GLuint prog = buildProg(QUAD_VS, fs), vao;
    MGLTestTarget t;
    unsigned char px[4];

    if (!prog || !mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    readPixel(3, 5, px);
    CHECK_MSG(px[0] == 255 && px[1] == 255 && px[2] == 255 && px[3] == 255,
              "id %d, position %d, mask in %d, sample count %d", px[0], px[1], px[2], px[3]);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 14.4, 14.5 points and lines ---------- */

static int countLit(const MGLTestTarget *t, int channel)
{
    unsigned char *px = mgl_read_rgba8(t);
    int n = 0;

    for (int i = 0; px && i < t->width * t->height; i++)
        n += px[i * 4 + channel] > 127;

    free(px);
    return n;
}

// GL 4.6 core 14.4
GPU_TEST(spec_core_raster, point_size_comes_from_glPointSize_unless_program_point_size_is_on)
{
    static const char *vs =
        "#version 460 core\n"
        "void main() { gl_Position = vec4(0.0625, 0.0625, 0, 1); gl_PointSize = 9.0; }\n";
    GLuint prog = buildProg(vs, GREEN_FS), vao;
    MGLTestTarget t;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    glPointSize(3.0f);
    glPointSize(0.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glPointSize(-1.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK_EQ_INT(getFloat(GL_POINT_SIZE), 3);

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);

    // the point sits on pixel (8, 8)'s centre
    glDisable(GL_PROGRAM_POINT_SIZE);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 0, 1);
    CHECK_EQ_INT(countLit(&t, 1), 3 * 3);

    glEnable(GL_PROGRAM_POINT_SIZE);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 0, 1);
    CHECK_EQ_INT(countLit(&t, 1), 9 * 9);
    glDisable(GL_PROGRAM_POINT_SIZE);

    glPointSize(1.0f);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 14.5, 14.5.1 rules 2 and 3
GPU_TEST(spec_core_raster, a_thin_line_has_one_fragment_per_major_step)
{
    static const char *vs =
        "#version 460 core\n"
        "uniform vec4 ends;\n"
        "void main() { vec2 w = gl_VertexID == 0 ? ends.xy : ends.zw;\n"
        "              gl_Position = vec4(w / 16.0 - 1.0, 0, 1); }\n";
    GLuint prog = buildProg(vs, GREEN_FS), vao;
    MGLTestTarget t;
    unsigned char *px;

    if (!prog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0))
        return;

    glLineWidth(0.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glLineWidth(-2.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK_EQ_INT(getFloat(GL_LINE_WIDTH), 1);

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);

    for (int ymajor = 0; ymajor < 2; ymajor++)
    {
        int most = 0, total = 0;

        // 27 pixels along the major axis, a third of that across
        if (ymajor)
            glUniform4f(glGetUniformLocation(prog, "ends"), 5.5f, 2.5f, 14.5f, 29.5f);
        else
            glUniform4f(glGetUniformLocation(prog, "ends"), 2.5f, 5.5f, 29.5f, 14.5f);

        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_LINES, 0, 2);
        px = mgl_read_rgba8(&t);

        for (int a = 0; px && a < 32; a++)
        {
            int n = 0;

            for (int b = 0; b < 32; b++)
            {
                int i = ymajor ? a * 32 + b : b * 32 + a;

                n += px[i * 4 + 1] > 127;
            }

            most = n > most ? n : most;
            total += n;
        }

        free(px);
        CHECK_MSG(most == 1, "%s line put %d fragments in one %s", ymajor ? "y-major" : "x-major", most,
                  ymajor ? "row" : "column");
        CHECK_MSG(total >= 26 && total <= 28, "%s line made %d fragments, want 27 +- 1",
                  ymajor ? "y-major" : "x-major", total);
    }

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 14.4, 14.5, 15.2.2: culling is for polygons; points and lines face front
GPU_TEST(spec_core_raster, points_and_lines_are_front_facing_and_never_culled)
{
    static const char *vs =
        "#version 460 core\n"
        "const vec2 P[3] = vec2[](vec2(0.0625, 0.0625), vec2(-0.9, -0.4375), vec2(0.9, -0.4375));\n"
        "void main() { gl_Position = vec4(P[gl_VertexID], 0, 1); }\n";
    static const char *fs =
        "#version 460 core\n"
        "out vec4 o;\n"
        "void main() { o = gl_FrontFacing ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1); }\n";
    GLuint prog = buildProg(vs, fs), vao;
    MGLTestTarget t;
    unsigned char px[4];

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glFrontFace(GL_CW);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT_AND_BACK);

    glDrawArrays(GL_POINTS, 0, 1);
    glDrawArrays(GL_LINES, 1, 2);
    readPixel(8, 8, px);
    CHECK_MSG(px[1] == 255 && px[0] == 0, "point read %d %d", px[0], px[1]);
    CHECK_EQ_INT(countLit(&t, 0), 0);
    CHECK_MSG(countLit(&t, 1) > 10, "line and point lit %d pixels", countLit(&t, 1));

    glDisable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 14.6 polygons ---------- */

// GL 4.6 core 14.6.1, 14.6.4: facing and culling come from the triangle before line mode
GPU_TEST(spec_core_raster, line_mode_keeps_the_triangle_facing_and_culling)
{
    static const char *vs =
        "#version 460 core\n"
        "const vec2 P[3] = vec2[](vec2(-0.6875, -0.6875), vec2(-0.6875, 0.6875), vec2(0.6875, -0.6875));\n"
        "void main() { gl_Position = vec4(P[gl_VertexID], 0, 1); }\n";
    static const char *fs =
        "#version 460 core\n"
        "out vec4 o;\n"
        "void main() { o = gl_FrontFacing ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1); }\n";
    GLuint prog = buildProg(vs, fs), vao;
    MGLTestTarget t;
    int red, green;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

    // clockwise, so back-facing
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    red = countLit(&t, 0);
    green = countLit(&t, 1);
    CHECK_MSG(red > 10 && green == 0, "edges lit %d back-facing and %d front-facing pixels", red, green);

    glEnable(GL_CULL_FACE);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_EQ_INT(countLit(&t, 0) + countLit(&t, 1), 0);

    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 14.6.1: smooth inputs are perspective correct, noperspective ones are linear on screen
GPU_TEST(spec_core_raster, noperspective_inputs_interpolate_in_window_space)
{
    static const char *vs =
        "#version 460 core\n"
        "const vec2 P[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));\n"
        "out float smooth_t;\n"
        "noperspective out float linear_t;\n"
        "void main() {\n"
        "    vec2 p = P[gl_VertexID];\n"
        "    float w = p.x < 0.0 ? 1.0 : 3.0;\n"
        "    smooth_t = linear_t = p.x < 0.0 ? 0.0 : 1.0;\n"
        "    gl_Position = vec4(p * w, 0, w);\n"
        "}\n";
    static const char *fs =
        "#version 460 core\n"
        "in float smooth_t;\n"
        "noperspective in float linear_t;\n"
        "out vec4 o;\n"
        "void main() { o = vec4(smooth_t, linear_t, 0, 1); }\n";
    GLuint prog = buildProg(vs, fs), vao;
    MGLTestTarget t;
    unsigned char px[4];
    double s = 7.5 / 16.0, persp = (s / 3.0) / ((1.0 - s) + s / 3.0);

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    readPixel(7, 3, px);
    CHECK_NEAR(px[0] / 255.0, persp, 2.5 / 255.0);
    CHECK_NEAR(px[1] / 255.0, s, 2.5 / 255.0);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 14.6.5: each polygon mode has its own offset enable
GPU_TEST(spec_core_raster, polygon_offset_follows_the_enable_of_the_polygon_mode)
{
    static const char *vs =
        "#version 460 core\n"
        "const vec2 P[3] = vec2[](vec2(-0.4375, -0.4375), vec2(0.4375, -0.4375), vec2(-0.4375, 0.4375));\n"
        "void main() { gl_Position = vec4(P[gl_VertexID], 0, 1); }\n";
    static const struct { GLenum mode, own, other; int x, y; } cases[] = {
        { GL_POINT, GL_POLYGON_OFFSET_POINT, GL_POLYGON_OFFSET_FILL, 4, 4 },
        { GL_LINE, GL_POLYGON_OFFSET_LINE, GL_POLYGON_OFFSET_FILL, 7, 4 },
        { GL_FILL, GL_POLYGON_OFFSET_FILL, GL_POLYGON_OFFSET_LINE, 6, 6 },
    };
    GLuint prog = buildProg(vs, GREEN_FS), vao;
    DepthTarget t;

    if (!prog)
        return;

    if (!depthTargetCreate(&t, GL_DEPTH_COMPONENT32F, 16))
    {
        CHECK_MSG(0, "depth target incomplete");
        depthTargetDestroy(&t);
        return;
    }

    vao = emptyVao();
    glUseProgram(prog);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glPolygonOffset(0.0f, 10000.0f);

    for (int i = 0; i < 3; i++)
    {
        unsigned char px[4];
        float off, on;

        glPolygonMode(GL_FRONT_AND_BACK, cases[i].mode);

        glEnable(cases[i].other);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        readPixel(cases[i].x, cases[i].y, px);
        off = readDepth(cases[i].x, cases[i].y);
        glDisable(cases[i].other);

        glEnable(cases[i].own);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        on = readDepth(cases[i].x, cases[i].y);
        glDisable(cases[i].own);

        CHECK_MSG(px[1] == 255, "mode %#x missed pixel (%d, %d)", cases[i].mode, cases[i].x, cases[i].y);
        CHECK_MSG(fabsf(off - 0.5f) < 1e-5f, "mode %#x moved by another mode's enable: %g", cases[i].mode, off);
        CHECK_MSG(on > 0.5f + 1e-4f, "mode %#x not moved by its own enable: %g", cases[i].mode, on);
    }

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glPolygonOffset(0.0f, 0.0f);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    depthTargetDestroy(&t);
}

// GL 4.6 core 14.6.5: offset depth is clamped to [0, 1] even in a float depth buffer
GPU_TEST(spec_core_raster, offset_depth_is_clamped_in_a_float_depth_buffer)
{
    GLuint prog = buildProg(QUAD_VS, GREEN_FS), vao;
    DepthTarget t;
    GLint z;

    if (!prog)
        return;

    if (!depthTargetCreate(&t, GL_DEPTH_COMPONENT32F, 8))
    {
        CHECK_MSG(0, "depth target incomplete");
        depthTargetDestroy(&t);
        return;
    }

    vao = emptyVao();
    glUseProgram(prog);
    z = glGetUniformLocation(prog, "z");
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glEnable(GL_POLYGON_OFFSET_FILL);

    glClearDepth(0.5);
    glClear(GL_DEPTH_BUFFER_BIT);
    glPolygonOffset(0.0f, 1.0e8f);
    glUniform1f(z, 0.9f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_MSG(readDepth(4, 4) == 1.0f, "pushed past far: depth %.9g", readDepth(4, 4));

    glClear(GL_DEPTH_BUFFER_BIT);
    glPolygonOffset(0.0f, -1.0e8f);
    glUniform1f(z, -0.9f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_MSG(readDepth(4, 4) == 0.0f, "pulled past near: depth %.9g", readDepth(4, 4));

    glClearDepth(1.0);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(0.0f, 0.0f);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    depthTargetDestroy(&t);
}

/* ---------- 14.9 early per-fragment tests ---------- */

// GL 4.6 core 14.9.2: a primitive uses the scissor of its viewport, a clear uses scissor 0
GPU_TEST(spec_core_raster, scissor_follows_the_viewport_index)
{
    static const char *gs =
        "#version 460 core\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 3) out;\n"
        "void main() {\n"
        "    for (int i = 0; i < 3; i++) { gl_Position = gl_in[i].gl_Position; gl_ViewportIndex = 1; EmitVertex(); }\n"
        "}\n";
    GLuint plain = buildProg(QUAD_VS, GREEN_FS), routed = linkWith(QUAD_VS, gs, GREEN_FS, NULL), vao;
    MGLTestTarget t;

    if (!plain || !routed || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    glViewportIndexedf(1, 0, 0, 16, 16);
    glScissorIndexed(1, 0, 0, 4, 4);
    glEnablei(GL_SCISSOR_TEST, 1);
    vao = emptyVao();
    glClearColor(0, 0, 0, 1);

    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(routed);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_INT(countLit(&t, 1), 16);

    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(plain);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_INT(countLit(&t, 1), 256);

    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    CHECK_EQ_INT(countLit(&t, 0), 256);

    glDisablei(GL_SCISSOR_TEST, 1);
    glScissorIndexed(1, 0, 0, 16, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(plain);
    glDeleteProgram(routed);
    mgl_target_destroy(&t);
}

// GL 4.6 core 14.9.4, 15.2.4
GPU_TEST(spec_core_raster, early_fragment_tests_keep_the_rasterized_depth)
{
    static const char *early =
        "#version 460 core\n"
        "layout(early_fragment_tests) in;\n"
        "out vec4 o;\n"
        "void main() { gl_FragDepth = 0.9; o = vec4(0, 1, 0, 1); }\n";
    static const char *late =
        "#version 460 core\n"
        "out vec4 o;\n"
        "void main() { gl_FragDepth = 0.9; o = vec4(0, 1, 0, 1); }\n";
    GLuint pe = buildProg(QUAD_VS, early), pl = buildProg(QUAD_VS, late), vao;
    MGLTestTarget t;

    if (!pe || !pl || !mgl_target_create(&t, 8, 8, GL_RGBA8, 1))
        return;

    mgl_target_bind(&t);
    vao = emptyVao();
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);

    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(pl);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_NEAR(readDepth(4, 4), 0.9, 1e-3);

    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(pe);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_NEAR(readDepth(4, 4), 0.5, 1e-3);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(pe);
    glDeleteProgram(pl);
    mgl_target_destroy(&t);
}

// GL 4.6 core 14.9.4: with early tests a hidden fragment never runs the shader
GPU_TEST(spec_core_raster, early_fragment_tests_skip_the_shader_for_hidden_fragments)
{
    static const char *fs =
        "#version 460 core\n"
        "layout(early_fragment_tests) in;\n"
        "layout(std430, binding = 3) buffer Count { uint n; };\n"
        "out vec4 o;\n"
        "void main() { atomicAdd(n, 1u); o = vec4(0, 1, 0, 1); }\n";
    GLuint prog = buildProg(QUAD_VS, fs), vao, ssbo, zero = 0, n = 0;
    MGLTestTarget t;
    GLint z;

    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 1))
        return;

    glGenBuffers(1, &ssbo);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, ssbo);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 4, &zero, GL_DYNAMIC_COPY);

    mgl_target_bind(&t);
    vao = emptyVao();
    glUseProgram(prog);
    z = glGetUniformLocation(prog, "z");
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glClearColor(0, 0, 0, 1);
    glClearDepth(0.2);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glUniform1f(z, 0.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 4, &n);
    CHECK_MSG(n == 0, "hidden fragments ran the shader %u times", n);
    CHECK_EQ_INT(countLit(&t, 1), 0);

    glUniform1f(z, -0.9f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 4, &n);
    CHECK_MSG(n == 256, "visible fragments ran the shader %u times, want 256", n);

    glClearDepth(1.0);
    glUseProgram(0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glDeleteBuffers(1, &ssbo);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

/* ---------- 15 fragment shaders ---------- */

// GL 4.6 core 15.2.2, equation 15.1
GPU_TEST(spec_core_raster, frag_coord_follows_pixel_center_and_origin_layouts)
{
    static const char *vs =
        "#version 460 core\n"
        "const vec2 P[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));\n"
        "void main() { gl_Position = vec4(P[gl_VertexID] * 2.0, 0.5, 2.0); }\n";
    static const char *layouts[4] = {
        "",
        "layout(pixel_center_integer) in vec4 gl_FragCoord;\n",
        "layout(origin_upper_left) in vec4 gl_FragCoord;\n",
        "layout(origin_upper_left, pixel_center_integer) in vec4 gl_FragCoord;\n",
    };
    static const float want[4][2] = { { 3.5f, 5.5f }, { 3.0f, 5.0f }, { 3.5f, 2.5f }, { 3.0f, 2.0f } };
    MGLTestTarget t;
    GLuint vao;

    if (!mgl_target_create(&t, 8, 8, GL_RGBA32F, 0))
        return;

    mgl_target_bind(&t);
    vao = emptyVao();

    for (int i = 0; i < 4; i++)
    {
        char fs[512];
        GLuint prog;
        float px[4] = { -1, -1, -1, -1 };

        snprintf(fs, sizeof fs, "#version 460 core\n%sout vec4 o;\nvoid main() { o = gl_FragCoord; }\n",
                 layouts[i]);
        prog = buildProg(vs, fs);
        if (!prog)
            continue;

        glUseProgram(prog);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glReadPixels(3, 5, 1, 1, GL_RGBA, GL_FLOAT, px);
        CHECK_MSG(px[0] == want[i][0] && px[1] == want[i][1], "layout %d: xy %g %g, want %g %g", i, px[0],
                  px[1], want[i][0], want[i][1]);

        // z is window depth 0.625, w is 1 / clip w
        CHECK_NEAR(px[2], 0.625, 1e-4);
        CHECK_NEAR(px[3], 0.5, 1e-5);
        glUseProgram(0);
        glDeleteProgram(prog);
    }

    glDeleteVertexArrays(1, &vao);
    mgl_target_destroy(&t);
}

// GL 4.6 core 15.2.2: no geometry shader, so gl_PrimitiveID counts from 0 in each draw, across restarts
GPU_TEST(spec_core_raster, primitive_id_counts_each_draw_and_ignores_restarts)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0, 1); }\n";
    static const char *fs =
        "#version 460 core\n"
        "out vec4 o;\n"
        "void main() { o = vec4(float(gl_PrimitiveID) * 0.2, 0, 0, 1); }\n";
    static const float verts[16] = { -1, -1, -1, 1, 0, -1, 0, 1,  0, -1, 0, 1, 1, -1, 1, 1 };
    static const GLuint idx[9] = { 0, 1, 2, 3, 0xFFFFFFFFu, 4, 5, 6, 7 };
    static const int spots[4][2] = { { 1, 1 }, { 14, 6 }, { 17, 1 }, { 30, 6 } };
    GLuint prog = buildProg(vs, fs), vao, vbo, ebo;
    MGLTestTarget t;
    unsigned char px[4];

    if (!prog || !mgl_target_create(&t, 32, 8, GL_RGBA8, 0))
        return;

    mgl_target_bind(&t);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    glEnableVertexAttribArray(0);
    glGenBuffers(1, &ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
    glUseProgram(prog);
    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);

    glDrawElements(GL_TRIANGLE_STRIP, 9, GL_UNSIGNED_INT, NULL);
    for (int i = 0; i < 4; i++)
    {
        readPixel(spots[i][0], spots[i][1], px);
        CHECK_MSG(abs(px[0] - i * 51) <= 2, "triangle %d read id %.1f", i, px[0] / 51.0);
    }

    // a new draw starts again at 0
    glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_INT, (const void *)(5 * sizeof(GLuint)));
    readPixel(spots[2][0], spots[2][1], px);
    CHECK_MSG(px[0] <= 2, "second draw's first triangle read id %.1f", px[0] / 51.0);

    glDisable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ebo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// GL 4.6 core 15.2.3: gl_FragDepth is clamped to [0, 1] in a float depth buffer too
GPU_TEST(spec_core_raster, frag_depth_is_clamped_in_a_float_depth_buffer)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform float d;\n"
        "out vec4 o;\n"
        "void main() { gl_FragDepth = d; o = vec4(0, 1, 0, 1); }\n";
    GLuint prog = buildProg(QUAD_VS, fs), vao;
    DepthTarget t;
    GLint d;

    if (!prog)
        return;

    if (!depthTargetCreate(&t, GL_DEPTH_COMPONENT32F, 8))
    {
        CHECK_MSG(0, "depth target incomplete");
        depthTargetDestroy(&t);
        return;
    }

    vao = emptyVao();
    glUseProgram(prog);
    d = glGetUniformLocation(prog, "d");
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glClearDepth(0.5);
    glClear(GL_DEPTH_BUFFER_BIT);

    glUniform1f(d, 1.5f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_MSG(readDepth(4, 4) == 1.0f, "gl_FragDepth 1.5 stored %.9g", readDepth(4, 4));

    glUniform1f(d, -0.5f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_MSG(readDepth(4, 4) == 0.0f, "gl_FragDepth -0.5 stored %.9g", readDepth(4, 4));

    glClearDepth(1.0);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    depthTargetDestroy(&t);
}

// GL 4.6 core 15.2.3
GPU_TEST(spec_core_raster, bind_frag_data_location_errors_follow_the_spec)
{
    GLuint prog = buildProg(QUAD_VS, GREEN_FS);
    GLuint sh = glCreateShader(GL_FRAGMENT_SHADER);
    GLint draw = 0, dual = 0;

    if (!prog)
        return;

    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &draw);
    glGetIntegerv(GL_MAX_DUAL_SOURCE_DRAW_BUFFERS, &dual);

    glBindFragDataLocation(999123, 0, "o");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindFragDataLocation(sh, 0, "o");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindFragDataLocationIndexed(prog, (GLuint)draw, 0, "o");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindFragDataLocationIndexed(prog, (GLuint)dual, 1, "o");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindFragDataLocationIndexed(prog, 0, 1, "o");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteShader(sh);
    glDeleteProgram(prog);
}

// GL 4.6 core 15.2.3: bindings take effect at the next link and route outputs to draw buffers
GPU_TEST(spec_core_raster, frag_data_bindings_wait_for_the_next_link)
{
    static const char *fs =
        "#version 460 core\n"
        "out vec4 a;\n"
        "out vec4 b;\n"
        "void main() { a = vec4(1, 0, 0, 1); b = vec4(0, 1, 0, 1); }\n";
    static const char *cs =
        "#version 460 core\n"
        "layout(local_size_x = 1) in;\n"
        "void main() {}\n";
    GLuint prog = glCreateProgram(), vs, f, never, comp, vao;
    ColorTargets t;
    unsigned char p0[4], p1[4];
    char log[512];
    GLint ok = 0;

    vs = compileStage(GL_VERTEX_SHADER, QUAD_VS, log, sizeof log);
    f = compileStage(GL_FRAGMENT_SHADER, fs, log, sizeof log);
    CHECK(vs && f);
    if (!vs || !f)
        return;

    glAttachShader(prog, vs);
    glAttachShader(prog, f);
    glBindFragDataLocation(prog, 1, "a");
    glBindFragDataLocation(prog, 0, "b");
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    CHECK(ok);
    CHECK_EQ_INT(glGetFragDataLocation(prog, "a"), 1);
    CHECK_EQ_INT(glGetFragDataLocation(prog, "b"), 0);

    // not until the next link
    glBindFragDataLocation(prog, 0, "a");
    glBindFragDataLocation(prog, 1, "b");
    CHECK_EQ_INT(glGetFragDataLocation(prog, "a"), 1);

    colorTargetsCreate(&t, 2);
    vao = emptyVao();
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    colorTargetRead(&t, 0, p0);
    colorTargetRead(&t, 1, p1);
    CHECK_MSG(p0[1] == 255 && p0[0] == 0 && p1[0] == 255 && p1[1] == 0, "buffers read %d %d / %d %d", p0[0],
              p0[1], p1[0], p1[1]);

    glLinkProgram(prog);
    CHECK_EQ_INT(glGetFragDataLocation(prog, "a"), 0);
    CHECK_EQ_INT(glGetFragDataLocation(prog, "b"), 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    never = glCreateProgram();
    CHECK_EQ_INT(glGetFragDataLocation(never, "a"), -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    comp = mgl_build_compute_program(cs, log, sizeof log);
    CHECK_MSG(comp != 0, "%s", log);
    CHECK_EQ_INT(glGetFragDataLocation(comp, "a"), -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    colorTargetsDestroy(&t);
    glDeleteShader(vs);
    glDeleteShader(f);
    glDeleteProgram(prog);
    glDeleteProgram(never);
    glDeleteProgram(comp);
}

// GL 4.6 core 15.2.3: array elements go to consecutive colour numbers
GPU_TEST(spec_core_raster, an_output_array_fills_consecutive_draw_buffers)
{
    static const char *fs =
        "#version 460 core\n"
        "layout(location = 1) out vec4 o[2];\n"
        "void main() { o[0] = vec4(1, 0, 0, 1); o[1] = vec4(0, 0, 1, 1); }\n";
    GLuint prog = buildProg(QUAD_VS, fs), vao;
    ColorTargets t;
    unsigned char px[3][4];

    if (!prog)
        return;

    colorTargetsCreate(&t, 3);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    vao = emptyVao();
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    for (int i = 0; i < 3; i++)
        colorTargetRead(&t, i, px[i]);

    CHECK_MSG(px[1][0] == 255 && px[1][2] == 0, "buffer 1 read %d %d %d", px[1][0], px[1][1], px[1][2]);
    CHECK_MSG(px[2][2] == 255 && px[2][0] == 0, "buffer 2 read %d %d %d", px[2][0], px[2][1], px[2][2]);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    colorTargetsDestroy(&t);
    glDeleteProgram(prog);
}

// GL 4.6 core 15.2.3: overlapping components, or mixed types on one location, fail to link
GPU_TEST(spec_core_raster, outputs_that_share_a_location_badly_do_not_link)
{
    static const char *same =
        "#version 460 core\n"
        "layout(location = 0) out vec4 a;\n"
        "layout(location = 0) out vec4 b;\n"
        "void main() { a = vec4(1); b = vec4(0); }\n";
    static const char *mixed =
        "#version 460 core\n"
        "layout(location = 1, component = 0) out float x;\n"
        "layout(location = 1, component = 1) out int y;\n"
        "void main() { x = 1.0; y = 2; }\n";
    char log[1024];
    GLuint p;

    p = mgl_build_program(QUAD_VS, same, log, sizeof log);
    CHECK_MSG(p == 0, "two vec4 outputs at location 0 linked");
    if (p) glDeleteProgram(p);

    p = mgl_build_program(QUAD_VS, mixed, log, sizeof log);
    CHECK_MSG(p == 0, "a float and an int output at location 1 linked");
    if (p) glDeleteProgram(p);
    mgl_drain_errors();
}

/* ---------- 19 compute shaders ---------- */

// GL 4.6 core 19: zero groups run nothing; indirect reads past the end are refused
GPU_TEST(spec_core_raster, a_dispatch_of_zero_groups_runs_nothing)
{
    static const char *cs =
        "#version 460 core\n"
        "layout(local_size_x = 1) in;\n"
        "layout(std430, binding = 2) buffer Count { uint n; };\n"
        "void main() { atomicAdd(n, 1u); }\n";
    static const GLuint groups[4] = { 0, 1, 1, 1 };
    char log[1024];
    GLuint prog = mgl_build_compute_program(cs, log, sizeof log), ssbo, ind, zero = 0, n = 99;

    CHECK_MSG(prog != 0, "%s", log);
    if (!prog)
        return;

    glGenBuffers(1, &ssbo);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, ssbo);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 4, &zero, GL_DYNAMIC_COPY);
    glGenBuffers(1, &ind);
    glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, ind);
    glBufferData(GL_DISPATCH_INDIRECT_BUFFER, sizeof groups, groups, GL_STATIC_DRAW);
    glUseProgram(prog);

    glDispatchCompute(0, 1, 1);
    glDispatchCompute(1, 0, 1);
    glDispatchComputeIndirect(0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // 4 + 12 bytes is the end of the buffer; 8 + 12 is past it
    glDispatchComputeIndirect(8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 4, &n);
    CHECK_MSG(n == 0, "zero-group dispatches ran %u invocations", n);

    glDispatchComputeIndirect(4);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 4, &n);
    CHECK_MSG(n == 1, "a (1, 1, 1) indirect dispatch ran %u invocations", n);

    glUseProgram(0);
    glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glDeleteBuffers(1, &ssbo);
    glDeleteBuffers(1, &ind);
    glDeleteProgram(prog);
}

// GL 4.6 core 19, GLSL 7.1.6: the work-group built-ins agree with the dispatch
GPU_TEST(spec_core_raster, compute_built_in_ids_agree_with_the_dispatch)
{
    static const char *cs =
        "#version 460 core\n"
        "layout(local_size_x = 2, local_size_y = 2, local_size_z = 1) in;\n"
        "layout(std430, binding = 2) buffer Out { uint v[48]; };\n"
        "void main() {\n"
        "    uvec3 g = gl_GlobalInvocationID;\n"
        "    bool ok = g == gl_WorkGroupID * gl_WorkGroupSize + gl_LocalInvocationID\n"
        "           && gl_LocalInvocationIndex == gl_LocalInvocationID.y * 2u + gl_LocalInvocationID.x\n"
        "           && gl_NumWorkGroups == uvec3(3, 2, 2) && gl_WorkGroupSize == uvec3(2, 2, 1);\n"
        "    v[g.z * 24u + g.y * 6u + g.x] = ok ? 1u : 2u;\n"
        "}\n";
    char log[1024];
    GLuint prog = mgl_build_compute_program(cs, log, sizeof log), ssbo, out[48];
    int good = 0;

    CHECK_MSG(prog != 0, "%s", log);
    if (!prog)
        return;

    memset(out, 0, sizeof out);
    glGenBuffers(1, &ssbo);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, ssbo);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof out, out, GL_DYNAMIC_COPY);
    glUseProgram(prog);
    glDispatchCompute(3, 2, 2);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof out, out);

    for (int i = 0; i < 48; i++)
        good += out[i] == 1;
    CHECK_MSG(good == 48, "%d of 48 invocations saw consistent ids (first value %u)", good, out[0]);

    glUseProgram(0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glDeleteBuffers(1, &ssbo);
    glDeleteProgram(prog);
}
