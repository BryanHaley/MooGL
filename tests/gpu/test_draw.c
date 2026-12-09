/*
 * test_draw.c
 * MGL
 *
 * Shader compilation and the draw paths, verified by reading pixels back.
 */

#include "mgl_test.h"
#include "harness.h"

#define W 32
#define H 32

static const char *VS_PASSTHRU =
    "#version 460 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";

static const char *FS_SOLID =
    "#version 460 core\n"
    "layout(location = 0) out vec4 frag;\n"
    "void main() { frag = vec4(0.0, 1.0, 0.0, 1.0); }\n";

/* ---------- shader objects ---------- */

GPU_TEST(shader, compiles_vertex_and_fragment)
{
    char log[2048] = { 0 };
    GLuint p = mgl_build_program(VS_PASSTHRU, FS_SOLID, log, sizeof log);

    CHECK_MSG(p != 0, "link failed: %s", log);

    if (p) glDeleteProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(shader, reports_compile_error_for_bad_source)
{
    GLuint s = glCreateShader(GL_FRAGMENT_SHADER);
    const char *bad = "#version 460 core\nthis is not glsl at all\n";
    GLint ok = 1;

    CHECK(s != 0);

    glShaderSource(s, 1, &bad, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);

    CHECK_MSG(ok == GL_FALSE, "bad shader reported success");

    glDeleteShader(s);
}

GPU_TEST(shader, info_log_is_populated_on_failure)
{
    GLuint s = glCreateShader(GL_VERTEX_SHADER);
    const char *bad = "#version 460 core\nvoid main() { undefined_thing(); }\n";
    GLint ok = 1, len = 0;

    glShaderSource(s, 1, &bad, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);

    CHECK(ok == GL_FALSE);
    CHECK_MSG(len > 0, "INFO_LOG_LENGTH = %d", len);

    glDeleteShader(s);
}

GPU_TEST(shader, is_shader_and_delete)
{
    GLuint s = glCreateShader(GL_VERTEX_SHADER);

    CHECK(glIsShader(s) == GL_TRUE);
    glDeleteShader(s);
    CHECK(glIsShader(s) == GL_FALSE);
}

GPU_TEST(shader, create_shader_rejects_bad_stage)
{
    GLuint s = glCreateShader(0x9999);

    CHECK_EQ_UINT(s, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
}

GPU_TEST(program, is_program_and_delete)
{
    GLuint p = glCreateProgram();

    CHECK(p != 0);
    CHECK(glIsProgram(p) == GL_TRUE);
    glDeleteProgram(p);
    CHECK(glIsProgram(p) == GL_FALSE);
}

/* ---------- drawing ---------- */

GPU_TEST(draw, fullscreen_quad_fills_target)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo = 0;
    unsigned char *px, c[4];

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS_PASSTHRU, FS_SOLID, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("shader pipeline unavailable"); }

    vao = mgl_fullscreen_quad(&vbo);

    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(prog);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    if (!px) { SKIP("readback failed"); }

    mgl_pixel_at(px, &t, W / 2, H / 2, c);
    CHECK_MSG(c[1] > 200 && c[0] < 60, "centre = %d,%d,%d - want green", c[0], c[1], c[2]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, triangles_ignore_a_written_point_size)
{
    static const char *VS =
        "#version 460 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "void main() { gl_Position = vec4(pos, 0.0, 1.0); gl_PointSize = 1.0; }\n";
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo = 0;
    unsigned char *px, c[4];

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS, FS_SOLID, log, sizeof log);
    CHECK_MSG(prog != 0, "link failed: %s", log);
    if (!prog) { mgl_target_destroy(&t); return; }

    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    mgl_pixel_at(px, &t, W / 2, H / 2, c);
    CHECK_MSG(c[1] > 200 && c[0] < 60, "centre = %d,%d,%d - want green", c[0], c[1], c[2]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, vertex_id_mixes_with_int_math)
{
    static const char *VS =
        "#version 460 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "out vec4 c;\n"
        "void main() {\n"
        "    int i = min(4, gl_VertexID) + max(0, gl_InstanceID);\n"
        "    c = i >= 0 ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);\n"
        "    gl_Position = vec4(pos, 0.0, 1.0);\n"
        "}\n";
    static const char *FS =
        "#version 460 core\n"
        "in vec4 c;\n"
        "out vec4 o;\n"
        "void main() { o = c; }\n";
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo = 0;
    unsigned char *px, c[4];

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "link failed: %s", log);
    if (!prog) { mgl_target_destroy(&t); return; }

    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    mgl_pixel_at(px, &t, W / 2, H / 2, c);
    CHECK_MSG(c[1] > 200 && c[0] < 60, "centre = %d,%d,%d - want green", c[0], c[1], c[2]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, half_covering_triangle_leaves_background)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao = 0, vbo = 0;
    unsigned char *px, lo[4], hi[4];

    // covers the bottom-left half only
    static const float tri[] = { -1.0f, -1.0f,  1.0f, -1.0f,  -1.0f, 1.0f };

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS_PASSTHRU, FS_SOLID, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("shader pipeline unavailable"); }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);

    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);   // blue background
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    if (!px) SKIP("readback failed");

    mgl_pixel_at(px, &t, 4, 4, lo);            // inside the triangle
    mgl_pixel_at(px, &t, W - 4, H - 4, hi);    // outside it

    CHECK_MSG(lo[1] > 200, "inside triangle G = %d, want green", lo[1]);
    CHECK_MSG(hi[2] > 200, "outside triangle B = %d, want blue", hi[2]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, elements_indexed_draw)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao = 0, vbo = 0, ibo = 0;
    unsigned char *px, c[4];

    static const float quad[] = { -1,-1,  1,-1,  1,1,  -1,1 };
    static const unsigned short idx[] = { 0,1,2, 0,2,3 };

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS_PASSTHRU, FS_SOLID, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("shader pipeline unavailable"); }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);

    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);

    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(prog);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    if (!px) SKIP("readback failed");

    mgl_pixel_at(px, &t, W / 2, H / 2, c);
    CHECK_MSG(c[1] > 200, "indexed draw centre G = %d, want green", c[1]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ibo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, uniform_controls_output_colour)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo = 0;
    GLint loc;
    unsigned char *px, c[4];

    static const char *fs =
        "#version 460 core\n"
        "layout(location = 0) uniform vec4 tint;\n"
        "layout(location = 0) out vec4 frag;\n"
        "void main() { frag = tint; }\n";

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS_PASSTHRU, fs, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("uniform shader failed to build"); }

    vao = mgl_fullscreen_quad(&vbo);

    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(prog);
    loc = glGetUniformLocation(prog, "tint");

    glUniform4f(loc >= 0 ? loc : 0, 1.0f, 0.0f, 0.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    px = mgl_read_rgba8(&t);
    if (!px) SKIP("readback failed");

    mgl_pixel_at(px, &t, W / 2, H / 2, c);
    CHECK_MSG(c[0] > 200 && c[1] < 60, "tinted centre = %d,%d,%d - want red", c[0], c[1], c[2]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, vertex_colour_interpolates)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao = 0, vpos = 0, vcol = 0;
    unsigned char *px, left[4], right[4];

    static const char *vs =
        "#version 460 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "layout(location = 1) in vec3 col;\n"
        "layout(location = 0) out vec3 vcol;\n"
        "void main() { vcol = col; gl_Position = vec4(pos, 0.0, 1.0); }\n";
    static const char *fs =
        "#version 460 core\n"
        "layout(location = 0) in vec3 vcol;\n"
        "layout(location = 0) out vec4 frag;\n"
        "void main() { frag = vec4(vcol, 1.0); }\n";

    static const float pos[] = { -1,-1,  1,-1,  1,1,  -1,-1,  1,1,  -1,1 };
    static const float col[] = { 1,0,0,  0,0,1,  0,0,1,  1,0,0,  0,0,1,  1,0,0 };

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(vs, fs, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("varying shader failed to build"); }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);

    glGenBuffers(1, &vpos);
    glBindBuffer(GL_ARRAY_BUFFER, vpos);
    glBufferData(GL_ARRAY_BUFFER, sizeof pos, pos, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);

    glGenBuffers(1, &vcol);
    glBindBuffer(GL_ARRAY_BUFFER, vcol);
    glBufferData(GL_ARRAY_BUFFER, sizeof col, col, GL_STATIC_DRAW);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, NULL);

    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    if (!px) SKIP("readback failed");

    mgl_pixel_at(px, &t, 2, H / 2, left);
    mgl_pixel_at(px, &t, W - 3, H / 2, right);

    CHECK_MSG(left[0] > right[0], "expected red to fall left..right (%d vs %d)", left[0], right[0]);
    CHECK_MSG(right[2] > left[2], "expected blue to rise left..right (%d vs %d)", left[2], right[2]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vpos);
    glDeleteBuffers(1, &vcol);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, depth_test_hides_far_geometry)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao = 0, vbo = 0;
    unsigned char *px, c[4];

    static const char *vs =
        "#version 460 core\n"
        "layout(location = 0) in vec3 pos;\n"
        "void main() { gl_Position = vec4(pos, 1.0); }\n";
    static const char *fs_near =
        "#version 460 core\n"
        "layout(location = 0) out vec4 frag;\n"
        "void main() { frag = vec4(0.0, 1.0, 0.0, 1.0); }\n";

    // near quad at z=-0.5, then a far quad at z=0.5 that must be rejected
    static const float verts[] = {
        -1,-1,-0.5f,  1,-1,-0.5f,  1,1,-0.5f,  -1,-1,-0.5f,  1,1,-0.5f,  -1,1,-0.5f,
        -1,-1, 0.5f,  1,-1, 0.5f,  1,1, 0.5f,  -1,-1, 0.5f,  1,1, 0.5f,  -1,1, 0.5f,
    };

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 1)) SKIP("no depth target");

    prog = mgl_build_program(vs, fs_near, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("depth shader failed to build"); }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, NULL);

    mgl_target_bind(&t);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 12);      // both quads, near one first
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    if (!px) SKIP("readback failed");

    mgl_pixel_at(px, &t, W / 2, H / 2, c);
    CHECK_MSG(c[1] > 200, "depth-tested centre G = %d, want the near quad", c[1]);

    free(px);
    glDisable(GL_DEPTH_TEST);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, blending_averages_two_layers)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo = 0;
    GLint loc;
    unsigned char *px, c[4];

    static const char *fs =
        "#version 460 core\n"
        "layout(location = 0) uniform vec4 tint;\n"
        "layout(location = 0) out vec4 frag;\n"
        "void main() { frag = tint; }\n";

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS_PASSTHRU, fs, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("blend shader failed to build"); }

    vao = mgl_fullscreen_quad(&vbo);

    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(prog);
    loc = glGetUniformLocation(prog, "tint");
    if (loc < 0) loc = 0;

    // opaque red, then white at 50% alpha over it
    glDisable(GL_BLEND);
    glUniform4f(loc, 1.0f, 0.0f, 0.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUniform4f(loc, 1.0f, 1.0f, 1.0f, 0.5f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisable(GL_BLEND);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    if (!px) SKIP("readback failed");

    mgl_pixel_at(px, &t, W / 2, H / 2, c);

    // red stays high, green rises to roughly half
    CHECK_MSG(c[0] > 200, "blended R = %d", c[0]);
    CHECK_MSG(c[1] > 90 && c[1] < 170, "blended G = %d, want ~128", c[1]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, colour_mask_blocks_channels)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo = 0;
    unsigned char *px, c[4];

    static const char *fs_white =
        "#version 460 core\n"
        "layout(location = 0) out vec4 frag;\n"
        "void main() { frag = vec4(1.0); }\n";

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS_PASSTHRU, fs_white, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("shader failed to build"); }

    vao = mgl_fullscreen_quad(&vbo);

    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glColorMask(GL_TRUE, GL_FALSE, GL_FALSE, GL_TRUE);   // red only
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    px = mgl_read_rgba8(&t);
    if (!px) SKIP("readback failed");

    mgl_pixel_at(px, &t, W / 2, H / 2, c);
    CHECK_MSG(c[0] > 200, "masked R = %d, want written", c[0]);
    CHECK_MSG(c[1] < 60, "masked G = %d, want blocked", c[1]);
    CHECK_MSG(c[2] < 60, "masked B = %d, want blocked", c[2]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, instanced_draw_runs)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo = 0;

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS_PASSTHRU, FS_SOLID, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("shader failed to build"); }

    vao = mgl_fullscreen_quad(&vbo);

    mgl_target_bind(&t);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, 4);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, rejects_bad_primitive_mode)
{
    glDrawArrays(0x9999, 0, 3);
    CHECK(mgl_drain_errors() != GL_NO_ERROR);
}

