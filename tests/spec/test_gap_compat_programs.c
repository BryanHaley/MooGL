/*
 * test_gap_compat_programs.c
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
 * ARB vertex and fragment programs and old-style GLSL in a compatibility
 * context: program objects, load errors and limits, the results of each
 * instruction, parameters, state bindings, attributes and results, the
 * program options, two-sided colour and colour clamping, and how programs
 * mix with fixed function and with GLSL. Each test gets its own context.
 */

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"
#include "legacy_gl.h"

#ifndef MGL_NO_COMPAT_PROFILE

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);
extern GLboolean glIsProgramARB(GLuint program);
extern void glGetProgramivARB(GLenum target, GLenum pname, GLint *params);
extern void glGetProgramStringARB(GLenum target, GLenum pname, void *string);
extern void glProgramEnvParameter4fvARB(GLenum target, GLuint index, const GLfloat *params);
extern void glProgramLocalParameter4dARB(GLenum target, GLuint index, GLdouble x, GLdouble y, GLdouble z,
                                         GLdouble w);
extern void glGetProgramEnvParameterfvARB(GLenum target, GLuint index, GLfloat *params);
extern void glGetProgramLocalParameterfvARB(GLenum target, GLuint index, GLfloat *params);
extern void glFogCoordf(GLfloat f);
extern void glSecondaryColor3f(GLfloat r, GLfloat g, GLfloat b);
extern void glTexCoord4f(GLfloat s, GLfloat t, GLfloat r, GLfloat q);

#ifndef GL_PROGRAM_ERROR_STRING_ARB
#define GL_PROGRAM_ERROR_STRING_ARB 0x8874
#endif
#define P_LENGTH 0x8627
#define P_STRING 0x8628
#define P_FORMAT 0x8876
#define P_BINDING 0x8677
#define P_INSTRUCTIONS 0x88A0
#define P_MAX_INSTRUCTIONS 0x88A1
#define P_TEMPORARIES 0x88A4
#define P_MAX_TEMPORARIES 0x88A5
#define P_MAX_PARAMETERS 0x88A9
#define P_ATTRIBS 0x88AC
#define P_MAX_ATTRIBS 0x88AD
#define P_MAX_ADDRESS_REGISTERS 0x88B1
#define P_MAX_LOCAL 0x88B4
#define P_MAX_ENV 0x88B5
#define P_UNDER_NATIVE 0x88B6
#define P_ALU 0x8805
#define P_TEX 0x8806
#define P_TEX_INDIRECTIONS 0x8807
#define P_MAX_ALU 0x880B
#define P_MAX_TEX 0x880C
#define P_MAX_TEX_INDIRECTIONS 0x880D
#define P_MAX_MATRICES 0x862F
#define P_MAX_MATRIX_STACK_DEPTH 0x862E
#define P_MAX_TEXTURE_COORDS 0x8871
#define P_MAX_TEXTURE_IMAGE_UNITS 0x8872
#define P_MATRIX0 0x88C0
#ifndef GL_CLAMP_VERTEX_COLOR
#define GL_CLAMP_VERTEX_COLOR 0x891A
#endif

#define W 32
#define H 32
#define VPT GL_VERTEX_PROGRAM_ARB
#define FPT GL_FRAGMENT_PROGRAM_ARB

static GLMContext was;

static GLMContext openCompat(MGLTestTarget *t)
{
    GLMContext c;

    was = MGLgetCurrentContext();
    c = createGLMContextProfile(GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_DEPTH_COMPONENT, GL_FLOAT,
                                GL_STENCIL_INDEX8, GL_UNSIGNED_BYTE, NULL, GL_CONTEXT_COMPATIBILITY_PROFILE_BIT);
    if (c == NULL)
        return NULL;

    MGLsetCurrentContext(c);
    CppCreateMGLRendererHeadless(c);

    if (!mgl_target_create(t, W, H, GL_RGBA8, 1))
    {
        MGLsetCurrentContext(was);
        destroyGLMContext(c);
        return NULL;
    }

    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return c;
}

static void closeCompat(GLMContext c, MGLTestTarget *t)
{
    mgl_target_destroy(t);
    MGLsetCurrentContext(was);
    destroyGLMContext(c);
}

static void pixel(const MGLTestTarget *t, int x, int y, unsigned char out[4])
{
    unsigned char *px = mgl_read_rgba8(t);

    memset(out, 0, 4);
    if (px)
        mgl_pixel_at(px, t, x, y, out);
    free(px);
}

// within 3 of each wanted value; a negative want is not checked
static bool near4(const unsigned char p[4], int r, int g, int b, int a)
{
    int want[4] = { r, g, b, a };

    for (int i = 0; i < 4; i++)
        if (want[i] >= 0 && abs(p[i] - want[i]) > 3)
            return false;
    return true;
}

#define PX "%d %d %d %d"
#define PV(p) (p)[0], (p)[1], (p)[2], (p)[3]

// the whole viewport, counter-clockwise, texture coordinates 0..1
static void quad(void)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1, -1);
    glTexCoord2f(1, 0); glVertex2f(1, -1);
    glTexCoord2f(1, 1); glVertex2f(1, 1);
    glTexCoord2f(0, 1); glVertex2f(-1, 1);
    glEnd();
}

static void clockwiseQuad(void)
{
    glBegin(GL_QUADS);
    glVertex2f(-1, -1);
    glVertex2f(-1, 1);
    glVertex2f(1, 1);
    glVertex2f(1, -1);
    glEnd();
}

static void drawCentre(const MGLTestTarget *t, unsigned char out[4])
{
    glClear(GL_COLOR_BUFFER_BIT);
    quad();
    pixel(t, W / 2, H / 2, out);
}

// a new program bound on target with text loaded; *err gets the first GL error
static GLuint load(GLenum target, const char *text, GLenum *err)
{
    GLuint p = 0;
    GLenum e;

    mgl_drain_errors();
    glGenProgramsARB(1, &p);
    glBindProgramARB(target, p);
    glProgramStringARB(target, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(text), text);
    e = mgl_drain_errors();
    if (err)
        *err = e;
    return p;
}

static const char *errorString(void)
{
    const char *s = (const char *)glGetString(GL_PROGRAM_ERROR_STRING_ARB);
    return s ? s : "(null)";
}

// draws the viewport with the given programs (NULL leaves that stage to fixed
// function) and reads the centre
static void drawArb(const MGLTestTarget *t, const char *vp, const char *fp, unsigned char out[4])
{
    GLuint v = 0, f = 0;
    GLenum e;

    memset(out, 0, 4);
    if (vp)
    {
        v = load(VPT, vp, &e);
        CHECK_MSG(e == GL_NO_ERROR, "vertex program did not load: 0x%x %s", e, errorString());
        glEnable(VPT);
    }
    if (fp)
    {
        f = load(FPT, fp, &e);
        CHECK_MSG(e == GL_NO_ERROR, "fragment program did not load: 0x%x %s", e, errorString());
        glEnable(FPT);
    }

    drawCentre(t, out);

    glDisable(VPT);
    glDisable(FPT);
    glBindProgramARB(VPT, 0);
    glBindProgramARB(FPT, 0);
    if (v)
        glDeleteProgramsARB(1, &v);
    if (f)
        glDeleteProgramsARB(1, &f);
}

static const char *PASS_VP =
    "!!ARBvp1.0\n"
    "MOV result.position, vertex.position;\n"
    "MOV result.color, vertex.color;\n"
    "MOV result.texcoord[0], vertex.texcoord[0];\n"
    "END\n";

// a #version 120 vertex shader that writes expr to gl_FrontColor, drawn over
// the viewport, and the centre read back
static void glslProbe(const MGLTestTarget *t, const char *expr, unsigned char out[4])
{
    static const char *FS = "#version 120\nvoid main() { gl_FragColor = gl_Color; }\n";
    char vs[1024], log[1024] = "";

    snprintf(vs, sizeof(vs),
             "#version 120\nvoid main() {\n    gl_Position = gl_Vertex;\n    gl_FrontColor = %s;\n}\n", expr);
    memset(out, 0, 4);
    GLuint prog = mgl_build_program(vs, FS, log, sizeof(log));
    CHECK_MSG(prog != 0, "probe '%s' did not build: %s", expr, log);
    if (!prog)
        return;
    glUseProgram(prog);
    drawCentre(t, out);
    glUseProgram(0);
    glDeleteProgram(prog);
}

#define OPEN()                       \
    MGLTestTarget t;                 \
    unsigned char p[4];              \
    GLMContext c = openCompat(&t);   \
    CHECK(c != NULL);                \
    if (!c)                          \
        return;                      \
    (void)p

// --- ARB program objects, loading and queries ------------------------------------

