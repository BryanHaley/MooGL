/*
 * test_sync.c
 * MGL
 *
 * Sync objects (fences), memory barriers and texture barrier.
 */

#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"

static const char *VS_POS =
    "#version 460 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";

// GPU time per pixel, so a few full-target draws keep the GPU busy for a while
static const char *FS_SLOW_GREEN =
    "#version 460 core\n"
    "layout(location = 0) out vec4 frag;\n"
    "void main() {\n"
    "    float a = gl_FragCoord.x;\n"
    "    for (int i = 0; i < 2000; i++) a = fract(sin(a) * 43758.5453 + float(i));\n"
    "    frag = vec4(0, 1, step(2.0, a), 1);\n"
    "}\n";

static const char *FS_COLOUR =
    "#version 460 core\n"
    "uniform vec4 c;\n"
    "layout(location = 0) out vec4 frag;\n"
    "void main() { frag = c; }\n";

static double now_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void read_px(const MGLTestTarget *t, int x, int y, unsigned char out[4])
{
    unsigned char *px = mgl_read_rgba8(t);

    out[0] = out[1] = out[2] = out[3] = 0;
    if (px)
        mgl_pixel_at(px, t, x, y, out);
    free(px);
}

static GLenum poll_fence(GLsync s, double limit_ms)
{
    double t0 = now_ms();
    GLenum w;

    while ((w = glClientWaitSync(s, 0, 0)) == GL_TIMEOUT_EXPIRED && now_ms() - t0 < limit_ms)
        usleep(500);
    return w;
}

/* ---------- fence sync: lifecycle ---------- */

GPU_TEST(sync, fence_create_and_query)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK_MSG(s != NULL, "glFenceSync returned NULL for a valid call");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // IsSync recognises it
    CHECK_EQ_INT(glIsSync(s), GL_TRUE);

    // Object type is always GL_SYNC_FENCE
    {
        GLsizei len = 0;
        GLint v = 0;
        glGetSynciv(s, GL_OBJECT_TYPE, 1, &len, &v);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(len, 1);
        CHECK_EQ_INT(v, GL_SYNC_FENCE);
    }

    // Sync condition is GPU_COMMANDS_COMPLETE
    {
        GLsizei len = 0;
        GLint v = 0;
        glGetSynciv(s, GL_SYNC_CONDITION, 1, &len, &v);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(v, GL_SYNC_GPU_COMMANDS_COMPLETE);
    }

    // Flags are always zero
    {
        GLsizei len = 0;
        GLint v = -1;
        glGetSynciv(s, GL_SYNC_FLAGS, 1, &len, &v);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(v, 0);
    }

    // Sync status is either SIGNALED or UNSIGNALED
    {
        GLsizei len = 0;
        GLint v = -1;
        glGetSynciv(s, GL_SYNC_STATUS, 1, &len, &v);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_MSG(v == GL_SIGNALED || v == GL_UNSIGNALED,
                  "GL_SYNC_STATUS is 0x%x, expected SIGNALED or UNSIGNALED",
                  v);
    }

    glDeleteSync(s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // After delete, IsSync returns GL_FALSE
    CHECK_EQ_INT(glIsSync(s), GL_FALSE);
}

GPU_TEST(sync, fence_client_wait_and_server_wait)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    mgl_drain_errors();

    // Client wait with zero timeout and no flush bit
    // Returns ALREADY_SIGNALED, TIMEOUT_EXPIRED, or CONDITION_SATISFIED
    // Never WAIT_FAILED
    {
        GLenum status = glClientWaitSync(s, 0, 0);
        CHECK_MSG(status != GL_WAIT_FAILED,
                  "glClientWaitSync returned WAIT_FAILED for valid sync");
        CHECK_MSG(status == GL_ALREADY_SIGNALED ||
                  status == GL_CONDITION_SATISFIED ||
                  status == GL_TIMEOUT_EXPIRED,
                  "unexpected client wait status 0x%x", status);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    }

    // Server wait with GL_TIMEOUT_IGNORED is valid
    glWaitSync(s, 0, GL_TIMEOUT_IGNORED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteSync(s);
}