GPU_TEST(draw, negative_count_errors)
{
    glDrawArrays(GL_TRIANGLES, 0, -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

GPU_TEST(uniform, update_between_draws_takes_effect)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo = 0;
    GLint loc;
    unsigned char *px, c[4];

    static const char *fs =
        "#version 460 core\n"
        "layout(location = 0) uniform vec4 tint;\n"
        "layout(location = 0) out vec4 frag;\n"
        "void main() { frag = tint; }\n";

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS_PASSTHRU, fs, log, sizeof log);
    if (!prog) { mgl_target_destroy(&t); SKIP("shader failed to build"); }

    vao = mgl_fullscreen_quad(&vbo);

    mgl_target_bind(&t);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(prog);
    loc = glGetUniformLocation(prog, "tint");
    if (loc < 0) loc = 0;

    // red first, then green over the top; the green must win
    glUniform4f(loc, 1.0f, 0.0f, 0.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glUniform4f(loc, 0.0f, 1.0f, 0.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    px = mgl_read_rgba8(&t);
    if (!px) SKIP("readback failed");

    mgl_pixel_at(px, &t, W / 2, H / 2, c);
    CHECK_MSG(c[1] > 200, "second draw G = %d, want green from the updated uniform", c[1]);
    CHECK_MSG(c[0] < 60, "second draw R = %d, want the first draw overwritten", c[0]);

    free(px);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

// Each program keeps its uniforms in buffers of its own. A program bound in
// the middle of a pass, whose uniforms nobody had written since they were last
// on an encoder, drew with the buffers of the program before it: Project
// Zomboid's interface shader read 0 for the switch that says to use its
// texture, and painted the screen white.
GPU_TEST(uniform, a_program_bound_mid_pass_reads_its_own)
{
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint first, second, vao, vbo = 0;
    unsigned char *px, c[4];

    static const char *fs_first =
        "#version 460 core\n"
        "uniform vec4 shade;\n"
        "layout(location = 0) out vec4 frag;\n"
        "void main() { frag = shade; }\n";
    static const char *fs_second =
        "#version 460 core\n"
        "uniform int green;\n"
        "layout(location = 0) out vec4 frag;\n"
        "void main() { frag = green == 1 ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0); }\n";

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    first = mgl_build_program(VS_PASSTHRU, fs_first, log, sizeof log);
    second = mgl_build_program(VS_PASSTHRU, fs_second, log, sizeof log);
    if (!first || !second) { mgl_target_destroy(&t); SKIP("shader failed to build"); }

    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);

    // the second program's uniform is set and drawn with once, so its buffer
    // has been on an encoder and has nothing new in it
    glUseProgram(second);
    glUniform1i(glGetUniformLocation(second, "green"), 1);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // one pass: the first program, then the second with nothing else changed
    glUseProgram(first);
    glUniform4f(glGetUniformLocation(first, "shade"), 0.0f, 0.0f, 0.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glUseProgram(second);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    px = mgl_read_rgba8(&t);
    if (!px) SKIP("readback failed");

    mgl_pixel_at(px, &t, W / 2, H / 2, c);
    CHECK_MSG(c[0] < 60 && c[1] > 200 && c[2] < 60, "drew %d %d %d, want the second program's green", c[0], c[1], c[2]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    free(px);
    glUseProgram(0);
    glDeleteProgram(first);
    glDeleteProgram(second);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

// GL draws with no fragment shader at all: nothing is coloured, but depth
// and stencil are still written. The vertex function such a program is
// built with returns nothing, for GL_RASTERIZER_DISCARD, so a second one
// that keeps its position draws when the raster is on.
GPU_TEST(draw, a_program_with_no_fragment_shader_still_writes_depth)
{
    static const char *vs =
        "#version 430 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.5, 1.0); }\n";
    GLuint vsh, prog, fbo = 0, color = 0, depth = 0, vao, vbo;
    GLint ok = 0;
    GLfloat z = 0.0f;

    vsh = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vsh, 1, &vs, NULL);
    glCompileShader(vsh);
    prog = glCreateProgram();
    glAttachShader(prog, vsh);
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    CHECK(ok);

    glGenTextures(1, &color);
    glBindTexture(GL_TEXTURE_2D, color);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 8, 8);
    glGenTextures(1, &depth);
    glBindTexture(GL_TEXTURE_2D, depth);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_DEPTH_COMPONENT32F, 8, 8);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);

    glViewport(0, 0, 8, 8);
    glClearDepth(1.0);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &z);
    CHECK_MSG(z > 0.74f && z < 0.76f, "depth is %f, want 0.75", z);

    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteShader(vsh);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &color);
    glDeleteTextures(1, &depth);
}

