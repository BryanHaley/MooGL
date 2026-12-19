#include <stdio.h>
/*
 * test_program_introspect.c
 * MGL
 *
 * Attribute/frag-data binding, program introspection, pipeline stages.
 */

#include "mgl_test.h"
#include "harness.h"
#include <string.h>

static const char *VS_POS =
    "#version 460 core\n"
    "layout(location = 2) in vec4 mgl_pos;\n"
    "void main() { gl_Position = mgl_pos; }\n";

static const char *FS_BLUE =
    "#version 460 core\n"
    "layout(location = 1) out vec4 mgl_frag;\n"
    "void main() { mgl_frag = vec4(0.0, 0.0, 1.0, 1.0); }\n";

static const char *VS_EMPTY =
    "#version 460 core\n"
    "void main() { gl_Position = vec4(0.0); }\n";

static const char *FS_EMPTY =
    "#version 460 core\n"
    "void main() { }\n";

/* ---------- attribute binding and query ---------- */

GPU_TEST(prog_introspect, attrib_binding_and_query)
{
    char err[1024] = { 0 };
    GLuint p = mgl_build_program(VS_POS, FS_BLUE, err, sizeof err);
    GLint loc = -2;
    GLint size = -2;
    GLenum type = 0;
    char name[64] = { 0 };
    GLsizei len = 0;

    CHECK_MSG(p != 0, "link failed: %s", err);
    if (!p) return;

    /* glGetAttribLocation — implemented, searches SPIR-V inputs */
    loc = glGetAttribLocation(p, "mgl_pos");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(loc, 2);

    /* unknown name returns -1 with no error */
    loc = glGetAttribLocation(p, "nope");
    CHECK_EQ_INT(loc, -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    /* glBindAttribLocation — spec: INVALID_VALUE if index >= MAX_VERTEX_ATTRIBS */
    GLint max_attribs = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &max_attribs);
    glBindAttribLocation(p, (GLuint)max_attribs, "mgl_pos");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* spec: INVALID_OPERATION if name starts with "gl_" */
    glBindAttribLocation(p, 0, "gl_Vertex");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    /* spec: INVALID_VALUE for a non-program name */
    glBindAttribLocation(999123, 0, "mgl_pos");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* spec: valid call should succeed (MGL sets INVALID_OPERATION — bug) */
    glBindAttribLocation(p, 0, "mgl_pos");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    /* glGetActiveAttrib — spec: returns name, size and type */
    glGetActiveAttrib(p, 0, sizeof name, &len, &size, &type, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_STR_EQ(name, "mgl_pos");
    CHECK_EQ_INT(size, 1);
    CHECK_EQ_UINT(type, GL_FLOAT_VEC4);

    /* index past the end */
    glGetActiveAttrib(p, 999, sizeof name, &len, &size, &type, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* invalid program */
    glGetActiveAttrib(999123, 0, sizeof name, &len, &size, &type, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteProgram(p);
}

/* ---------- fragment data location binding ---------- */

GPU_TEST(prog_introspect, frag_data_binding)
{
    char err[1024] = { 0 };
    GLuint p = mgl_build_program(VS_EMPTY, FS_BLUE, err, sizeof err);
    GLint loc;

    CHECK_MSG(p != 0, "link failed: %s", err);
    if (!p) return;

    /* glGetFragDataLocation returns the output's layout location */
    loc = glGetFragDataLocation(p, "mgl_frag");
    CHECK_EQ_INT(loc, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_EQ_INT(glGetFragDataLocation(p, "nope"), -1);

    /* glBindFragDataLocation — delegates to Indexed with index 0 */
    glBindFragDataLocation(p, 0, "mgl_frag");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    /* glBindFragDataLocationIndexed */
    glBindFragDataLocationIndexed(p, 0, 0, "mgl_frag");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    /* spec: index > 1 is INVALID_VALUE (dual-source blending index) */
    glBindFragDataLocationIndexed(p, 0, 2, "mgl_frag");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* spec: colorNumber >= MAX_COLOR_ATTACHMENTS is INVALID_VALUE */
    GLint max_ca = 0;
    glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &max_ca);
    glBindFragDataLocationIndexed(p, (GLuint)max_ca, 0, "mgl_frag");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* spec: name starting with "gl_" is INVALID_OPERATION */
    glBindFragDataLocationIndexed(p, 0, 0, "gl_FragColor");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    /* invalid program */
    glBindFragDataLocation(999123, 0, "mgl_frag");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* NULL name */
    glBindFragDataLocation(p, 0, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteProgram(p);
}

/* ---------- glCreateShaderProgramv ---------- */

// GL 4.6 7.3.1.1: a bound colour index shows in the output's LOCATION_INDEX
GPU_TEST(prog_introspect, bound_colour_index_is_the_outputs_location_index)
{
    static const char *fs =
        "#version 460 core\n"
        "out vec4 colour;\n"
        "void main() { colour = vec4(1.0); }\n";
    GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER), p = glCreateProgram();
    GLenum prop = GL_LOCATION_INDEX;
    GLint got = -1;

    glShaderSource(v, 1, &VS_EMPTY, NULL);
    glShaderSource(f, 1, &fs, NULL);
    glCompileShader(v);
    glCompileShader(f);
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindFragDataLocationIndexed(p, 0, 1, "colour");
    glLinkProgram(p);

    GLuint idx = glGetProgramResourceIndex(p, GL_PROGRAM_OUTPUT, "colour");
    glGetProgramResourceiv(p, GL_PROGRAM_OUTPUT, idx, 1, &prop, 1, NULL, &got);
    CHECK_EQ_INT(got, 1);
    CHECK_EQ_INT(glGetProgramResourceLocationIndex(p, GL_PROGRAM_OUTPUT, "colour"), 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
}

GPU_TEST(prog_introspect, create_shader_programv)
{
    const char *src = VS_EMPTY;
    GLuint p;
    GLint status = 0;

    p = glCreateShaderProgramv(GL_VERTEX_SHADER, 1, &src);
    CHECK_MSG(p != 0, "CreateShaderProgramv returned 0");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetProgramiv(p, GL_LINK_STATUS, &status);
    CHECK_EQ_INT(status, GL_TRUE);

    /* the internal shader was deleted, so GetAttachedShaders returns 0 */
    {
        GLuint shaders[4] = { 0xAA, 0xBB, 0xCC, 0xDD };
        GLsizei count = -1;

        glGetAttachedShaders(p, 4, &count, shaders);
        CHECK_EQ_INT(count, 0);
    }

    glDeleteProgram(p);

    /* invalid type — the spec says GL_INVALID_ENUM */
    p = glCreateShaderProgramv(0x9999, 1, &src);
    CHECK_EQ_UINT(p, 0u);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
}

/* ---------- program pipelines ---------- */

GPU_TEST(prog_introspect, program_pipelines)
{
    const char *src = VS_EMPTY;
    GLuint pp[2] = { 0, 0 };
    GLuint p;
    GLint v = -1;

    /* glCreateProgramPipelines */
    glCreateProgramPipelines(2, pp);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK(pp[0] != 0 && pp[1] != 0);
    CHECK(pp[0] != pp[1]);

    glBindProgramPipeline(pp[0]);

    /* create a separable single-stage program */
    p = glCreateShaderProgramv(GL_VERTEX_SHADER, 1, &src);
    CHECK(p != 0);

    /* glUseProgramStages */
    glUseProgramStages(pp[0], GL_VERTEX_SHADER_BIT, p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetProgramPipelineiv(pp[0], GL_VERTEX_SHADER, &v);
    CHECK_EQ_INT(v, (GLint)p);

    /* unknown pipeline -> INVALID_OPERATION */
    glUseProgramStages(999123, GL_VERTEX_SHADER_BIT, p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    /* valid pipeline, unknown program -> INVALID_VALUE */
    glUseProgramStages(pp[0], GL_VERTEX_SHADER_BIT, 999123);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* glGetProgramPipelineInfoLog — returns empty string */
    {
        char log[32] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        GLsizei len = 99;

        glGetProgramPipelineInfoLog(pp[0], sizeof log, &len, log);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(len, 0);
        CHECK_STR_EQ(log, "");

        /* no such pipeline — GL 4.6 section 7.14 says INVALID_VALUE */
        glGetProgramPipelineInfoLog(999123, sizeof log, &len, log);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    }

    glBindProgramPipeline(0);
    glDeleteProgramPipelines(2, pp);
    glDeleteProgram(p);
}

/* ---------- get active subroutine name ---------- */

GPU_TEST(prog_introspect, active_subroutine_name)
{
    char err[1024] = { 0 };
    GLuint p = mgl_build_program(VS_EMPTY, FS_EMPTY, err, sizeof err);
    char name[64] = "UNTOUCHED";
    GLsizei len = 99;

    CHECK_MSG(p != 0, "link failed: %s", err);
    if (!p) return;

    /* MGL has no subroutines, so any index should return INVALID_VALUE */
    glGetActiveSubroutineName(p, GL_VERTEX_SHADER, 0, sizeof name, &len, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* invalid program */
    glGetActiveSubroutineName(999123, GL_VERTEX_SHADER, 0, sizeof name, &len, name);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteProgram(p);
}

/* ---------- get active atomic counter buffer, shader storage block ---------- */

GPU_TEST(prog_introspect, storage_and_atomic)
{
    char err[1024] = { 0 };
    GLuint p = mgl_build_program(VS_EMPTY, FS_EMPTY, err, sizeof err);
    GLint params[4] = { 0xAA, 0xBB, 0xCC, 0xDD };

    CHECK_MSG(p != 0, "link failed: %s", err);
    if (!p) return;

    /* glGetActiveAtomicCounterBufferiv — no atomic counters, so INVALID_VALUE */
    glGetActiveAtomicCounterBufferiv(p, 0, GL_ATOMIC_COUNTER_BUFFER_BINDING, params);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* invalid program */
    glGetActiveAtomicCounterBufferiv(999123, 0, GL_ATOMIC_COUNTER_BUFFER_BINDING, params);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* glShaderStorageBlockBinding — no storage buffers, so index 0 is out of range */
    glShaderStorageBlockBinding(p, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* binding >= MAX_BINDABLE_BUFFERS (16) */
    glShaderStorageBlockBinding(p, 0, 999);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* invalid program */
    glShaderStorageBlockBinding(999123, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteProgram(p);
}

/* ---------- program resource location ---------- */

GPU_TEST(prog_introspect, program_resource_location)
{
    char err[1024] = { 0 };
    GLuint p = mgl_build_program(VS_POS, FS_BLUE, err, sizeof err);
    GLint loc;

    CHECK_MSG(p != 0, "link failed: %s", err);
    if (!p) return;

    /* glGetProgramResourceLocation — spec: INVALID_VALUE if program not valid */
    loc = glGetProgramResourceLocation(p, GL_PROGRAM_INPUT, "mgl_pos");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(loc, 2);

    /* unknown name returns -1 */
    loc = glGetProgramResourceLocation(p, GL_PROGRAM_INPUT, "nope");
    CHECK_EQ_INT(loc, -1);

    /* unknown interface -> INVALID_ENUM */
    loc = glGetProgramResourceLocation(p, 0x9999, "mgl_pos");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    /* invalid program -> INVALID_VALUE */
    loc = glGetProgramResourceLocation(999123, GL_PROGRAM_INPUT, "mgl_pos");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    /* glGetProgramResourceLocationIndex — the colour index, 0 with no layout(index) */
    loc = glGetProgramResourceLocationIndex(p, GL_PROGRAM_OUTPUT, "mgl_frag");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(loc, 0);

    /* unknown name */
    loc = glGetProgramResourceLocationIndex(p, GL_PROGRAM_OUTPUT, "nope");
    CHECK_EQ_INT(loc, -1);

    /* invalid program */
    loc = glGetProgramResourceLocationIndex(999123, GL_PROGRAM_OUTPUT, "mgl_frag");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteProgram(p);
}

// A separable program reports the locations its inputs asked for, a
// constant expression included. A vertex input at location "last" came back
// as 1, the first free one.
GPU_TEST(program_introspect, separable_inputs_keep_their_locations)
{
    static const char *vs =
        "#version 460 core\n"
        "layout(location = 0) in vec4 a;\n"
        "const int last = 15;\n"
        "layout(location = last, component = 0) in vec4 b;\n"
        "in vec4 c;\n"
        "out gl_PerVertex { vec4 gl_Position; };\n"
        "void main() { gl_Position = a + b + c; }\n";
    GLuint prog = glCreateShaderProgramv(GL_VERTEX_SHADER, 1, &vs);
    GLint ok = 0, loc = -1;

    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    CHECK(ok);

    loc = glGetProgramResourceLocation(prog, GL_PROGRAM_INPUT, "b");
    CHECK_EQ_INT(loc, 15);
    loc = glGetAttribLocation(prog, "b");
    CHECK_EQ_INT(loc, 15);

    // and through the index the name gives
    {
        GLuint index = glGetProgramResourceIndex(prog, GL_PROGRAM_INPUT, "b");

        glGetProgramResourceiv(prog, GL_PROGRAM_INPUT, index, 1, (GLenum[]){ GL_LOCATION }, 1, NULL, &loc);
        CHECK_EQ_INT(loc, 15);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(prog);

    // integer inputs whose locations come from uint constants
    {
        static const char *vs2 =
            "#version 460 core\n"
            "const uint vertex_index_location = 2;\n"
            "const uint instance_index_location = 5;\n"
            "layout (location = vertex_index_location) in uint vertex_index;\n"
            "layout (location = instance_index_location) in uint instance_index;\n"
            "out gl_PerVertex { vec4 gl_Position; };\n"
            "void main() { gl_Position = vec4(float(vertex_index + instance_index)); }\n";

        prog = glCreateShaderProgramv(GL_VERTEX_SHADER, 1, &vs2);
        CHECK_EQ_INT(glGetProgramResourceLocation(prog, GL_PROGRAM_INPUT, "vertex_index"), 2);
        CHECK_EQ_INT(glGetProgramResourceLocation(prog, GL_PROGRAM_INPUT, "instance_index"), 5);
        glDeleteProgram(prog);
    }
}

// An element of a fragment output array has the array's index. Asking for
// "a[0]" read -1.
GPU_TEST(program_introspect, an_output_element_has_its_array_index)
{
    static const char *VS = "#version 460\nvoid main() { gl_Position = vec4(0); }\n";
    static const char *FS = "#version 460\nlayout(location = 0) out vec4 a[2];\nvoid main() { a[0] = vec4(1); a[1] = vec4(0); }\n";
    char log[4096] = { 0 };
    GLuint prog = mgl_build_program(VS, FS, log, sizeof log);

    CHECK_MSG(prog != 0, "link: %s", log);
    if (!prog) return;

    CHECK_EQ_INT(glGetProgramResourceLocationIndex(prog, GL_PROGRAM_OUTPUT, "a[0]"), 0);
    CHECK_EQ_INT(glGetProgramResourceLocationIndex(prog, GL_PROGRAM_OUTPUT, "a[1]"), 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteProgram(prog);
}

static GLuint compile(GLenum type, const char *src)
{
    GLuint sh = glCreateShader(type);

    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    return sh;
}

// Shaders linked again with new partners. Linking wrote each program's
// uniform locations into the shaders it used, and the crossed link failed with
// "Uniform location overlaps across stages".
GPU_TEST(program_introspect, shaders_link_again_with_new_partners)
{
#define COMMON "#version 330 core\nuniform mat4 mvp;\nuniform vec4 tint;\n"
    static const char *vs1 = COMMON
        "in vec4 pos;\n"
        "out vec4 color;\n"
        "void main() { gl_Position = mvp * pos; color = tint; }\n";
    static const char *vs2 = COMMON
        "uniform vec4 wind;\n"
        "in vec4 pos;\n"
        "out vec4 color;\n"
        "void main() { gl_Position = mvp * (pos + wind); color = tint; }\n";
    static const char *fs1 = COMMON
        "uniform float alpha_ref;\n"
        "uniform vec4 fog;\n"
        "in vec4 color;\n"
        "out vec4 o;\n"
        "void main() { if (color.a < alpha_ref) discard; o = color * tint + fog; }\n";
    static const char *fs2 = COMMON
        "uniform float fade;\n"
        "in vec4 color;\n"
        "out vec4 o;\n"
        "void main() { o = color * tint * fade; }\n";
#undef COMMON
    GLuint v1 = compile(GL_VERTEX_SHADER, vs1), v2 = compile(GL_VERTEX_SHADER, vs2);
    GLuint f1 = compile(GL_FRAGMENT_SHADER, fs1), f2 = compile(GL_FRAGMENT_SHADER, fs2);
    GLuint pairs[4][2] = { { v1, f1 }, { v2, f2 }, { v1, f2 }, { v2, f1 } };
    GLuint progs[4];

    for (int i = 0; i < 4; i++)
    {
        GLint ok = 0;

        progs[i] = glCreateProgram();
        glAttachShader(progs[i], pairs[i][0]);
        glAttachShader(progs[i], pairs[i][1]);
        glLinkProgram(progs[i]);
        glGetProgramiv(progs[i], GL_LINK_STATUS, &ok);
        CHECK(ok);
    }

    CHECK(glGetUniformLocation(progs[2], "fade") >= 0);
    CHECK(glGetUniformLocation(progs[3], "wind") >= 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 4; i++)
        glDeleteProgram(progs[i]);
    glDeleteShader(v1);
    glDeleteShader(v2);
    glDeleteShader(f1);
    glDeleteShader(f2);
}

// ARB_ES3_compatibility: a desktop context links GLSL ES 3.00, and keeps its
// __VERSION__ although it compiles it as 3.10
GPU_TEST(prog_introspect, glsl_es_300_links_in_a_desktop_context)
{
    static const char *vs =
        "#version 300 es\n"
        "void main (void) { gl_Position = vec4(float(__VERSION__ == 300)); }\n";
    static const char *fs =
        "#version 300 es\n"
        "layout(location = 0) out mediump vec4 fragColor;\n"
        "uniform mediump vec4 tint;\n"
        "void main (void) { fragColor = tint; }\n";
    char err[2048] = { 0 };
    GLuint p = mgl_build_program(vs, fs, err, sizeof err);
    GLint n = 0;

    CHECK_MSG(p != 0, "link failed: %s", err);
    if (!p)
        return;

    glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &n);
    CHECK_EQ_INT(n, 1);
    glDeleteProgram(p);
}

// GLSL ES 3.00 has no layout(binding), which 3.10 brought
GPU_TEST(prog_introspect, glsl_es_300_keeps_its_own_rules)
{
    static const char *fs =
        "#version 300 es\n"
        "layout(binding = 0) uniform mediump sampler2D t;\n"
        "out mediump vec4 o;\n"
        "void main (void) { o = texture(t, vec2(0.0)); }\n";
    GLuint sh = glCreateShader(GL_FRAGMENT_SHADER);
    GLint ok = GL_TRUE;

    glShaderSource(sh, 1, &fs, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    CHECK(ok == GL_FALSE);
    glDeleteShader(sh);
}

// GLSL ES 3.10 3.4: an extension's built-ins need its #extension line
GPU_TEST(prog_introspect, glsl_es_needs_the_extension_for_its_built_ins)
{
    // each use, then the extension it needs
    static const struct { const char *use, *ext; } cases[] = {
        { "o = vec4(float(gl_SampleMaskIn[0]));", "GL_OES_sample_variables" },
        { "o = vec4(float(gl_NumSamples));", "GL_OES_sample_variables" },
        { "o = textureGatherOffsets(t, vec2(0.0), ivec2[4](ivec2(0), ivec2(1, 0), ivec2(0, 1), ivec2(1)));",
          "GL_EXT_gpu_shader5" },
    };

    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++)
        for (int i = 0; i < 2; i++)
        {
            char src[512];
            const char *p = src;
            GLuint sh = glCreateShader(GL_FRAGMENT_SHADER);
            GLint ok = -1;

            snprintf(src, sizeof src, "#version 310 es\n%s%s%s"
                     "uniform mediump sampler2D t;\nout mediump vec4 o;\nvoid main (void) { %s }\n",
                     i ? "#extension " : "", i ? cases[c].ext : "", i ? " : require\n" : "", cases[c].use);
            glShaderSource(sh, 1, &p, NULL);
            glCompileShader(sh);
            glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
            CHECK_MSG(ok == (i ? GL_TRUE : GL_FALSE), "%s %s %s: compile status %d", cases[c].use,
                      i ? "with" : "without", cases[c].ext, ok);
            glDeleteShader(sh);
        }
}