// ARB_vertex_program 2.14.1: names from Gen are not programs until bound; a
// name keeps its target; deleting a bound program binds 0
GPU_TEST(gap_compat_programs, arb_program_names_bind_query_and_delete)
{
    OPEN();
    static const char *VP = "!!ARBvp1.0\nMOV result.position, vertex.position;\nEND\n";
    GLuint n[2] = { 0, 0 };
    GLint b = -1;

    mgl_drain_errors();
    CHECK(!glIsEnabled(VPT));
    CHECK(!glIsEnabled(FPT));
    CHECK(!glIsEnabled(GL_VERTEX_PROGRAM_POINT_SIZE));
    CHECK(!glIsEnabled(GL_VERTEX_PROGRAM_TWO_SIDE));
    glGetProgramivARB(VPT, P_BINDING, &b);
    CHECK_EQ_INT(b, 0);

    glGenProgramsARB(2, n);
    CHECK(n[0] != 0 && n[1] != 0 && n[0] != n[1]);
    CHECK_MSG(!glIsProgramARB(n[0]), "a generated name is a program before it is bound");
    CHECK(!glIsProgramARB(0));

    glBindProgramARB(VPT, n[0]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK(glIsProgramARB(n[0]));
    glGetProgramivARB(VPT, P_BINDING, &b);
    CHECK_EQ_INT(b, (GLint)n[0]);
    glGetProgramivARB(FPT, P_BINDING, &b);
    CHECK_EQ_INT(b, 0);

    glBindProgramARB(FPT, n[0]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindProgramARB(GL_TEXTURE_2D, n[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glProgramStringARB(VPT, GL_RGBA, (GLsizei)strlen(VP), VP);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGenProgramsARB(-1, n + 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteProgramsARB(1, &n[0]);
    glGetProgramivARB(VPT, P_BINDING, &b);
    CHECK_EQ_INT(b, 0);
    CHECK(!glIsProgramARB(n[0]));
    glDeleteProgramsARB(1, &n[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program 2.14.1 and 6.1.12: error position -1 after a good load,
// the byte offset and a message after a bad one; the program queries
GPU_TEST(gap_compat_programs, arb_program_string_reports_errors_and_reads_back)
{
    OPEN();
    static const char *GOOD =
        "!!ARBvp1.0\n"
        "TEMP r;\n"
        "MOV r, vertex.position;\n"
        "MOV result.position, r;\n"
        "MOV result.color, vertex.color;\n"
        "END\n";
    static const char *BAD =
        "!!ARBvp1.0\n"
        "MOV result.position, vertex.position;\n"
        "FOO result.color, vertex.color;\n"
        "END\n";
    char back[256] = "";
    GLint v = -2;
    GLenum e;

    GLuint prog = load(VPT, GOOD, &e);
    CHECK_EQ_UINT(e, GL_NO_ERROR);
    glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &v);
    CHECK_EQ_INT(v, -1);
    CHECK(glGetString(GL_PROGRAM_ERROR_STRING_ARB) != NULL);

    glGetProgramivARB(VPT, P_LENGTH, &v);
    CHECK_EQ_INT(v, (GLint)strlen(GOOD));
    glGetProgramivARB(VPT, P_FORMAT, &v);
    CHECK_EQ_INT(v, GL_PROGRAM_FORMAT_ASCII_ARB);
    glGetProgramivARB(VPT, P_INSTRUCTIONS, &v);
    CHECK_EQ_INT(v, 3);
    glGetProgramivARB(VPT, P_TEMPORARIES, &v);
    CHECK_EQ_INT(v, 1);
    glGetProgramivARB(VPT, P_UNDER_NATIVE, &v);
    CHECK_EQ_INT(v, 1);
    glGetProgramStringARB(VPT, P_STRING, back);
    CHECK_MSG(!strcmp(back, GOOD), "program string read back as '%s'", back);

    glProgramStringARB(VPT, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(BAD), BAD);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &v);
    int foo = (int)(strstr(BAD, "FOO") - BAD);
    CHECK_MSG(v >= foo && v < (GLint)strlen(BAD), "error position %d, the bad line starts at %d", v, foo);
    const char *msg = (const char *)glGetString(GL_PROGRAM_ERROR_STRING_ARB);
    CHECK_MSG(msg && msg[0], "no error string");

    // a fragment program header on the vertex target
    static const char *WRONG = "!!ARBfp1.0\nMOV result.color, fragment.color;\nEND\n";
    glProgramStringARB(VPT, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(WRONG), WRONG);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &v);
    CHECK(v >= 0);

    glBindProgramARB(VPT, 0);
    glDeleteProgramsARB(1, &prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

static void loadFails(GLenum target, const char *text, const char *what)
{
    GLenum e;
    GLint pos = -1;
    GLuint prog = load(target, text, &e);

    glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &pos);
    CHECK_MSG(e == GL_INVALID_OPERATION && pos >= 0, "%s: error 0x%x, position %d", what, e, pos);
    glBindProgramARB(target, 0);
    glDeleteProgramsARB(1, &prog);
}

// ARB_vertex_program and ARB_fragment_program grammar and semantic restrictions
GPU_TEST(gap_compat_programs, arb_loader_rejects_programs_the_extensions_forbid)
{
    OPEN();
    char text[256];
    GLint maxLocal = 0;

    loadFails(VPT, "!!ARBvp1.0\nMOV_SAT result.position, vertex.position;\nEND\n", "_SAT in a vertex program");
    loadFails(VPT, "!!ARBvp1.0\nTEX result.color, vertex.position, texture[0], 2D;\nEND\n",
              "TEX in a vertex program");
    loadFails(FPT, "!!ARBfp1.0\nADDRESS a;\nARL a.x, fragment.color.x;\nEND\n", "ARL in a fragment program");
    loadFails(VPT, "!!ARBvp1.0\nTEMP r;\nMOV r, vertex.position.xy;\nMOV result.position, r;\nEND\n",
              "a two-component swizzle");
    loadFails(VPT,
              "!!ARBvp1.0\nOPTION ARB_position_invariant;\nMOV result.position, vertex.position;\nEND\n",
              "writing result.position under ARB_position_invariant");
    loadFails(VPT,
              "!!ARBvp1.0\nTEMP r;\nADD r, vertex.position, vertex.attrib[0];\nMOV result.position, r;\nEND\n",
              "binding vertex.position and vertex.attrib[0] together");
    loadFails(VPT, "!!ARBvp1.0\nMOV result.position, nothing;\nEND\n", "an undeclared name");
    loadFails(VPT, "!!ARBvp1.0\nMOV result.position, vertex.position;\n", "no END");
    loadFails(FPT,
              "!!ARBfp1.0\nTEMP a, b;\nTEX a, fragment.texcoord[0], texture[0], 2D;\n"
              "TEX b, fragment.texcoord[0], texture[0], CUBE;\nADD result.color, a, b;\nEND\n",
              "one texture unit with two targets");
    loadFails(VPT, "!!ARBvp1.0\nATTRIB c = vertex.color;\nMOV c, vertex.position;\nEND\n",
              "writing an attribute");

    glGetProgramivARB(VPT, P_MAX_LOCAL, &maxLocal);
    snprintf(text, sizeof(text), "!!ARBvp1.0\nMOV result.position, program.local[%d];\nEND\n", maxLocal);
    loadFails(VPT, text, "program.local past the limit");

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program 6.1.12 and ARB_fragment_program table limits
GPU_TEST(gap_compat_programs, arb_limit_and_count_queries)
{
    OPEN();
    static const struct { GLenum target, pname; GLint min; const char *name; } mins[] = {
        { VPT, P_MAX_INSTRUCTIONS, 128, "vp instructions" }, { VPT, P_MAX_TEMPORARIES, 12, "vp temporaries" },
        { VPT, P_MAX_PARAMETERS, 96, "vp parameters" }, { VPT, P_MAX_ATTRIBS, 16, "vp attribs" },
        { VPT, P_MAX_ADDRESS_REGISTERS, 1, "vp address registers" }, { VPT, P_MAX_LOCAL, 96, "vp local" },
        { VPT, P_MAX_ENV, 96, "vp env" }, { FPT, P_MAX_INSTRUCTIONS, 72, "fp instructions" },
        { FPT, P_MAX_TEMPORARIES, 16, "fp temporaries" }, { FPT, P_MAX_PARAMETERS, 24, "fp parameters" },
        { FPT, P_MAX_ATTRIBS, 10, "fp attribs" }, { FPT, P_MAX_ALU, 48, "fp alu" },
        { FPT, P_MAX_TEX, 24, "fp tex" }, { FPT, P_MAX_TEX_INDIRECTIONS, 4, "fp tex indirections" },
        { FPT, P_MAX_LOCAL, 24, "fp local" }, { FPT, P_MAX_ENV, 24, "fp env" },
    };
    static const char *FP =
        "!!ARBfp1.0\n"
        "TEMP r;\n"
        "TEX r, fragment.texcoord[0], texture[0], 2D;\n"
        "MUL result.color, r, fragment.color;\n"
        "END\n";
    GLint v;
    GLenum e;

    mgl_drain_errors();
    for (size_t i = 0; i < sizeof(mins) / sizeof(mins[0]); i++)
    {
        v = -1;
        glGetProgramivARB(mins[i].target, mins[i].pname, &v);
        CHECK_MSG(v >= mins[i].min, "%s: %d, at least %d", mins[i].name, v, mins[i].min);
    }
    v = -1;
    glGetIntegerv(P_MAX_MATRICES, &v);
    CHECK_MSG(v >= 8, "max program matrices %d", v);
    v = -1;
    glGetIntegerv(P_MAX_MATRIX_STACK_DEPTH, &v);
    CHECK_MSG(v >= 1, "max program matrix stack depth %d", v);
    v = -1;
    glGetIntegerv(P_MAX_TEXTURE_COORDS, &v);
    CHECK_MSG(v >= 2, "max texture coords %d", v);
    v = -1;
    glGetIntegerv(P_MAX_TEXTURE_IMAGE_UNITS, &v);
    CHECK_MSG(v >= 2, "max texture image units %d", v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    GLuint prog = load(FPT, FP, &e);
    CHECK_EQ_UINT(e, GL_NO_ERROR);
    glGetProgramivARB(FPT, P_INSTRUCTIONS, &v);
    CHECK_EQ_INT(v, 2);
    glGetProgramivARB(FPT, P_ALU, &v);
    CHECK_EQ_INT(v, 1);
    glGetProgramivARB(FPT, P_TEX, &v);
    CHECK_EQ_INT(v, 1);
    glGetProgramivARB(FPT, P_TEX_INDIRECTIONS, &v);
    CHECK_EQ_INT(v, 1);
    v = -1;
    glGetProgramivARB(FPT, P_ATTRIBS, &v);
    CHECK_MSG(v == 2, "attributes used by texcoord[0] and color: %d", v);

    // the fragment-only counts are not vertex program queries
    glGetProgramivARB(VPT, P_ALU, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetProgramivARB(FPT, GL_TEXTURE_2D, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glBindProgramARB(FPT, 0);
    glDeleteProgramsARB(1, &prog);
    closeCompat(c, &t);
}

// ARB_vertex_program 2.14.1.2: env parameters are per target and shared, local
// parameters belong to each program
GPU_TEST(gap_compat_programs, arb_env_and_local_parameters)
{
    OPEN();
    static const char *FP = "!!ARBfp1.0\nADD result.color, program.local[0], program.env[1];\nEND\n";
    static const GLfloat env[4] = { 0, 0.5f, 0, 1 };
    GLfloat v[4] = { -1, -1, -1, -1 };
    GLint maxEnv = 0, maxLocal = 0;
    GLuint a, b;
    GLenum e;

    glGetProgramEnvParameterfvARB(VPT, 0, v);
    CHECK_MSG(v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 0, "default env %g %g %g %g", v[0], v[1], v[2], v[3]);

    glProgramEnvParameter4fvARB(FPT, 1, env);
    glGetProgramEnvParameterfvARB(FPT, 1, v);
    CHECK(v[1] == 0.5f && v[3] == 1);
    glGetProgramEnvParameterfvARB(VPT, 1, v);
    CHECK_MSG(v[1] == 0 && v[3] == 0, "vertex env 1 took the fragment value: %g %g", v[1], v[3]);

    a = load(FPT, FP, &e);
    CHECK_EQ_UINT(e, GL_NO_ERROR);
    glProgramLocalParameter4fARB(FPT, 0, 0.25f, 0, 0, 0);
    b = load(FPT, FP, &e);
    CHECK_EQ_UINT(e, GL_NO_ERROR);
    glProgramLocalParameter4dARB(FPT, 0, 0, 0, 0.75, 0);
    glGetProgramLocalParameterfvARB(FPT, 0, v);
    CHECK(v[0] == 0 && v[2] == 0.75f);

    glEnable(FPT);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 0, 128, 191, 255), "program b: " PX, PV(p));
    glBindProgramARB(FPT, a);
    glGetProgramLocalParameterfvARB(FPT, 0, v);
    CHECK(v[0] == 0.25f && v[2] == 0);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 64, 128, 0, 255), "program a: " PX, PV(p));
    glProgramEnvParameter4fARB(FPT, 1, 0.5f, 0, 0, 1);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 191, 0, 0, 255), "after an env change: " PX, PV(p));
    glDisable(FPT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetProgramivARB(VPT, P_MAX_ENV, &maxEnv);
    glGetProgramivARB(FPT, P_MAX_LOCAL, &maxLocal);
    glProgramEnvParameter4fARB(VPT, (GLuint)maxEnv, 1, 1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glProgramLocalParameter4fARB(FPT, (GLuint)maxLocal, 1, 1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetProgramEnvParameterfvARB(FPT, (GLuint)maxEnv, v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glProgramEnvParameter4fARB(GL_TEXTURE_2D, 0, 1, 1, 1, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glBindProgramARB(FPT, 0);
    glDeleteProgramsARB(1, &a);
    glDeleteProgramsARB(1, &b);
    closeCompat(c, &t);
}

// --- instruction results ------------------------------------------------------------

// ARB_fragment_program 3.11.5: ADD SUB MUL MAD ABS MIN FLR FRC DST
GPU_TEST(gap_compat_programs, arb_arithmetic_instructions)
{
    OPEN();
    static const char *A =
        "!!ARBfp1.0\n"
        "PARAM a = {0.25, 0.5, 0.75, 1.0};\n"
        "TEMP r;\n"
        "ADD r.x, a.x, a.y;\n"
        "SUB r.y, a.w, a.z;\n"
        "MUL r.z, a.y, a.z;\n"
        "MAD r.w, a.x, a.y, a.x;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *B =
        "!!ARBfp1.0\n"
        "PARAM n = {-0.25, 1.5, -0.5, 3.75};\n"
        "PARAM h = {0.5, 0.5, 0.5, 0.5};\n"
        "TEMP r, f;\n"
        "ABS r.x, n.x;\n"
        "MIN r.y, n, h;\n"
        "FLR f, n;\n"
        "ADD r.z, f.z, n.y;\n"
        "FRC f, n;\n"
        "MOV r.w, f.x;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *D =
        "!!ARBfp1.0\n"
        "PARAM a = {9.0, 4.0, 0.5, 9.0};\n"
        "PARAM b = {9.0, 0.125, 9.0, 0.75};\n"
        "DST result.color, a, b;\n"
        "END\n";

    drawArb(&t, NULL, A, p);
    CHECK_MSG(near4(p, 191, 64, 96, 96), "ADD SUB MUL MAD: " PX, PV(p));
    // FLR(-0.5) is -1 and FRC(-0.25) is 0.75
    drawArb(&t, NULL, B, p);
    CHECK_MSG(near4(p, 64, 128, 128, 191), "ABS MIN FLR FRC: " PX, PV(p));
    drawArb(&t, NULL, D, p);
    CHECK_MSG(near4(p, 255, 128, 128, 191), "DST: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_fragment_program 3.11.5: DP3 DP4 DPH XPD SGE SLT CMP LRP MAX
GPU_TEST(gap_compat_programs, arb_dot_compare_and_select_instructions)
{
    OPEN();
    static const char *DOTS =
        "!!ARBfp1.0\n"
        "PARAM a = {0.5, 0.25, 0.25, 0.5};\n"
        "PARAM b = {0.5, 1.0, 0.0, 0.25};\n"
        "PARAM i = {0.5, 0.0, 0.0, 0.0};\n"
        "PARAM j = {0.0, 0.5, 0.0, 0.0};\n"
        "TEMP r, x;\n"
        "DP3 r.x, a, b;\n"
        "DP4 r.y, a, b;\n"
        "DPH r.z, a, b;\n"
        "XPD x, i, j;\n"
        "MOV r.w, x.z;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *SETS =
        "!!ARBfp1.0\n"
        "PARAM a = {0.25, 0.5, -0.5, 0.75};\n"
        "PARAM b = {0.5, 0.5, 0.0, 0.25};\n"
        "PARAM h = {0.75, 0.25, 0.0, 0.0};\n"
        "TEMP s, u, r;\n"
        "SGE s, a, b;\n"
        "SLT u, a, b;\n"
        "MUL r, s, h.x;\n"
        "MAD r, u, h.y, r;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *SELECT =
        "!!ARBfp1.0\n"
        "PARAM a = {-0.5, 0.0, 0.5, -1.0};\n"
        "PARAM b = {0.25, 0.25, 0.25, 0.25};\n"
        "PARAM c = {0.75, 0.75, 0.75, 0.75};\n"
        "PARAM l = {0.25, 1.0, 0.5, 0.0};\n"
        "TEMP r;\n"
        "CMP r.xy, a, b, c;\n"
        "LRP r.z, l.x, l.y, l.z;\n"
        "MAX r.w, a.z, l.x;\n"
        "MOV result.color, r;\n"
        "END\n";

    drawArb(&t, NULL, DOTS, p);
    CHECK_MSG(near4(p, 128, 159, 191, 64), "DP3 DP4 DPH XPD: " PX, PV(p));
    drawArb(&t, NULL, SETS, p);
    CHECK_MSG(near4(p, 64, 191, 64, 191), "SGE SLT: " PX, PV(p));
    drawArb(&t, NULL, SELECT, p);
    CHECK_MSG(near4(p, 64, 191, 159, 128), "CMP LRP MAX: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_fragment_program 3.11.5: scalar instructions replicate their result;
// RSQ takes the absolute value; LIT; SCS SIN COS
GPU_TEST(gap_compat_programs, arb_scalar_lighting_and_trig_instructions)
{
    OPEN();
    static const char *SCALARS =
        "!!ARBfp1.0\n"
        "PARAM v = {-2.0, 16.0, 0.25, 0.5};\n"
        "PARAM k = {0.125, 4.0, 0.0, 0.0};\n"
        "TEMP r;\n"
        "EX2 r.x, v.x;\n"
        "LG2 r.y, v.y;\n"
        "MUL r.y, r.y, k.x;\n"
        "POW r.z, v.z, v.w;\n"
        "RCP r.w, k.y;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *RSQ =
        "!!ARBfp1.0\n"
        "PARAM v = {-16.0, 4.0, 0.0, 0.0};\n"
        "TEMP r, s;\n"
        "RSQ r, v.y;\n"
        "RSQ s.x, v.x;\n"
        "MOV r.y, s.x;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *LIT =
        "!!ARBfp1.0\n"
        "PARAM s = {0.5, 0.25, 0.0, 0.5};\n"
        "PARAM n = {-0.5, 0.25, 0.0, 0.5};\n"
        "TEMP r, u;\n"
        "LIT r, s;\n"
        "LIT u, n;\n"
        "ADD r.w, u.z, s.y;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *TRIG =
        "!!ARBfp1.0\n"
        "PARAM a = {1.0471976, 0.5235988, 0.0, 0.0};\n"
        "TEMP r;\n"
        "SCS r.xy, a.x;\n"
        "SIN r.z, a.y;\n"
        "COS r.w, a.x;\n"
        "MOV result.color, r;\n"
        "END\n";

    drawArb(&t, NULL, SCALARS, p);
    CHECK_MSG(near4(p, 64, 128, 128, 64), "EX2 LG2 POW RCP: " PX, PV(p));
    drawArb(&t, NULL, RSQ, p);
    CHECK_MSG(near4(p, 128, 64, 128, 128), "RSQ: " PX, PV(p));
    drawArb(&t, NULL, LIT, p);
    CHECK_MSG(near4(p, 255, 128, 128, 64), "LIT: " PX, PV(p));
    drawArb(&t, NULL, TRIG, p);
    CHECK_MSG(near4(p, 128, 221, 128, 128), "SCS SIN COS: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_fragment_program 3.11.4: swizzles, negation, write masks, _SAT, SWZ,
// vector constants fill as (x, 0, 0, 1) and an inline scalar replicates
GPU_TEST(gap_compat_programs, arb_swizzles_masks_negation_saturate_and_constants)
{
    OPEN();
    static const char *SWZ =
        "!!ARBfp1.0\n"
        "PARAM a = {0.25, 0.5, 0.75, 2.0};\n"
        "PARAM o = {0.5, -0.5, 0.0, 1.0};\n"
        "TEMP r;\n"
        "SWZ r, a, -x, 1, z, 0;\n"
        "ADD r, r, o;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *MASKS =
        "!!ARBfp1.0\n"
        "PARAM a = {0.25, 0.5, 0.75, 2.0};\n"
        "TEMP r;\n"
        "MOV r, a.wzyx;\n"
        "MOV_SAT r.xy, r;\n"
        "MOV_SAT r.z, -r.z;\n"
        "MUL r.x, r.x, a.y;\n"
        "ADD r.z, r.z, a.x;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *VECTOR =
        "!!ARBfp1.0\n"
        "PARAM v = {0.5};\n"
        "MOV result.color, v;\n"
        "END\n";
    static const char *INLINE =
        "!!ARBfp1.0\n"
        "PARAM z = {0.0, 0.0, 0.0, 0.0};\n"
        "ADD result.color, z, 0.25;\n"
        "END\n";

    drawArb(&t, NULL, SWZ, p);
    CHECK_MSG(near4(p, 64, 128, 191, 255), "SWZ: " PX, PV(p));
    drawArb(&t, NULL, MASKS, p);
    CHECK_MSG(near4(p, 128, 191, 64, 64), "swizzle, masks and _SAT: " PX, PV(p));
    drawArb(&t, NULL, VECTOR, p);
    CHECK_MSG(near4(p, 128, 0, 0, 255), "{0.5}: " PX, PV(p));
    drawArb(&t, NULL, INLINE, p);
    CHECK_MSG(near4(p, 64, 64, 64, 64), "an inline scalar 0.25: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program 2.14.5: EXP and LOG (of the absolute value), ARL floors,
// and relative addressing follows an env parameter between draws
GPU_TEST(gap_compat_programs, arb_vertex_exp_log_and_relative_addressing)
{
    OPEN();
    static const char *EXPLOG =
        "!!ARBvp1.0\n"
        "PARAM v = {2.25, -12.0, 0.125, 0.25};\n"
        "PARAM k = {0.5, 0.0, 0.0, 0.0};\n"
        "TEMP e, l, r;\n"
        "EXP e, v.x;\n"
        "LOG l, v.y;\n"
        "MOV r.x, e.y;\n"
        "MUL r.y, e.x, v.z;\n"
        "MUL r.z, l.x, v.w;\n"
        "MUL r.w, l.y, k.x;\n"
        "MOV result.color, r;\n"
        "MOV result.position, vertex.position;\n"
        "END\n";
    static const char *ARL =
        "!!ARBvp1.0\n"
        "PARAM tab[4] = { {1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}, {1, 1, 0, 1} };\n"
        "PARAM i = program.env[0];\n"
        "ADDRESS A0;\n"
        "ARL A0.x, i.x;\n"
        "MOV result.color, tab[A0.x + 1];\n"
        "MOV result.position, vertex.position;\n"
        "END\n";
    GLenum e;

    drawArb(&t, EXPLOG, NULL, p);
    CHECK_MSG(near4(p, 64, 128, 191, 191), "EXP LOG: " PX, PV(p));

    GLuint prog = load(VPT, ARL, &e);
    CHECK_MSG(e == GL_NO_ERROR, "ARL program: 0x%x %s", e, errorString());
    glEnable(VPT);
    glProgramEnvParameter4fARB(VPT, 0, 1.7f, 0, 0, 0);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 0, 0, 255, 255), "ARL 1.7, +1: " PX, PV(p));
    glProgramEnvParameter4fARB(VPT, 0, -0.5f, 0, 0, 0);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 255, 0, 0, 255), "ARL -0.5 floors to -1, +1: " PX, PV(p));
    glProgramEnvParameter4fARB(VPT, 0, 2.2f, 0, 0, 0);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 255, 255, 0, 255), "ARL 2.2, +1: " PX, PV(p));
    glDisable(VPT);
    glBindProgramARB(VPT, 0);
    glDeleteProgramsARB(1, &prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// --- state bindings -----------------------------------------------------------------

// modelview translate (0.25, 0.5, 0.75) then scale 2; projection scale x 0.75;
// texture matrix 1 translate x 0.6
static void someMatrices(void)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glScalef(0.75f, 1, 1);
    glActiveTexture(GL_TEXTURE1);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glTranslatef(0.6f, 0, 0);
    glActiveTexture(GL_TEXTURE0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.25f, 0.5f, 0.75f);
    glScalef(2, 2, 2);
}

static void identityMatrices(void)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glActiveTexture(GL_TEXTURE1);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glActiveTexture(GL_TEXTURE0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

// ARB_vertex_program 2.14.3.4: state.matrix rows, inverse, transpose, invtrans
GPU_TEST(gap_compat_programs, arb_matrix_state_bindings)
{
    OPEN();
    static const char *S1 =
        "!!ARBvp1.0\n"
        "PARAM mv0 = state.matrix.modelview.row[0];\n"
        "PARAM inv0 = state.matrix.modelview.inverse.row[0];\n"
        "PARAM tr3 = state.matrix.modelview.transpose.row[3];\n"
        "PARAM tx0 = state.matrix.texture[1].row[0];\n"
        "TEMP r;\n"
        "MOV result.position, vertex.position;\n"
        "MOV r.x, mv0.w;\n"
        "MOV r.y, inv0.x;\n"
        "MOV r.z, tr3.z;\n"
        "MOV r.w, tx0.w;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *S2 =
        "!!ARBvp1.0\n"
        "PARAM mvp[4] = { state.matrix.mvp };\n"
        "PARAM p0 = state.matrix.projection.row[0];\n"
        "PARAM it3 = state.matrix.modelview.invtrans.row[3];\n"
        "TEMP r;\n"
        "MOV result.position, vertex.position;\n"
        "MOV r.x, mvp[0].w;\n"
        "MOV r.y, p0.x;\n"
        "MOV r.z, -it3.y;\n"
        "MOV r.w, mvp[3].w;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *S3 =
        "!!ARBvp1.0\n"
        "PARAM mi0 = state.matrix.mvp.inverse.row[0];\n"
        "MOV result.position, vertex.position;\n"
        "MOV result.color, mi0.x;\n"
        "END\n";

    someMatrices();
    drawArb(&t, S1, NULL, p);
    CHECK_MSG(near4(p, 64, 128, 191, 153), "modelview row, inverse, transpose, texture[1]: " PX, PV(p));
    drawArb(&t, S2, NULL, p);
    CHECK_MSG(near4(p, 48, 191, 64, 255), "mvp, projection, invtrans: " PX, PV(p));
    drawArb(&t, S3, NULL, p);
    CHECK_MSG(near4(p, 170, 170, 170, 170), "mvp inverse row 0: " PX, PV(p));
    identityMatrices();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program 2.14.3.4: light, material, light product, fog, clip
// plane, point, texgen, texenv state; positions and planes in eye space
GPU_TEST(gap_compat_programs, arb_light_fog_clip_point_and_texgen_state_bindings)
{
    OPEN();
    static const char *LIGHT =
        "!!ARBvp1.0\n"
        "PARAM ld = state.light[0].diffuse;\n"
        "PARAM lp = state.light[0].position;\n"
        "PARAM ms = state.material.shininess;\n"
        "PARAM pd = state.lightprod[0].diffuse;\n"
        "PARAM k = {0.0078125, 0.0, 0.0, 0.0};\n"
        "TEMP r;\n"
        "MOV result.position, vertex.position;\n"
        "MOV r.x, ld.y;\n"
        "MOV r.y, lp.x;\n"
        "MUL r.z, ms.x, k.x;\n"
        "MOV r.w, pd.z;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *FOG =
        "!!ARBvp1.0\n"
        "PARAM fc = state.fog.color;\n"
        "PARAM fp = state.fog.params;\n"
        "PARAM cp = state.clip[0].plane;\n"
        "PARAM ps = state.point.size;\n"
        "PARAM k = {0.125, 0.0, 0.0, 0.0};\n"
        "TEMP r;\n"
        "MOV result.position, vertex.position;\n"
        "MOV r.x, fc.x;\n"
        "MOV r.y, fp.w;\n"
        "MOV r.z, -cp.w;\n"
        "MUL r.w, ps.x, k.x;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *TEXGEN =
        "!!ARBvp1.0\n"
        "PARAM os = state.texgen[0].object.s;\n"
        "PARAM et = state.texgen[0].eye.t;\n"
        "PARAM ec = state.texenv[0].color;\n"
        "PARAM la = state.light[0].attenuation;\n"
        "TEMP r;\n"
        "MOV result.position, vertex.position;\n"
        "MOV r.x, os.y;\n"
        "MOV r.y, -et.w;\n"
        "MOV r.z, ec.z;\n"
        "MOV r.w, la.y;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const GLfloat origin[4] = { 0, 0, 0, 1 }, diffuse[4] = { 0.25f, 0.5f, 0.75f, 1 };
    static const GLfloat matDiffuse[4] = { 1, 1, 0.5f, 1 }, fogColour[4] = { 0.25f, 0, 0, 1 };
    static const GLfloat objS[4] = { 0, 0.25f, 0, 0 }, eyeT[4] = { 1, 0, 0, 0 }, envColour[4] = { 0, 0, 0.75f, 1 };
    static const GLdouble plane[4] = { 1, 0, 0, 0 };

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.25f, 0, 0);
    glLightfv(GL_LIGHT0, GL_POSITION, origin);
    glLoadIdentity();
    glTranslatef(0.75f, 0, 0);
    glClipPlane(GL_CLIP_PLANE0, plane);
    glLoadIdentity();
    glTranslatef(0.5f, 0, 0);
    glTexGenfv(GL_T, GL_EYE_PLANE, eyeT);
    glLoadIdentity();

    glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
    glLightf(GL_LIGHT0, GL_LINEAR_ATTENUATION, 0.5f);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, matDiffuse);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 64);
    glFogfv(GL_FOG_COLOR, fogColour);
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 2);
    glPointSize(4);
    glTexGenfv(GL_S, GL_OBJECT_PLANE, objS);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, envColour);

    drawArb(&t, LIGHT, NULL, p);
    CHECK_MSG(near4(p, 128, 64, 128, 96), "light diffuse, eye position, shininess, light product: " PX, PV(p));
    drawArb(&t, FOG, NULL, p);
    CHECK_MSG(near4(p, 64, 128, 191, 128), "fog colour, fog scale, eye clip plane, point size: " PX, PV(p));
    drawArb(&t, TEXGEN, NULL, p);
    CHECK_MSG(near4(p, 64, 128, 191, 128), "object plane, eye plane, texenv colour, attenuation: " PX, PV(p));

    glPointSize(1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program 2.14.3.4: state.depth.range is (n, f, f - n, 1)
GPU_TEST(gap_compat_programs, arb_depth_range_binding_follows_depth_range)
{
    OPEN();
    static const char *VP =
        "!!ARBvp1.0\n"
        "PARAM d = state.depth.range;\n"
        "MOV result.position, vertex.position;\n"
        "MOV result.color, d;\n"
        "END\n";

    glDepthRange(0.25, 0.75);
    drawArb(&t, VP, NULL, p);
    glDepthRange(0, 1);
    CHECK_MSG(near4(p, 64, 191, 128, 255), "state.depth.range for 0.25..0.75: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program 2.14.6: MatrixMode takes MATRIXi_ARB, and
// state.matrix.program[i] reads it
GPU_TEST(gap_compat_programs, arb_program_matrices_load_and_bind)
{
    OPEN();
    static const char *VP =
        "!!ARBvp1.0\n"
        "PARAM m0 = state.matrix.program[0].row[0];\n"
        "PARAM m1 = state.matrix.program[0].row[1];\n"
        "TEMP r;\n"
        "MOV result.position, vertex.position;\n"
        "MOV r, m0.w;\n"
        "MOV r.y, m1.w;\n"
        "MOV r.z, m1.x;\n"
        "MOV result.color, r;\n"
        "END\n";
    GLint mode = 0;

    mgl_drain_errors();
    glMatrixMode(P_MATRIX0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetIntegerv(GL_MATRIX_MODE, &mode);
    CHECK_EQ_INT(mode, P_MATRIX0);
    glLoadIdentity();
    glTranslatef(0.25f, 0.5f, 0);
    glMatrixMode(GL_MODELVIEW);
    mgl_drain_errors();

    drawArb(&t, VP, NULL, p);
    CHECK_MSG(near4(p, 64, 128, 0, 64), "state.matrix.program[0]: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// --- attributes and results ---------------------------------------------------------

// ARB_vertex_program 2.14.3.1: normal is (x, y, z, 1), fogcoord (f, 0, 0, 1),
// generic attributes from current values and from arrays
GPU_TEST(gap_compat_programs, arb_vertex_attribute_bindings)
{
    OPEN();
    static const char *CURRENT =
        "!!ARBvp1.0\n"
        "ATTRIB g = vertex.attrib[6];\n"
        "PARAM h = {0.25, 0.5, 0.0, 0.0};\n"
        "TEMP r;\n"
        "MOV result.position, vertex.position;\n"
        "MOV r.x, g.x;\n"
        "MAD r.y, vertex.normal.w, h.x, vertex.normal.x;\n"
        "MOV r.z, vertex.texcoord[1].y;\n"
        "MAD r.w, vertex.fogcoord.w, h.y, vertex.fogcoord.x;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const char *ARRAY =
        "!!ARBvp1.0\n"
        "TEMP r;\n"
        "MOV result.position, vertex.position;\n"
        "MOV r, vertex.attrib[7];\n"
        "MOV r.x, vertex.color.secondary.z;\n"
        "MOV result.color, r;\n"
        "END\n";
    static const GLfloat pos[8] = { -1, -1, 1, -1, 1, 1, -1, 1 };
    static const GLfloat gen[16] = { 0, 0.5f, 0.25f, 1, 0, 0.5f, 0.25f, 1, 0, 0.5f, 0.25f, 1, 0, 0.5f, 0.25f, 1 };
    GLuint prog;
    GLenum e;

    glVertexAttrib4f(6, 0.25f, 0, 0, 1);
    glNormal3f(0.5f, 0, 0);
    glMultiTexCoord2f(GL_TEXTURE1, 0, 0.5f);
    glFogCoordf(0.25f);
    drawArb(&t, CURRENT, NULL, p);
    CHECK_MSG(near4(p, 64, 191, 128, 191), "attrib[6], normal, texcoord[1], fogcoord: " PX, PV(p));

    glSecondaryColor3f(0, 0, 0.75f);
    prog = load(VPT, ARRAY, &e);
    CHECK_MSG(e == GL_NO_ERROR, "array program: 0x%x %s", e, errorString());
    glEnable(VPT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, pos);
    glEnableVertexAttribArray(7);
    glVertexAttribPointer(7, 4, GL_FLOAT, GL_FALSE, 0, gen);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
    pixel(&t, W / 2, H / 2, p);
    CHECK_MSG(near4(p, 191, 128, 64, 255), "secondary colour and an attrib[7] array: " PX, PV(p));
    glDisableVertexAttribArray(7);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisable(VPT);
    glBindProgramARB(VPT, 0);
    glDeleteProgramsARB(1, &prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program 2.14.3.2 and ARB_fragment_program 3.11.3.1: texcoord,
// fog coordinate and secondary colour results reach the fragment program
GPU_TEST(gap_compat_programs, arb_vertex_results_reach_fragment_inputs)
{
    OPEN();
    static const char *VP =
        "!!ARBvp1.0\n"
        "PARAM t = {0.25, 0.5, 0.75, 1.0};\n"
        "PARAM s = {0.0, 0.75, 0.0, 1.0};\n"
        "MOV result.position, vertex.position;\n"
        "MOV result.color, t;\n"
        "MOV result.color.secondary, s;\n"
        "MOV result.texcoord[2], t;\n"
        "MOV result.fogcoord.x, t.y;\n"
        "END\n";
    static const char *FP =
        "!!ARBfp1.0\n"
        "TEMP r;\n"
        "MOV r.x, fragment.texcoord[2].x;\n"
        "MOV r.y, fragment.fogcoord.x;\n"
        "MOV r.z, fragment.color.secondary.y;\n"
        "MOV r.w, fragment.texcoord[2].w;\n"
        "MOV result.color, r;\n"
        "END\n";

    drawArb(&t, VP, FP, p);
    CHECK_MSG(near4(p, 64, 128, 191, 255), "texcoord[2], fogcoord, secondary colour: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_fragment_program 3.11.3: fragment.position is in window coordinates,
// KIL drops fragments, result.depth replaces the depth
GPU_TEST(gap_compat_programs, arb_fragment_position_kil_and_depth_result)
{
    OPEN();
    static const char *FP =
        "!!ARBfp1.0\n"
        "PARAM k = {16.0, 0.03125, 0.25, 1.0};\n"
        "TEMP s;\n"
        "SUB s, fragment.position, k.x;\n"
        "KIL s.x;\n"
        "MUL result.color, fragment.position.y, k.y;\n"
        "MOV result.depth.z, k.z;\n"
        "END\n";
    GLuint prog;
    GLenum e;

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    prog = load(FPT, FP, &e);
    CHECK_MSG(e == GL_NO_ERROR, "0x%x %s", e, errorString());
    glEnable(FPT);
    quad();
    glDisable(FPT);

    // y 8.5 of 32
    pixel(&t, 20, 8, p);
    CHECK_MSG(near4(p, 68, 68, 68, 68), "kept fragment: " PX, PV(p));
    pixel(&t, 10, 8, p);
    CHECK_MSG(near4(p, 0, 0, 0, 0), "KIL: " PX, PV(p));

    // fixed function at depth 0.4 is behind 0.25 but in front of the cleared 1.0
    glColor3f(0, 0, 1);
    glBegin(GL_QUADS);
    glVertex3f(-1, -1, -0.2f);
    glVertex3f(1, -1, -0.2f);
    glVertex3f(1, 1, -0.2f);
    glVertex3f(-1, 1, -0.2f);
    glEnd();
    pixel(&t, 20, 8, p);
    CHECK_MSG(near4(p, 68, 68, 68, 68), "result.depth 0.25 kept the later draw out: " PX, PV(p));
    pixel(&t, 10, 8, p);
    CHECK_MSG(near4(p, 0, 0, 255, 255), "where KIL ran: " PX, PV(p));

    glDisable(GL_DEPTH_TEST);
    glBindProgramARB(FPT, 0);
    glDeleteProgramsARB(1, &prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program 2.14.3.5: result.pointsize is used only while
// VERTEX_PROGRAM_POINT_SIZE is enabled
GPU_TEST(gap_compat_programs, arb_point_size_result_needs_the_enable)
{
    OPEN();
    static const char *VP =
        "!!ARBvp1.0\n"
        "PARAM s = {8.0, 0.0, 0.0, 0.0};\n"
        "PARAM g = {0.0, 1.0, 0.0, 1.0};\n"
        "MOV result.position, vertex.position;\n"
        "MOV result.color, g;\n"
        "MOV result.pointsize, s.x;\n"
        "END\n";
    GLuint prog;
    GLenum e;

    prog = load(VPT, VP, &e);
    CHECK_MSG(e == GL_NO_ERROR, "0x%x %s", e, errorString());
    glEnable(VPT);
    glPointSize(1);

    // a pixel centre: window (16.5, 16.5)
    glBegin(GL_POINTS);
    glVertex2f(0.03125f, 0.03125f);
    glEnd();
    pixel(&t, 19, 16, p);
    CHECK_MSG(near4(p, 0, 0, 0, 0), "point size without the enable: " PX, PV(p));

    glEnable(GL_VERTEX_PROGRAM_POINT_SIZE);
    glClear(GL_COLOR_BUFFER_BIT);
    glBegin(GL_POINTS);
    glVertex2f(0.03125f, 0.03125f);
    glEnd();
    pixel(&t, 19, 16, p);
    CHECK_MSG(near4(p, 0, 255, 0, 255), "result.pointsize 8 with the enable: " PX, PV(p));

    glDisable(GL_VERTEX_PROGRAM_POINT_SIZE);
    glDisable(VPT);
    glBindProgramARB(VPT, 0);
    glDeleteProgramsARB(1, &prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// GL 4.6 compatibility 12.2.1.1 and ARB_vertex_program: with
// VERTEX_PROGRAM_TWO_SIDE, back faces take the back colour; the enable is its
// own state, not LIGHT_MODEL_TWO_SIDE
GPU_TEST(gap_compat_programs, arb_two_side_picks_the_back_colour)
{
    OPEN();
    static const char *VP =
        "!!ARBvp1.0\n"
        "PARAM f = {1.0, 0.0, 0.0, 1.0};\n"
        "PARAM b = {0.0, 1.0, 0.0, 1.0};\n"
        "MOV result.position, vertex.position;\n"
        "MOV result.color, f;\n"
        "MOV result.color.back, b;\n"
        "END\n";
    GLboolean lm = GL_TRUE;
    GLuint prog;
    GLenum e;

    prog = load(VPT, VP, &e);
    CHECK_MSG(e == GL_NO_ERROR, "0x%x %s", e, errorString());
    glEnable(VPT);

    clockwiseQuad();
    pixel(&t, W / 2, H / 2, p);
    CHECK_MSG(near4(p, 255, 0, 0, 255), "back face without two-side: " PX, PV(p));

    glEnable(GL_VERTEX_PROGRAM_TWO_SIDE);
    CHECK(glIsEnabled(GL_VERTEX_PROGRAM_TWO_SIDE));
    glGetBooleanv(GL_LIGHT_MODEL_TWO_SIDE, &lm);
    CHECK_MSG(lm == GL_FALSE, "enabling VERTEX_PROGRAM_TWO_SIDE set LIGHT_MODEL_TWO_SIDE");
    glClear(GL_COLOR_BUFFER_BIT);
    clockwiseQuad();
    pixel(&t, W / 2, H / 2, p);
    CHECK_MSG(near4(p, 0, 255, 0, 255), "back face with two-side: " PX, PV(p));
    glClear(GL_COLOR_BUFFER_BIT);
    quad();
    pixel(&t, W / 2, H / 2, p);
    CHECK_MSG(near4(p, 255, 0, 0, 255), "front face with two-side: " PX, PV(p));

    glDisable(GL_VERTEX_PROGRAM_TWO_SIDE);
    glDisable(VPT);
    glBindProgramARB(VPT, 0);
    glDeleteProgramsARB(1, &prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// GL 4.6 compatibility 13.1: vertex colours are clamped to [0, 1] while
// CLAMP_VERTEX_COLOR is TRUE, its initial value
GPU_TEST(gap_compat_programs, arb_vertex_program_colours_are_clamped)
{
    OPEN();
    static const char *VP =
        "!!ARBvp1.0\n"
        "PARAM c = {2.0, -1.0, 0.5, 1.0};\n"
        "MOV result.position, vertex.position;\n"
        "MOV result.color, c;\n"
        "END\n";
    static const char *FP =
        "!!ARBfp1.0\n"
        "PARAM q = {0.25, 0.25, 0.25, 0.25};\n"
        "MAD result.color, fragment.color, q, q;\n"
        "END\n";

    drawArb(&t, VP, FP, p);
    CHECK_MSG(near4(p, 128, 64, 96, 128), "clamped colour times 0.25 plus 0.25: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

static void tiltedView(void)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-1, 1, -1, 1, 1, 5);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0, 0, -2);
    glRotatef(30, 1, 1, 0);
}

static void smallQuad(void)
{
    glBegin(GL_QUADS);
    glVertex2f(-0.8f, -0.8f);
    glVertex2f(0.8f, -0.8f);
    glVertex2f(0.8f, 0.8f);
    glVertex2f(-0.8f, 0.8f);
    glEnd();
}

// red pixels left and green pixels found
static void countRedGreen(const MGLTestTarget *t, int *red, int *green)
{
    unsigned char *px = mgl_read_rgba8(t);

    *red = *green = 0;
    if (!px)
        return;
    for (int i = 0; i < W * H; i++)
    {
        if (px[i * 4] > 200)
            (*red)++;
        if (px[i * 4 + 1] > 200)
            (*green)++;
    }
    free(px);
}

// a red fixed-function pass, then a green pass with DepthFunc EQUAL
static void firstPassRed(void)
{
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    tiltedView();
    glColor3f(1, 0, 0);
    smallQuad();
    glDepthFunc(GL_EQUAL);
}

static void endPasses(void)
{
    glDepthFunc(GL_LESS);
    glDisable(GL_DEPTH_TEST);
    identityMatrices();
}

// ARB_vertex_program 2.14.4.5.1: ARB_position_invariant gives the same
// positions as fixed function
GPU_TEST(gap_compat_programs, arb_position_invariant_matches_fixed_function)
{
    OPEN();
    static const char *VP =
        "!!ARBvp1.0\n"
        "OPTION ARB_position_invariant;\n"
        "PARAM g = {0.0, 1.0, 0.0, 1.0};\n"
        "MOV result.color, g;\n"
        "END\n";
    int red, green;
    GLuint prog;
    GLenum e;

    firstPassRed();
    prog = load(VPT, VP, &e);
    CHECK_MSG(e == GL_NO_ERROR, "0x%x %s", e, errorString());
    glEnable(VPT);
    smallQuad();
    glDisable(VPT);
    endPasses();

    countRedGreen(&t, &red, &green);
    CHECK_MSG(red == 0 && green > 100, "second pass missed %d pixels, covered %d", red, green);
    glBindProgramARB(VPT, 0);
    glDeleteProgramsARB(1, &prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_fragment_program 3.11.4.5: the fog options fog the result whatever the
// FOG enable; without one, fixed-function fog does nothing
GPU_TEST(gap_compat_programs, arb_fog_options_ignore_the_fog_enable)
{
    OPEN();
    static const char *LINEAR =
        "!!ARBfp1.0\nOPTION ARB_fog_linear;\nPARAM r = {1.0, 0.0, 0.0, 1.0};\nMOV result.color, r;\nEND\n";
    static const char *EXP =
        "!!ARBfp1.0\nOPTION ARB_fog_exp;\nPARAM r = {1.0, 0.0, 0.0, 1.0};\nMOV result.color, r;\nEND\n";
    static const char *NONE = "!!ARBfp1.0\nPARAM r = {1.0, 0.0, 0.0, 1.0};\nMOV result.color, r;\nEND\n";
    static const GLfloat blue[4] = { 0, 0, 1, 1 };

    // eye distance 1
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-1, 1, -1, 1, 0, 4);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0, 0, -1);
    glFogfv(GL_FOG_COLOR, blue);
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 2);
    glFogf(GL_FOG_DENSITY, 0.693147f);

    drawArb(&t, NULL, LINEAR, p);
    CHECK_MSG(near4(p, 128, 0, 128, 255), "ARB_fog_linear with FOG off: " PX, PV(p));
    drawArb(&t, NULL, EXP, p);
    CHECK_MSG(near4(p, 128, 0, 128, 255), "ARB_fog_exp with FOG off: " PX, PV(p));
    glEnable(GL_FOG);
    drawArb(&t, NULL, NONE, p);
    CHECK_MSG(near4(p, 255, 0, 0, 255), "no option with FOG on: " PX, PV(p));
    glDisable(GL_FOG);

    identityMatrices();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_fragment_program 3.11.6: lookups ignore the texture enables; TXP divides
// by q; TXB adds w to the level of detail; texture[1] is unit 1
GPU_TEST(gap_compat_programs, arb_fragment_texture_lookups)
{
    OPEN();
    static const char *TEX = "!!ARBfp1.0\nTEX result.color, fragment.texcoord[0], texture[0], 2D;\nEND\n";
    static const char *TXP = "!!ARBfp1.0\nTXP result.color, fragment.texcoord[0], texture[0], 2D;\nEND\n";
    static const char *TXB =
        "!!ARBfp1.0\n"
        "PARAM b = {0.0, 0.0, 0.0, 5.0};\n"
        "TEMP c;\n"
        "MOV c, fragment.texcoord[0];\n"
        "MOV c.w, b.w;\n"
        "TXB result.color, c, texture[0], 2D;\n"
        "END\n";
    static const char *UNIT1 = "!!ARBfp1.0\nTEX result.color, fragment.texcoord[0], texture[1], 2D;\nEND\n";
    static const GLubyte level0[16] = { 255, 0, 0, 255, 0, 255, 0, 255, 255, 0, 0, 255, 0, 255, 0, 255 };
    static const GLubyte level1[4] = { 0, 0, 255, 255 }, yellow[4] = { 255, 255, 0, 255 };
    GLuint tex[2];

    glGenTextures(2, tex);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, level0);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, level1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, yellow);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE0);

    drawArb(&t, NULL, TEX, p);
    pixel(&t, 24, 16, p);
    CHECK_MSG(near4(p, 0, 255, 0, 255), "TEX with GL_TEXTURE_2D off, right half: " PX, PV(p));
    pixel(&t, 8, 16, p);
    CHECK_MSG(near4(p, 255, 0, 0, 255), "TEX, left half: " PX, PV(p));

    // q = 2 halves s, so the right half reads the left texels
    {
        GLuint prog;
        GLenum e;
        prog = load(FPT, TXP, &e);
        CHECK_MSG(e == GL_NO_ERROR, "0x%x %s", e, errorString());
        glEnable(FPT);
        glClear(GL_COLOR_BUFFER_BIT);
        glBegin(GL_QUADS);
        glTexCoord4f(0, 0, 0, 2); glVertex2f(-1, -1);
        glTexCoord4f(2, 0, 0, 2); glVertex2f(1, -1);
        glTexCoord4f(2, 2, 0, 2); glVertex2f(1, 1);
        glTexCoord4f(0, 2, 0, 2); glVertex2f(-1, 1);
        glEnd();
        glDisable(FPT);
        glBindProgramARB(FPT, 0);
        glDeleteProgramsARB(1, &prog);
        pixel(&t, 8, 16, p);
        CHECK_MSG(near4(p, 255, 0, 0, 255), "TXP left: " PX, PV(p));
        pixel(&t, 24, 16, p);
        CHECK_MSG(near4(p, 0, 255, 0, 255), "TXP right: " PX, PV(p));
        glTexCoord4f(0, 0, 0, 1);
    }

    drawArb(&t, NULL, TXB, p);
    CHECK_MSG(near4(p, 0, 0, 255, 255), "TXB bias 5 picks level 1: " PX, PV(p));
    drawArb(&t, NULL, UNIT1, p);
    CHECK_MSG(near4(p, 255, 255, 0, 255), "texture[1]: " PX, PV(p));

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(2, tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// --- mixing with fixed function and GLSL --------------------------------------------

// ARB_fragment_program: with only a fragment program, vertices go through
// fixed-function lighting, and the fog coordinate follows FOG_COORD_SRC
GPU_TEST(gap_compat_programs, arb_fragment_program_over_fixed_function_lighting_and_fog_coordinate)
{
    OPEN();
    static const char *PASS = "!!ARBfp1.0\nMOV result.color, fragment.color;\nEND\n";
    static const char *FOGGED =
        "!!ARBfp1.0\nOPTION ARB_fog_linear;\nPARAM r = {1.0, 0.0, 0.0, 1.0};\nMOV result.color, r;\nEND\n";
    static const GLfloat blue[4] = { 0, 0, 1, 1 };

    // default light 0 and material: 0.2 * 0.2 ambient plus 0.8 diffuse
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glNormal3f(0, 0, 1);
    glColor3f(0, 0, 0);
    drawArb(&t, NULL, PASS, p);
    CHECK_MSG(near4(p, 214, 214, 214, 255), "lit vertices under a fragment program: " PX, PV(p));
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);

    glFogfv(GL_FOG_COLOR, blue);
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 2);
    glFogi(GL_FOG_COORD_SRC, GL_FOG_COORD);
    glFogCoordf(1.0f);
    drawArb(&t, NULL, FOGGED, p);
    CHECK_MSG(near4(p, 128, 0, 128, 255), "fog coordinate 1 of 0..2: " PX, PV(p));
    glFogi(GL_FOG_COORD_SRC, GL_FRAGMENT_DEPTH);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program: with only a vertex program, fragments go through the
// fixed-function texture environment, color sum and fog, which uses
// result.fogcoord
GPU_TEST(gap_compat_programs, arb_vertex_program_over_fixed_function_texenv_color_sum_and_fog)
{
    OPEN();
    static const char *VP =
        "!!ARBvp1.0\n"
        "PARAM f = {1.0, 0.0, 0.0, 0.0};\n"
        "PARAM s = {0.0, 0.0, 1.0, 1.0};\n"
        "MOV result.position, vertex.position;\n"
        "MOV result.color, vertex.color;\n"
        "MOV result.color.secondary, s;\n"
        "MOV result.texcoord[0], vertex.texcoord[0];\n"
        "MOV result.fogcoord, f;\n"
        "END\n";
    static const GLubyte green[4] = { 0, 255, 0, 255 };
    static const GLfloat blue[4] = { 0, 0, 1, 1 };
    GLuint tex;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, green);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glColor3f(1, 0, 0);
    drawArb(&t, VP, NULL, p);
    CHECK_MSG(near4(p, 0, 255, 0, 255), "REPLACE under a vertex program: " PX, PV(p));
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);

    glEnable(GL_COLOR_SUM);
    drawArb(&t, VP, NULL, p);
    CHECK_MSG(near4(p, 255, 0, 255, 255), "color sum adds result.color.secondary: " PX, PV(p));
    glDisable(GL_COLOR_SUM);

    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogfv(GL_FOG_COLOR, blue);
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 2);
    drawArb(&t, VP, NULL, p);
    CHECK_MSG(near4(p, 128, 0, 128, 255), "fog from result.fogcoord 1 of 0..2: " PX, PV(p));
    glDisable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_EXP);

    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// ARB_vertex_program 2.14.1 and ARB_fragment_program 3.11.1: drawing with an
// enabled program that has no valid string is INVALID_OPERATION
GPU_TEST(gap_compat_programs, arb_drawing_with_an_invalid_enabled_program_is_an_error)
{
    OPEN();
    static const char *BAD = "!!ARBfp1.0\nMOV result.color, nothing;\nEND\n";
    static const GLfloat pos[8] = { -1, -1, 1, -1, 1, 1, -1, 1 };
    GLuint n[2];
    GLenum e;

    glColor3f(1, 1, 1);
    glGenProgramsARB(2, n);
    glBindProgramARB(VPT, n[0]);
    glEnable(VPT);
    mgl_drain_errors();
    glBegin(GL_QUADS);
    glVertex2f(-1, -1); glVertex2f(1, -1); glVertex2f(1, 1); glVertex2f(-1, 1);
    glEnd();
    e = mgl_drain_errors();
    CHECK_MSG(e == GL_INVALID_OPERATION, "Begin with an unloaded vertex program: 0x%x", e);
    pixel(&t, W / 2, H / 2, p);
    CHECK_MSG(near4(p, 0, 0, 0, 0), "drew with an unloaded vertex program: " PX, PV(p));
    glDisable(VPT);

    glBindProgramARB(FPT, n[1]);
    glProgramStringARB(FPT, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(BAD), BAD);
    mgl_drain_errors();
    glEnable(FPT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, pos);
    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
    e = mgl_drain_errors();
    CHECK_MSG(e == GL_INVALID_OPERATION, "DrawArrays with a fragment program that failed to load: 0x%x", e);
    pixel(&t, W / 2, H / 2, p);
    CHECK_MSG(near4(p, 0, 0, 0, 0), "drew with a failed fragment program: " PX, PV(p));
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisable(FPT);

    glBindProgramARB(VPT, 0);
    glBindProgramARB(FPT, 0);
    glDeleteProgramsARB(2, n);
    mgl_drain_errors();
    closeCompat(c, &t);
}

// GL 2.0 interaction in both extensions: a current GLSL program takes the
// place of enabled ARB programs
GPU_TEST(gap_compat_programs, glsl_program_takes_precedence_over_arb_programs)
{
    OPEN();
    static const char *FP = "!!ARBfp1.0\nPARAM r = {1.0, 0.0, 0.0, 1.0};\nMOV result.color, r;\nEND\n";
    static const char *VS = "#version 120\nvoid main() { gl_Position = gl_Vertex; }\n";
    static const char *FS = "#version 120\nvoid main() { gl_FragColor = vec4(0.0, 1.0, 0.0, 1.0); }\n";
    char log[512] = "";
    GLuint v, f, prog;
    GLenum e;

    v = load(VPT, PASS_VP, &e);
    CHECK_EQ_UINT(e, GL_NO_ERROR);
    f = load(FPT, FP, &e);
    CHECK_EQ_UINT(e, GL_NO_ERROR);
    glEnable(VPT);
    glEnable(FPT);
    prog = mgl_build_program(VS, FS, log, sizeof(log));
    CHECK_MSG(prog != 0, "%s", log);

    glUseProgram(prog);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 0, 255, 0, 255), "GLSL over ARB programs: " PX, PV(p));
    glUseProgram(0);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 255, 0, 0, 255), "ARB programs again: " PX, PV(p));

    glDisable(VPT);
    glDisable(FPT);
    glBindProgramARB(VPT, 0);
    glBindProgramARB(FPT, 0);
    glDeleteProgramsARB(1, &v);
    glDeleteProgramsARB(1, &f);
    glDeleteProgram(prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// --- old-style GLSL -----------------------------------------------------------------

// GLSL 1.20 7.5: the matrix uniforms track the fixed-function matrices
GPU_TEST(gap_compat_programs, glsl_builtin_matrix_uniforms)
{
    OPEN();

    someMatrices();
    glslProbe(&t,
              "vec4(gl_NormalMatrix[0][0], -gl_ModelViewMatrixInverse[3][1], gl_ProjectionMatrix[0][0], "
              "gl_TextureMatrix[1][3][0])",
              p);
    CHECK_MSG(near4(p, 128, 64, 191, 153), "normal, modelview inverse, projection, texture[1]: " PX, PV(p));
    glslProbe(&t,
              "vec4(gl_ModelViewMatrixTranspose[0][3], gl_ModelViewProjectionMatrix[0][0] * 0.5, "
              "-gl_ModelViewMatrixInverseTranspose[0][3], gl_ModelViewProjectionMatrix[3][1])",
              p);
    CHECK_MSG(near4(p, 64, 191, 32, 128), "transpose, mvp, inverse transpose: " PX, PV(p));
    identityMatrices();
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// GLSL 1.20 7.5: light, material and light model uniforms
GPU_TEST(gap_compat_programs, glsl_builtin_light_and_material_uniforms)
{
    OPEN();
    static const GLfloat amb1[4] = { 0, 0.25f, 0, 1 }, emission[4] = { 0.5f, 0, 0, 1 };
    static const GLfloat backDiffuse[4] = { 0, 0.25f, 0, 1 }, frontAmbient[4] = { 0.2f, 1, 0.2f, 1 };

    glLightfv(GL_LIGHT1, GL_AMBIENT, amb1);
    glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, 60);
    glLightf(GL_LIGHT1, GL_CONSTANT_ATTENUATION, 0.75f);
    glMaterialf(GL_FRONT, GL_SHININESS, 32);
    glMaterialfv(GL_FRONT, GL_EMISSION, emission);
    glMaterialfv(GL_BACK, GL_DIFFUSE, backDiffuse);
    glMaterialfv(GL_FRONT, GL_AMBIENT, frontAmbient);

    glslProbe(&t,
              "vec4(gl_LightSource[1].ambient.y, gl_LightSource[1].spotCosCutoff, "
              "gl_LightSource[1].constantAttenuation, gl_FrontMaterial.shininess / 128.0)",
              p);
    CHECK_MSG(near4(p, 64, 128, 191, 64), "light 1 ambient, spot cutoff, attenuation, shininess: " PX, PV(p));
    glslProbe(&t,
              "vec4(gl_FrontMaterial.emission.x, gl_BackMaterial.diffuse.y, gl_LightModel.ambient.x, "
              "gl_FrontLightProduct[1].ambient.y)",
              p);
    CHECK_MSG(near4(p, 128, 64, 51, 64), "emission, back diffuse, model ambient, light product: " PX, PV(p));
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// GLSL 1.20 7.5: fog, clip plane (eye space), point, depth range, texture
// environment and texgen plane uniforms
GPU_TEST(gap_compat_programs, glsl_builtin_fog_clip_point_depth_and_texgen_uniforms)
{
    OPEN();
    static const GLfloat fogColour[4] = { 0.25f, 0, 0, 1 }, envColour[4] = { 0, 0, 0.75f, 1 };
    static const GLfloat objS[4] = { 0, 0.5f, 0, 0 }, eyeS[4] = { 0.5f, 0, 0, 0 };
    static const GLdouble plane[4] = { 1, 0, 0, 0 };

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.75f, 0, 0);
    glClipPlane(GL_CLIP_PLANE0, plane);
    glTexGenfv(GL_S, GL_EYE_PLANE, eyeS);
    glLoadIdentity();
    glFogfv(GL_FOG_COLOR, fogColour);
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 2);
    glPointSize(2);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, envColour);
    glTexGenfv(GL_S, GL_OBJECT_PLANE, objS);

    glslProbe(&t, "vec4(gl_Fog.color.x, gl_Fog.scale, -gl_ClipPlane[0].w, gl_Point.size / 8.0)", p);
    CHECK_MSG(near4(p, 64, 128, 191, 64), "fog colour, fog scale, eye clip plane, point size: " PX, PV(p));
    glDepthRange(0.25, 0.75);
    glslProbe(&t,
              "vec4(gl_DepthRange.near, gl_DepthRange.diff, gl_TextureEnvColor[0].z, gl_ObjectPlaneS[0].y)", p);
    glDepthRange(0, 1);
    CHECK_MSG(near4(p, 64, 128, 191, 128), "depth range, texenv colour, object plane: " PX, PV(p));
    glslProbe(&t, "vec4(-gl_EyePlaneS[0].w, gl_Fog.end * 0.25, gl_Fog.density, 1.0)", p);
    CHECK_MSG(near4(p, 96, 128, 255, 255), "eye plane, fog end, fog density: " PX, PV(p));

    glPointSize(1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// GL 4.6 compatibility 12.2.1.1: gl_BackColor colours back faces while
// VERTEX_PROGRAM_TWO_SIDE is enabled
GPU_TEST(gap_compat_programs, glsl_back_colour_with_vertex_program_two_side)
{
    OPEN();
    static const char *VS =
        "#version 120\n"
        "void main() {\n"
        "    gl_Position = gl_Vertex;\n"
        "    gl_FrontColor = vec4(1.0, 0.0, 0.0, 1.0);\n"
        "    gl_BackColor = vec4(0.0, 1.0, 0.0, 1.0);\n"
        "}\n";
    static const char *FS = "#version 120\nvoid main() { gl_FragColor = gl_Color; }\n";
    char log[512] = "";
    GLuint prog = mgl_build_program(VS, FS, log, sizeof(log));

    CHECK_MSG(prog != 0, "%s", log);
    glUseProgram(prog);
    clockwiseQuad();
    pixel(&t, W / 2, H / 2, p);
    CHECK_MSG(near4(p, 255, 0, 0, 255), "back face without two-side: " PX, PV(p));
    glEnable(GL_VERTEX_PROGRAM_TWO_SIDE);
    glClear(GL_COLOR_BUFFER_BIT);
    clockwiseQuad();
    pixel(&t, W / 2, H / 2, p);
    CHECK_MSG(near4(p, 0, 255, 0, 255), "back face with two-side: " PX, PV(p));
    glClear(GL_COLOR_BUFFER_BIT);
    quad();
    pixel(&t, W / 2, H / 2, p);
    CHECK_MSG(near4(p, 255, 0, 0, 255), "front face with two-side: " PX, PV(p));
    glDisable(GL_VERTEX_PROGRAM_TWO_SIDE);
    glUseProgram(0);
    glDeleteProgram(prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// GL 4.6 compatibility 13.1 and 18.1.1: CLAMP_VERTEX_COLOR starts TRUE and
// clamps shader colours; ClampColor turns it off
GPU_TEST(gap_compat_programs, glsl_vertex_colours_follow_clamp_vertex_color)
{
    OPEN();
    static const char *VS =
        "#version 120\n"
        "void main() { gl_Position = gl_Vertex; gl_FrontColor = vec4(2.0, -1.0, 0.5, 1.0); }\n";
    static const char *FS = "#version 120\nvoid main() { gl_FragColor = gl_Color * 0.25 + 0.25; }\n";
    char log[512] = "";
    GLint v = -1;
    GLuint prog = mgl_build_program(VS, FS, log, sizeof(log));

    CHECK_MSG(prog != 0, "%s", log);
    mgl_drain_errors();
    glGetIntegerv(GL_CLAMP_VERTEX_COLOR, &v);
    CHECK_MSG(mgl_drain_errors() == GL_NO_ERROR && v == GL_TRUE, "CLAMP_VERTEX_COLOR starts as %d", v);

    glUseProgram(prog);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 128, 64, 96, 128), "clamped: " PX, PV(p));

    glClampColor(GL_CLAMP_VERTEX_COLOR, GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    drawCentre(&t, p);
    CHECK_MSG(near4(p, 191, 0, 96, 128), "not clamped: " PX, PV(p));
    glClampColor(GL_CLAMP_VERTEX_COLOR, GL_TRUE);
    mgl_drain_errors();

    glUseProgram(0);
    glDeleteProgram(prog);
    closeCompat(c, &t);
}

// GL 4.6 compatibility 11.1.3.11: ftransform gives the fixed-function position
GPU_TEST(gap_compat_programs, glsl_ftransform_matches_fixed_function)
{
    OPEN();
    static const char *VS = "#version 120\nvoid main() { gl_Position = ftransform(); }\n";
    static const char *FS = "#version 120\nvoid main() { gl_FragColor = vec4(0.0, 1.0, 0.0, 1.0); }\n";
    char log[512] = "";
    int red, green;
    GLuint prog = mgl_build_program(VS, FS, log, sizeof(log));

    CHECK_MSG(prog != 0, "%s", log);
    firstPassRed();
    glUseProgram(prog);
    smallQuad();
    glUseProgram(0);
    endPasses();

    countRedGreen(&t, &red, &green);
    CHECK_MSG(red == 0 && green > 100, "second pass missed %d pixels, covered %d", red, green);
    glDeleteProgram(prog);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// GL 4.6 compatibility 10.2 and 11.1.1: the built-in attributes take the
// current values, and generic attributes never alias conventional ones
GPU_TEST(gap_compat_programs, glsl_builtin_attributes_and_no_aliasing_with_generics)
{
    OPEN();
    static const char *VS =
        "#version 120\n"
        "attribute vec4 extra;\n"
        "void main() {\n"
        "    gl_Position = gl_Vertex;\n"
        "    gl_FrontColor = vec4(gl_Color.x, extra.y, 0.0, 1.0);\n"
        "}\n";
    static const char *FS = "#version 120\nvoid main() { gl_FragColor = gl_Color; }\n";
    GLint ok = GL_FALSE;

    glMultiTexCoord2f(GL_TEXTURE1, 0, 0.5f);
    glSecondaryColor3f(0, 0, 0.75f);
    glFogCoordf(0.25f);
    glNormal3f(0.5f, 0, 0);
    glslProbe(&t, "vec4(gl_MultiTexCoord1.y, gl_SecondaryColor.z, gl_FogCoord, gl_Normal.x)", p);
    CHECK_MSG(near4(p, 128, 191, 64, 128), "texcoord 1, secondary colour, fog coord, normal: " PX, PV(p));

    // a generic attribute at location 3, which MooGL also uses for gl_Color
    GLuint vs = glCreateShader(GL_VERTEX_SHADER), fs = glCreateShader(GL_FRAGMENT_SHADER);
    GLuint prog = glCreateProgram();
    glShaderSource(vs, 1, &VS, NULL);
    glCompileShader(vs);
    glShaderSource(fs, 1, &FS, NULL);
    glCompileShader(fs);
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 3, "extra");
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    CHECK_MSG(ok == GL_TRUE, "gl_Color with a generic attribute bound to 3 did not link");
    if (ok)
    {
        glUseProgram(prog);
        glColor4f(0.25f, 0, 0, 1);
        glVertexAttrib4f(3, 0, 0.75f, 0, 1);
        drawCentre(&t, p);
        CHECK_MSG(near4(p, 64, 191, 0, 255), "gl_Color and generic 3 kept apart: " PX, PV(p));
        glUseProgram(0);
    }
    glDeleteProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    closeCompat(c, &t);
}

#endif /* MGL_NO_COMPAT_PROFILE */