// glClear writes only what the write masks allow. A Metal load action ignores
// masks, so a masked clear used to wipe every channel, depth and stencil.
GPU_TEST(draw, clear_respects_write_masks)
{
    MGLTestTarget t;
    unsigned char *px, c[4] = { 0 };
    GLubyte stencil[16];
    GLfloat depth[16];

    mgl_target_create(&t, 4, 4, GL_RGBA8, 1);
    mgl_target_bind(&t);
    glViewport(0, 0, 4, 4);

    glClearColor(0, 0, 0, 0);
    glClearDepth(0.25);
    glClearStencil(0x0F);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    // green masked off, depth masked off, only the high stencil bits writable
    glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_FALSE);
    glStencilMask(0xF0);
    glClearColor(1, 1, 1, 1);
    glClearDepth(1.0);
    glClearStencil(0xFF);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glStencilMask(0xFF);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&t);
    if (px)
    {
        mgl_pixel_at(px, &t, 1, 1, c);
        free(px);
    }
    CHECK_MSG(c[0] == 255 && c[1] == 0 && c[2] == 255 && c[3] == 255,
              "colour %d,%d,%d,%d, want 255,0,255,255", c[0], c[1], c[2], c[3]);

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 4, 4, GL_DEPTH_COMPONENT, GL_FLOAT, depth);
    glReadPixels(0, 0, 4, 4, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, stencil);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(depth[5] > 0.24f && depth[5] < 0.26f, "depth %g, want 0.25", depth[5]);
    CHECK_MSG(stencil[5] == 0xFF, "stencil 0x%x, want 0xff", stencil[5]);

    mgl_target_destroy(&t);
}