GPU_TEST(sync, fence_rejects_bad_condition)
{
    // Invalid condition: must set GL_INVALID_ENUM and return NULL
    GLsync s = glFenceSync(0xDEAD, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    CHECK_MSG(s == NULL,
              "glFenceSync with invalid condition must return NULL, "
              "per GL_INVALID_ENUM spec");
}

GPU_TEST(sync, fence_rejects_nonzero_flags)
{
    // Non-zero flags: must set GL_INVALID_VALUE and return NULL
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK_MSG(s == NULL,
              "glFenceSync with non-zero flags must return NULL, "
              "per GL_INVALID_VALUE spec");
}

GPU_TEST(sync, is_sync_returns_false_for_null)
{
    // glIsSync on NULL returns GL_FALSE, no error
    CHECK_EQ_INT(glIsSync(NULL), GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(sync, is_sync_returns_false_for_deleted_sync)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    mgl_drain_errors();

    glDeleteSync(s);
    mgl_drain_errors();

    CHECK_EQ_INT(glIsSync(s), GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(sync, delete_sync_accepts_null)
{
    // The spec says glDeleteSync silently ignores a value of zero.
    // GLsync is a pointer type, so zero is NULL.
    glDeleteSync(NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(sync, delete_sync_rejects_invalid_sync)
{
    // Create and delete a sync, then delete it again — the second
    // delete gets an invalid (non-zero, non-NULL) name and must
    // set GL_INVALID_VALUE.
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    mgl_drain_errors();
    glDeleteSync(s);
    mgl_drain_errors();

    glDeleteSync(s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

/* ---------- glClientWaitSync ---------- */

GPU_TEST(sync, client_wait_rejects_bad_flags)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    mgl_drain_errors();

    // Flags with bits outside GL_SYNC_FLUSH_COMMANDS_BIT:
    // must set GL_INVALID_VALUE and return GL_WAIT_FAILED
    GLenum status = glClientWaitSync(s, 0xFFFF, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK_MSG(status == GL_WAIT_FAILED,
              "glClientWaitSync with bad flags must return "
              "GL_WAIT_FAILED, got 0x%x", status);

    glDeleteSync(s);
}

GPU_TEST(sync, client_wait_rejects_invalid_sync)
{
    // An invalid sync must set GL_INVALID_VALUE and return GL_WAIT_FAILED
    GLenum status = glClientWaitSync(NULL, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK_MSG(status == GL_WAIT_FAILED,
              "glClientWaitSync(NULL) must return "
              "GL_WAIT_FAILED, got 0x%x", status);
}

/* ---------- glWaitSync ---------- */

GPU_TEST(sync, server_wait_rejects_nonzero_flags)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    mgl_drain_errors();

    // Non-zero flags: must set GL_INVALID_VALUE
    glWaitSync(s, 1, GL_TIMEOUT_IGNORED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteSync(s);
}

GPU_TEST(sync, server_wait_rejects_bad_timeout)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    mgl_drain_errors();

    // timeout must be GL_TIMEOUT_IGNORED
    glWaitSync(s, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteSync(s);
}

GPU_TEST(sync, server_wait_rejects_invalid_sync)
{
    glWaitSync(NULL, 0, GL_TIMEOUT_IGNORED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

/* ---------- glGetSynciv ---------- */

GPU_TEST(sync, get_synciv_rejects_invalid_sync)
{
    GLint v = 0;
    glGetSynciv(NULL, GL_OBJECT_TYPE, 1, NULL, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

GPU_TEST(sync, get_synciv_rejects_bad_pname)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    GLint v = 0;
    CHECK(s != NULL);
    mgl_drain_errors();

    glGetSynciv(s, 0xDEAD, 1, NULL, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glDeleteSync(s);
}

GPU_TEST(sync, get_synciv_rejects_negative_count)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    GLint v = 0;
    CHECK(s != NULL);
    mgl_drain_errors();

    // Per OpenGL 4.6 spec §6.1.11, bufSize < 0 sets GL_INVALID_VALUE.
    // bufSize = 0 is valid (no values written, length set to 0).
    glGetSynciv(s, GL_OBJECT_TYPE, -1, NULL, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteSync(s);
}

/* ---------- glFinish / glFlush ---------- */

GPU_TEST(sync, finish_and_flush_are_observable)
{
    // Create a fence, flush to push it to the GPU, finish to wait,
    // then confirm the fence is already signaled — proving both
    // glFlush and glFinish did something.
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    mgl_drain_errors();

    glFlush();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glFinish();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // After finish all commands including the fence are done,
    // so the sync must be signaled.
    {
        GLenum status = glClientWaitSync(s, 0, 0);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_MSG(status == GL_ALREADY_SIGNALED,
                  "after glFinish, fence should be ALREADY_SIGNALED, "
                  "got 0x%x", status);
    }

    glDeleteSync(s);
}

GPU_TEST(sync, flush_with_sync_flush_bit)
{
    // ClientWaitSync with GL_SYNC_FLUSH_COMMANDS_BIT must flush
    // implicitly and not produce an error.
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    mgl_drain_errors();

    GLenum status = glClientWaitSync(s, GL_SYNC_FLUSH_COMMANDS_BIT,
                                     (GLuint64)1000000000ULL); // 1 sec
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(status != GL_WAIT_FAILED,
              "client wait with FLUSH_COMMANDS_BIT must not fail");
    CHECK_MSG(status != GL_TIMEOUT_EXPIRED,
              "1 second should be enough for a fence on a headless "
              "context; got TIMEOUT_EXPIRED. This may be a driver issue.");

    glDeleteSync(s);
}

// A fence goes to the GPU when it is made, so it goes off without a flush and
// a wait on it later finds the work done
GPU_TEST(sync, fence_goes_off_without_a_flush)
{
    GLsync s;
    GLint status = GL_UNSIGNALED;

    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);

    for (int i = 0; i < 1000 && status != GL_SIGNALED; i++)
    {
        usleep(1000);
        glGetSynciv(s, GL_SYNC_STATUS, 1, NULL, &status);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(status == GL_SIGNALED, "the fence had not gone off after 1 s");
    glDeleteSync(s);
}

// Metal ignores a command buffer after a few GPU errors close together, so its
// fence signal never comes. The fence must still go off (cf. GL 4.6 2.3.2).
GPU_TEST(sync, a_fence_on_ignored_work_goes_off)
{
    GLsync s;
    GLenum r;
    GLint status = GL_UNSIGNALED;
    struct timespec t0, t1;
    double ms;

    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();

    MGLset(NULL, MGL_TEST_FAIL_COMPLETION_CODE, 4);
    MGLset(NULL, MGL_TEST_FAIL_COMPLETIONS, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    glFlush();

    clock_gettime(CLOCK_MONOTONIC, &t0);
    r = glClientWaitSync(s, GL_SYNC_FLUSH_COMMANDS_BIT, 2000000000ull);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    MGLset(NULL, MGL_TEST_FAIL_COMPLETIONS, 0);
    MGLset(NULL, MGL_TEST_FAIL_COMPLETION_CODE, 0);

    CHECK_MSG(r == GL_ALREADY_SIGNALED || r == GL_CONDITION_SATISFIED,
              "glClientWaitSync gave %#x after %.0f ms, want the fence gone off", r, ms);
    glGetSynciv(s, GL_SYNC_STATUS, 1, NULL, &status);
    CHECK_MSG(status == GL_SIGNALED, "status %#x, want SIGNALED", status);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDeleteSync(s);
    glFinish();
}

// the slow draws count their fragments into a persistent coherent buffer
REAL_GPU_TEST(sync, a_fence_goes_off_only_after_the_work_before_it)
{
    static const char *fs =
        "#version 460 core\n"
        "layout(std430, binding = 1) coherent buffer Count { uint n; };\n"
        "layout(location = 0) out vec4 frag;\n"
        "void main() {\n"
        "    float a = gl_FragCoord.x;\n"
        "    for (int i = 0; i < 2000; i++) a = fract(sin(a) * 43758.5453 + float(i));\n"
        "    atomicAdd(n, 1u);\n"
        "    frag = vec4(0, 1, step(2.0, a), 1);\n"
        "}\n";
    const int draws = 8;
    MGLTestTarget t;
    char log[1024];
    GLuint p, vao, vbo, count;
    volatile GLuint *n;
    GLsync s;
    GLenum w;

    if (!mgl_target_create(&t, 256, 256, GL_RGBA8, 0)) SKIP("no target");
    p = mgl_build_program(VS_POS, fs, log, sizeof log);
    CHECK_MSG(p, "%s", log);
    if (!p) return;
    vao = mgl_fullscreen_quad(&vbo);
    glGenBuffers(1, &count);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, count);
    glBufferStorage(GL_SHADER_STORAGE_BUFFER, 4, NULL,
                    GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT);
    n = glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, 4,
                         GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT);
    CHECK(n != NULL);
    if (!n) return;
    *n = 0;
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, count);
    mgl_target_bind(&t);
    glViewport(0, 0, 256, 256);
    glBindVertexArray(vao);
    glUseProgram(p);

    for (int i = 0; i < draws; i++)
        glDrawArrays(GL_TRIANGLES, 0, 6);
    s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    w = poll_fence(s, 20000.0);
    CHECK_MSG(w == GL_ALREADY_SIGNALED || w == GL_CONDITION_SATISFIED, "the fence did not go off: 0x%x", w);
    CHECK_MSG(*n == (GLuint)draws * 256 * 256, "the fence went off with %u of %u fragments done", *n,
              (GLuint)draws * 256 * 256);
    glDeleteSync(s);
    glFinish();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
    glDeleteBuffers(1, &count);
    glDeleteProgram(p);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

// the first poll sends the fence
GPU_TEST(sync, polling_without_a_flush_ends)
{
    MGLTestTarget t;
    char log[1024];
    GLuint p, vao, vbo;
    GLsync s;
    GLenum w = GL_TIMEOUT_EXPIRED;

    if (!mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) SKIP("no target");
    p = mgl_build_program(VS_POS, FS_COLOUR, log, sizeof log);
    CHECK_MSG(p, "%s", log);
    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glBindVertexArray(vao);
    glUseProgram(p);
    glUniform4f(glGetUniformLocation(p, "c"), 0, 1, 0, 1);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);

    for (int i = 0; i < 4000 && w == GL_TIMEOUT_EXPIRED; i++)
    {
        w = glClientWaitSync(s, 0, 0);
        if (w == GL_TIMEOUT_EXPIRED)
            usleep(500);
    }
    CHECK_MSG(w == GL_ALREADY_SIGNALED || w == GL_CONDITION_SATISFIED, "the fence did not go off: 0x%x", w);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteSync(s);
    glDeleteProgram(p);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(sync, a_fence_between_draws_keeps_both_draws)
{
    MGLTestTarget t;
    char log[1024];
    GLuint p, vao, vbo;
    GLint loc, status = 0;
    GLsync s;
    GLenum w;
    unsigned char c[4];

    if (!mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) SKIP("no target");
    p = mgl_build_program(VS_POS, FS_COLOUR, log, sizeof log);
    CHECK_MSG(p, "%s", log);
    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glBindVertexArray(vao);
    glUseProgram(p);
    loc = glGetUniformLocation(p, "c");

    glViewport(0, 0, 16, 32);
    glUniform4f(loc, 1, 0, 0, 1);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    CHECK(s != NULL);
    glViewport(16, 0, 16, 32);
    glUniform4f(loc, 0, 1, 0, 1);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    w = poll_fence(s, 5000.0);
    CHECK_MSG(w == GL_ALREADY_SIGNALED || w == GL_CONDITION_SATISFIED, "the fence did not go off: 0x%x", w);

    read_px(&t, 8, 16, c);
    CHECK_MSG(c[0] > 200 && c[1] < 50 && c[2] < 50, "left half %d,%d,%d, want red", c[0], c[1], c[2]);
    read_px(&t, 24, 16, c);
    CHECK_MSG(c[0] < 50 && c[1] > 200 && c[2] < 50, "right half %d,%d,%d, want green", c[0], c[1], c[2]);

    glFinish();
    glGetSynciv(s, GL_SYNC_STATUS, 1, NULL, &status);
    CHECK_EQ_INT(status, GL_SIGNALED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glViewport(0, 0, 32, 32);
    glDeleteSync(s);
    glDeleteProgram(p);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(sync, finish_signals_every_fence_made_mid_pass)
{
    MGLTestTarget t;
    char log[1024];
    GLuint p, vao, vbo;
    GLint sa = 0, sb = 0;
    GLsync a, b;

    if (!mgl_target_create(&t, 32, 32, GL_RGBA8, 0)) SKIP("no target");
    p = mgl_build_program(VS_POS, FS_COLOUR, log, sizeof log);
    CHECK_MSG(p, "%s", log);
    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glBindVertexArray(vao);
    glUseProgram(p);
    glUniform4f(glGetUniformLocation(p, "c"), 0, 1, 0, 1);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    a = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    b = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glFinish();

    glGetSynciv(a, GL_SYNC_STATUS, 1, NULL, &sa);
    glGetSynciv(b, GL_SYNC_STATUS, 1, NULL, &sb);
    CHECK_EQ_INT(sa, GL_SIGNALED);
    CHECK_EQ_INT(sb, GL_SIGNALED);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteSync(a);
    glDeleteSync(b);
    glDeleteProgram(p);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

/* ---------- glMemoryBarrier ---------- */

GPU_TEST(sync, memory_barrier_accepts_valid_bits)
{
    // Zero is valid
    glMemoryBarrier(0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // Every individual valid bit must be accepted
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_ELEMENT_ARRAY_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_UNIFORM_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_COMMAND_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_PIXEL_BUFFER_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_TRANSFORM_FEEDBACK_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_ATOMIC_COUNTER_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // Combined valid bits
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT |
                    GL_UNIFORM_BARRIER_BIT |
                    GL_SHADER_STORAGE_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // GL_ALL_BARRIER_BITS must be accepted
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // Per spec, CLIENT_MAPPED_BUFFER and QUERY_BUFFER barriers are
    // also valid for glMemoryBarrier
    glMemoryBarrier(GL_CLIENT_MAPPED_BUFFER_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_QUERY_BUFFER_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(sync, memory_barrier_rejects_undefined_bits)
{
    // An undefined bit must set GL_INVALID_VALUE
    glMemoryBarrier(0x10000000);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

GPU_TEST(sync, memory_barrier_by_region_accepts_valid_bits)
{
    // Zero is valid
    glMemoryBarrierByRegion(0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // Each valid bit for ByRegion
    glMemoryBarrierByRegion(GL_ATOMIC_COUNTER_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrierByRegion(GL_FRAMEBUFFER_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrierByRegion(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrierByRegion(GL_SHADER_STORAGE_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrierByRegion(GL_TEXTURE_FETCH_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrierByRegion(GL_UNIFORM_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // Combined
    glMemoryBarrierByRegion(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT |
                            GL_UNIFORM_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // GL_ALL_BARRIER_BITS covers the by-region subset
    glMemoryBarrierByRegion(GL_ALL_BARRIER_BITS);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(sync, memory_barrier_by_region_rejects_undefined_bits)
{
    // An undefined bit must set GL_INVALID_VALUE
    glMemoryBarrierByRegion(0x10000000);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

/* ---------- glTextureBarrier ---------- */

GPU_TEST(sync, texture_barrier)
{
    // glTextureBarrier has no errors per the spec.
    glTextureBarrier();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

static GLuint commits(void)
{
    GLuint n = 0;

    MGLget(NULL, MGL_STAT_COMMITS, &n);
    return n;
}

GPU_TEST(sync, a_flush_with_nothing_recorded_commits_nothing_but_fences_and_finish_still_land)
{
    MGLTestTarget t;
    char log[1024];
    GLuint p, vao, vbo, c0;
    unsigned char px[4];
    GLsync s;
    GLenum w;

    if (!mgl_target_create(&t, 256, 256, GL_RGBA8, 0)) SKIP("no target");
    p = mgl_build_program(VS_POS, FS_SLOW_GREEN, log, sizeof log);
    CHECK_MSG(p, "%s", log);
    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glBindVertexArray(vao);
    glUseProgram(p);
    glFinish();

    c0 = commits();
    glFlush();
    glFlush();
    glFinish();
    CHECK_MSG(commits() == c0, "glFlush, glFlush, glFinish with nothing recorded committed %u command buffers",
              commits() - c0);

    s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    w = poll_fence(s, 5000.0);
    CHECK_MSG(w == GL_ALREADY_SIGNALED || w == GL_CONDITION_SATISFIED,
              "a fence made with nothing drawn did not go off after glFlush: 0x%x", w);
    glDeleteSync(s);

    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    for (int i = 0; i < 16; i++)
        glDrawArrays(GL_TRIANGLES, 0, 6);
    s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    glFinish();
    w = glClientWaitSync(s, 0, 0);
    CHECK_MSG(w == GL_ALREADY_SIGNALED, "glFinish after a glFlush returned before the flushed work was done: 0x%x", w);
    read_px(&t, 128, 128, px);
    CHECK_MSG(px[0] == 0 && px[1] == 255, "the draws before glFinish did not land: %u,%u,%u", px[0], px[1], px[2]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteSync(s);
    glClearColor(0, 0, 0, 0);
    glDeleteProgram(p);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(sync, a_memory_barrier_ends_the_pass_only_after_shader_writes)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0, 1); }\n";
    static const char *fs_plain =
        "#version 460 core\n"
        "layout(location = 0) out vec4 f;\n"
        "void main() { f = vec4(0, 0, 1, 1); }\n";
    static const char *fs_count =
        "#version 460 core\n"
        "layout(std430, binding = 0) buffer Count { uint n; };\n"
        "layout(location = 0) out vec4 f;\n"
        "void main() { atomicAdd(n, 1u); f = vec4(0, 0, 1, 1); }\n";
    static const char *fs_check =
        "#version 460 core\n"
        "layout(std430, binding = 0) readonly buffer Count { uint n; };\n"
        "layout(location = 0) out vec4 f;\n"
        "void main() { f = n >= 16u ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1); }\n";
    MGLTestTarget t;
    GLuint plain, count, check, vao, vbo, ssbo, before, after;
    GLuint zero = 0;
    unsigned char px[4];
    char log[512];

    CHECK(mgl_target_create(&t, 4, 4, GL_RGBA8, 0));
    plain = mgl_build_program(vs, fs_plain, log, sizeof log);
    count = mgl_build_program(vs, fs_count, log, sizeof log);
    check = mgl_build_program(vs, fs_check, log, sizeof log);
    CHECK_MSG(plain && count && check, "%s", log);
    if (!plain || !count || !check) return;

    vao = mgl_fullscreen_quad(&vbo);
    glGenBuffers(1, &ssbo);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbo);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 4, &zero, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, ssbo);
    glViewport(0, 0, 4, 4);

    glUseProgram(plain);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    MGLget(NULL, MGL_STAT_RENDER_PASSES, &before);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    MGLget(NULL, MGL_STAT_RENDER_PASSES, &after);
    CHECK_MSG(after == before, "a barrier after plain draws started %u passes, want none", after - before);

    glUseProgram(count);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    MGLget(NULL, MGL_STAT_RENDER_PASSES, &before);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    glUseProgram(check);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    MGLget(NULL, MGL_STAT_RENDER_PASSES, &after);
    CHECK_MSG(after == before + 1, "a barrier after shader writes started %u passes, want 1", after - before);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[1] == 255 && px[0] == 0, "read %u %u %u, want green", px[0], px[1], px[2]);

    glUseProgram(0);
    glDeleteBuffers(1, &ssbo);
    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(plain);
    glDeleteProgram(count);
    glDeleteProgram(check);
    mgl_target_destroy(&t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}
