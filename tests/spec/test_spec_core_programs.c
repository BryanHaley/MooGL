/*
 * test_spec_core_programs.c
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
 * Rules from chapter 7 of the GL 4.6 core spec (programs and shaders) that no
 * other test checks: shader and program object rules, link rules, the program
 * resource queries, program pipelines and interface matching, uniform and
 * block bindings, sampler unit conflicts, barrier bits and the object queries.
 */

#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"

#define NOT_FOUND (-12345)

// An empty vertex shader with entry point "main" (same module as test_tier2.c)
static const GLuint SPIRV_VS[] = {
    0x07230203u, 0x00010000u, 0x00000000u, 7u, 0u,
    0x00020011u, 1u,
    0x0003000Eu, 0u, 1u,
    0x0005000Fu, 0u, 1u, 0x6E69616Du, 0u,
    0x00040047u, 5u, 1u, 7u,
    0x00020013u, 2u,
    0x00030021u, 3u, 2u,
    0x00040015u, 4u, 32u, 1u,
    0x00040032u, 4u, 5u, 3u,
    0x00050036u, 2u, 1u, 0u, 3u,
    0x000200F8u, 6u,
    0x000100FDu,
    0x00010038u,
};

static const char *VS_STRIP =
    "#version 460 core\n"
    "void main() {\n"
    "    const vec2 p[4] = vec2[4](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1));\n"
    "    gl_Position = vec4(p[gl_VertexID], 0.0, 1.0);\n"
    "}\n";

static const char *VS_STRIP_SEP =
    "#version 460 core\n"
    "out gl_PerVertex { vec4 gl_Position; };\n"
    "void main() {\n"
    "    const vec2 p[4] = vec2[4](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1));\n"
    "    gl_Position = vec4(p[gl_VertexID], 0.0, 1.0);\n"
    "}\n";

static const char *FS_GREEN =
    "#version 460 core\nlayout(location = 0) out vec4 o;\nvoid main() { o = vec4(0, 1, 0, 1); }\n";

static const char *FS_RED =
    "#version 460 core\nlayout(location = 0) out vec4 o;\nvoid main() { o = vec4(1, 0, 0, 1); }\n";

static GLuint compileShader(GLenum type, const char *src)
{
    GLuint sh = glCreateShader(type);

    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    return sh;
}