GPU_TEST(draw, blend_uses_the_blend_color)
{
    static const char *VS =
        "#version 330 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 330 core\n"
        "out vec4 color;\n"
        "void main() { color = vec4(1.0); }\n";
    MGLTestTarget t;
    char log[512] = "";
    GLuint vbo, vao, prog;
    unsigned char *px, p[4];

    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        SKIP("no target");

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "%s", log);
    vao = mgl_fullscreen_quad(&vbo);

    mgl_target_bind(&t);
    glViewport(0, 0, 8, 8);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glEnable(GL_BLEND);
    glBlendFunc(GL_CONSTANT_COLOR, GL_ZERO);
    glBlendColor(0.5f, 0.25f, 0.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisable(GL_BLEND);

    px = mgl_read_rgba8(&t);
    mgl_pixel_at(px, &t, 4, 4, p);
    CHECK_MSG(abs(p[0] - 128) <= 2 && abs(p[1] - 64) <= 2 && p[2] == 0, "drew %d %d %d", p[0], p[1], p[2]);
    free(px);

    glBlendColor(0, 0, 0, 0);
    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, a_scissor_box_off_the_target_draws_nothing)
{
    static const char *VS =
        "#version 330 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 330 core\n"
        "out vec4 color;\n"
        "void main() { color = vec4(1.0); }\n";
    MGLTestTarget t;
    char log[512] = "";
    GLuint vbo, vao, prog;
    unsigned char *px, p[4];

    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        SKIP("no target");

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "%s", log);
    vao = mgl_fullscreen_quad(&vbo);

    mgl_target_bind(&t);
    glViewport(0, 0, 8, 8);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glEnable(GL_SCISSOR_TEST);
    glScissor(-20, -20, 10, 10);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisable(GL_SCISSOR_TEST);

    px = mgl_read_rgba8(&t);
    mgl_pixel_at(px, &t, 4, 4, p);
    CHECK_MSG(p[0] == 0, "drew %d %d %d", p[0], p[1], p[2]);
    free(px);

    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

