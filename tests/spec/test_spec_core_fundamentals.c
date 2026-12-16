/*
 * test_spec_core_fundamentals.c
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
 * Rules from the GL 4.6 core spec chapters 2, 4, 5, 20, 21 and 22: how glGet
 * converts values, what a failing command does, sync and query objects, what
 * deleting a bound object unbinds, debug output, hints, string and internal
 * format queries, and the starting values of that state in a new context.
 */

#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);

#define BAD_ENUM 0x9999

static const char *VS_POS =
    "#version 330 core\n"
    "layout(location = 0) in vec2 p;\n"
    "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";

static const char *FS_WHITE =
    "#version 330 core\n"
    "out vec4 c;\n"
    "void main() { c = vec4(1.0); }\n";

static GLMContext newCoreContext(void)
{
    GLMContext c = createGLMContextProfile(GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_DEPTH_COMPONENT,
                                           GL_FLOAT, GL_STENCIL_INDEX8, GL_UNSIGNED_BYTE, NULL,
                                           GL_CONTEXT_CORE_PROFILE_BIT);
    if (!c)
        return NULL;

    MGLsetCurrentContext(c);
    CppCreateMGLRendererHeadless(c);
    return c;
}

static void drainDebugLog(void)
{
    while (glGetDebugMessageLog(16, 0, NULL, NULL, NULL, NULL, NULL, NULL) > 0)
        ;
}

/* ---------- 2.2.2 data conversions for queries ---------- */