// Links a and b (either may be 0); the shaders stay attached.
static GLuint linkWith(GLuint a, GLuint b, int separable)
{
    GLuint p = glCreateProgram();

    if (separable)
        glProgramParameteri(p, GL_PROGRAM_SEPARABLE, GL_TRUE);
    if (a)
        glAttachShader(p, a);
    if (b)
        glAttachShader(p, b);
    glLinkProgram(p);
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

static GLint prop(GLuint p, GLenum iface, const char *name, GLenum pr)
{
    GLuint idx = glGetProgramResourceIndex(p, iface, name);
    GLint v = NOT_FOUND;

    if (idx != GL_INVALID_INDEX)
        glGetProgramResourceiv(p, iface, idx, 1, &pr, 1, NULL, &v);
    return v;
}

static GLint pipelinei(GLuint pp, GLenum pname)
{
    GLint v = NOT_FOUND;

    glGetProgramPipelineiv(pp, pname, &v);
    return v;
}

// Draws a viewport-filling strip with the current program or pipeline and
// returns the centre pixel of a 16x16 target.
static void drawCentre(unsigned char rgba[4])
{
    static const GLfloat clear[4] = { 0, 0, 0, 0 };
    MGLTestTarget t;
    GLuint vao = 0;
    unsigned char *px;

    memset(rgba, 0, 4);
    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
        return;

    glBindTexture(GL_TEXTURE_2D, 0);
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

/* ---------- 7.1 shader objects ---------- */

GPU_TEST(spec_core_programs, shader_source_rejects_a_negative_count_and_a_program_name)
{
    GLuint sh = glCreateShader(GL_VERTEX_SHADER), p = glCreateProgram();

    mgl_drain_errors();
    glShaderSource(sh, -1, &VS_STRIP, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glShaderSource(p, 1, &VS_STRIP, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glShaderSource(p + sh + 500, 1, &VS_STRIP, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK_EQ_INT(shaderi(sh, GL_SHADER_SOURCE_LENGTH), 0);

    glDeleteShader(sh);
    glDeleteProgram(p);
}

// GL 4.6 core 7.1: new source changes neither the compile status nor the
// compiled code; only the next compile does.
GPU_TEST(spec_core_programs, new_source_does_not_replace_the_compiled_shader)
{
    static const char *junk = "#version 460 core\nthis is not glsl\n";
    GLuint vs = compileShader(GL_VERTEX_SHADER, VS_STRIP);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, FS_GREEN);
    GLuint p;
    unsigned char c[4];

    glShaderSource(fs, 1, &junk, NULL);
    CHECK_EQ_INT(shaderi(fs, GL_COMPILE_STATUS), GL_TRUE);

    p = linkWith(vs, fs, 0);
    CHECK_EQ_INT(progi(p, GL_LINK_STATUS), GL_TRUE);
    glUseProgram(p);
    drawCentre(c);
    CHECK_PX(c, 0, 255, 0, 255);
    glUseProgram(0);

    glCompileShader(fs);
    CHECK_EQ_INT(shaderi(fs, GL_COMPILE_STATUS), GL_FALSE);
    CHECK(shaderi(fs, GL_INFO_LOG_LENGTH) > 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
}

GPU_TEST(spec_core_programs, compiling_a_spirv_shader_is_invalid_operation)
{
    GLuint sh = glCreateShader(GL_VERTEX_SHADER);

    glShaderBinary(1, &sh, GL_SHADER_BINARY_FORMAT_SPIR_V, SPIRV_VS, sizeof SPIRV_VS);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glCompileShader(sh);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(shaderi(sh, GL_COMPILE_STATUS), GL_FALSE);
    glDeleteShader(sh);
}

GPU_TEST(spec_core_programs, delete_and_is_treat_zero_and_wrong_kinds_by_the_rules)
{
    GLuint sh = glCreateShader(GL_FRAGMENT_SHADER), p = glCreateProgram();

    mgl_drain_errors();
    glDeleteShader(0);
    glDeleteProgram(0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(glIsShader(0), GL_FALSE);
    CHECK_EQ_INT(glIsProgram(0), GL_FALSE);

    glDeleteShader(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glDeleteProgram(sh);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glDeleteShader(p + sh + 500);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK(glIsShader(sh) && glIsProgram(p));

    glDeleteShader(sh);
    glDeleteProgram(p);
}

// GL 4.6 core 7.3: deleting a program detaches its shaders, so a shader
// flagged for deletion goes with it.
GPU_TEST(spec_core_programs, deleting_a_program_frees_its_flagged_shaders)
{
    GLuint sh = compileShader(GL_FRAGMENT_SHADER, FS_GREEN), p = glCreateProgram();

    glAttachShader(p, sh);
    glDeleteShader(sh);
    CHECK_EQ_INT(glIsShader(sh), GL_TRUE);
    CHECK_EQ_INT(shaderi(sh, GL_DELETE_STATUS), GL_TRUE);

    glDeleteProgram(p);
    CHECK_EQ_INT(glIsProgram(p), GL_FALSE);
    CHECK_EQ_INT(glIsShader(sh), GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 7.3 program objects ---------- */

GPU_TEST(spec_core_programs, attaching_twice_or_detaching_a_stranger_is_invalid_operation)
{
    GLuint a = glCreateShader(GL_VERTEX_SHADER), b = glCreateShader(GL_FRAGMENT_SHADER);
    GLuint p = glCreateProgram(), q = glCreateProgram();

    mgl_drain_errors();
    glAttachShader(p, a);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glAttachShader(p, a);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glDetachShader(p, b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(progi(p, GL_ATTACHED_SHADERS), 1);

    // one shader may sit in several programs
    glAttachShader(q, a);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(progi(q, GL_ATTACHED_SHADERS), 1);

    glDeleteProgram(p);
    glDeleteProgram(q);
    glDeleteShader(a);
    glDeleteShader(b);
}

GPU_TEST(spec_core_programs, two_shaders_of_one_stage_link_into_one_stage)
{
    static const char *fs_main =
        "#version 460 core\n"
        "vec4 colour();\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = colour(); }\n";
    static const char *fs_lib =
        "#version 460 core\n"
        "vec4 colour() { return vec4(0.0, 0.0, 1.0, 1.0); }\n";
    GLuint vs = compileShader(GL_VERTEX_SHADER, VS_STRIP);
    GLuint f1 = compileShader(GL_FRAGMENT_SHADER, fs_main);
    GLuint f2 = compileShader(GL_FRAGMENT_SHADER, fs_lib);
    GLuint p = glCreateProgram();
    unsigned char c[4];
    char log[512] = "";

    glAttachShader(p, vs);
    glAttachShader(p, f1);
    glAttachShader(p, f2);
    glLinkProgram(p);
    glGetProgramInfoLog(p, sizeof log, NULL, log);
    CHECK_MSG(progi(p, GL_LINK_STATUS) == GL_TRUE, "link: %s", log);

    if (progi(p, GL_LINK_STATUS) == GL_TRUE)
    {
        glUseProgram(p);
        drawCentre(c);
        CHECK_PX(c, 0, 0, 255, 255);
        glUseProgram(0);
    }

    glDeleteProgram(p);
    glDeleteShader(vs);
    glDeleteShader(f1);
    glDeleteShader(f2);
    mgl_drain_errors();
}

// GL 4.6 core 7.3: a geometry or tessellation evaluation stage needs a vertex
// stage beside it, unless the program is separable.
GPU_TEST(spec_core_programs, geometry_or_tess_eval_without_a_vertex_stage_links_only_when_separable)
{
    static const char *gs =
        "#version 460 core\n"
        "layout(points) in;\n"
        "layout(points, max_vertices = 1) out;\n"
        "void main() { EmitVertex(); }\n";
    static const char *tes =
        "#version 460 core\n"
        "layout(triangles) in;\n"
        "void main() {}\n";
    GLuint g = compileShader(GL_GEOMETRY_SHADER, gs);
    GLuint e = compileShader(GL_TESS_EVALUATION_SHADER, tes);
    GLuint f = compileShader(GL_FRAGMENT_SHADER, FS_GREEN);
    GLuint p[4];

    CHECK_EQ_INT(shaderi(g, GL_COMPILE_STATUS), GL_TRUE);
    CHECK_EQ_INT(shaderi(e, GL_COMPILE_STATUS), GL_TRUE);

    p[0] = linkWith(g, f, 0);
    p[1] = linkWith(e, f, 0);
    p[2] = linkWith(g, 0, 1);
    p[3] = linkWith(e, 0, 1);
    CHECK_MSG(progi(p[0], GL_LINK_STATUS) == GL_FALSE, "geometry without vertex linked");
    CHECK_MSG(progi(p[1], GL_LINK_STATUS) == GL_FALSE, "tess eval without vertex linked");
    CHECK_MSG(progi(p[2], GL_LINK_STATUS) == GL_TRUE, "separable geometry did not link");
    CHECK_MSG(progi(p[3], GL_LINK_STATUS) == GL_TRUE, "separable tess eval did not link");

    for (int i = 0; i < 4; i++)
        glDeleteProgram(p[i]);
    glDeleteShader(g);
    glDeleteShader(e);
    glDeleteShader(f);
    mgl_drain_errors();
}

// GL 4.6 core 7.3: changing, recompiling or detaching the shaders after a
// link leaves the executable alone.
GPU_TEST(spec_core_programs, the_executable_outlives_changes_to_its_shaders)
{
    GLuint vs = compileShader(GL_VERTEX_SHADER, VS_STRIP);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, FS_GREEN);
    GLuint p = linkWith(vs, fs, 0);
    unsigned char c[4];

    CHECK_EQ_INT(progi(p, GL_LINK_STATUS), GL_TRUE);

    glShaderSource(fs, 1, &FS_RED, NULL);
    glCompileShader(fs);
    glDetachShader(p, vs);
    glDetachShader(p, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);

    CHECK_EQ_INT(progi(p, GL_LINK_STATUS), GL_TRUE);
    CHECK_EQ_INT(progi(p, GL_ATTACHED_SHADERS), 0);

    glUseProgram(p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    drawCentre(c);
    CHECK_PX(c, 0, 255, 0, 255);
    glUseProgram(0);
    glDeleteProgram(p);
}

// GL 4.6 core 7.3 and 7.14: PROGRAM_SEPARABLE counts from the next link.
GPU_TEST(spec_core_programs, program_separable_takes_effect_at_the_next_link)
{
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, FS_GREEN);
    GLuint p = linkWith(fs, 0, 0), pp = 0;

    glGenProgramPipelines(1, &pp);
    glBindProgramPipeline(pp);
    CHECK_EQ_INT(progi(p, GL_LINK_STATUS), GL_TRUE);

    glProgramParameteri(fs, GL_PROGRAM_SEPARABLE, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glProgramParameteri(p, GL_PROGRAM_SEPARABLE, GL_TRUE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(progi(p, GL_PROGRAM_SEPARABLE), GL_FALSE);
    glUseProgramStages(pp, GL_FRAGMENT_SHADER_BIT, p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(pipelinei(pp, GL_FRAGMENT_SHADER), 0);

    glLinkProgram(p);
    CHECK_EQ_INT(progi(p, GL_PROGRAM_SEPARABLE), GL_TRUE);
    glUseProgramStages(pp, GL_FRAGMENT_SHADER_BIT, p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(pipelinei(pp, GL_FRAGMENT_SHADER), (GLint)p);

    glBindProgramPipeline(0);
    glDeleteProgramPipelines(1, &pp);
    glDeleteProgram(p);
    glDeleteShader(fs);
}

GPU_TEST(spec_core_programs, create_shader_programv_is_separable_and_keeps_the_compile_log)
{
    static const char *bad = "#version 460 core\nvoid main() { nonsense(); }\n";
    GLuint good = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, &FS_GREEN);
    GLuint broken = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, &bad);
    GLuint none;

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(progi(good, GL_PROGRAM_SEPARABLE), GL_TRUE);

    CHECK_MSG(broken != 0, "a failed compile still makes a program");
    CHECK_EQ_INT(progi(broken, GL_LINK_STATUS), GL_FALSE);
    CHECK_MSG(progi(broken, GL_INFO_LOG_LENGTH) > 1, "the compile log was not copied to the program");

    none = glCreateShaderProgramv(GL_FRAGMENT_SHADER, -1, &FS_GREEN);
    CHECK_EQ_UINT(none, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteProgram(good);
    glDeleteProgram(broken);
}

/* ---------- 7.3.1 program interfaces ---------- */

GPU_TEST(spec_core_programs, a_never_linked_program_has_no_resources)
{
    GLuint p = glCreateProgram();
    GLint v = NOT_FOUND;
    GLfloat f[4];

    glGetProgramInterfaceiv(p, GL_UNIFORM, GL_ACTIVE_RESOURCES, &v);
    CHECK_EQ_INT(v, 0);
    glGetProgramInterfaceiv(p, GL_PROGRAM_INPUT, GL_MAX_NAME_LENGTH, &v);
    CHECK_EQ_INT(v, 0);
    CHECK_EQ_INT(progi(p, GL_ACTIVE_UNIFORMS), 0);
    CHECK_EQ_UINT(glGetProgramResourceIndex(p, GL_UNIFORM, "u"), GL_INVALID_INDEX);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // location queries and uniform reads need a successful link
    CHECK_EQ_INT(glGetProgramResourceLocation(p, GL_UNIFORM, "u"), -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(glGetUniformLocation(p, "u"), -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetUniformfv(p, 0, f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteProgram(p);
}

GPU_TEST(spec_core_programs, interface_queries_refuse_a_pname_the_interface_lacks)
{
    GLuint p = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, &FS_GREEN);
    GLuint sh = glCreateShader(GL_VERTEX_SHADER);
    GLint v = 0;

    mgl_drain_errors();
    glGetProgramInterfaceiv(p, GL_ATOMIC_COUNTER_BUFFER, GL_MAX_NAME_LENGTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetProgramInterfaceiv(p, GL_TRANSFORM_FEEDBACK_BUFFER, GL_MAX_NAME_LENGTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetProgramInterfaceiv(p, GL_UNIFORM, GL_MAX_NUM_ACTIVE_VARIABLES, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetProgramInterfaceiv(p, GL_UNIFORM, GL_MAX_NUM_COMPATIBLE_SUBROUTINES, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetProgramInterfaceiv(p, GL_UNIFORM, GL_TYPE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetProgramInterfaceiv(sh, GL_UNIFORM, GL_ACTIVE_RESOURCES, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // fine on the interfaces that have them
    glGetProgramInterfaceiv(p, GL_UNIFORM_BLOCK, GL_MAX_NUM_ACTIVE_VARIABLES, &v);
    glGetProgramInterfaceiv(p, GL_FRAGMENT_SUBROUTINE_UNIFORM, GL_MAX_NUM_COMPATIBLE_SUBROUTINES, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteShader(sh);
    glDeleteProgram(p);
}

GPU_TEST(spec_core_programs, block_interface_maxima_cover_the_largest_block)
{
    static const char *fs =
        "#version 460 core\n"
        "layout(std140, binding = 0) uniform Small { vec4 a; };\n"
        "layout(std140, binding = 1) uniform BiggerBlock { vec4 b; vec4 c; vec4 d; };\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = a + b + c + d; }\n";
    char log[512] = "";
    GLuint p = mgl_build_program(VS_STRIP, fs, log, sizeof log);
    GLint v = NOT_FOUND;

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    glGetProgramInterfaceiv(p, GL_UNIFORM_BLOCK, GL_MAX_NUM_ACTIVE_VARIABLES, &v);
    CHECK_EQ_INT(v, 3);
    glGetProgramInterfaceiv(p, GL_UNIFORM_BLOCK, GL_MAX_NAME_LENGTH, &v);
    CHECK_EQ_INT(v, (GLint)sizeof "BiggerBlock");
    CHECK_EQ_INT(progi(p, GL_ACTIVE_UNIFORM_BLOCKS), 2);
    CHECK_EQ_INT(progi(p, GL_ACTIVE_UNIFORM_BLOCK_MAX_NAME_LENGTH), (GLint)sizeof "BiggerBlock");

    // block members have no location, and point back at their block
    CHECK_EQ_INT(glGetUniformLocation(p, "c"), -1);
    CHECK_EQ_INT(prop(p, GL_UNIFORM, "c", GL_LOCATION), -1);
    CHECK_EQ_INT(prop(p, GL_UNIFORM, "c", GL_BLOCK_INDEX),
                 (GLint)glGetProgramResourceIndex(p, GL_UNIFORM_BLOCK, "BiggerBlock"));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(p);
}

// GL 4.6 core 7.3.1: "arr" finds "arr[0]", a later element is not a resource
// name, and locations take only plain decimal element numbers.
GPU_TEST(spec_core_programs, array_names_match_by_the_rules)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform vec4 arr[3];\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = arr[0] + arr[1] + arr[2]; }\n";
    static const GLfloat val[4] = { 0.5f, 0.25f, 0.125f, 1.0f };
    char log[512] = "";
    GLuint p = mgl_build_program(VS_STRIP, fs, log, sizeof log);
    GLuint idx;
    GLint l2;
    GLfloat got[4] = { 0 };

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    idx = glGetProgramResourceIndex(p, GL_UNIFORM, "arr");
    CHECK(idx != GL_INVALID_INDEX);
    CHECK_EQ_UINT(idx, glGetProgramResourceIndex(p, GL_UNIFORM, "arr[0]"));
    CHECK_EQ_UINT(glGetProgramResourceIndex(p, GL_UNIFORM, "arr[1]"), GL_INVALID_INDEX);

    CHECK_EQ_INT(glGetProgramResourceLocation(p, GL_UNIFORM, "arr"),
                 glGetProgramResourceLocation(p, GL_UNIFORM, "arr[0]"));
    l2 = glGetProgramResourceLocation(p, GL_UNIFORM, "arr[2]");
    CHECK(l2 >= 0);
    CHECK_EQ_INT(glGetProgramResourceLocation(p, GL_UNIFORM, "arr[02]"), -1);
    CHECK_EQ_INT(glGetProgramResourceLocation(p, GL_UNIFORM, "arr[+2]"), -1);
    CHECK_EQ_INT(glGetProgramResourceLocation(p, GL_UNIFORM, "arr[ 2]"), -1);
    CHECK_EQ_INT(glGetProgramResourceLocation(p, GL_UNIFORM, "arr[3]"), -1);

    glProgramUniform4fv(p, l2, 1, val);
    glGetUniformfv(p, l2, got);
    CHECK(got[0] == 0.5f && got[2] == 0.125f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(p);
}

GPU_TEST(spec_core_programs, resource_name_truncates_and_checks_its_arguments)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform vec4 a_long_name;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = a_long_name; }\n";
    char log[512] = "", name[32];
    GLuint p = mgl_build_program(VS_STRIP, fs, log, sizeof log);
    GLuint idx;
    GLint n = 0;
    GLsizei len = -1;

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    idx = glGetProgramResourceIndex(p, GL_UNIFORM, "a_long_name");
    glGetProgramResourceName(p, GL_UNIFORM, idx, 5, &len, name);
    CHECK_STR_EQ(name, "a_lo");
    CHECK_EQ_INT(len, 4);

    memset(name, 'x', sizeof name);
    glGetProgramResourceName(p, GL_UNIFORM, idx, 0, &len, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(name[0] == 'x', "bufSize 0 wrote into the name");

    glGetProgramResourceName(p, GL_UNIFORM, idx, -1, &len, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glGetProgramInterfaceiv(p, GL_UNIFORM, GL_ACTIVE_RESOURCES, &n);
    glGetProgramResourceName(p, GL_UNIFORM, (GLuint)n, sizeof name, &len, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetProgramResourceName(p, GL_ATOMIC_COUNTER_BUFFER, 0, sizeof name, &len, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glDeleteProgram(p);
}

GPU_TEST(spec_core_programs, resourceiv_writes_at_most_count_values_and_checks_props)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform vec4 u;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = u; }\n";
    char log[512] = "";
    GLuint p = mgl_build_program(VS_STRIP, fs, log, sizeof log);
    const GLenum props[3] = { GL_TYPE, GL_ARRAY_SIZE, GL_NAME_LENGTH };
    const GLenum binding = GL_BUFFER_BINDING, bogus = GL_TEXTURE_2D;
    GLint vals[3] = { -7, -7, -7 };
    GLsizei len = -1;
    GLuint idx;

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    idx = glGetProgramResourceIndex(p, GL_UNIFORM, "u");
    glGetProgramResourceiv(p, GL_UNIFORM, idx, 3, props, 2, &len, vals);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(len, 2);
    CHECK_EQ_INT(vals[0], GL_FLOAT_VEC4);
    CHECK_EQ_INT(vals[1], 1);
    CHECK_EQ_INT(vals[2], -7);

    glGetProgramResourceiv(p, GL_UNIFORM, idx, 0, props, 3, &len, vals);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetProgramResourceiv(p, GL_UNIFORM, idx, 1, props, -1, &len, vals);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetProgramResourceiv(p, GL_UNIFORM, idx, 1, &binding, 1, &len, vals);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetProgramResourceiv(p, GL_UNIFORM, idx, 1, &bogus, 1, &len, vals);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glDeleteProgram(p);
}

// GL 4.6 core 7.3.1: a uniform outside any block has no buffer layout.
GPU_TEST(spec_core_programs, a_default_block_uniform_reports_no_buffer_layout)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform mat4 m;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = m[2]; }\n";
    static const GLenum props[5] = { GL_BLOCK_INDEX, GL_ARRAY_STRIDE, GL_MATRIX_STRIDE,
                                     GL_IS_ROW_MAJOR, GL_ATOMIC_COUNTER_BUFFER_INDEX };
    char log[512] = "";
    GLuint p = mgl_build_program(VS_STRIP, fs, log, sizeof log);
    GLint v[5] = { 0 };

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    glGetProgramResourceiv(p, GL_UNIFORM, glGetProgramResourceIndex(p, GL_UNIFORM, "m"),
                           5, props, 5, NULL, v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(v[0], -1);
    CHECK_EQ_INT(v[1], -1);
    CHECK_EQ_INT(v[2], -1);
    CHECK_EQ_INT(v[3], 0);
    CHECK_EQ_INT(v[4], -1);

    glDeleteProgram(p);
}

// GL 4.6 core 7.3.1 and 7.6.2.2: a row_major matrix is stored row by row
// with a vec4-aligned row stride.
GPU_TEST(spec_core_programs, a_row_major_block_matrix_is_read_row_by_row)
{
    static const char *cs =
        "#version 460 core\n"
        "layout(local_size_x = 1) in;\n"
        "layout(std140, binding = 0) uniform M { layout(row_major) mat2x3 m; mat2x3 c; };\n"
        "layout(std430, binding = 1) buffer O { vec4 o; };\n"
        "void main() { o = vec4(m[1], m[0].y + c[1].z); }\n";
    char log[1024] = "";
    GLuint p = mgl_build_compute_program(cs, log, sizeof log);
    GLuint buf[2];
    GLfloat ubo[20] = { 0 }, out[4] = { 0 };

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    CHECK_EQ_INT(prop(p, GL_UNIFORM, "m", GL_IS_ROW_MAJOR), 1);
    CHECK_EQ_INT(prop(p, GL_UNIFORM, "c", GL_IS_ROW_MAJOR), 0);
    CHECK_EQ_INT(prop(p, GL_UNIFORM, "m", GL_MATRIX_STRIDE), 16);
    CHECK_EQ_INT(prop(p, GL_UNIFORM, "c", GL_OFFSET), 48);

    // rows (1,2) (3,4) (5,6), so m[0] = (1,3,5) and m[1] = (2,4,6)
    ubo[0] = 1; ubo[1] = 2;
    ubo[4] = 3; ubo[5] = 4;
    ubo[8] = 5; ubo[9] = 6;

    glGenBuffers(2, buf);
    glBindBuffer(GL_UNIFORM_BUFFER, buf[0]);
    glBufferData(GL_UNIFORM_BUFFER, sizeof ubo, ubo, GL_STATIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buf[1]);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof out, out, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, buf[0]);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, buf[1]);

    glUseProgram(p);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof out, out);
    CHECK_MSG(out[0] == 2 && out[1] == 4 && out[2] == 6 && out[3] == 3,
              "read %g %g %g %g, want 2 4 6 3", out[0], out[1], out[2], out[3]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glDeleteBuffers(2, buf);
    glDeleteProgram(p);
}

// GL 4.6 core 7.3.1: component layouts, and active built-in inputs without a
// location. Two inputs share location 1 by component.
GPU_TEST(spec_core_programs, inputs_report_their_component_and_share_a_location)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(location = 1) in vec2 xy;\n"
        "layout(location = 1, component = 2) in vec2 zw;\n"
        "out vec4 v;\n"
        "void main() {\n"
        "    const vec2 p[4] = vec2[4](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1));\n"
        "    gl_Position = vec4(p[gl_VertexID], 0.0, 1.0);\n"
        "    v = vec4(xy, zw);\n"
        "}\n";
    static const char *fs =
        "#version 460 core\nin vec4 v;\nlayout(location = 0) out vec4 o;\nvoid main() { o = v; }\n";
    char log[1024] = "";
    GLuint p = mgl_build_program(vs, fs, log, sizeof log);
    unsigned char c[4];

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    CHECK_EQ_INT(prop(p, GL_PROGRAM_INPUT, "zw", GL_LOCATION), 1);
    CHECK_EQ_INT(prop(p, GL_PROGRAM_INPUT, "zw", GL_LOCATION_COMPONENT), 2);
    CHECK_EQ_INT(prop(p, GL_PROGRAM_INPUT, "xy", GL_LOCATION_COMPONENT), 0);
    CHECK_EQ_INT(prop(p, GL_PROGRAM_INPUT, "gl_VertexID", GL_LOCATION), -1);
    CHECK_EQ_INT(prop(p, GL_PROGRAM_OUTPUT, "o", GL_LOCATION_COMPONENT), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glVertexAttrib4f(1, 0.25f, 0.5f, 0.75f, 1.0f);
    glUseProgram(p);
    drawCentre(c);
    CHECK_PX(c, 64, 128, 191, 255);

    glUseProgram(0);
    glVertexAttrib4f(1, 0.0f, 0.0f, 0.0f, 1.0f);
    glDeleteProgram(p);
}

GPU_TEST(spec_core_programs, fragment_outputs_report_their_colour_index)
{
    static const char *fs =
        "#version 460 core\n"
        "layout(location = 0, index = 0) out vec4 c0;\n"
        "layout(location = 0, index = 1) out vec4 c1;\n"
        "void main() { c0 = vec4(1.0); c1 = vec4(0.5); }\n";
    char log[1024] = "";
    GLuint p = mgl_build_program(VS_STRIP, fs, log, sizeof log);

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    CHECK_EQ_INT(prop(p, GL_PROGRAM_OUTPUT, "c1", GL_LOCATION), 0);
    CHECK_EQ_INT(prop(p, GL_PROGRAM_OUTPUT, "c1", GL_LOCATION_INDEX), 1);
    CHECK_EQ_INT(prop(p, GL_PROGRAM_OUTPUT, "c0", GL_LOCATION_INDEX), 0);
    CHECK_EQ_INT(glGetProgramResourceLocationIndex(p, GL_PROGRAM_OUTPUT, "c1"), 1);
    CHECK_EQ_INT(glGetFragDataIndex(p, "c1"), 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(p);
}

// GL 4.6 core 7.3.1: patch inputs are flagged, and a non-vertex input with
// no location qualifier has location -1.
GPU_TEST(spec_core_programs, tess_eval_patch_inputs_are_flagged_per_patch)
{
    static const char *tes =
        "#version 460 core\n"
        "layout(triangles) in;\n"
        "patch in vec4 pp;\n"
        "layout(location = 0) in vec4 pv[];\n"
        "out gl_PerVertex { vec4 gl_Position; };\n"
        "void main() { gl_Position = pp + pv[0]; }\n";
    GLuint p = glCreateShaderProgramv(GL_TESS_EVALUATION_SHADER, 1, &tes);
    char log[1024] = "";

    glGetProgramInfoLog(p, sizeof log, NULL, log);
    CHECK_MSG(progi(p, GL_LINK_STATUS) == GL_TRUE, "link: %s", log);

    CHECK_EQ_INT(prop(p, GL_PROGRAM_INPUT, "pp", GL_IS_PER_PATCH), 1);
    CHECK_EQ_INT(prop(p, GL_PROGRAM_INPUT, "pv", GL_IS_PER_PATCH), 0);
    CHECK_EQ_INT(prop(p, GL_PROGRAM_INPUT, "pp", GL_LOCATION), -1);
    CHECK_EQ_INT(prop(p, GL_PROGRAM_INPUT, "pv", GL_LOCATION), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(p);
}

/* ---------- 7.4 program pipeline objects ---------- */

// GL 4.6 core 7.4: a generated name becomes an object when first bound or
// used; created names are objects at once.
GPU_TEST(spec_core_programs, a_generated_pipeline_name_is_an_object_only_after_first_use)
{
    GLuint fs = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, &FS_GREEN);
    GLuint gen[2] = { 0, 0 }, made = 0;

    glGenProgramPipelines(2, gen);
    glCreateProgramPipelines(1, &made);
    CHECK_EQ_INT(glIsProgramPipeline(gen[0]), GL_FALSE);
    CHECK_EQ_INT(glIsProgramPipeline(made), GL_TRUE);

    glUseProgramStages(gen[0], GL_FRAGMENT_SHADER_BIT, fs);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(glIsProgramPipeline(gen[0]), GL_TRUE);
    CHECK_EQ_INT(pipelinei(gen[0], GL_FRAGMENT_SHADER), (GLint)fs);

    // a name never generated, or deleted, cannot be bound
    glBindProgramPipeline(made + gen[1] + 1000);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glDeleteProgramPipelines(1, &gen[1]);
    glBindProgramPipeline(gen[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glBindProgramPipeline(0);
    glDeleteProgramPipelines(1, &gen[0]);
    glDeleteProgramPipelines(1, &made);
    glDeleteProgram(fs);
}

GPU_TEST(spec_core_programs, deleting_the_bound_pipeline_unbinds_it)
{
    GLuint pp = 0, unused[2] = { 0, 0 };
    GLint v = NOT_FOUND;

    glGenProgramPipelines(1, &pp);
    glBindProgramPipeline(pp);
    glGetIntegerv(GL_PROGRAM_PIPELINE_BINDING, &v);
    CHECK_EQ_INT(v, (GLint)pp);

    glDeleteProgramPipelines(1, &pp);
    glGetIntegerv(GL_PROGRAM_PIPELINE_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // zero and unused names are ignored
    unused[1] = pp + 777;
    glDeleteProgramPipelines(2, unused);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGenProgramPipelines(-1, unused);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glCreateProgramPipelines(-1, unused);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glDeleteProgramPipelines(-1, unused);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

GPU_TEST(spec_core_programs, use_program_stages_checks_its_bits_and_program)
{
    GLuint sep = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, &FS_GREEN);
    GLuint sh = compileShader(GL_FRAGMENT_SHADER, FS_RED);
    GLuint whole = linkWith(sh, 0, 0);
    GLuint unlinked = glCreateProgram();
    GLuint pp = 0;

    glCreateProgramPipelines(1, &pp);
    glUseProgramStages(pp, GL_FRAGMENT_SHADER_BIT, sep);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgramStages(pp, 0x10000, sep);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glUseProgramStages(pp, GL_FRAGMENT_SHADER_BIT, whole);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glProgramParameteri(unlinked, GL_PROGRAM_SEPARABLE, GL_TRUE);
    glUseProgramStages(pp, GL_FRAGMENT_SHADER_BIT, unlinked);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glUseProgramStages(pp, GL_FRAGMENT_SHADER_BIT, sh);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(pipelinei(pp, GL_FRAGMENT_SHADER), (GLint)sep);

    // program 0 empties the stage
    glUseProgramStages(pp, GL_ALL_SHADER_BITS, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(pipelinei(pp, GL_FRAGMENT_SHADER), 0);

    glDeleteProgramPipelines(1, &pp);
    glDeleteProgram(sep);
    glDeleteProgram(whole);
    glDeleteProgram(unlinked);
    glDeleteShader(sh);
}

// GL 4.6 core 7.4 and 7.6.1: with no UseProgram, glUniform writes to the
// pipeline's active program.
GPU_TEST(spec_core_programs, active_shader_program_receives_uniform_writes)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform vec4 col;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = col; }\n";
    GLuint vp = glCreateShaderProgramv(GL_VERTEX_SHADER, 1, &VS_STRIP_SEP);
    GLuint fp = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, &fs);
    GLuint unlinked = glCreateProgram(), pp = 0;
    GLint loc = glGetUniformLocation(fp, "col");
    unsigned char c[4];

    CHECK(progi(vp, GL_LINK_STATUS) == GL_TRUE && progi(fp, GL_LINK_STATUS) == GL_TRUE);
    CHECK(loc >= 0);

    glGenProgramPipelines(1, &pp);
    glUseProgramStages(pp, GL_VERTEX_SHADER_BIT, vp);
    glUseProgramStages(pp, GL_FRAGMENT_SHADER_BIT, fp);
    glBindProgramPipeline(pp);
    glActiveShaderProgram(pp, fp);
    CHECK_EQ_INT(pipelinei(pp, GL_ACTIVE_PROGRAM), (GLint)fp);

    glUniform4f(loc, 0.0f, 1.0f, 1.0f, 1.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    drawCentre(c);
    CHECK_PX(c, 0, 255, 255, 255);

    glActiveShaderProgram(pp, unlinked);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(pipelinei(pp, GL_ACTIVE_PROGRAM), (GLint)fp);

    // no active program left to write to
    glActiveShaderProgram(pp, 0);
    glUniform4f(loc, 1.0f, 0.0f, 0.0f, 1.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glBindProgramPipeline(0);
    glDeleteProgramPipelines(1, &pp);
    glDeleteProgram(vp);
    glDeleteProgram(fp);
    glDeleteProgram(unlinked);
}

GPU_TEST(spec_core_programs, use_program_overrides_the_bound_pipeline)
{
    GLuint vp = glCreateShaderProgramv(GL_VERTEX_SHADER, 1, &VS_STRIP_SEP);
    GLuint fp = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, &FS_GREEN);
    char log[512] = "";
    GLuint red = mgl_build_program(VS_STRIP, FS_RED, log, sizeof log);
    GLuint pp = 0;
    unsigned char c[4];

    CHECK_MSG(red != 0, "link: %s", log);
    glGenProgramPipelines(1, &pp);
    glUseProgramStages(pp, GL_VERTEX_SHADER_BIT, vp);
    glUseProgramStages(pp, GL_FRAGMENT_SHADER_BIT, fp);
    glBindProgramPipeline(pp);

    drawCentre(c);
    CHECK_PX(c, 0, 255, 0, 255);
    glUseProgram(red);
    drawCentre(c);
    CHECK_PX(c, 255, 0, 0, 255);
    glUseProgram(0);
    drawCentre(c);
    CHECK_PX(c, 0, 255, 0, 255);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindProgramPipeline(0);
    glDeleteProgramPipelines(1, &pp);
    glDeleteProgram(vp);
    glDeleteProgram(fp);
    glDeleteProgram(red);
}

// GL 4.6 core 7.4.1: between programs, location decides the match (names
// may differ), and a wider vector output feeds a narrower input.
GPU_TEST(spec_core_programs, separate_programs_match_by_location_and_a_wider_output_feeds_a_narrower_input)
{
    static const char *vs =
        "#version 460 core\n"
        "out gl_PerVertex { vec4 gl_Position; };\n"
        "layout(location = 2) out vec4 sent;\n"
        "void main() {\n"
        "    const vec2 p[4] = vec2[4](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1));\n"
        "    gl_Position = vec4(p[gl_VertexID], 0.0, 1.0);\n"
        "    sent = vec4(0.25, 0.75, 0.5, 0.5);\n"
        "}\n";
    static const char *fs =
        "#version 460 core\n"
        "layout(location = 2) in vec2 got;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = vec4(got, 0.0, 1.0); }\n";
    GLuint vp = glCreateShaderProgramv(GL_VERTEX_SHADER, 1, &vs);
    GLuint fp = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, &fs);
    GLuint pp = 0;
    unsigned char c[4];

    CHECK(progi(vp, GL_LINK_STATUS) == GL_TRUE && progi(fp, GL_LINK_STATUS) == GL_TRUE);

    glGenProgramPipelines(1, &pp);
    glUseProgramStages(pp, GL_VERTEX_SHADER_BIT, vp);
    glUseProgramStages(pp, GL_FRAGMENT_SHADER_BIT, fp);
    glBindProgramPipeline(pp);
    drawCentre(c);
    CHECK_PX(c, 64, 191, 0, 255);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindProgramPipeline(0);
    glDeleteProgramPipelines(1, &pp);
    glDeleteProgram(vp);
    glDeleteProgram(fp);
}

// GL 4.6 core 7.4.1: inside one program a read input needs an output of the
// same name and type.
GPU_TEST(spec_core_programs, an_input_without_a_matching_output_fails_the_link)
{
    static const char *vs_vec3 =
        "#version 460 core\n"
        "out vec3 v;\n"
        "void main() { v = vec3(1.0); gl_Position = vec4(0.0); }\n";
    static const char *fs_missing =
        "#version 460 core\n"
        "in vec4 nowhere;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = nowhere; }\n";
    static const char *fs_vec4 =
        "#version 460 core\n"
        "in vec4 v;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = v; }\n";
    GLuint vs = compileShader(GL_VERTEX_SHADER, vs_vec3);
    GLuint f1 = compileShader(GL_FRAGMENT_SHADER, fs_missing);
    GLuint f2 = compileShader(GL_FRAGMENT_SHADER, fs_vec4);
    GLuint p1 = linkWith(vs, f1, 0), p2 = linkWith(vs, f2, 0);

    CHECK_MSG(progi(p1, GL_LINK_STATUS) == GL_FALSE, "an input with no output linked");
    CHECK_MSG(progi(p2, GL_LINK_STATUS) == GL_FALSE, "a vec3 output fed a vec4 input");

    glDeleteProgram(p1);
    glDeleteProgram(p2);
    glDeleteShader(vs);
    glDeleteShader(f1);
    glDeleteShader(f2);
    mgl_drain_errors();
}

/* ---------- 7.6 uniform variables and blocks ---------- */

GPU_TEST(spec_core_programs, uniform_vector_limits_are_a_quarter_of_the_component_limits)
{
    GLint vec = 0, comp = 0;

    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_VECTORS, &vec);
    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_COMPONENTS, &comp);
    CHECK_EQ_INT(vec, comp / 4);
    glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_VECTORS, &vec);
    glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, &comp);
    CHECK_EQ_INT(vec, comp / 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 7.6.1: values past the last active element are dropped
// without an error.
GPU_TEST(spec_core_programs, writes_past_the_end_of_a_uniform_array_are_dropped)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform vec4 arr[2];\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = arr[0] + arr[1]; }\n";
    static const GLfloat three[12] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
    static const GLfloat first[4] = { -1, -1, -1, -1 };
    char log[512] = "";
    GLuint p = mgl_build_program(VS_STRIP, fs, log, sizeof log);
    GLint l0, l1;
    GLfloat got[4] = { 0 };

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    l0 = glGetUniformLocation(p, "arr[0]");
    l1 = glGetUniformLocation(p, "arr[1]");
    glUseProgram(p);
    glUniform4fv(l0, 1, first);
    glUniform4fv(l1, 3, three);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetUniformfv(p, l1, got);
    CHECK(got[0] == 1 && got[3] == 4);
    glGetUniformfv(p, l0, got);
    CHECK(got[0] == -1 && got[3] == -1);

    glUseProgram(0);
    glDeleteProgram(p);
}

GPU_TEST(spec_core_programs, a_block_declared_differently_in_two_stages_fails_the_link)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(std140) uniform Shared { vec4 a; };\n"
        "void main() { gl_Position = a; }\n";
    static const char *fs =
        "#version 460 core\n"
        "layout(std140) uniform Shared { vec4 a; float b; };\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = a * b; }\n";
    GLuint v = compileShader(GL_VERTEX_SHADER, vs), f = compileShader(GL_FRAGMENT_SHADER, fs);
    GLuint p = linkWith(v, f, 0);

    CHECK_EQ_INT(shaderi(v, GL_COMPILE_STATUS), GL_TRUE);
    CHECK_EQ_INT(shaderi(f, GL_COMPILE_STATUS), GL_TRUE);
    CHECK_MSG(progi(p, GL_LINK_STATUS) == GL_FALSE, "two different blocks named Shared linked");

    glDeleteProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    mgl_drain_errors();
}

// GL 4.6 core 7.6.3 and 7.8: a relink puts block bindings back to the layout
// binding, or zero without one.
GPU_TEST(spec_core_programs, a_relink_resets_block_bindings_to_the_layout_value)
{
    static const char *cs =
        "#version 460 core\n"
        "layout(local_size_x = 1) in;\n"
        "layout(std140, binding = 3) uniform U { vec4 u; };\n"
        "layout(std430) buffer S { vec4 s; };\n"
        "void main() { s = u; }\n";
    GLuint sh = compileShader(GL_COMPUTE_SHADER, cs);
    GLuint p = linkWith(sh, 0, 0);
    GLuint ui, si;

    CHECK_EQ_INT(progi(p, GL_LINK_STATUS), GL_TRUE);
    ui = glGetProgramResourceIndex(p, GL_UNIFORM_BLOCK, "U");
    si = glGetProgramResourceIndex(p, GL_SHADER_STORAGE_BLOCK, "S");
    CHECK_EQ_INT(prop(p, GL_UNIFORM_BLOCK, "U", GL_BUFFER_BINDING), 3);
    CHECK_EQ_INT(prop(p, GL_SHADER_STORAGE_BLOCK, "S", GL_BUFFER_BINDING), 0);

    glUniformBlockBinding(p, ui, 5);
    glShaderStorageBlockBinding(p, si, 6);
    CHECK_EQ_INT(prop(p, GL_UNIFORM_BLOCK, "U", GL_BUFFER_BINDING), 5);
    CHECK_EQ_INT(prop(p, GL_SHADER_STORAGE_BLOCK, "S", GL_BUFFER_BINDING), 6);

    glLinkProgram(p);
    CHECK_EQ_INT(prop(p, GL_UNIFORM_BLOCK, "U", GL_BUFFER_BINDING), 3);
    CHECK_EQ_INT(prop(p, GL_SHADER_STORAGE_BLOCK, "S", GL_BUFFER_BINDING), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(p);
    glDeleteShader(sh);
}

/* ---------- 7.11 samplers ---------- */

// GL 4.6 core 7.11: two sampler types on one texture unit make the draw an
// INVALID_OPERATION.
GPU_TEST(spec_core_programs, two_sampler_types_on_one_unit_fail_the_draw)
{
    static const char *fs =
        "#version 460 core\n"
        "uniform sampler2D a;\n"
        "uniform sampler3D b;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() { o = texture(a, vec2(0.5)) + texture(b, vec3(0.5)); }\n";
    char log[512] = "";
    GLuint p = mgl_build_program(VS_STRIP, fs, log, sizeof log), vao = 0;

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "a"), 0);
    glUniform1i(glGetUniformLocation(p, "b"), 0);
    mgl_drain_errors();
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glUniform1i(glGetUniformLocation(p, "b"), 1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(p);
}

/* ---------- 7.13 shader memory access ---------- */

GPU_TEST(spec_core_programs, memory_barrier_by_region_refuses_bits_outside_its_list)
{
    glMemoryBarrierByRegion(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glMemoryBarrierByRegion(GL_COMMAND_BARRIER_BIT | GL_UNIFORM_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glMemoryBarrierByRegion(GL_BUFFER_UPDATE_BARRIER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

/* ---------- 7.14 queries ---------- */

GPU_TEST(spec_core_programs, new_objects_start_with_the_listed_state)
{
    GLuint sh = glCreateShader(GL_GEOMETRY_SHADER), p = glCreateProgram();
    char log[8] = "xxxxxxx";
    GLsizei len = -1;
    GLint v = 0;

    CHECK_EQ_INT(shaderi(sh, GL_SHADER_TYPE), GL_GEOMETRY_SHADER);
    CHECK_EQ_INT(shaderi(sh, GL_DELETE_STATUS), GL_FALSE);
    CHECK_EQ_INT(shaderi(sh, GL_COMPILE_STATUS), GL_FALSE);
    CHECK_EQ_INT(shaderi(sh, GL_SPIR_V_BINARY), GL_FALSE);
    CHECK_EQ_INT(shaderi(sh, GL_INFO_LOG_LENGTH), 0);
    CHECK_EQ_INT(shaderi(sh, GL_SHADER_SOURCE_LENGTH), 0);
    glGetShaderInfoLog(sh, sizeof log, &len, log);
    CHECK_EQ_INT(len, 0);
    CHECK_STR_EQ(log, "");

    CHECK_EQ_INT(progi(p, GL_DELETE_STATUS), GL_FALSE);
    CHECK_EQ_INT(progi(p, GL_LINK_STATUS), GL_FALSE);
    CHECK_EQ_INT(progi(p, GL_VALIDATE_STATUS), GL_FALSE);
    CHECK_EQ_INT(progi(p, GL_INFO_LOG_LENGTH), 0);
    CHECK_EQ_INT(progi(p, GL_ATTACHED_SHADERS), 0);
    CHECK_EQ_INT(progi(p, GL_PROGRAM_SEPARABLE), GL_FALSE);
    CHECK_EQ_INT(progi(p, GL_PROGRAM_BINARY_RETRIEVABLE_HINT), GL_FALSE);
    CHECK_EQ_INT(progi(p, GL_TRANSFORM_FEEDBACK_BUFFER_MODE), GL_INTERLEAVED_ATTRIBS);
    CHECK_EQ_INT(progi(p, GL_TRANSFORM_FEEDBACK_VARYINGS), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetShaderiv(sh, GL_LINK_STATUS, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glDeleteShader(sh);
    glDeleteProgram(p);
}

GPU_TEST(spec_core_programs, source_and_log_queries_follow_the_buffer_size)
{
    static const char *src = "abcdefgh";
    GLuint sh = glCreateShader(GL_VERTEX_SHADER), p = glCreateProgram(), pp = 0;
    char buf[16];
    GLsizei len = -1;

    glShaderSource(sh, 1, &src, NULL);
    CHECK_EQ_INT(shaderi(sh, GL_SHADER_SOURCE_LENGTH), 9);
    glGetShaderSource(sh, 4, &len, buf);
    CHECK_STR_EQ(buf, "abc");
    CHECK_EQ_INT(len, 3);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetShaderSource(sh, -1, &len, buf);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetShaderInfoLog(sh, -1, &len, buf);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetProgramInfoLog(p, -1, &len, buf);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glCreateProgramPipelines(1, &pp);
    glGetProgramPipelineInfoLog(pp, -1, &len, buf);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    // a failed link log, cut to fit
    glLinkProgram(p);
    if (progi(p, GL_INFO_LOG_LENGTH) > 4)
    {
        glGetProgramInfoLog(p, 4, &len, buf);
        CHECK_EQ_INT(len, 3);
        CHECK_EQ_INT((int)strlen(buf), 3);
    }

    glDeleteProgramPipelines(1, &pp);
    glDeleteShader(sh);
    glDeleteProgram(p);
}

GPU_TEST(spec_core_programs, get_attached_shaders_stops_at_max_count)
{
    GLuint a = glCreateShader(GL_VERTEX_SHADER), b = glCreateShader(GL_FRAGMENT_SHADER);
    GLuint p = glCreateProgram(), got[2] = { 0, 0 };
    GLsizei n = -1;

    glAttachShader(p, a);
    glAttachShader(p, b);
    CHECK_EQ_INT(progi(p, GL_ATTACHED_SHADERS), 2);

    glGetAttachedShaders(p, 1, &n, got);
    CHECK_EQ_INT(n, 1);
    CHECK(got[0] == a || got[0] == b);
    CHECK_EQ_UINT(got[1], 0);

    glGetAttachedShaders(p, 2, &n, got);
    CHECK_EQ_INT(n, 2);
    CHECK((got[0] == a && got[1] == b) || (got[0] == b && got[1] == a));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetAttachedShaders(p, -1, &n, got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteProgram(p);
    glDeleteShader(a);
    glDeleteShader(b);
}

// GL 4.6 core 7.14: tessellation queries need those stages; stage queries
// on a stage the program lacks read as an empty stage.
GPU_TEST(spec_core_programs, stage_queries_on_a_missing_stage)
{
    char log[512] = "";
    GLuint p = mgl_build_program(VS_STRIP, FS_GREEN, log, sizeof log);
    GLint v = NOT_FOUND;

    CHECK_MSG(p != 0, "link: %s", log);
    if (!p) return;

    glGetProgramiv(p, GL_TESS_CONTROL_OUTPUT_VERTICES, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetProgramiv(p, GL_TESS_GEN_MODE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetProgramiv(p, GL_TESS_GEN_POINT_MODE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    v = NOT_FOUND;
    glGetProgramStageiv(p, GL_GEOMETRY_SHADER, GL_ACTIVE_SUBROUTINE_UNIFORMS, &v);
    CHECK_EQ_INT(v, 0);
    v = NOT_FOUND;
    glGetProgramStageiv(p, GL_TESS_CONTROL_SHADER, GL_ACTIVE_SUBROUTINE_MAX_LENGTH, &v);
    CHECK_EQ_INT(v, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetProgramStageiv(p, GL_TEXTURE_2D, GL_ACTIVE_SUBROUTINES, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glDeleteProgram(p);
}