static GLuint drawProgram(const char *fs_body)
{
    static const char *VS =
        "#version 330 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "void main() { gl_Position = vec4(pos, 0.0, 1.0); gl_PointSize = 4.0; }\n";
    char fs[512], log[512] = "";

    snprintf(fs, sizeof fs, "#version 330 core\nout vec4 color;\nvoid main() { %s }\n", fs_body);
    return mgl_build_program(VS, fs, log, sizeof log);
}

static void centre(MGLTestTarget *t, unsigned char p[4])
{
    unsigned char *px = mgl_read_rgba8(t);

    mgl_pixel_at(px, t, 4, 4, p);
    free(px);
}

GPU_TEST(draw, discard_cull_and_depth_range_rules)
{
    MGLTestTarget t;
    GLuint vbo, vao, prog, ranged;
    unsigned char p[4];
    GLint v = 0;

    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        SKIP("no target");

    prog = drawProgram("color = vec4(1.0);");
    ranged = drawProgram("color = vec4(gl_DepthRange.far, gl_DepthRange.near, gl_DepthRange.diff, 1.0);");
    CHECK(prog != 0 && ranged != 0);
    vao = mgl_fullscreen_quad(&vbo);

    mgl_target_bind(&t);
    glViewport(0, 0, 8, 8);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    // a clear does nothing while the raster is off
    glEnable(GL_RASTERIZER_DISCARD);
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_RASTERIZER_DISCARD);
    centre(&t, p);
    CHECK_MSG(p[0] == 0, "discarded clear left %d", p[0]);

    // both faces culled: no triangles
    glUseProgram(prog);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT_AND_BACK);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    centre(&t, p);
    CHECK_MSG(p[0] == 0, "culled triangles drew %d", p[0]);
    glDisable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    // gl_DepthRange follows glDepthRange
    glUseProgram(ranged);
    glDepthRange(0.25, 0.75);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    centre(&t, p);
    CHECK_MSG(abs(p[0] - 191) <= 2 && abs(p[1] - 64) <= 2 && abs(p[2] - 128) <= 2, "depth range read %d %d %d",
              p[0], p[1], p[2]);
    glDepthRange(0.0, 1.0);

    // GL's provoking vertex starts as the last one
    glGetIntegerv(GL_PROVOKING_VERTEX, &v);
    CHECK_EQ_INT(v, GL_LAST_VERTEX_CONVENTION);

    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteProgram(ranged);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, fixed_point_attributes_pack_tightly)
{
    static const GLint quad[12] = { -65536, -65536,  65536, -65536,  -65536, 65536,
                                       65536, -65536,  65536, 65536,  -65536, 65536 };
    MGLTestTarget t;
    GLuint vbo, vao, prog;
    unsigned char p[4];

    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        SKIP("no target");

    prog = drawProgram("color = vec4(1.0);");
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FIXED, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    mgl_target_bind(&t);
    glViewport(0, 0, 8, 8);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    centre(&t, p);
    CHECK_MSG(p[0] == 255, "fixed quad drew %d", p[0]);

    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

GPU_TEST(draw, front_facing_follows_front_face_without_culling)
{
    MGLTestTarget t;
    GLuint vbo, vao, prog;
    unsigned char a[4], b[4];

    if (!mgl_target_create(&t, 8, 8, GL_RGBA8, 0))
        SKIP("no target");

    prog = drawProgram("color = gl_FrontFacing ? vec4(0, 1, 0, 1) : vec4(0, 0, 1, 1);");
    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);
    glViewport(0, 0, 8, 8);
    glUseProgram(prog);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    centre(&t, a);
    glFrontFace(GL_CW);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    centre(&t, b);
    glFrontFace(GL_CCW);

    CHECK_MSG(a[1] != b[1] && a[2] != b[2], "the same face both times: %d %d / %d %d", a[1], a[2], b[1], b[2]);

    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}