GPU_TEST(spec_core_fundamentals, get_boolean_is_false_only_for_zero)
{
    GLboolean b = GL_TRUE;

    glClearStencil(0);
    glGetBooleanv(GL_STENCIL_CLEAR_VALUE, &b);
    CHECK(b == GL_FALSE);

    glClearStencil(5);
    glGetBooleanv(GL_STENCIL_CLEAR_VALUE, &b);
    CHECK(b == GL_TRUE);
    glClearStencil(0);

    b = GL_FALSE;
    glPointSize(0.25f);
    glGetBooleanv(GL_POINT_SIZE, &b);
    CHECK(b == GL_TRUE);
    glPointSize(1.0f);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(spec_core_fundamentals, get_reads_booleans_as_one_and_zero)
{
    GLint i = -1;
    GLint64 i64 = -1;
    GLfloat f = -1;
    GLdouble d = -1;

    glDepthMask(GL_TRUE);
    glGetIntegerv(GL_DEPTH_WRITEMASK, &i);
    glGetInteger64v(GL_DEPTH_WRITEMASK, &i64);
    glGetFloatv(GL_DEPTH_WRITEMASK, &f);
    glGetDoublev(GL_DEPTH_WRITEMASK, &d);
    CHECK_EQ_INT(i, 1);
    CHECK_EQ_INT(i64, 1);
    CHECK(f == 1.0f);
    CHECK(d == 1.0);

    glDepthMask(GL_FALSE);
    glGetIntegerv(GL_DEPTH_WRITEMASK, &i);
    glGetFloatv(GL_DEPTH_WRITEMASK, &f);
    CHECK_EQ_INT(i, 0);
    CHECK(f == 0.0f);
    glDepthMask(GL_TRUE);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(spec_core_fundamentals, get_integer_rounds_floats_to_the_nearest)
{
    GLint i = 0;
    GLint64 i64 = 0;

    glPointSize(2.6f);
    glGetIntegerv(GL_POINT_SIZE, &i);
    glGetInteger64v(GL_POINT_SIZE, &i64);
    CHECK_EQ_INT(i, 3);
    CHECK_EQ_INT(i64, 3);

    glPointSize(2.4f);
    glGetIntegerv(GL_POINT_SIZE, &i);
    CHECK_EQ_INT(i, 2);
    glPointSize(1.0f);
}

// GL 4.6 core 2.2.2: colours and depth ranges use the INT entry of table 18.2
GPU_TEST(spec_core_fundamentals, get_integer_scales_colours_and_depth_range)
{
    GLint c[4] = { 0 }, r[2] = { -1, -1 };

    glClearColor(1.0f, -1.0f, 0.0f, 1.0f);
    glGetIntegerv(GL_COLOR_CLEAR_VALUE, c);
    CHECK_EQ_INT(c[0], INT_MAX);
    CHECK_EQ_INT(c[1], -INT_MAX);
    CHECK_EQ_INT(c[2], 0);
    CHECK_EQ_INT(c[3], INT_MAX);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);

    glDepthRange(0.0, 1.0);
    glGetIntegerv(GL_DEPTH_RANGE, r);
    CHECK_EQ_INT(r[0], 0);
    CHECK_EQ_INT(r[1], INT_MAX);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(spec_core_fundamentals, get_float_reads_integers_and_enums_exactly)
{
    GLint i = 0;
    GLfloat f = 0;
    GLdouble d = 0;

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &i);
    glGetFloatv(GL_MAX_TEXTURE_SIZE, &f);
    glGetDoublev(GL_MAX_TEXTURE_SIZE, &d);
    CHECK(i > 0);
    CHECK(f == (GLfloat)i);
    CHECK(d == (GLdouble)i);

    glDepthFunc(GL_GEQUAL);
    glGetFloatv(GL_DEPTH_FUNC, &f);
    CHECK(f == (GLfloat)GL_GEQUAL);
    glDepthFunc(GL_LESS);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 2.2.2: too big for the type gives the nearest value it holds
GPU_TEST(spec_core_fundamentals, get_clamps_values_the_type_cannot_hold)
{
    GLuint s = 0, u = 99;
    GLint i = 0;

    glGenSamplers(1, &s);
    glSamplerParameterf(s, GL_TEXTURE_MAX_LOD, 1e20f);
    glGetSamplerParameteriv(s, GL_TEXTURE_MAX_LOD, &i);
    CHECK_EQ_INT(i, INT_MAX);

    glSamplerParameterf(s, GL_TEXTURE_MIN_LOD, -1e20f);
    glGetSamplerParameteriv(s, GL_TEXTURE_MIN_LOD, &i);
    CHECK_EQ_INT(i, INT_MIN);

    // unsigned queries clamp negatives to zero
    glSamplerParameterf(s, GL_TEXTURE_MIN_LOD, -5.0f);
    glGetSamplerParameterIuiv(s, GL_TEXTURE_MIN_LOD, &u);
    CHECK_EQ_UINT(u, 0u);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDeleteSamplers(1, &s);
}

GPU_TEST(spec_core_fundamentals, bitmask_queries_keep_the_high_bit)
{
    GLint v = 0;

    glStencilMask(0x80000001u);
    glGetIntegerv(GL_STENCIL_WRITEMASK, &v);
    CHECK_EQ_UINT((GLuint)v, 0x80000001u);
    glStencilMask(0xFFFFFFFFu);
    glGetIntegerv(GL_STENCIL_WRITEMASK, &v);
    CHECK_EQ_INT(v, -1);

    glSampleMaski(0, 0x80000001u);
    glGetIntegeri_v(GL_SAMPLE_MASK_VALUE, 0, &v);
    CHECK_EQ_UINT((GLuint)v, 0x80000001u);
    glSampleMaski(0, 0xFFFFFFFFu);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 2.3.1 errors ---------- */

// GL 4.6 core 2.3.1: a command that errors has no effect on state or pixels
GPU_TEST(spec_core_fundamentals, a_command_that_errors_changes_nothing)
{
    MGLTestTarget t;
    unsigned char *px, p[4];
    GLint vp[4] = { 0 };

    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK(0);
        return;
    }

    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | 0x00000008);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    px = mgl_read_rgba8(&t);
    CHECK(px != NULL);
    if (px)
    {
        mgl_pixel_at(px, &t, 8, 8, p);
        CHECK_MSG(p[0] == 0 && p[1] == 255, "pixel %d %d %d", p[0], p[1], p[2]);
        free(px);
    }

    glViewport(1, 2, 3, 4);
    glViewport(0, 0, -1, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetIntegerv(GL_VIEWPORT, vp);
    CHECK(vp[0] == 1 && vp[1] == 2 && vp[2] == 3 && vp[3] == 4);

    glDepthFunc(GL_GREATER);
    glDepthFunc(BAD_ENUM);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetIntegerv(GL_DEPTH_FUNC, vp);
    CHECK_EQ_INT(vp[0], GL_GREATER);

    glDepthFunc(GL_LESS);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 2.3.1: a command that returns a value returns zero when it errors
GPU_TEST(spec_core_fundamentals, a_command_that_errors_returns_zero)
{
    GLint n = 0;
    char log[8];

    CHECK(glIsEnabled(BAD_ENUM) == GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    CHECK(glGetString(BAD_ENUM) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    CHECK(glGetStringi(GL_EXTENSIONS, (GLuint)n) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    CHECK_EQ_UINT(glCreateShader(BAD_ENUM), 0u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    CHECK(glFenceSync(BAD_ENUM, 0) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    CHECK_EQ_UINT(glCheckFramebufferStatus(BAD_ENUM), 0u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    CHECK_EQ_UINT(glGetDebugMessageLog(1, -1, NULL, NULL, NULL, NULL, NULL, log), 0u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

/* ---------- 22.1 simple queries ---------- */

GPU_TEST(spec_core_fundamentals, simple_queries_reject_names_they_do_not_know)
{
    GLboolean b[4];
    GLint i[4];
    GLint64 i64[4];
    GLfloat f[4];
    GLdouble d[4];
    void *p = NULL;

    glGetBooleanv(BAD_ENUM, b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetIntegerv(BAD_ENUM, i);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetInteger64v(BAD_ENUM, i64);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetFloatv(BAD_ENUM, f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetDoublev(BAD_ENUM, d);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetPointerv(BAD_ENUM, &p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    // depth func is state, but not an enable
    glIsEnabled(GL_DEPTH_FUNC);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
}

GPU_TEST(spec_core_fundamentals, indexed_queries_check_the_name_and_the_index)
{
    GLint vps = 0, bufs = 0, ubos = 0, words = 0, i[4];
    GLint64 i64[4];
    GLfloat f[4];

    glGetIntegerv(GL_MAX_VIEWPORTS, &vps);
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &bufs);
    glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &ubos);
    glGetIntegerv(GL_MAX_SAMPLE_MASK_WORDS, &words);

    // not indexed state
    glGetIntegeri_v(GL_DEPTH_FUNC, 0, i);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glIsEnabledi(GL_DEPTH_TEST, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glGetIntegeri_v(GL_VIEWPORT, (GLuint)vps, i);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetFloati_v(GL_VIEWPORT, (GLuint)vps, f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetIntegeri_v(GL_SAMPLE_MASK_VALUE, (GLuint)words, i);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetInteger64i_v(GL_UNIFORM_BUFFER_START, (GLuint)ubos, i64);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glIsEnabledi(GL_BLEND, (GLuint)bufs);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    // the last valid index is fine
    glGetIntegeri_v(GL_VIEWPORT, (GLuint)vps - 1, i);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core chapter 23: blend and write mask state is queried per draw buffer
GPU_TEST(spec_core_fundamentals, indexed_get_reads_per_draw_buffer_state)
{
    GLboolean m[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
    GLint v = 0;

    glColorMaski(1, GL_FALSE, GL_TRUE, GL_FALSE, GL_TRUE);
    glBlendFunci(1, GL_SRC_ALPHA, GL_ONE);
    glBlendEquationi(1, GL_MAX);

    glGetBooleani_v(GL_COLOR_WRITEMASK, 1, m);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK(m[0] == GL_FALSE && m[1] == GL_TRUE && m[2] == GL_FALSE && m[3] == GL_TRUE);
    glGetBooleani_v(GL_COLOR_WRITEMASK, 0, m);
    CHECK(m[0] == GL_TRUE && m[1] == GL_TRUE && m[2] == GL_TRUE && m[3] == GL_TRUE);

    glGetIntegeri_v(GL_BLEND_SRC_RGB, 1, &v);
    CHECK_EQ_INT(v, GL_SRC_ALPHA);
    glGetIntegeri_v(GL_BLEND_DST_ALPHA, 1, &v);
    CHECK_EQ_INT(v, GL_ONE);
    glGetIntegeri_v(GL_BLEND_EQUATION_RGB, 1, &v);
    CHECK_EQ_INT(v, GL_MAX);
    glGetIntegeri_v(GL_BLEND_SRC_RGB, 0, &v);
    CHECK_EQ_INT(v, GL_ONE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBlendFunci(1, GL_ONE, GL_ZERO);
    glBlendEquationi(1, GL_FUNC_ADD);
}

/* ---------- 22.2 pointer, string and context queries ---------- */

GPU_TEST(spec_core_fundamentals, shading_language_versions_list_460_core_first)
{
    const char *sl = (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION);
    const char *first;
    GLint n = 0;

    CHECK_MSG(sl && strncmp(sl, "4.60", 4) == 0, "version string \"%s\"", sl ? sl : "(null)");

    glGetIntegerv(GL_NUM_SHADING_LANGUAGE_VERSIONS, &n);
    CHECK(n >= 1);

    first = (const char *)glGetStringi(GL_SHADING_LANGUAGE_VERSION, 0);
    CHECK_STR_EQ(first, "460 core");

    for (GLint k = 1; k < n; k++)
        CHECK(glGetStringi(GL_SHADING_LANGUAGE_VERSION, (GLuint)k) != NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK(glGetStringi(GL_SHADING_LANGUAGE_VERSION, (GLuint)n) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glGetStringi(GL_VENDOR, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
}

GPU_TEST(spec_core_fundamentals, context_is_core_and_flushes_on_release)
{
    GLint mask = 0, rel = 0;

    glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &mask);
    CHECK_EQ_INT(mask, GL_CONTEXT_CORE_PROFILE_BIT);

    glGetIntegerv(GL_CONTEXT_RELEASE_BEHAVIOR, &rel);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(rel, GL_CONTEXT_RELEASE_BEHAVIOR_FLUSH);
}

static void APIENTRY nopCallback(GLenum source, GLenum type, GLuint id, GLenum severity,
                                 GLsizei length, const GLchar *message, const void *user)
{
    (void)source; (void)type; (void)id; (void)severity; (void)length; (void)message; (void)user;
}

GPU_TEST(spec_core_fundamentals, get_pointer_returns_the_debug_callback_and_its_parameter)
{
    static int token;
    void *fn = NULL, *user = NULL;

    glDebugMessageCallback(nopCallback, &token);
    glGetPointerv(GL_DEBUG_CALLBACK_FUNCTION, &fn);
    glGetPointerv(GL_DEBUG_CALLBACK_USER_PARAM, &user);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK(fn == (void *)nopCallback);
    CHECK(user == (void *)&token);

    glDebugMessageCallback(NULL, NULL);
    glGetPointerv(GL_DEBUG_CALLBACK_FUNCTION, &fn);
    glGetPointerv(GL_DEBUG_CALLBACK_USER_PARAM, &user);
    CHECK(fn == NULL);
    CHECK(user == NULL);
}

/* ---------- 22.3 internal format queries ---------- */

GPU_TEST(spec_core_fundamentals, sample_counts_come_in_descending_order)
{
    GLint n = 0, maxColour = 0, one = 0;
    GLint s[32];

    glGetInternalformativ(GL_RENDERBUFFER, GL_RGBA8, GL_NUM_SAMPLE_COUNTS, 1, &n);
    CHECK(n >= 1 && n <= 32);
    if (n < 1 || n > 32)
        return;

    memset(s, 0, sizeof s);
    glGetInternalformativ(GL_RENDERBUFFER, GL_RGBA8, GL_SAMPLES, n, s);
    for (GLint k = 0; k < n; k++)
    {
        CHECK_MSG(s[k] > 0, "sample count %d is %d", k, s[k]);
        if (k > 0)
            CHECK_MSG(s[k] < s[k - 1], "counts not descending at %d: %d after %d", k, s[k], s[k - 1]);
    }

    // a count of one gives just the largest
    glGetInternalformativ(GL_RENDERBUFFER, GL_RGBA8, GL_SAMPLES, 1, &one);
    CHECK_EQ_INT(one, s[0]);

    glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES, &maxColour);
    glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, GL_RGBA8, GL_SAMPLES, 1, &one);
    CHECK_MSG(one >= maxColour, "2D multisample max %d below MAX_COLOR_TEXTURE_SAMPLES %d", one, maxColour);

    // a target without samples has no sample counts
    n = -1;
    glGetInternalformativ(GL_TEXTURE_2D, GL_RGBA8, GL_NUM_SAMPLE_COUNTS, 1, &n);
    CHECK_EQ_INT(n, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 22.3: an unsupported format gets the unsupported answer, not an error
GPU_TEST(spec_core_fundamentals, internal_format_queries_answer_unsupported_without_error)
{
    GLint v = -1;

    glGetInternalformativ(GL_TEXTURE_2D, 0x1234, GL_INTERNALFORMAT_SUPPORTED, 1, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(v, GL_FALSE);

    v = -1;
    glGetInternalformativ(GL_TEXTURE_2D, 0x1234, GL_COLOR_RENDERABLE, 1, &v);
    CHECK_EQ_INT(v, GL_FALSE);

    // depth formats make no buffer textures
    v = -1;
    glGetInternalformativ(GL_TEXTURE_BUFFER, GL_DEPTH_COMPONENT32F, GL_INTERNALFORMAT_SUPPORTED, 1, &v);
    CHECK_EQ_INT(v, GL_FALSE);

    // dimensions a target does not have are zero
    v = -1;
    glGetInternalformativ(GL_TEXTURE_2D, GL_RGBA8, GL_MAX_DEPTH, 1, &v);
    CHECK_EQ_INT(v, 0);
    v = -1;
    glGetInternalformativ(GL_TEXTURE_1D, GL_RGBA8, GL_MAX_HEIGHT, 1, &v);
    CHECK_EQ_INT(v, 0);
    v = 0;
    glGetInternalformativ(GL_TEXTURE_3D, GL_RGBA8, GL_MAX_DEPTH, 1, &v);
    CHECK(v > 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetInternalformativ(GL_TEXTURE_2D, GL_RGBA8, BAD_ENUM, 1, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetInternalformativ(GL_TEXTURE_2D, GL_RGBA8, GL_INTERNALFORMAT_SUPPORTED, -1, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    // a count of zero writes nothing
    v = -7;
    glGetInternalformativ(GL_TEXTURE_2D, GL_RGBA8, GL_INTERNALFORMAT_SUPPORTED, 0, &v);
    CHECK_EQ_INT(v, -7);
}

GPU_TEST(spec_core_fundamentals, internal_format_queries_report_components_and_encoding)
{
    GLint v = -1;

    glGetInternalformativ(GL_TEXTURE_2D, GL_SRGB8_ALPHA8, GL_COLOR_ENCODING, 1, &v);
    CHECK_EQ_INT(v, GL_SRGB);
    glGetInternalformativ(GL_TEXTURE_2D, GL_RGBA8, GL_COLOR_ENCODING, 1, &v);
    CHECK_EQ_INT(v, GL_LINEAR);
    glGetInternalformativ(GL_TEXTURE_2D, GL_DEPTH_COMPONENT24, GL_COLOR_ENCODING, 1, &v);
    CHECK_EQ_INT(v, GL_NONE);

    glGetInternalformativ(GL_TEXTURE_2D, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENTS, 1, &v);
    CHECK_EQ_INT(v, GL_TRUE);
    glGetInternalformativ(GL_TEXTURE_2D, GL_DEPTH_COMPONENT24, GL_COLOR_COMPONENTS, 1, &v);
    CHECK_EQ_INT(v, GL_FALSE);
    glGetInternalformativ(GL_TEXTURE_2D, GL_DEPTH_COMPONENT24, GL_DEPTH_RENDERABLE, 1, &v);
    CHECK_EQ_INT(v, GL_TRUE);
    glGetInternalformativ(GL_TEXTURE_2D, GL_RGBA8, GL_DEPTH_RENDERABLE, 1, &v);
    CHECK_EQ_INT(v, GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 4.1 sync objects ---------- */

GPU_TEST(spec_core_fundamentals, a_finished_fence_is_already_signaled)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    GLint v = -1;
    GLsizei len = -1;
    GLint64 maxWait = -1;

    glFinish();

    glGetSynciv(s, GL_SYNC_STATUS, 1, &len, &v);
    CHECK_EQ_INT(len, 1);
    CHECK_EQ_INT(v, GL_SIGNALED);

    // even with a zero timeout
    CHECK_EQ_UINT(glClientWaitSync(s, 0, 0), GL_ALREADY_SIGNALED);
    CHECK_EQ_UINT(glClientWaitSync(s, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ull), GL_ALREADY_SIGNALED);

    // a count of zero writes nothing
    v = -7;
    len = -1;
    glGetSynciv(s, GL_SYNC_STATUS, 0, &len, &v);
    CHECK_EQ_INT(len, 0);
    CHECK_EQ_INT(v, -7);

    glGetSynciv(s, GL_OBJECT_TYPE, 1, NULL, &v);
    CHECK_EQ_INT(v, GL_SYNC_FENCE);

    glGetInteger64v(GL_MAX_SERVER_WAIT_TIMEOUT, &maxWait);
    CHECK(maxWait >= 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteSync(s);
}

/* ---------- 4.2 and 4.3 query objects ---------- */

GPU_TEST(spec_core_fundamentals, reading_a_query_name_never_begun_is_invalid_operation)
{
    GLuint q = 0, v = 77;

    glGenQueries(1, &q);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT_AVAILABLE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_UINT(v, 77u);
    glDeleteQueries(1, &q);
}

GPU_TEST(spec_core_fundamentals, begin_query_rejects_zero_deleted_and_active_names)
{
    GLuint q = 0, d = 0;

    glBeginQuery(GL_SAMPLES_PASSED, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGenQueries(1, &d);
    glDeleteQueries(1, &d);
    glBeginQuery(GL_SAMPLES_PASSED, d);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // a name active on one target cannot begin on another
    glGenQueries(1, &q);
    glBeginQuery(GL_TIME_ELAPSED, q);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBeginQuery(GL_PRIMITIVES_GENERATED, q);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // a timestamp may be taken inside a time elapsed query
    glGenQueries(1, &d);
    glQueryCounter(d, GL_TIMESTAMP);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glEndQuery(GL_TIME_ELAPSED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDeleteQueries(1, &q);
    glDeleteQueries(1, &d);
}

// GL 4.6 core 4.2.2: any-samples objects swap targets, samples-passed objects do not
GPU_TEST(spec_core_fundamentals, occlusion_query_objects_keep_their_kind)
{
    GLuint any = 0, all = 0;
    GLint target = 0;

    glGenQueries(1, &any);
    glGenQueries(1, &all);

    glBeginQuery(GL_ANY_SAMPLES_PASSED, any);
    glEndQuery(GL_ANY_SAMPLES_PASSED);
    glBeginQuery(GL_ANY_SAMPLES_PASSED_CONSERVATIVE, any);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glEndQuery(GL_ANY_SAMPLES_PASSED_CONSERVATIVE);

    glBeginQuery(GL_SAMPLES_PASSED, any);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glBeginQuery(GL_SAMPLES_PASSED, all);
    glEndQuery(GL_SAMPLES_PASSED);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, all);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGetQueryObjectiv(all, GL_QUERY_TARGET, &target);
    CHECK_EQ_INT(target, GL_SAMPLES_PASSED);

    glDeleteQueries(1, &any);
    glDeleteQueries(1, &all);
}

GPU_TEST(spec_core_fundamentals, query_counter_checks_the_name)
{
    GLuint q = 0, s = 0;

    glGenQueries(1, &q);
    glDeleteQueries(1, &q);
    glQueryCounter(q, GL_TIMESTAMP);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glQueryCounter(0x7fff0000u, GL_TIMESTAMP);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glCreateQueries(GL_SAMPLES_PASSED, 1, &s);
    glQueryCounter(s, GL_TIMESTAMP);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glDeleteQueries(1, &s);
}

GPU_TEST(spec_core_fundamentals, query_targets_and_counter_bits)
{
    GLuint q = 0;
    GLint v = -1;

    glCreateQueries(GL_TIME_ELAPSED, 1, &q);
    glGetQueryObjectiv(q, GL_QUERY_TARGET, &v);
    CHECK_EQ_INT(v, GL_TIME_ELAPSED);
    glDeleteQueries(1, &q);

    // a timestamp is never the current query, and asking is no error
    v = -1;
    glGetQueryiv(GL_TIMESTAMP, GL_CURRENT_QUERY, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(v, 0);

    glGetQueryiv(GL_SAMPLES_PASSED, GL_QUERY_COUNTER_BITS, &v);
    CHECK_MSG(v == 0 || v >= 32, "samples passed bits %d", v);
    glGetQueryiv(GL_ANY_SAMPLES_PASSED, GL_QUERY_COUNTER_BITS, &v);
    CHECK_MSG(v == 0 || v >= 1, "any samples passed bits %d", v);
    glGetQueryiv(GL_PRIMITIVES_GENERATED, GL_QUERY_COUNTER_BITS, &v);
    CHECK_MSG(v == 0 || v >= 32, "primitives generated bits %d", v);
    glGetQueryiv(GL_TRANSFORM_FEEDBACK_OVERFLOW, GL_QUERY_COUNTER_BITS, &v);
    CHECK_MSG(v == 0 || v >= 1, "overflow bits %d", v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(spec_core_fundamentals, query_results_check_pname_offset_and_buffer)
{
    GLuint q = 0, b = 0, v = 0;

    glCreateQueries(GL_SAMPLES_PASSED, 1, &q);
    glCreateBuffers(1, &b);
    glNamedBufferData(b, 16, NULL, GL_STATIC_DRAW);

    glGetQueryObjectuiv(q, BAD_ENUM, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glGetQueryBufferObjectuiv(q, b, GL_QUERY_RESULT, -4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glGetQueryBufferObjectuiv(q, 0x7fff0000u, GL_QUERY_RESULT, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteBuffers(1, &b);
    glDeleteQueries(1, &q);
}

// GL 4.6 core 4.2.3: a reused query reports only its last run
GPU_TEST(spec_core_fundamentals, a_reused_query_reports_its_last_run)
{
    MGLTestTarget t;
    GLuint prog, vao, vbo, q = 0, avail = 0;
    GLuint first = 0, last = 99, noWait = 99;
    char log[512];

    prog = mgl_build_program(VS_POS, FS_WHITE, log, sizeof log);
    if (!prog || !mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        CHECK_MSG(0, "setup failed: %s", log);
        return;
    }

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glGenQueries(1, &q);

    glBeginQuery(GL_SAMPLES_PASSED, q);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_SAMPLES_PASSED);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &first);
    CHECK_EQ_UINT(first, 256u);

    glBeginQuery(GL_SAMPLES_PASSED, q);
    glEndQuery(GL_SAMPLES_PASSED);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &last);
    CHECK_EQ_UINT(last, 0u);

    // once available, the no-wait form gives the same result
    glGetQueryObjectuiv(q, GL_QUERY_RESULT_AVAILABLE, &avail);
    CHECK_EQ_UINT(avail, GL_TRUE);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT_NO_WAIT, &noWait);
    CHECK_EQ_UINT(noWait, 0u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteQueries(1, &q);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
}

// GL 4.6 core 4.3: GL time read now is not later than a timestamp taken after it
GPU_TEST(spec_core_fundamentals, timestamp_get_and_timestamp_query_share_a_clock)
{
    GLint64 now = 0;
    GLint i = 0;
    GLuint q = 0;
    GLuint64 later = 0;

    glGetInteger64v(GL_TIMESTAMP, &now);
    glGetIntegerv(GL_TIMESTAMP, &i);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK(now > 0);

    glGenQueries(1, &q);
    glQueryCounter(q, GL_TIMESTAMP);
    glGetQueryObjectui64v(q, GL_QUERY_RESULT, &later);
    CHECK_MSG(later >= (GLuint64)now, "query %llu before get %lld", (unsigned long long)later, (long long)now);
    glDeleteQueries(1, &q);
}

/* ---------- 5.1 deleting bound objects ---------- */

// GL 4.6 core 5.1.2: a deleted buffer leaves every bind point of the current context
GPU_TEST(spec_core_fundamentals, deleting_a_buffer_unbinds_it_from_the_bound_vertex_array_and_indexed_points)
{
    GLuint vao = 0, buf = 0;
    GLint v = -1;
    GLint64 v64 = -1;

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &buf);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glBufferData(GL_ARRAY_BUFFER, 1024, NULL, GL_STATIC_DRAW);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buf);
    glBindBufferRange(GL_UNIFORM_BUFFER, 2, buf, 0, 256);

    glDeleteBuffers(1, &buf);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    glGetVertexAttribiv(1, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 2, &v);
    CHECK_EQ_INT(v, 0);
    glGetInteger64i_v(GL_UNIFORM_BUFFER_SIZE, 2, &v64);
    CHECK_EQ_INT(v64, 0);

    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
}

GPU_TEST(spec_core_fundamentals, deleting_a_texture_unbinds_it_from_every_unit_and_image_unit)
{
    GLuint tex = 0, smp = 0;
    GLint v = -1;
    GLboolean layered = GL_TRUE;

    glGenTextures(1, &tex);
    glGenSamplers(1, &smp);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 2, GL_RGBA8, 4, 4, 2);
    glBindSampler(3, smp);
    glBindSampler(5, smp);
    glActiveTexture(GL_TEXTURE0);
    glBindImageTexture(1, tex, 1, GL_TRUE, 1, GL_WRITE_ONLY, GL_RGBA8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteTextures(1, &tex);
    glDeleteSamplers(1, &smp);

    glGetIntegeri_v(GL_TEXTURE_BINDING_2D_ARRAY, 3, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_SAMPLER_BINDING, 3, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_SAMPLER_BINDING, 5, &v);
    CHECK_EQ_INT(v, 0);

    // the image unit goes back to its starting state
    glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 1, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_IMAGE_BINDING_LEVEL, 1, &v);
    CHECK_EQ_INT(v, 0);
    glGetBooleani_v(GL_IMAGE_BINDING_LAYERED, 1, &layered);
    CHECK(layered == GL_FALSE);
    glGetIntegeri_v(GL_IMAGE_BINDING_LAYER, 1, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_IMAGE_BINDING_ACCESS, 1, &v);
    CHECK_EQ_INT(v, GL_READ_ONLY);
    glGetIntegeri_v(GL_IMAGE_BINDING_FORMAT, 1, &v);
    CHECK_EQ_INT(v, GL_R8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 5.1.3: a deleted name still in use cannot be attached again
GPU_TEST(spec_core_fundamentals, a_deleted_texture_still_attached_elsewhere_cannot_be_attached_by_name)
{
    GLuint fbo[2] = { 0, 0 }, tex = 0;
    GLint type = -1;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
    glBindTexture(GL_TEXTURE_2D, 0);

    glCreateFramebuffers(2, fbo);
    glNamedFramebufferTexture(fbo[0], GL_COLOR_ATTACHMENT0, tex, 0);
    glDeleteTextures(1, &tex);
    CHECK(glIsTexture(tex) == GL_FALSE);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo[1]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    CHECK_EQ_INT(type, GL_NONE);

    // the unbound framebuffer still holds it
    glGetNamedFramebufferAttachmentParameteriv(fbo[0], GL_COLOR_ATTACHMENT0,
                                               GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    CHECK_EQ_INT(type, GL_TEXTURE);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(2, fbo);
}

/* ---------- 20 debug output ---------- */

static int g_seen;

static void APIENTRY countCallback(GLenum source, GLenum type, GLuint id, GLenum severity,
                                   GLsizei length, const GLchar *message, const void *user)
{
    (void)source; (void)type; (void)id; (void)severity; (void)length; (void)message; (void)user;
    g_seen++;
}

GPU_TEST(spec_core_fundamentals, disabled_debug_output_drops_messages_without_error)
{
    GLint n = -1;

    glDisable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(NULL, NULL);
    drainDebugLog();

    glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_MARKER, 1,
                         GL_DEBUG_SEVERITY_HIGH, -1, "dropped");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetIntegerv(GL_DEBUG_LOGGED_MESSAGES, &n);
    CHECK_EQ_INT(n, 0);

    g_seen = 0;
    glDebugMessageCallback(countCallback, NULL);
    glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_MARKER, 1,
                         GL_DEBUG_SEVERITY_HIGH, -1, "dropped");
    CHECK_EQ_INT(g_seen, 0);
    glDebugMessageCallback(NULL, NULL);
}

GPU_TEST(spec_core_fundamentals, debug_insert_and_push_check_their_arguments)
{
    GLint maxLen = 0;
    char *big;

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(NULL, NULL);
    glGetIntegerv(GL_MAX_DEBUG_MESSAGE_LENGTH, &maxLen);
    CHECK(maxLen >= 1);

    big = malloc((size_t)maxLen + 1);
    if (big)
    {
        memset(big, 'x', (size_t)maxLen);
        big[maxLen] = 0;

        glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_MARKER, 1,
                             GL_DEBUG_SEVERITY_HIGH, maxLen, big);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
        glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 1, -1, big);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

        glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_MARKER, 1,
                             GL_DEBUG_SEVERITY_HIGH, maxLen - 1, big);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        free(big);
    }

    glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, BAD_ENUM, 1, GL_DEBUG_SEVERITY_HIGH, -1, "x");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_MARKER, 1, BAD_ENUM, -1, "x");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glPushDebugGroup(GL_DEBUG_SOURCE_API, 1, -1, "x");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    drainDebugLog();
    glDisable(GL_DEBUG_OUTPUT);
}

GPU_TEST(spec_core_fundamentals, pushing_past_the_group_stack_limit_overflows)
{
    GLint maxDepth = 0, depth = 0;

    glGetIntegerv(GL_MAX_DEBUG_GROUP_STACK_DEPTH, &maxDepth);
    CHECK_MSG(maxDepth >= 64, "max group depth %d", maxDepth);
    if (maxDepth < 2 || maxDepth > 4096)
        return;

    // the default group counts as one
    for (GLint k = 1; k < maxDepth; k++)
        glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, (GLuint)k, -1, "g");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetIntegerv(GL_DEBUG_GROUP_STACK_DEPTH, &depth);
    CHECK_EQ_INT(depth, maxDepth);

    glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, "g");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_STACK_OVERFLOW);
    glGetIntegerv(GL_DEBUG_GROUP_STACK_DEPTH, &depth);
    CHECK_EQ_INT(depth, maxDepth);

    for (GLint k = 1; k < maxDepth; k++)
        glPopDebugGroup();
    glGetIntegerv(GL_DEBUG_GROUP_STACK_DEPTH, &depth);
    CHECK_EQ_INT(depth, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 20.6: the pop message repeats the push's source, id and text
GPU_TEST(spec_core_fundamentals, the_pop_message_repeats_the_push)
{
    GLenum src[2] = { 0 }, typ[2] = { 0 }, sev[2] = { 0 };
    GLuint ids[2] = { 0 };
    GLsizei lens[2] = { 0 };
    char log[64] = { 0 };

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(NULL, NULL);
    drainDebugLog();

    glPushDebugGroup(GL_DEBUG_SOURCE_THIRD_PARTY, 42, 3, "grpXYZ");
    glPopDebugGroup();

    CHECK_EQ_UINT(glGetDebugMessageLog(2, sizeof log, src, typ, ids, sev, lens, log), 2u);
    CHECK_EQ_UINT(typ[0], GL_DEBUG_TYPE_PUSH_GROUP);
    CHECK_EQ_UINT(typ[1], GL_DEBUG_TYPE_POP_GROUP);
    CHECK_EQ_UINT(src[0], GL_DEBUG_SOURCE_THIRD_PARTY);
    CHECK_EQ_UINT(src[1], GL_DEBUG_SOURCE_THIRD_PARTY);
    CHECK_EQ_UINT(ids[0], 42u);
    CHECK_EQ_UINT(ids[1], 42u);
    CHECK_EQ_UINT(sev[0], GL_DEBUG_SEVERITY_NOTIFICATION);
    CHECK_EQ_UINT(sev[1], GL_DEBUG_SEVERITY_NOTIFICATION);
    CHECK_EQ_INT(lens[0], 4);
    CHECK_EQ_INT(lens[1], 4);
    CHECK_STR_EQ(log, "grp");
    CHECK_STR_EQ(log + 4, "grp");

    glDisable(GL_DEBUG_OUTPUT);
}

// GL 4.6 core 20.9: a message that does not fit stays in the log
GPU_TEST(spec_core_fundamentals, a_message_too_long_for_the_buffer_stays_in_the_log)
{
    GLint n = 0;
    GLsizei len = 0;
    char log[16] = { 0 };

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(NULL, NULL);
    drainDebugLog();

    glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_MARKER, 3,
                         GL_DEBUG_SEVERITY_HIGH, -1, "hello");
    CHECK_EQ_UINT(glGetDebugMessageLog(1, 5, NULL, NULL, NULL, NULL, &len, log), 0u);
    glGetIntegerv(GL_DEBUG_LOGGED_MESSAGES, &n);
    CHECK_EQ_INT(n, 1);

    CHECK_EQ_UINT(glGetDebugMessageLog(1, 6, NULL, NULL, NULL, NULL, &len, log), 1u);
    CHECK_STR_EQ(log, "hello");
    CHECK_EQ_INT(len, 6);
    glGetIntegerv(GL_DEBUG_LOGGED_MESSAGES, &n);
    CHECK_EQ_INT(n, 0);
    glGetIntegerv(GL_DEBUG_NEXT_LOGGED_MESSAGE_LENGTH, &n);
    CHECK_EQ_INT(n, 0);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDisable(GL_DEBUG_OUTPUT);
}

GPU_TEST(spec_core_fundamentals, labels_start_empty_truncate_and_have_a_length_limit)
{
    GLuint buf = 0;
    GLint maxLen = 0;
    GLsizei len = -1;
    char got[8];
    char *big;

    glCreateBuffers(1, &buf);

    memset(got, 'z', sizeof got);
    glGetObjectLabel(GL_BUFFER, buf, sizeof got, &len, got);
    CHECK_EQ_INT(len, 0);
    CHECK_EQ_INT(got[0], 0);

    // a short buffer gets what fits plus the null
    glObjectLabel(GL_BUFFER, buf, -1, "abcdefghij");
    glGetObjectLabel(GL_BUFFER, buf, 4, &len, got);
    CHECK_EQ_INT(len, 3);
    CHECK_STR_EQ(got, "abc");

    // a NULL label removes it
    glObjectLabel(GL_BUFFER, buf, 0, NULL);
    glGetObjectLabel(GL_BUFFER, buf, sizeof got, &len, got);
    CHECK_EQ_INT(len, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetIntegerv(GL_MAX_LABEL_LENGTH, &maxLen);
    CHECK_MSG(maxLen >= 256, "max label length %d", maxLen);
    big = malloc((size_t)maxLen + 1);
    if (big)
    {
        memset(big, 'x', (size_t)maxLen);
        big[maxLen] = 0;
        glObjectLabel(GL_BUFFER, buf, -1, big);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
        glObjectLabel(GL_BUFFER, buf, maxLen - 1, big);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        free(big);
    }

    glGetObjectLabel(GL_BUFFER, buf, -1, &len, got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteBuffers(1, &buf);
}

/* ---------- 21.5 hints ---------- */

GPU_TEST(spec_core_fundamentals, hints_round_trip_and_reject_unknown_targets)
{
    static const GLenum targets[] = { GL_LINE_SMOOTH_HINT, GL_POLYGON_SMOOTH_HINT,
                                      GL_TEXTURE_COMPRESSION_HINT, GL_FRAGMENT_SHADER_DERIVATIVE_HINT };
    GLint v = 0;

    for (int k = 0; k < 4; k++)
    {
        glHint(targets[k], GL_FASTEST);
        glGetIntegerv(targets[k], &v);
        CHECK_MSG(v == GL_FASTEST, "hint 0x%x reads 0x%x", targets[k], v);
        glHint(targets[k], GL_DONT_CARE);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glHint(BAD_ENUM, GL_FASTEST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glHint(GL_TEXTURE_COMPRESSION_HINT, GL_LINEAR);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
}

/* ---------- 23 starting state, in a new context ---------- */

GPU_TEST(spec_core_fundamentals, a_new_context_starts_with_the_spec_defaults)
{
    static const GLenum hints[] = { GL_LINE_SMOOTH_HINT, GL_POLYGON_SMOOTH_HINT,
                                    GL_TEXTURE_COMPRESSION_HINT, GL_FRAGMENT_SHADER_DERIVATIVE_HINT };
    GLMContext was = MGLgetCurrentContext();
    GLMContext c = newCoreContext();
    GLint v = -1, flags = 0, maxLogged = 0;
    void *p = (void *)&v;

    CHECK(c != NULL);
    if (!c)
    {
        MGLsetCurrentContext(was);
        return;
    }

    for (int k = 0; k < 4; k++)
    {
        glGetIntegerv(hints[k], &v);
        CHECK_MSG(v == GL_DONT_CARE, "hint 0x%x starts as 0x%x", hints[k], v);
    }

    glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
    CHECK(glIsEnabled(GL_DEBUG_OUTPUT) == ((flags & GL_CONTEXT_FLAG_DEBUG_BIT) ? GL_TRUE : GL_FALSE));
    CHECK(glIsEnabled(GL_DEBUG_OUTPUT_SYNCHRONOUS) == GL_FALSE);
    glGetIntegerv(GL_DEBUG_GROUP_STACK_DEPTH, &v);
    CHECK_EQ_INT(v, 1);
    glGetIntegerv(GL_DEBUG_LOGGED_MESSAGES, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegerv(GL_DEBUG_NEXT_LOGGED_MESSAGE_LENGTH, &v);
    CHECK_EQ_INT(v, 0);
    glGetPointerv(GL_DEBUG_CALLBACK_FUNCTION, &p);
    CHECK(p == NULL);
    glGetIntegerv(GL_MAX_DEBUG_LOGGED_MESSAGES, &maxLogged);
    CHECK(maxLogged >= 1);

    glGetIntegerv(GL_QUERY_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    glGetQueryiv(GL_SAMPLES_PASSED, GL_CURRENT_QUERY, &v);
    CHECK_EQ_INT(v, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    MGLsetCurrentContext(was);
    destroyGLMContext(c);
}

// GL 4.6 core 20.3: each context keeps its own message log
GPU_TEST(spec_core_fundamentals, each_context_keeps_its_own_debug_log)
{
    GLMContext was = MGLgetCurrentContext();
    GLMContext c;
    GLint n = -1;

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(NULL, NULL);
    drainDebugLog();

    c = newCoreContext();
    CHECK(c != NULL);
    if (!c)
    {
        MGLsetCurrentContext(was);
        glDisable(GL_DEBUG_OUTPUT);
        return;
    }

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_MARKER, 9,
                         GL_DEBUG_SEVERITY_HIGH, -1, "other");

    MGLsetCurrentContext(was);
    glGetIntegerv(GL_DEBUG_LOGGED_MESSAGES, &n);
    CHECK_EQ_INT(n, 0);

    MGLsetCurrentContext(c);
    glGetIntegerv(GL_DEBUG_LOGGED_MESSAGES, &n);
    CHECK_EQ_INT(n, 1);

    MGLsetCurrentContext(was);
    destroyGLMContext(c);
    glDisable(GL_DEBUG_OUTPUT);
}