// DawnCraft's sprint particles: new vertex data, then an unrelated buffer bind
// before the next draw, which used to keep the previous draw's vertices
GPU_TEST(draw, new_vertex_data_survives_an_unrelated_buffer_bind)
{
    static const GLfloat left[12]  = { -1,-1, 0,-1, 0,1,  -1,-1, 0,1, -1,1 };
    static const GLfloat right[12] = {  0,-1, 1,-1, 1,1,   0,-1, 1,1,  0,1 };
    // inline (under 4 KB) and a Metal buffer of its own
    static const GLsizeiptr sizes[2] = { sizeof left, 8192 };
    MGLTestTarget t;
    char log[2048] = { 0 };
    GLuint prog, vao, vbo, other;
    GLubyte *data = calloc(1, 8192);

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    prog = mgl_build_program(VS_PASSTHRU, FS_SOLID, log, sizeof log);
    CHECK_MSG(prog != 0, "link: %s", log);

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &other);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glUseProgram(prog);
    mgl_target_bind(&t);

    for (int s = 0; s < 2; s++)
    {
        unsigned char *px, c[4];

        glBindBuffer(GL_COPY_READ_BUFFER, 0);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        memcpy(data, left, sizeof left);
        glBufferData(GL_ARRAY_BUFFER, sizes[s], data, GL_DYNAMIC_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        memcpy(data, right, sizeof right);
        glBufferData(GL_ARRAY_BUFFER, sizes[s], data, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_COPY_READ_BUFFER, other);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

        px = mgl_read_rgba8(&t);
        CHECK_MSG(px != NULL, "readback failed");
        mgl_pixel_at(px, &t, W * 3 / 4, H / 2, c);
        CHECK_MSG(c[1] > 200, "%ld byte buffer: right half = %d,%d,%d, want green",
                  (long)sizes[s], c[0], c[1], c[2]);
        free(px);
    }

    free(data);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &other);
    mgl_target_destroy(&t);
}

static GLuint shaderOf(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);

    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}

// A fragment stage split across two shaders, the helper shared by two
// programs as TrenchBroom's grid is. glslang merged the helper into the
// shader with main, so the next link found its functions twice.
GPU_TEST(draw, fragment_stage_split_across_shaders_links_twice)
{
    static const char *FS_HELPER =
        "#version 460 core\n"
        "float half_of(float x) { return x * 0.5; }\n"
        "vec4 tint(float g) { return vec4(0.0, half_of(g) * 2.0, 0.0, 1.0); }\n";
    static const char *FS_MAIN_A =
        "#version 460 core\n"
        "layout(location = 0) out vec4 frag;\n"
        "vec4 tint(float g);\n"
        "void main() { frag = tint(1.0); }\n";
    static const char *FS_MAIN_B =
        "#version 460 core\n"
        "layout(location = 0) out vec4 frag;\n"
        "vec4 tint(float g);\n"
        "void main() { frag = tint(0.5); }\n";
    const char *mains[2] = { FS_MAIN_A, FS_MAIN_B };
    const int want_green[2] = { 255, 128 };
    MGLTestTarget t;
    GLuint vs, helper, vao, vbo = 0;
    unsigned char *px, c[4];

    if (!mgl_target_create(&t, W, H, GL_RGBA8, 0)) SKIP("no target");

    vs = shaderOf(GL_VERTEX_SHADER, VS_PASSTHRU);
    helper = shaderOf(GL_FRAGMENT_SHADER, FS_HELPER);
    vao = mgl_fullscreen_quad(&vbo);
    mgl_target_bind(&t);

    for (int i = 0; i < 2; i++)
    {
        GLuint fs = shaderOf(GL_FRAGMENT_SHADER, mains[i]), p = glCreateProgram();
        GLint ok = 0;
        char log[1024] = "";

        glAttachShader(p, vs);
        glAttachShader(p, fs);
        glAttachShader(p, helper);
        glLinkProgram(p);
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        CHECK_MSG(ok, "program %d did not link: %s", i, log);

        if (ok)
        {
            glClear(GL_COLOR_BUFFER_BIT);
            glUseProgram(p);
            glBindVertexArray(vao);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            px = mgl_read_rgba8(&t);
            mgl_pixel_at(px, &t, W / 2, H / 2, c);
            CHECK_MSG(abs(c[1] - want_green[i]) <= 2 && c[0] == 0, "program %d drew %d,%d,%d", i, c[0], c[1], c[2]);
            free(px);
        }

        glUseProgram(0);
        glDeleteProgram(p);
        glDeleteShader(fs);
    }

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDeleteShader(vs);
    glDeleteShader(helper);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
}
