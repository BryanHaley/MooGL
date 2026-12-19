/*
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
 * compat_arb.c
 * MGL
 *
 * GL_ARB_vertex_program and GL_ARB_fragment_program. Each program's text is
 * translated to old-style GLSL (gl_ModelViewMatrix, gl_TexCoord and the rest,
 * which compat_glsl.c handles), and the enabled vertex and fragment programs
 * are linked as a pair when they are first drawn with. A stage without a
 * program gets a simple fixed-function one. Local and environment parameters
 * are uniform arrays written before each draw.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glm_context.h"
#include "compat.h"
#include "mgl_log.h"

#ifdef MGL_COMPAT_CONTEXTS

#define C (ctx->compat)

#ifndef GL_VERTEX_PROGRAM_ARB
#define GL_VERTEX_PROGRAM_ARB 0x8620
#define GL_FRAGMENT_PROGRAM_ARB 0x8804
#define GL_PROGRAM_FORMAT_ASCII_ARB 0x8875
#define GL_PROGRAM_LENGTH_ARB 0x8627
#define GL_PROGRAM_STRING_ARB 0x8628
#define GL_PROGRAM_FORMAT_ARB 0x8876
#define GL_PROGRAM_BINDING_ARB 0x8677
#define GL_PROGRAM_ERROR_POSITION_ARB 0x864B
#define GL_CURRENT_MATRIX_STACK_DEPTH_ARB 0x8640
#define GL_MAX_PROGRAM_MATRIX_STACK_DEPTH_ARB 0x862E
#define GL_MAX_PROGRAM_MATRICES_ARB 0x862F
#define GL_MAX_TEXTURE_COORDS_ARB 0x8871
#define GL_PROGRAM_ALU_INSTRUCTIONS_ARB 0x8805
#define GL_MAX_PROGRAM_NATIVE_TEX_INDIRECTIONS_ARB 0x8810
#define GL_PROGRAM_INSTRUCTIONS_ARB 0x88A0
#define GL_MAX_PROGRAM_NATIVE_ADDRESS_REGISTERS_ARB 0x88B3
#define GL_MAX_PROGRAM_LOCAL_PARAMETERS_ARB 0x88B4
#define GL_MAX_PROGRAM_ENV_PARAMETERS_ARB 0x88B5
#define GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB 0x88B6
#endif

#define ARB_PARAMS MGL_ARB_PARAMS
#define VP 0
#define FP 1

extern Program *findProgram(GLMContext ctx, GLuint program);
GLuint mglCreateProgram(GLMContext ctx);
void mglDeleteProgram(GLMContext ctx, GLuint program);
void mglLinkProgram(GLMContext ctx, GLuint program);
void mglAttachShader(GLMContext ctx, GLuint program, GLuint shader);
GLuint mglCreateShader(GLMContext ctx, GLenum type);
void mglDeleteShader(GLMContext ctx, GLuint shader);
void mglShaderSource(GLMContext ctx, GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length);
void mglCompileShader(GLMContext ctx, GLuint shader);
void mglGetProgramInfoLog(GLMContext ctx, GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
void mglBindAttribLocation(GLMContext ctx, GLuint program, GLuint index, const GLchar *name);
GLint mglGetUniformLocation(GLMContext ctx, GLuint program, const GLchar *name);
void mglProgramUniform4fv(GLMContext ctx, GLuint program, GLint location, GLsizei count, const GLfloat *value);
void mglProgramUniform1i(GLMContext ctx, GLuint program, GLint location, GLint v0);

typedef struct MGLArbProgram_t {
    GLuint name;
    GLenum target;
    char *text;
    GLint length;
    char *glsl;                // NULL until a string loads
    GLuint serial;             // bumped when the string changes
    GLfloat local[ARB_PARAMS][4];
    int nlocal, nenv;          // how many of each the program reads
    int instructions, alu, tex, temps, params, attribs, address;
    GLuint samplers;           // the units it samples
    GLuint generic;            // vertex.attrib[n] that are not aliased to a built-in
} MGLArbProgram;

typedef struct MGLArbLink_t {
    struct MGLArbLink_t *next;
    MGLArbProgram *stage[2];
    GLuint serial[2];
    uint8_t ff_key[512];       // the fixed-function stage's key, when one stage has no program
    MGLFFProgram *ff;
    GLuint name;
    Program *prog;
    GLint loc_local[2], loc_env[2];
    GLuint written;            // C->arb_serial when the parameters were last written
} MGLArbLink;

// --- the translator -----------------------------------------------------------------

typedef struct {
    char *s;
    size_t len, cap;
} Str;

static void add(Str *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void add(Str *b, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;

    if (b->len + n + 1 > b->cap)
    {
        size_t cap = (b->len + n + 1) * 2 + 256;
        char *s = (char *)realloc(b->s, cap);
        if (s == NULL)
            return;
        b->s = s;
        b->cap = cap;
    }

    va_start(ap, fmt);
    vsnprintf(b->s + b->len, b->cap - b->len, fmt, ap);
    va_end(ap);
    b->len += n;
}

enum { SYM_TEMP, SYM_ADDRESS, SYM_ATTRIB, SYM_PARAM, SYM_OUTPUT };

typedef struct {
    char name[64];
    int kind;
    int size;            // PARAM arrays; 0 for a single value
    char expr[128];      // what an ATTRIB or OUTPUT stands for
} Sym;

#define MAX_SYMS 512
#define MAX_OUTPUTS 32

typedef struct {
    const char *src, *p, *end;
    int stage;
    bool error;
    int error_pos;
    char error_msg[256];

    Sym syms[MAX_SYMS];
    int nsyms;

    Str decls, body;
    bool position_invariant;
    int fog;                   // 0, or GL_EXP, GL_EXP2, GL_LINEAR
    int max_local, max_env;
    GLuint samplers;
    int sampler_target[16];    // the sampler type used for each unit
    GLuint generic;
    GLuint outputs;            // which of out_names the program writes
    int instructions, alu, tex, temps, params, attribs, address;
    GLuint conv_slots, gen_slots;  // vertex attributes bound by name and as vertex.attrib[n]
    GLuint frag_slots;             // fragment attributes used
    bool need_lit, need_log;
} Parser;

// the outputs, written to local copies and stored at the end of main
static const char *out_names[] = {
    "gl_Position", "gl_FrontColor", "gl_FrontSecondaryColor", "gl_BackColor", "gl_BackSecondaryColor",
    "gl_FogFragCoord", "gl_PointSize", "gl_FragColor", "gl_FragDepth",
    "gl_TexCoord[0]", "gl_TexCoord[1]", "gl_TexCoord[2]", "gl_TexCoord[3]",
    "gl_TexCoord[4]", "gl_TexCoord[5]", "gl_TexCoord[6]", "gl_TexCoord[7]",
    "gl_FragData[0]", "gl_FragData[1]", "gl_FragData[2]", "gl_FragData[3]",
    "gl_FragData[4]", "gl_FragData[5]", "gl_FragData[6]", "gl_FragData[7]",
};
enum { O_POS, O_COL0, O_COL1, O_BCOL0, O_BCOL1, O_FOG, O_PSIZE, O_FRAG, O_DEPTH, O_TEX0 = 9, O_DATA0 = 17, O_COUNT = 25 };

static void fail(Parser *ps, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void fail(Parser *ps, const char *fmt, ...)
{
    va_list ap;

    if (ps->error)
        return;

    ps->error = true;
    ps->error_pos = (int)(ps->p - ps->src);
    va_start(ap, fmt);
    vsnprintf(ps->error_msg, sizeof(ps->error_msg), fmt, ap);
    va_end(ap);
}

static void skip(Parser *ps)
{
    for (;;)
    {
        while (ps->p < ps->end && isspace((unsigned char)*ps->p))
            ps->p++;
        if (ps->p < ps->end && *ps->p == '#')
        {
            while (ps->p < ps->end && *ps->p != '\n')
                ps->p++;
            continue;
        }
        return;
    }
}

// the next word: an identifier, or 1D, 2D and the like
static bool word(Parser *ps, char *out, size_t cap)
{
    const char *s;
    size_t n;

    skip(ps);
    s = ps->p;

    if (s < ps->end && isdigit((unsigned char)*s) && s + 1 < ps->end && s[1] == 'D' &&
        (s + 2 >= ps->end || !isalnum((unsigned char)s[2])))
    {
        ps->p += 2;
    }
    else
    {
        if (s >= ps->end || !(isalpha((unsigned char)*s) || *s == '_' || *s == '$'))
            return false;
        while (ps->p < ps->end && (isalnum((unsigned char)*ps->p) || *ps->p == '_' || *ps->p == '$'))
            ps->p++;
    }

    n = (size_t)(ps->p - s);
    if (n >= cap)
        n = cap - 1;
    memcpy(out, s, n);
    out[n] = 0;
    return true;
}

static bool peek(Parser *ps, char c)
{
    skip(ps);
    return ps->p < ps->end && *ps->p == c;
}

static bool accept(Parser *ps, char c)
{
    if (!peek(ps, c))
        return false;
    ps->p++;
    return true;
}

static void expect(Parser *ps, char c)
{
    if (!accept(ps, c))
        fail(ps, "expected '%c'", c);
}

static bool peekRange(Parser *ps)
{
    skip(ps);
    return ps->p + 1 < ps->end && ps->p[0] == '.' && ps->p[1] == '.';
}

static bool number(Parser *ps, double *out)
{
    char *e;

    skip(ps);
    if (ps->p >= ps->end || !(isdigit((unsigned char)*ps->p) || *ps->p == '.'))
        return false;
    if (*ps->p == '.' && !(ps->p + 1 < ps->end && isdigit((unsigned char)ps->p[1])))
        return false;

    *out = strtod(ps->p, &e);
    if (e == ps->p)
        return false;
    ps->p = e;
    return true;
}

// digits only, so the "5" of "5..6" leaves the range's dots
static int integer(Parser *ps)
{
    int n = 0;

    skip(ps);
    if (ps->p >= ps->end || !isdigit((unsigned char)*ps->p))
    {
        fail(ps, "expected a number");
        return 0;
    }
    while (ps->p < ps->end && isdigit((unsigned char)*ps->p))
        n = n * 10 + (*ps->p++ - '0');
    return n;
}

static Sym *findSym(Parser *ps, const char *name)
{
    for (int i = ps->nsyms - 1; i >= 0; i--)
        if (!strcmp(ps->syms[i].name, name))
            return &ps->syms[i];
    return NULL;
}

static Sym *newSym(Parser *ps, const char *name, int kind)
{
    Sym *s;

    if (findSym(ps, name))
    {
        fail(ps, "'%s' declared twice", name);
        return NULL;
    }
    if (ps->nsyms == MAX_SYMS)
    {
        fail(ps, "too many names");
        return NULL;
    }

    s = &ps->syms[ps->nsyms++];
    memset(s, 0, sizeof(*s));
    snprintf(s->name, sizeof(s->name), "%s", name);
    s->kind = kind;
    return s;
}

static void fmtFloat(char *out, size_t cap, double v)
{
    snprintf(out, cap, "%.9g", v);
    if (!strpbrk(out, ".eEn"))
        strncat(out, ".0", cap - strlen(out) - 1);
}

// "[n]", optional, for names like texcoord[n]; def when absent
static int optIndex(Parser *ps, int def)
{
    if (!accept(ps, '['))
        return def;
    int n = integer(ps);
    expect(ps, ']');
    return n;
}

// a constant: a scalar, or a vector of one to four; a scalar replicates
static bool constant(Parser *ps, char *out, size_t cap, bool scalar_replicates)
{
    double v[4] = { 0, 0, 0, 1 };
    int n = 0;
    bool neg = false;
    char f[4][40];

    skip(ps);
    if (accept(ps, '{'))
    {
        do
        {
            neg = accept(ps, '-');
            if (!neg)
                accept(ps, '+');
            if (n == 4 || !number(ps, &v[n]))
            {
                fail(ps, "bad vector constant");
                return false;
            }
            if (neg)
                v[n] = -v[n];
            n++;
        } while (accept(ps, ','));
        expect(ps, '}');
    }
    else
    {
        const char *save = ps->p;
        neg = accept(ps, '-');
        if (!neg)
            accept(ps, '+');
        if (!number(ps, &v[0]))
        {
            ps->p = save;
            return false;
        }
        if (neg)
            v[0] = -v[0];
        if (scalar_replicates)
            v[1] = v[2] = v[3] = v[0];
    }

    for (int i = 0; i < 4; i++)
        fmtFloat(f[i], sizeof(f[i]), v[i]);
    snprintf(out, cap, "vec4(%s, %s, %s, %s)", f[0], f[1], f[2], f[3]);
    return true;
}

// one row of a matrix: ARB rows are GLSL's rows, so a plain matrix gives
// vec4(m[0][i], m[1][i], ...) and a transposed one its column m[i]
static void matrixRow(char *out, size_t cap, const char *m, bool columns, int row)
{
    if (columns)
        snprintf(out, cap, "%s[%d]", m, row);
    else
        snprintf(out, cap, "vec4(%s[0][%d], %s[1][%d], %s[2][%d], %s[3][%d])", m, row, m, row, m, row, m, row);
}

typedef struct {
    char e[4][640];   // up to four vec4 expressions
    int n;
} Items;

static void bindingMatrix(Parser *ps, Items *it, bool single)
{
    char what[32], mod[32] = "", m[96];
    int unit = 0, first = 0, last = 3;
    bool columns = false;

    expect(ps, '.');
    if (!word(ps, what, sizeof(what)))
    {
        fail(ps, "expected a matrix");
        return;
    }
    if (!strcmp(what, "modelview") || !strcmp(what, "texture") || !strcmp(what, "palette") ||
        !strcmp(what, "program"))
        unit = optIndex(ps, 0);

    while (accept(ps, '.'))
    {
        char w[32];
        if (!word(ps, w, sizeof(w)))
            break;
        if (!strcmp(w, "row"))
        {
            expect(ps, '[');
            first = last = integer(ps);
            skip(ps);
            if (peekRange(ps))
            {
                ps->p += 2;
                last = integer(ps);
            }
            expect(ps, ']');
            break;
        }
        snprintf(mod, sizeof(mod), "%s", w);
    }

    const char *inv = (!strcmp(mod, "inverse") || !strcmp(mod, "invtrans")) ? "Inverse" : "";
    columns = !strcmp(mod, "transpose") || !strcmp(mod, "invtrans");

    if (!strcmp(what, "modelview"))
        snprintf(m, sizeof(m), "gl_ModelViewMatrix%s", inv);
    else if (!strcmp(what, "projection"))
        snprintf(m, sizeof(m), "gl_ProjectionMatrix%s", inv);
    else if (!strcmp(what, "mvp"))
        snprintf(m, sizeof(m), "gl_ModelViewProjectionMatrix%s", inv);
    else if (!strcmp(what, "texture"))
        snprintf(m, sizeof(m), "gl_TextureMatrix%s[%d]", inv, unit & 7);
    else if (!strcmp(what, "program"))
        snprintf(m, sizeof(m), "gl_MGLProgramMatrix%s[%d]", inv, unit & 7);
    else
        snprintf(m, sizeof(m), "mat4(1.0)");   // palette matrices are not kept

    if (single && first != last)
        fail(ps, "a single parameter can't hold several rows");

    it->n = 0;
    for (int r = first; r <= last && it->n < 4; r++)
        matrixRow(it->e[it->n++], sizeof(it->e[0]), m, columns, r & 3);
}

static const char *face(Parser *ps, char *w, size_t cap)
{
    // an optional .front or .back, after which w holds the next word
    if (!strcmp(w, "front") || !strcmp(w, "back"))
    {
        bool back = !strcmp(w, "back");
        expect(ps, '.');
        word(ps, w, cap);
        return back ? "Back" : "Front";
    }
    return "Front";
}

// a state.* binding
static void bindingState(Parser *ps, Items *it, bool single)
{
    char w[32], v[32];
    char *e = it->e[0];
    size_t cap = sizeof(it->e[0]);

    it->n = 1;
    expect(ps, '.');
    word(ps, w, sizeof(w));

    if (!strcmp(w, "matrix"))
    {
        bindingMatrix(ps, it, single);
        return;
    }

    if (!strcmp(w, "material"))
    {
        expect(ps, '.');
        word(ps, v, sizeof(v));
        const char *f = face(ps, v, sizeof(v));
        if (!strcmp(v, "shininess"))
            snprintf(e, cap, "vec4(gl_%sMaterial.shininess, 0.0, 0.0, 1.0)", f);
        else
            snprintf(e, cap, "gl_%sMaterial.%s", f, v);
        return;
    }

    if (!strcmp(w, "light"))
    {
        int n = optIndex(ps, 0) & 7;
        expect(ps, '.');
        word(ps, v, sizeof(v));
        if (!strcmp(v, "attenuation"))
            snprintf(e, cap, "vec4(gl_LightSource[%d].constantAttenuation, gl_LightSource[%d].linearAttenuation, "
                     "gl_LightSource[%d].quadraticAttenuation, gl_LightSource[%d].spotExponent)", n, n, n, n);
        else if (!strcmp(v, "spot"))
        {
            expect(ps, '.');
            word(ps, v, sizeof(v));
            snprintf(e, cap, "vec4(gl_LightSource[%d].spotDirection, gl_LightSource[%d].spotCosCutoff)", n, n);
        }
        else if (!strcmp(v, "half"))
            snprintf(e, cap, "vec4(gl_LightSource[%d].halfVector.xyz, 1.0)", n);
        else
            snprintf(e, cap, "gl_LightSource[%d].%s", n, v);
        return;
    }

    if (!strcmp(w, "lightmodel"))
    {
        expect(ps, '.');
        word(ps, v, sizeof(v));
        const char *f = face(ps, v, sizeof(v));
        if (!strcmp(v, "scenecolor"))
            snprintf(e, cap, "gl_%sLightModelProduct.sceneColor", f);
        else
            snprintf(e, cap, "gl_LightModel.ambient");
        return;
    }

    if (!strcmp(w, "lightprod"))
    {
        int n = optIndex(ps, 0) & 7;
        expect(ps, '.');
        word(ps, v, sizeof(v));
        const char *f = face(ps, v, sizeof(v));
        snprintf(e, cap, "gl_%sLightProduct[%d].%s", f, n, v);
        return;
    }

    if (!strcmp(w, "texgen"))
    {
        int n = optIndex(ps, 0) & 7;
        char c[8];
        expect(ps, '.');
        word(ps, v, sizeof(v));
        expect(ps, '.');
        word(ps, c, sizeof(c));
        snprintf(e, cap, "gl_%sPlane%c[%d]", !strcmp(v, "eye") ? "Eye" : "Object", toupper((unsigned char)c[0]), n);
        return;
    }

    if (!strcmp(w, "fog"))
    {
        expect(ps, '.');
        word(ps, v, sizeof(v));
        if (!strcmp(v, "color"))
            snprintf(e, cap, "gl_Fog.color");
        else
            snprintf(e, cap, "vec4(gl_Fog.density, gl_Fog.start, gl_Fog.end, gl_Fog.scale)");
        return;
    }

    if (!strcmp(w, "clip"))
    {
        int n = optIndex(ps, 0) & 7;
        expect(ps, '.');
        word(ps, v, sizeof(v));
        snprintf(e, cap, "gl_ClipPlane[%d]", n);
        return;
    }

    if (!strcmp(w, "point"))
    {
        expect(ps, '.');
        word(ps, v, sizeof(v));
        if (!strcmp(v, "size"))
            snprintf(e, cap, "vec4(gl_Point.size, gl_Point.sizeMin, gl_Point.sizeMax, gl_Point.fadeThresholdSize)");
        else
            snprintf(e, cap, "vec4(gl_Point.distanceConstantAttenuation, gl_Point.distanceLinearAttenuation, "
                     "gl_Point.distanceQuadraticAttenuation, 1.0)");
        return;
    }

    if (!strcmp(w, "texenv"))
    {
        int n = optIndex(ps, 0) & 7;
        expect(ps, '.');
        word(ps, v, sizeof(v));
        snprintf(e, cap, "gl_TextureEnvColor[%d]", n);
        return;
    }

    if (!strcmp(w, "depth"))
    {
        expect(ps, '.');
        word(ps, v, sizeof(v));
        snprintf(e, cap, "vec4(gl_DepthRange.near, gl_DepthRange.far, gl_DepthRange.diff, 1.0)");
        return;
    }

    fail(ps, "unknown state '%s'", w);
}

// program.local[...] or program.env[...]
static void bindingProgram(Parser *ps, Items *it, bool single, bool allow_range)
{
    char w[16];
    int first, last;
    const char *stage = ps->stage == VP ? "V" : "F";

    expect(ps, '.');
    word(ps, w, sizeof(w));
    bool local = !strcmp(w, "local");
    if (!local && strcmp(w, "env"))
    {
        fail(ps, "expected program.local or program.env");
        return;
    }

    expect(ps, '[');
    first = last = integer(ps);
    if (peekRange(ps))
    {
        ps->p += 2;
        last = integer(ps);
        if (single || !allow_range)
            fail(ps, "a range where one parameter goes");
    }
    expect(ps, ']');

    if (first < 0 || last < first || last >= ARB_PARAMS)
    {
        fail(ps, "parameter out of range");
        return;
    }

    int *max = local ? &ps->max_local : &ps->max_env;
    if (last + 1 > *max)
        *max = last + 1;

    it->n = last - first + 1;
    if (it->n > 4)
        it->n = 0;   // the caller takes long ranges itself
    for (int i = 0; i < it->n; i++)
        snprintf(it->e[i], sizeof(it->e[i]), "mgl_arb%s%s[%d]", stage, local ? "L" : "E", first + i);
}

// vertex.* in a vertex program, fragment.* in a fragment program
static bool bindingAttrib(Parser *ps, const char *w, char *e, size_t cap)
{
    char v[32];

    if (ps->stage == VP && !strcmp(w, "vertex"))
    {
        expect(ps, '.');
        word(ps, v, sizeof(v));
        int slot = -1;

        if (!strcmp(v, "position"))
            snprintf(e, cap, "gl_Vertex"), slot = 0;
        else if (!strcmp(v, "normal"))
            snprintf(e, cap, "vec4(gl_Normal, 1.0)"), slot = 2;
        else if (!strcmp(v, "color"))
        {
            bool secondary = false;
            if (accept(ps, '.'))
            {
                word(ps, v, sizeof(v));
                secondary = !strcmp(v, "secondary");
            }
            snprintf(e, cap, secondary ? "gl_SecondaryColor" : "gl_Color");
            slot = secondary ? 4 : 3;
        }
        else if (!strcmp(v, "fogcoord"))
            snprintf(e, cap, "vec4(gl_FogCoord, 0.0, 0.0, 1.0)"), slot = 5;
        else if (!strcmp(v, "texcoord"))
        {
            int n = optIndex(ps, 0) & 7;
            snprintf(e, cap, "gl_MultiTexCoord%d", n);
            slot = 8 + n;
        }
        else if (!strcmp(v, "attrib"))
        {
            int n = optIndex(ps, 0) & 15;
            ps->gen_slots |= 1u << n;
            // only attribute 0 is shared, with the vertex; the rest are
            // generic attributes of their own (GL 4.6 compatibility 10.2)
            if (n == 0)
                snprintf(e, cap, "gl_Vertex");
            else
            {
                ps->generic |= 1u << n;
                snprintf(e, cap, "mgl_arbAttrib%d", n);
            }
        }
        else if (!strcmp(v, "weight") || !strcmp(v, "matrixindex"))
        {
            optIndex(ps, 0);
            snprintf(e, cap, "vec4(1.0, 0.0, 0.0, 0.0)");
            slot = 1;
        }
        else
            fail(ps, "unknown vertex attribute '%s'", v);
        if (slot >= 0)
            ps->conv_slots |= 1u << slot;
        // ARB_vertex_program 2.14.3: a name and the generic attribute it aliases can't both be bound
        if (ps->conv_slots & ps->gen_slots)
            fail(ps, "vertex.attrib[%d] aliases an attribute already bound",
                 __builtin_ctz(ps->conv_slots & ps->gen_slots));
        return true;
    }

    if (ps->stage == FP && !strcmp(w, "fragment"))
    {
        expect(ps, '.');
        word(ps, v, sizeof(v));
        if (!strcmp(v, "color"))
        {
            bool secondary = false;
            if (accept(ps, '.'))
            {
                word(ps, v, sizeof(v));
                secondary = !strcmp(v, "secondary");
            }
            snprintf(e, cap, secondary ? "gl_SecondaryColor" : "gl_Color");
            ps->frag_slots |= secondary ? 2u : 1u;
        }
        else if (!strcmp(v, "texcoord"))
        {
            int n = optIndex(ps, 0) & 7;
            snprintf(e, cap, "gl_TexCoord[%d]", n);
            ps->frag_slots |= 4u << n;
        }
        else if (!strcmp(v, "fogcoord"))
            snprintf(e, cap, "vec4(gl_FogFragCoord, 0.0, 0.0, 1.0)"), ps->frag_slots |= 1u << 10;
        else if (!strcmp(v, "position"))
            snprintf(e, cap, "gl_FragCoord"), ps->frag_slots |= 1u << 11;
        else
            fail(ps, "unknown fragment attribute '%s'", v);
        return true;
    }

    return false;
}

// result.*: the index of an output in out_names
static int bindingResult(Parser *ps)
{
    char v[32];

    expect(ps, '.');
    word(ps, v, sizeof(v));

    if (ps->stage == VP)
    {
        if (!strcmp(v, "position"))
        {
            // ARB_vertex_program 2.14.4.5.1: the GL computes it
            if (ps->position_invariant)
                fail(ps, "result.position is written under ARB_position_invariant");
            return O_POS;
        }
        if (!strcmp(v, "fogcoord"))
            return O_FOG;
        if (!strcmp(v, "pointsize"))
            return O_PSIZE;
        if (!strcmp(v, "texcoord"))
            return O_TEX0 + (optIndex(ps, 0) & 7);
        if (!strcmp(v, "color"))
        {
            bool back = false, secondary = false;
            // .front/.back then .primary/.secondary, each optional; a write mask
            // may follow, so stop at anything else
            while (peek(ps, '.'))
            {
                const char *save = ps->p;
                char w[16];
                ps->p++;
                if (!word(ps, w, sizeof(w)))
                {
                    ps->p = save;
                    break;
                }
                if (!strcmp(w, "back"))
                    back = true;
                else if (!strcmp(w, "secondary"))
                    secondary = true;
                else if (strcmp(w, "front") && strcmp(w, "primary"))
                {
                    ps->p = save;
                    break;
                }
            }
            return back ? (secondary ? O_BCOL1 : O_BCOL0) : (secondary ? O_COL1 : O_COL0);
        }
    }
    else
    {
        if (!strcmp(v, "color"))
        {
            if (accept(ps, '['))
            {
                int n = integer(ps);
                expect(ps, ']');
                return O_DATA0 + (n & 7);
            }
            return O_FRAG;
        }
        if (!strcmp(v, "depth"))
            return O_DEPTH;
    }

    fail(ps, "unknown result '%s'", v);
    return O_POS;
}

static const char *outVar(int o)
{
    static char names[O_COUNT][12];
    snprintf(names[o], sizeof(names[o]), "o_%d", o);
    return names[o];
}

// a parameter binding for a PARAM, or one used in place
static bool paramBinding(Parser *ps, Items *it, bool single, bool allow_range)
{
    const char *save = ps->p;
    char w[32];

    it->n = 1;
    // a bare scalar is {s, s, s, s} wherever it appears
    if (constant(ps, it->e[0], sizeof(it->e[0]), true))
        return true;

    if (!word(ps, w, sizeof(w)))
        return false;

    if (!strcmp(w, "state"))
    {
        bindingState(ps, it, single);
        return true;
    }
    if (!strcmp(w, "program"))
    {
        bindingProgram(ps, it, single, allow_range);
        return true;
    }

    ps->p = save;
    return false;
}

static void declare(Parser *ps)
{
    char kind[16], name[64];

    word(ps, kind, sizeof(kind));

    if (!strcmp(kind, "TEMP") || !strcmp(kind, "ADDRESS"))
    {
        bool address = !strcmp(kind, "ADDRESS");
        do
        {
            if (!word(ps, name, sizeof(name)))
            {
                fail(ps, "expected a name");
                return;
            }
            if (!newSym(ps, name, address ? SYM_ADDRESS : SYM_TEMP))
                return;
            if (address)
            {
                add(&ps->body, "    ivec4 a_%s = ivec4(0);\n", name);
                ps->address++;
            }
            else
            {
                add(&ps->body, "    vec4 a_%s = vec4(0.0);\n", name);
                ps->temps++;
            }
        } while (accept(ps, ','));
        return;
    }

    if (!word(ps, name, sizeof(name)))
    {
        fail(ps, "expected a name");
        return;
    }

    if (!strcmp(kind, "ALIAS"))
    {
        char target[64];
        expect(ps, '=');
        // Apple's GL also took a binding or a constant here, as QuickTime 7 uses.
        if (peek(ps, '{'))
        {
            Items it;
            Sym *s = newSym(ps, name, SYM_PARAM);
            if (s == NULL)
                return;
            if (!paramBinding(ps, &it, true, false) || it.n != 1)
            {
                fail(ps, "expected a parameter");
                return;
            }
            add(&ps->body, "    vec4 a_%s = %s;\n", name, it.e[0]);
            ps->params++;
            return;
        }
        word(ps, target, sizeof(target));
        Sym *t = findSym(ps, target);
        if (t == NULL && (!strcmp(target, "fragment") || !strcmp(target, "vertex")))
        {
            Sym *s = newSym(ps, name, SYM_ATTRIB);
            if (s == NULL)
                return;
            if (!bindingAttrib(ps, target, s->expr, sizeof(s->expr)))
                fail(ps, "expected an attribute");
            return;
        }
        if (t == NULL)
        {
            fail(ps, "unknown name '%s'", target);
            return;
        }
        Sym copy = *t;
        Sym *s = newSym(ps, name, copy.kind);
        if (s)
        {
            *s = copy;
            snprintf(s->name, sizeof(s->name), "%s", name);
            if (copy.kind != SYM_ATTRIB && copy.kind != SYM_OUTPUT)
                snprintf(s->expr, sizeof(s->expr), "a_%s", target);
        }
        return;
    }

    if (!strcmp(kind, "ATTRIB"))
    {
        char w[32];
        Sym *s;
        expect(ps, '=');
        word(ps, w, sizeof(w));
        if ((s = newSym(ps, name, SYM_ATTRIB)) == NULL)
            return;
        if (!bindingAttrib(ps, w, s->expr, sizeof(s->expr)))
            fail(ps, "expected an attribute");
        return;
    }

    if (!strcmp(kind, "OUTPUT"))
    {
        char w[32];
        Sym *s;
        expect(ps, '=');
        word(ps, w, sizeof(w));
        if (strcmp(w, "result"))
        {
            fail(ps, "expected result");
            return;
        }
        if ((s = newSym(ps, name, SYM_OUTPUT)) == NULL)
            return;
        int o = bindingResult(ps);
        snprintf(s->expr, sizeof(s->expr), "%d", o);
        return;
    }

    if (!strcmp(kind, "PARAM"))
    {
        int size = 0;
        bool array = false;
        Sym *s;

        if (accept(ps, '['))
        {
            array = true;
            if (!peek(ps, ']'))
                size = integer(ps);
            expect(ps, ']');
        }
        expect(ps, '=');

        if ((s = newSym(ps, name, SYM_PARAM)) == NULL)
            return;

        if (!array)
        {
            Items it;
            if (!paramBinding(ps, &it, true, false) || it.n != 1)
            {
                fail(ps, "expected a parameter");
                return;
            }
            add(&ps->body, "    vec4 a_%s = %s;\n", name, it.e[0]);
            ps->params++;
            return;
        }

        // the entries go into a local array, which relative addressing can index
        Str init = { 0 };
        int count = 0;

        expect(ps, '{');
        do
        {
            Items it;
            const char *save = ps->p;
            char w[16];

            // program.local and env ranges of any length, entry by entry
            if (word(ps, w, sizeof(w)) && !strcmp(w, "program"))
            {
                char lw[16];
                int first, last;
                expect(ps, '.');
                word(ps, lw, sizeof(lw));
                bool local = !strcmp(lw, "local");
                expect(ps, '[');
                first = last = integer(ps);
                if (peekRange(ps))
                {
                    ps->p += 2;
                    last = integer(ps);
                }
                expect(ps, ']');
                if (first < 0 || last < first || last >= ARB_PARAMS)
                {
                    fail(ps, "parameter out of range");
                    break;
                }
                int *max = local ? &ps->max_local : &ps->max_env;
                if (last + 1 > *max)
                    *max = last + 1;
                for (int i = first; i <= last; i++)
                    add(&init, "    a_%s[%d] = mgl_arb%s%s[%d];\n", name, count++, ps->stage == VP ? "V" : "F",
                        local ? "L" : "E", i);
                continue;
            }
            ps->p = save;

            if (!paramBinding(ps, &it, false, true))
            {
                fail(ps, "expected a parameter");
                break;
            }
            for (int i = 0; i < it.n; i++)
                add(&init, "    a_%s[%d] = %s;\n", name, count++, it.e[i]);
        } while (accept(ps, ','));
        expect(ps, '}');

        if (size && size != count)
            fail(ps, "'%s' has %d entries, not %d", name, count, size);
        s->size = count;
        ps->params += count;
        if (count)
        {
            add(&ps->body, "    vec4 a_%s[%d];\n", name, count);
            if (init.s)
                add(&ps->body, "%s", init.s);
        }
        free(init.s);
        return;
    }

    fail(ps, "unknown declaration '%s'", kind);
}

// a swizzle or write mask after '.'; returns its letters as xyzw, or "" when none
static void suffix(Parser *ps, char *out, bool mask)
{
    const char *save = ps->p;
    char w[8];

    out[0] = 0;
    if (!accept(ps, '.'))
        return;
    if (!word(ps, w, sizeof(w)))
    {
        ps->p = save;
        return;
    }

    size_t n = strlen(w);
    for (size_t i = 0; i < n; i++)
    {
        char c = w[i];
        switch (c)
        {
            case 'x': case 'r': out[i] = 'x'; break;
            case 'y': case 'g': out[i] = 'y'; break;
            case 'z': case 'b': out[i] = 'z'; break;
            case 'w': case 'a': out[i] = 'w'; break;
            default:
                ps->p = save;
                out[0] = 0;
                return;
        }
    }
    out[n] = 0;

    if (!mask && n != 1 && n != 4)
        fail(ps, "a swizzle takes one or four components");
}

// a source operand as a vec4 expression
static void source(Parser *ps, char *out, size_t cap)
{
    bool neg = false;
    char base[700], sw[8];
    Items it;
    char w[64];

    neg = accept(ps, '-');
    if (!neg)
        accept(ps, '+');

    const char *save = ps->p;
    if (paramBinding(ps, &it, false, false))
    {
        if (it.n != 1)
        {
            fail(ps, "expected one parameter");
            return;
        }
        snprintf(base, sizeof(base), "%s", it.e[0]);
        ps->params++;
    }
    else if (word(ps, w, sizeof(w)))
    {
        Sym *s;
        if (bindingAttrib(ps, w, base, sizeof(base)))
            ;
        else if ((s = findSym(ps, w)) != NULL)
        {
            const char *nm = s->expr[0] && s->kind != SYM_ATTRIB ? s->expr : NULL;
            char var[80];

            if (s->kind == SYM_ATTRIB)
                snprintf(var, sizeof(var), "%s", s->expr);
            else if (nm)
                snprintf(var, sizeof(var), "%s", nm);
            else
                snprintf(var, sizeof(var), "a_%s", s->name);

            if (s->kind == SYM_OUTPUT || s->kind == SYM_ADDRESS)
                fail(ps, "'%s' can't be read", w);

            if (s->kind == SYM_PARAM && s->size)
            {
                expect(ps, '[');
                char aw[64];
                const char *before = ps->p;
                if (word(ps, aw, sizeof(aw)))
                {
                    Sym *a = findSym(ps, aw);
                    char comp[8];
                    int off = 0;
                    if (a == NULL || a->kind != SYM_ADDRESS)
                    {
                        fail(ps, "expected an address register");
                        return;
                    }
                    suffix(ps, comp, true);
                    if (accept(ps, '+'))
                        off = integer(ps);
                    else if (accept(ps, '-'))
                        off = -integer(ps);
                    snprintf(base, sizeof(base), "%s[clamp(a_%s.x + %d, 0, %d)]", var, aw, off, s->size - 1);
                }
                else
                {
                    ps->p = before;
                    int n = integer(ps);
                    if (n < 0 || n >= s->size)
                        fail(ps, "index %d out of range", n);
                    snprintf(base, sizeof(base), "%s[%d]", var, n);
                }
                expect(ps, ']');
            }
            else
                snprintf(base, sizeof(base), "%s", var);
        }
        else
        {
            ps->p = save;
            fail(ps, "unknown name '%s'", w);
            return;
        }
    }
    else
    {
        fail(ps, "expected an operand");
        return;
    }

    suffix(ps, sw, false);
    if (strlen(sw) == 1)
        snprintf(out, cap, "%s(%s).%c%c%c%c", neg ? "-" : "", base, sw[0], sw[0], sw[0], sw[0]);
    else if (sw[0])
        snprintf(out, cap, "%s(%s).%s", neg ? "-" : "", base, sw);
    else
        snprintf(out, cap, "%s(%s)", neg ? "-" : "", base);
}

// SWZ's extended swizzle: four of 0, 1, x, y, z, w, each maybe negated
static void extSwizzle(Parser *ps, const char *src, char *out, size_t cap)
{
    char comp[4][64];

    for (int i = 0; i < 4; i++)
    {
        char w[8];
        bool neg = false;

        if (i)
            expect(ps, ',');
        neg = accept(ps, '-');
        if (!neg)
            accept(ps, '+');

        double d;
        if (number(ps, &d))
            snprintf(comp[i], sizeof(comp[i]), "%s%s", neg ? "-" : "", d != 0 ? "1.0" : "0.0");
        else if (word(ps, w, sizeof(w)) && strlen(w) == 1 && strchr("xyzwrgba", w[0]))
        {
            char c = strchr("xr", w[0]) ? 'x' : strchr("yg", w[0]) ? 'y' : strchr("zb", w[0]) ? 'z' : 'w';
            snprintf(comp[i], sizeof(comp[i]), "%s(%s).%c", neg ? "-" : "", src, c);
        }
        else
            fail(ps, "bad extended swizzle");
    }

    snprintf(out, cap, "vec4(%s, %s, %s, %s)", comp[0], comp[1], comp[2], comp[3]);
}

// the texture operand: texture[n], 2D
static void textureOperand(Parser *ps, int *unit, const char **sampler, const char **fn, int *coords,
                           const char *op)
{
    char w[16];

    expect(ps, ',');
    word(ps, w, sizeof(w));
    if (strcmp(w, "texture"))
        fail(ps, "expected texture");
    *unit = optIndex(ps, 0) & 15;
    expect(ps, ',');
    word(ps, w, sizeof(w));

    bool proj = !strcmp(op, "TXP");
    static const struct { const char *t, *sampler, *fn, *pfn; int coords, pcoords; } targets[] = {
        { "1D", "sampler1D", "texture1D", "texture1DProj", 1, 4 },
        { "2D", "sampler2D", "texture2D", "texture2DProj", 2, 4 },
        { "3D", "sampler3D", "texture3D", "texture3DProj", 3, 4 },
        { "CUBE", "samplerCube", "textureCube", "textureCube", 3, 3 },
        { "RECT", "sampler2DRect", "texture2DRect", "texture2DRectProj", 2, 4 },
        { "SHADOW1D", "sampler1DShadow", "shadow1D", "shadow1DProj", 3, 4 },
        { "SHADOW2D", "sampler2DShadow", "shadow2D", "shadow2DProj", 3, 4 },
        { "SHADOWRECT", "sampler2DRectShadow", "shadow2DRect", "shadow2DRectProj", 3, 4 },
    };

    for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); i++)
        if (!strcmp(w, targets[i].t))
        {
            *sampler = targets[i].sampler;
            *fn = proj ? targets[i].pfn : targets[i].fn;
            *coords = proj ? targets[i].pcoords : targets[i].coords;
            if (ps->samplers & (1u << *unit))
            {
                if (ps->sampler_target[*unit] != (int)i)
                    fail(ps, "texture[%d] used with two targets", *unit);
            }
            ps->samplers |= 1u << *unit;
            ps->sampler_target[*unit] = (int)i;
            return;
        }

    fail(ps, "unknown texture target '%s'", w);
    *sampler = "sampler2D";
    *fn = "texture2D";
    *coords = 2;
}

static const char *swz(int n)
{
    static const char *s[] = { "", "x", "xy", "xyz", "xyzw" };
    return s[n];
}

static void instruction(Parser *ps, const char *op_in)
{
    char op[16], dst[96] = "", mask[8] = "", a[1024] = "", b[1024] = "", c[1024] = "", expr[3400];
    bool sat = false;
    int nsrc;
    bool scalar = false, address = false, kil = false;

    snprintf(op, sizeof(op), "%s", op_in);
    size_t ol = strlen(op);
    if (ol > 4 && !strcmp(op + ol - 4, "_SAT"))
    {
        op[ol - 4] = 0;
        sat = true;
        if (ps->stage == VP)
            fail(ps, "_SAT in a vertex program");
    }

    static const struct { const char *op; int nsrc; int stages; } ops[] = {
        { "ABS", 1, 3 }, { "ADD", 2, 3 }, { "ARL", 1, 1 }, { "CMP", 3, 2 }, { "COS", 1, 2 }, { "DP3", 2, 3 },
        { "DP4", 2, 3 }, { "DPH", 2, 3 }, { "DST", 2, 3 }, { "EX2", 1, 3 }, { "EXP", 1, 1 }, { "FLR", 1, 3 },
        { "FRC", 1, 3 }, { "KIL", 1, 2 }, { "LG2", 1, 3 }, { "LIT", 1, 3 }, { "LOG", 1, 1 }, { "LRP", 3, 2 },
        { "MAD", 3, 3 }, { "MAX", 2, 3 }, { "MIN", 2, 3 }, { "MOV", 1, 3 }, { "MUL", 2, 3 }, { "POW", 2, 3 },
        { "RCP", 1, 3 }, { "RSQ", 1, 3 }, { "SCS", 1, 2 }, { "SGE", 2, 3 }, { "SIN", 1, 2 }, { "SLT", 2, 3 },
        { "SUB", 2, 3 }, { "SWZ", 1, 3 }, { "TEX", 1, 2 }, { "TXB", 1, 2 }, { "TXP", 1, 2 }, { "XPD", 2, 3 },
    };
    int found = -1;
    for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
        if (!strcmp(op, ops[i].op))
            found = (int)i;
    if (found < 0 || !((ops[found].stages >> ps->stage) & 1))
    {
        fail(ps, "unknown instruction '%s'", op);
        return;
    }
    nsrc = ops[found].nsrc;
    kil = !strcmp(op, "KIL");
    address = !strcmp(op, "ARL");

    ps->instructions++;
    if (!strcmp(op, "TEX") || !strcmp(op, "TXB") || !strcmp(op, "TXP") || kil)
        ps->tex++;
    else
        ps->alu++;

    // the destination
    int out = -1;
    if (!kil)
    {
        char w[64];
        if (!word(ps, w, sizeof(w)))
        {
            fail(ps, "expected a destination");
            return;
        }
        if (!strcmp(w, "result"))
            out = bindingResult(ps);
        else
        {
            Sym *s = findSym(ps, w);
            if (s == NULL)
            {
                fail(ps, "unknown name '%s'", w);
                return;
            }
            if (s->kind == SYM_OUTPUT)
                out = atoi(s->expr);
            else if (s->kind == SYM_TEMP || s->kind == SYM_ADDRESS)
            {
                if ((s->kind == SYM_ADDRESS) != address)
                    fail(ps, "'%s' can't be written by %s", w, op);
                snprintf(dst, sizeof(dst), "%s", s->expr[0] ? s->expr : "");
                if (!dst[0])
                    snprintf(dst, sizeof(dst), "a_%s", s->name);
            }
            else
                fail(ps, "'%s' can't be written", w);
        }
        if (out >= 0)
        {
            snprintf(dst, sizeof(dst), "%s", outVar(out));
            ps->outputs |= 1u << out;
        }
        suffix(ps, mask, true);
        expect(ps, ',');
    }

    source(ps, a, sizeof(a));
    if (!strcmp(op, "SWZ"))
    {
        char src[1024];
        // SWZ takes a plain operand: drop the swizzle source() may have read
        snprintf(src, sizeof(src), "%s", a);
        expect(ps, ',');
        extSwizzle(ps, src, a, sizeof(a));
    }
    if (nsrc > 1)
    {
        expect(ps, ',');
        source(ps, b, sizeof(b));
    }
    if (nsrc > 2)
    {
        expect(ps, ',');
        source(ps, c, sizeof(c));
    }

    if (!strcmp(op, "TEX") || !strcmp(op, "TXB") || !strcmp(op, "TXP"))
    {
        int unit, coords;
        const char *sampler, *fn;
        textureOperand(ps, &unit, &sampler, &fn, &coords, op);
        if (!strcmp(op, "TXB"))
            snprintf(expr, sizeof(expr), "%s(mgl_arbS%d, (%s).%s, (%s).w)", fn, unit, a, swz(coords), a);
        else
            snprintf(expr, sizeof(expr), "%s(mgl_arbS%d, (%s).%s)", fn, unit, a, swz(coords));
    }
    else if (!strcmp(op, "ABS")) snprintf(expr, sizeof(expr), "abs(%s)", a);
    else if (!strcmp(op, "ADD")) snprintf(expr, sizeof(expr), "(%s + %s)", a, b);
    else if (!strcmp(op, "SUB")) snprintf(expr, sizeof(expr), "(%s - %s)", a, b);
    else if (!strcmp(op, "MUL")) snprintf(expr, sizeof(expr), "(%s * %s)", a, b);
    else if (!strcmp(op, "MAD")) snprintf(expr, sizeof(expr), "(%s * %s + %s)", a, b, c);
    else if (!strcmp(op, "MAX")) snprintf(expr, sizeof(expr), "max(%s, %s)", a, b);
    else if (!strcmp(op, "MIN")) snprintf(expr, sizeof(expr), "min(%s, %s)", a, b);
    else if (!strcmp(op, "MOV") || !strcmp(op, "SWZ")) snprintf(expr, sizeof(expr), "%s", a);
    else if (!strcmp(op, "FLR")) snprintf(expr, sizeof(expr), "floor(%s)", a);
    else if (!strcmp(op, "FRC")) snprintf(expr, sizeof(expr), "fract(%s)", a);
    else if (!strcmp(op, "DP3")) { snprintf(expr, sizeof(expr), "dot((%s).xyz, (%s).xyz)", a, b); scalar = true; }
    else if (!strcmp(op, "DP4")) { snprintf(expr, sizeof(expr), "dot(%s, %s)", a, b); scalar = true; }
    else if (!strcmp(op, "DPH")) { snprintf(expr, sizeof(expr), "(dot((%s).xyz, (%s).xyz) + (%s).w)", a, b, b); scalar = true; }
    else if (!strcmp(op, "DST")) snprintf(expr, sizeof(expr), "vec4(1.0, (%s).y * (%s).y, (%s).z, (%s).w)", a, b, a, b);
    else if (!strcmp(op, "EX2")) { snprintf(expr, sizeof(expr), "exp2((%s).x)", a); scalar = true; }
    else if (!strcmp(op, "LG2")) { snprintf(expr, sizeof(expr), "log2((%s).x)", a); scalar = true; }
    else if (!strcmp(op, "POW")) { snprintf(expr, sizeof(expr), "pow((%s).x, (%s).x)", a, b); scalar = true; }
    else if (!strcmp(op, "RCP")) { snprintf(expr, sizeof(expr), "(1.0 / (%s).x)", a); scalar = true; }
    else if (!strcmp(op, "RSQ")) { snprintf(expr, sizeof(expr), "inversesqrt(abs((%s).x))", a); scalar = true; }
    else if (!strcmp(op, "COS")) { snprintf(expr, sizeof(expr), "cos((%s).x)", a); scalar = true; }
    else if (!strcmp(op, "SIN")) { snprintf(expr, sizeof(expr), "sin((%s).x)", a); scalar = true; }
    else if (!strcmp(op, "SCS")) snprintf(expr, sizeof(expr), "vec4(cos((%s).x), sin((%s).x), 0.0, 0.0)", a, a);
    else if (!strcmp(op, "SGE")) snprintf(expr, sizeof(expr), "vec4(greaterThanEqual(%s, %s))", a, b);
    else if (!strcmp(op, "SLT")) snprintf(expr, sizeof(expr), "vec4(lessThan(%s, %s))", a, b);
    else if (!strcmp(op, "CMP")) snprintf(expr, sizeof(expr), "mix(%s, %s, vec4(lessThan(%s, vec4(0.0))))", c, b, a);
    else if (!strcmp(op, "LRP")) snprintf(expr, sizeof(expr), "mix(%s, %s, %s)", c, b, a);
    else if (!strcmp(op, "XPD")) snprintf(expr, sizeof(expr), "vec4(cross((%s).xyz, (%s).xyz), 0.0)", a, b);
    else if (!strcmp(op, "LIT")) { snprintf(expr, sizeof(expr), "mgl_arbLit(%s)", a); ps->need_lit = true; }
    else if (!strcmp(op, "LOG")) { snprintf(expr, sizeof(expr), "mgl_arbLog(%s)", a); ps->need_log = true; }
    else if (!strcmp(op, "EXP")) snprintf(expr, sizeof(expr), "vec4(exp2(floor((%s).x)), fract((%s).x), exp2((%s).x), 1.0)", a, a, a);
    else if (kil) snprintf(expr, sizeof(expr), "%s", a);
    else if (address) snprintf(expr, sizeof(expr), "ivec4(floor((%s).x))", a);

    if (kil)
    {
        add(&ps->body, "    if (any(lessThan(%s, vec4(0.0)))) discard;\n", expr);
        return;
    }

    if (scalar)
    {
        char tmp[900];
        snprintf(tmp, sizeof(tmp), "vec4(%s)", expr);
        snprintf(expr, sizeof(expr), "%s", tmp);
    }

    if (sat)
    {
        char tmp[900];
        snprintf(tmp, sizeof(tmp), "clamp(%s, 0.0, 1.0)", expr);
        snprintf(expr, sizeof(expr), "%s", tmp);
    }

    if (mask[0])
        add(&ps->body, "    %s.%s = (%s).%s;\n", dst, mask, expr, mask);
    else
        add(&ps->body, "    %s = %s;\n", dst, expr);
}

static void statement(Parser *ps)
{
    char w[64];
    const char *save;

    skip(ps);
    save = ps->p;

    if (!word(ps, w, sizeof(w)))
    {
        fail(ps, "expected a statement");
        return;
    }

    if (!strcmp(w, "OPTION"))
    {
        char o[64];
        word(ps, o, sizeof(o));
        if (!strcmp(o, "ARB_position_invariant"))
            ps->position_invariant = true;
        else if (!strcmp(o, "ARB_fog_exp"))
            ps->fog = GL_EXP;
        else if (!strcmp(o, "ARB_fog_exp2"))
            ps->fog = GL_EXP2;
        else if (!strcmp(o, "ARB_fog_linear"))
            ps->fog = GL_LINEAR;
    }
    else if (!strcmp(w, "TEMP") || !strcmp(w, "ADDRESS") || !strcmp(w, "ATTRIB") || !strcmp(w, "PARAM") ||
             !strcmp(w, "OUTPUT") || !strcmp(w, "ALIAS"))
    {
        ps->p = save;
        declare(ps);
    }
    else
        instruction(ps, w);

    expect(ps, ';');
}

// The GLSL for an ARB program's text, or NULL with *errpos and msg set
static char *translate(const char *text, int len, int stage, MGLArbProgram *info, int *errpos, char *msg,
                       size_t msgcap)
{
    Parser *ps = (Parser *)calloc(1, sizeof(Parser));
    const char *header = stage == VP ? "!!ARBvp1.0" : "!!ARBfp1.0";
    Str out = { 0 };

    if (ps == NULL)
        return NULL;

    ps->src = text;
    ps->p = text;
    ps->end = text + len;
    ps->stage = stage;

    if (len < (int)strlen(header) || strncmp(text, header, strlen(header)))
        fail(ps, "the program doesn't start with %s", header);
    else
        ps->p += strlen(header);

    for (;;)
    {
        char w[8];
        const char *save;

        if (ps->error)
            break;

        skip(ps);
        save = ps->p;
        if (word(ps, w, sizeof(w)) && !strcmp(w, "END"))
            break;
        ps->p = save;

        if (ps->p >= ps->end)
        {
            fail(ps, "no END");
            break;
        }
        statement(ps);
    }

    if (ps->error)
    {
        *errpos = ps->error_pos;
        snprintf(msg, msgcap, "%s", ps->error_msg);
        free(ps->body.s);
        free(ps->decls.s);
        free(ps);
        return NULL;
    }

    add(&out, "#version 120\n");
    if (ps->max_local)
        add(&out, "uniform vec4 mgl_arb%sL[%d];\n", stage == VP ? "V" : "F", ps->max_local);
    if (ps->max_env)
        add(&out, "uniform vec4 mgl_arb%sE[%d];\n", stage == VP ? "V" : "F", ps->max_env);
    for (int n = 0; n < 16; n++)
        if ((ps->generic >> n) & 1)
            add(&out, "attribute vec4 mgl_arbAttrib%d;\n", n);
    for (int u = 0; u < 16; u++)
        if ((ps->samplers >> u) & 1)
        {
            static const char *types[] = { "sampler1D", "sampler2D", "sampler3D", "samplerCube", "sampler2DRect",
                                           "sampler1DShadow", "sampler2DShadow", "sampler2DRectShadow" };
            add(&out, "uniform %s mgl_arbS%d;\n", types[ps->sampler_target[u]], u);
        }
    if (ps->need_lit)
        add(&out, "vec4 mgl_arbLit(vec4 s) {\n"
                  "    float x = max(s.x, 0.0), y = max(s.y, 0.0), w = clamp(s.w, -128.0, 128.0);\n"
                  "    return vec4(1.0, x, x > 0.0 ? (y > 0.0 ? pow(y, w) : (w == 0.0 ? 1.0 : 0.0)) : 0.0, 1.0);\n"
                  "}\n");
    if (ps->need_log)
        add(&out, "vec4 mgl_arbLog(vec4 s) {\n"
                  "    float a = abs(s.x), e = floor(log2(a));\n"
                  "    return vec4(e, a / exp2(e), log2(a), 1.0);\n"
                  "}\n");

    add(&out, "void main() {\n");
    for (int o = 0; o < O_COUNT; o++)
        if ((ps->outputs >> o) & 1)
            add(&out, "    vec4 %s = vec4(0.0);\n", outVar(o));
    if (ps->body.s)
        add(&out, "%s", ps->body.s);

    if (stage == VP && ps->position_invariant)
        add(&out, "    gl_Position = ftransform();\n");

    for (int o = 0; o < O_COUNT; o++)
    {
        if (!((ps->outputs >> o) & 1))
            continue;
        if (o == O_FOG)
            add(&out, "    gl_FogFragCoord = %s.x;\n", outVar(o));
        else if (o == O_PSIZE)
            add(&out, "    gl_PointSize = %s.x;\n", outVar(o));
        else if (o == O_DEPTH)
            add(&out, "    gl_FragDepth = %s.z;\n", outVar(o));
        else if (o == O_FRAG && ps->fog)
        {
            const char *f = ps->fog == GL_EXP ? "exp(-gl_Fog.density * gl_FogFragCoord)"
                          : ps->fog == GL_EXP2 ? "exp(-gl_Fog.density * gl_Fog.density * gl_FogFragCoord * gl_FogFragCoord)"
                          : "(gl_Fog.end - gl_FogFragCoord) * gl_Fog.scale";
            add(&out, "    gl_FragColor = vec4(mix(gl_Fog.color.rgb, %s.rgb, clamp(%s, 0.0, 1.0)), %s.a);\n",
                outVar(o), f, outVar(o));
        }
        else
            add(&out, "    %s = %s;\n", out_names[o], outVar(o));
    }
    // a vertex program that writes no fog coordinate still feeds fragment programs' fog
    if (stage == VP && !((ps->outputs >> O_FOG) & 1))
        add(&out, "    gl_FogFragCoord = 0.0;\n");
    add(&out, "}\n");

    info->nlocal = ps->max_local;
    info->nenv = ps->max_env;
    info->instructions = ps->instructions;
    info->alu = ps->alu;
    info->tex = ps->tex;
    info->temps = ps->temps;
    info->params = ps->params;
    info->attribs = __builtin_popcount(ps->stage == VP ? ps->conv_slots | ps->gen_slots : ps->frag_slots);
    info->address = ps->address;
    info->samplers = ps->samplers;
    info->generic = ps->generic;

    free(ps->body.s);
    free(ps->decls.s);
    free(ps);
    return out.s;
}

// --- the stand-ins for a stage without a program ------------------------------------

// --- objects ------------------------------------------------------------------------

static int stageOf(GLenum target)
{
    if (target == GL_VERTEX_PROGRAM_ARB)
        return VP;
    if (target == GL_FRAGMENT_PROGRAM_ARB)
        return FP;
    return -1;
}

static MGLArbProgram *object(GLMContext ctx, GLuint name, bool create, GLenum target)
{
    if (name == 0)
        return NULL;

    if (name >= C->arb_objects_cap)
    {
        if (!create)
            return NULL;
        GLuint cap = name * 2 + 16;
        void *p = realloc(C->arb_objects, cap * sizeof(MGLArbProgram *));
        if (p == NULL)
            return NULL;
        C->arb_objects = (MGLArbProgram **)p;
        memset(C->arb_objects + C->arb_objects_cap, 0, (cap - C->arb_objects_cap) * sizeof(MGLArbProgram *));
        C->arb_objects_cap = cap;
    }

    if (C->arb_objects[name] == NULL && create)
    {
        MGLArbProgram *p = (MGLArbProgram *)calloc(1, sizeof(MGLArbProgram));
        if (p == NULL)
            return NULL;
        p->name = name;
        p->target = target;
        C->arb_objects[name] = p;
        if (name >= C->arb_next_name)
            C->arb_next_name = name + 1;
    }

    return C->arb_objects[name];
}

static void dropLinks(GLMContext ctx, MGLArbProgram *p)
{
    MGLArbLink **l = &C->arb_links;

    while (*l)
    {
        if ((*l)->stage[VP] == p || (*l)->stage[FP] == p)
        {
            MGLArbLink *gone = *l;
            *l = gone->next;
            mglDeleteProgram(ctx, gone->name);
            free(gone->ff);
            free(gone);
        }
        else
            l = &(*l)->next;
    }
}

#define CTX_OR_RETURN(...) \
    GLMContext ctx = mgl_current(); \
    if (ctx == NULL) return __VA_ARGS__; \
    if (ctx->compat == NULL) { ctx->error_func(ctx, __FUNCTION__, GL_INVALID_OPERATION); return __VA_ARGS__; }

extern __thread GLMContext _ctx;
extern void mgl_lazy_init(void);

void glGenProgramsARB(GLsizei n, GLuint *programs)
{
    CTX_OR_RETURN();
    ERROR_CHECK_RETURN(n >= 0, GL_INVALID_VALUE);

    if (C->arb_next_name == 0)
        C->arb_next_name = 1;
    for (GLsizei i = 0; i < n; i++)
    {
        while (object(ctx, C->arb_next_name, false, 0))
            C->arb_next_name++;
        programs[i] = C->arb_next_name++;
    }
}

void glDeleteProgramsARB(GLsizei n, const GLuint *programs)
{
    CTX_OR_RETURN();
    ERROR_CHECK_RETURN(n >= 0, GL_INVALID_VALUE);

    for (GLsizei i = 0; i < n; i++)
    {
        MGLArbProgram *p = object(ctx, programs[i], false, 0);
        if (p == NULL)
            continue;
        dropLinks(ctx, p);
        for (int s = 0; s < 2; s++)
            if (C->arb_bound[s] == p)
                C->arb_bound[s] = NULL;
        C->arb_objects[programs[i]] = NULL;
        free(p->text);
        free(p->glsl);
        free(p);
    }
}

GLboolean glIsProgramARB(GLuint program)
{
    CTX_OR_RETURN(GL_FALSE);
    return object(ctx, program, false, 0) != NULL;
}

void glBindProgramARB(GLenum target, GLuint program)
{
    CTX_OR_RETURN();
    int s = stageOf(target);
    ERROR_CHECK_RETURN(s >= 0, GL_INVALID_ENUM);

    if (program == 0)
    {
        C->arb_bound[s] = NULL;
        return;
    }

    MGLArbProgram *p = object(ctx, program, true, target);
    ERROR_CHECK_RETURN(p != NULL, GL_OUT_OF_MEMORY);
    ERROR_CHECK_RETURN(p->target == target, GL_INVALID_OPERATION);
    C->arb_bound[s] = p;
}

void glProgramStringARB(GLenum target, GLenum format, GLsizei len, const void *string)
{
    CTX_OR_RETURN();
    int s = stageOf(target);
    char msg[256] = "";
    int errpos = -1;

    ERROR_CHECK_RETURN(s >= 0, GL_INVALID_ENUM);
    ERROR_CHECK_RETURN(format == GL_PROGRAM_FORMAT_ASCII_ARB, GL_INVALID_ENUM);
    ERROR_CHECK_RETURN(len >= 0 && string != NULL, GL_INVALID_VALUE);

    // program 0 has a string of its own
    MGLArbProgram *p = C->arb_bound[s];
    if (p == NULL)
    {
        p = C->arb_default[s];
        if (p == NULL)
        {
            p = (MGLArbProgram *)calloc(1, sizeof(MGLArbProgram));
            ERROR_CHECK_RETURN(p != NULL, GL_OUT_OF_MEMORY);
            p->target = target;
            C->arb_default[s] = p;
        }
    }

    char *glsl = translate((const char *)string, len, s, p, &errpos, msg, sizeof(msg));

    free(C->arb_error);
    if (glsl == NULL)
    {
        C->arb_error_pos = errpos;
        C->arb_error = strdup(msg);
        MGL_ERR("MGL: ARB program error at %d: %s\n", errpos, msg);
        ERROR_RETURN(GL_INVALID_OPERATION);
    }

    C->arb_error_pos = -1;
    C->arb_error = strdup("");
    MGL_DEBUG("MGL: ARB program %u as GLSL:\n%s\n", p->name, glsl);

    dropLinks(ctx, p);
    free(p->text);
    free(p->glsl);
    p->text = (char *)malloc((size_t)len + 1);
    if (p->text)
    {
        memcpy(p->text, string, (size_t)len);
        p->text[len] = 0;
    }
    p->length = len;
    p->glsl = glsl;
    p->serial++;
    C->arb_serial++;
}

static MGLArbProgram *current(GLMContext ctx, int s)
{
    return C->arb_bound[s] ? C->arb_bound[s] : C->arb_default[s];
}

static GLfloat *param(GLMContext ctx, GLenum target, GLuint index, bool local)
{
    int s = stageOf(target);

    if (s < 0)
    {
        ctx->error_func(ctx, "glProgramParameterARB", GL_INVALID_ENUM);
        return NULL;
    }
    if (index >= ARB_PARAMS)
    {
        ctx->error_func(ctx, "glProgramParameterARB", GL_INVALID_VALUE);
        return NULL;
    }

    if (!local)
        return C->arb_env[s][index];

    MGLArbProgram *p = current(ctx, s);
    if (p == NULL)
    {
        // parameters set before any string load land on the default object
        p = C->arb_default[s] = C->arb_default[s] ? C->arb_default[s]
                                                  : (MGLArbProgram *)calloc(1, sizeof(MGLArbProgram));
        if (p == NULL)
            return NULL;
        p->target = target;
    }
    return p->local[index];
}

static void setParams(GLenum target, GLuint index, GLsizei count, const GLfloat *v, bool local)
{
    CTX_OR_RETURN();
    ERROR_CHECK_RETURN(count >= 0, GL_INVALID_VALUE);
    for (GLsizei i = 0; i < count; i++)
    {
        GLfloat *d = param(ctx, target, index + i, local);
        if (d == NULL)
            return;
        memcpy(d, v + 4 * i, 4 * sizeof(GLfloat));
    }
    C->arb_serial++;
}

void glProgramEnvParameter4fARB(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    GLfloat v[4] = { x, y, z, w };
    setParams(target, index, 1, v, false);
}

void glProgramEnvParameter4dARB(GLenum target, GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w)
{
    GLfloat v[4] = { (GLfloat)x, (GLfloat)y, (GLfloat)z, (GLfloat)w };
    setParams(target, index, 1, v, false);
}

void glProgramEnvParameter4fvARB(GLenum target, GLuint index, const GLfloat *params)
{
    setParams(target, index, 1, params, false);
}

void glProgramEnvParameter4dvARB(GLenum target, GLuint index, const GLdouble *params)
{
    GLfloat v[4] = { (GLfloat)params[0], (GLfloat)params[1], (GLfloat)params[2], (GLfloat)params[3] };
    setParams(target, index, 1, v, false);
}

void glProgramEnvParameters4fvEXT(GLenum target, GLuint index, GLsizei count, const GLfloat *params)
{
    setParams(target, index, count, params, false);
}

void glProgramLocalParameter4fARB(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    GLfloat v[4] = { x, y, z, w };
    setParams(target, index, 1, v, true);
}

void glProgramLocalParameter4dARB(GLenum target, GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w)
{
    GLfloat v[4] = { (GLfloat)x, (GLfloat)y, (GLfloat)z, (GLfloat)w };
    setParams(target, index, 1, v, true);
}

void glProgramLocalParameter4fvARB(GLenum target, GLuint index, const GLfloat *params)
{
    setParams(target, index, 1, params, true);
}

void glProgramLocalParameter4dvARB(GLenum target, GLuint index, const GLdouble *params)
{
    GLfloat v[4] = { (GLfloat)params[0], (GLfloat)params[1], (GLfloat)params[2], (GLfloat)params[3] };
    setParams(target, index, 1, v, true);
}

void glProgramLocalParameters4fvEXT(GLenum target, GLuint index, GLsizei count, const GLfloat *params)
{
    setParams(target, index, count, params, true);
}

static void getParam(GLenum target, GLuint index, GLfloat *out, bool local)
{
    CTX_OR_RETURN();
    GLfloat *d = param(ctx, target, index, local);
    if (d)
        memcpy(out, d, 4 * sizeof(GLfloat));
}

void glGetProgramEnvParameterfvARB(GLenum target, GLuint index, GLfloat *params)
{
    getParam(target, index, params, false);
}

void glGetProgramLocalParameterfvARB(GLenum target, GLuint index, GLfloat *params)
{
    getParam(target, index, params, true);
}

void glGetProgramEnvParameterdvARB(GLenum target, GLuint index, GLdouble *params)
{
    GLfloat v[4] = { 0 };
    getParam(target, index, v, false);
    for (int i = 0; i < 4; i++)
        params[i] = v[i];
}

void glGetProgramLocalParameterdvARB(GLenum target, GLuint index, GLdouble *params)
{
    GLfloat v[4] = { 0 };
    getParam(target, index, v, true);
    for (int i = 0; i < 4; i++)
        params[i] = v[i];
}

void glGetProgramivARB(GLenum target, GLenum pname, GLint *params)
{
    CTX_OR_RETURN();
    int s = stageOf(target);
    ERROR_CHECK_RETURN(s >= 0, GL_INVALID_ENUM);
    MGLArbProgram *p = current(ctx, s);

    switch (pname)
    {
        case GL_PROGRAM_LENGTH_ARB: *params = p ? p->length : 0; return;
        case GL_PROGRAM_FORMAT_ARB: *params = GL_PROGRAM_FORMAT_ASCII_ARB; return;
        case GL_PROGRAM_BINDING_ARB: *params = C->arb_bound[s] ? (GLint)C->arb_bound[s]->name : 0; return;
        case GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB: *params = 1; return;
        case GL_MAX_PROGRAM_LOCAL_PARAMETERS_ARB:
        case GL_MAX_PROGRAM_ENV_PARAMETERS_ARB: *params = ARB_PARAMS; return;
    }

    // counts and their limits, in pairs: the program's, then the most it may have
    if (pname >= GL_PROGRAM_INSTRUCTIONS_ARB && pname <= GL_MAX_PROGRAM_NATIVE_ADDRESS_REGISTERS_ARB)
    {
        int i = (int)(pname - GL_PROGRAM_INSTRUCTIONS_ARB);
        static const int limits[] = { 16384, 256, 256, 16 };
        int what = i / 4;
        if (i & 1)
            *params = what < 4 ? limits[what] : (s == VP ? 1 : 0);
        else if (p == NULL)
            *params = 0;
        else
        {
            int counts[] = { p->instructions, p->temps, p->params, p->attribs, p->address };
            *params = counts[what];
        }
        return;
    }

    if (s == FP && pname >= GL_PROGRAM_ALU_INSTRUCTIONS_ARB && pname <= GL_MAX_PROGRAM_NATIVE_TEX_INDIRECTIONS_ARB)
    {
        int i = (int)(pname - GL_PROGRAM_ALU_INSTRUCTIONS_ARB);
        if (i >= 6)
            *params = 16384;
        else if (p == NULL)
            *params = 0;
        else
            *params = (i % 3 == 0) ? p->alu : (i % 3 == 1) ? p->tex : (p->tex ? 1 : 0);
        return;
    }

    ERROR_RETURN(GL_INVALID_ENUM);
}

void glGetProgramStringARB(GLenum target, GLenum pname, void *string)
{
    CTX_OR_RETURN();
    int s = stageOf(target);
    ERROR_CHECK_RETURN(s >= 0, GL_INVALID_ENUM);
    ERROR_CHECK_RETURN(pname == GL_PROGRAM_STRING_ARB, GL_INVALID_ENUM);
    MGLArbProgram *p = current(ctx, s);
    if (p && p->text)
        memcpy(string, p->text, (size_t)p->length);
}

// --- for compat_state.c -------------------------------------------------------------

bool mglCompatArbCap(GLMContext ctx, GLenum cap, int set, GLboolean *out)
{
    int s = stageOf(cap);

    if (s < 0)
        return false;
    if (set >= 0)
        C->arb_enabled[s] = set ? GL_TRUE : GL_FALSE;
    if (out)
        *out = C->arb_enabled[s];
    return true;
}

int mglCompatArbGet(GLMContext ctx, GLenum pname, GLdouble *out)
{
    switch (pname)
    {
        case GL_PROGRAM_ERROR_POSITION_ARB: out[0] = C->arb_error_pos; return 1;
        case GL_VERTEX_PROGRAM_ARB: out[0] = C->arb_enabled[VP]; return 1;
        case GL_FRAGMENT_PROGRAM_ARB: out[0] = C->arb_enabled[FP]; return 1;
        case GL_MAX_PROGRAM_MATRICES_ARB: out[0] = MGL_PROGRAM_MATRICES; return 1;
        case GL_MAX_PROGRAM_MATRIX_STACK_DEPTH_ARB: out[0] = MGL_PROGRAM_MATRIX_DEPTH; return 1;
        case GL_CURRENT_MATRIX_STACK_DEPTH_ARB: out[0] = mglCompatCurrentStackDepth(ctx); return 1;
        case GL_MAX_TEXTURE_COORDS_ARB: out[0] = 8; return 1;
    }
    return 0;
}

const GLubyte *mglCompatArbErrorString(GLMContext ctx)
{
    return (const GLubyte *)(C->arb_error ? C->arb_error : "");
}

// --- the draw -----------------------------------------------------------------------

static GLuint compile(GLMContext ctx, GLenum type, const char *src)
{
    GLuint s = mglCreateShader(ctx, type);

    mglShaderSource(ctx, s, 1, &src, NULL);
    mglCompileShader(ctx, s);
    return s;
}

static MGLArbLink *link(GLMContext ctx, MGLArbProgram *vp, MGLArbProgram *fp, const uint8_t *key)
{
    char *vs = vp ? NULL : mglCompatFFBridgeSource(ctx, key), *fs = fp ? NULL : mglCompatFFBridgeSource(ctx, key);
    const char *vsrc = vp ? vp->glsl : vs, *fsrc = fp ? fp->glsl : fs;
    GLenum err = STATE(error);
    MGLArbLink *l = NULL;
    Program *prog;
    GLuint v, f, p;

    ctx->error_suppress++;
    v = compile(ctx, GL_VERTEX_SHADER, vsrc);
    f = compile(ctx, GL_FRAGMENT_SHADER, fsrc);
    p = mglCreateProgram(ctx);
    mglAttachShader(ctx, p, v);
    mglAttachShader(ctx, p, f);
    for (int n = 0; vp && n < 16; n++)
        if ((vp->generic >> n) & 1)
        {
            char name[32];
            snprintf(name, sizeof(name), "mgl_arbAttrib%d", n);
            mglBindAttribLocation(ctx, p, (GLuint)n, name);
        }
    mglLinkProgram(ctx, p);
    mglDeleteShader(ctx, v);
    mglDeleteShader(ctx, f);
    ctx->error_suppress--;
    STATE(error) = err;

    prog = findProgram(ctx, p);
    if (prog == NULL || !prog->executable)
    {
        char log[2048] = "";
        mglGetProgramInfoLog(ctx, p, sizeof(log), NULL, log);
        MGL_ERR("MGL Error: an ARB program pair did not build: %s\n%s\n%s\n", log, vsrc, fsrc);
        mglDeleteProgram(ctx, p);
        STATE(error) = err;
        goto out;
    }

    l = (MGLArbLink *)calloc(1, sizeof(MGLArbLink));
    if (l == NULL)
    {
        mglDeleteProgram(ctx, p);
        goto out;
    }

    l->stage[VP] = vp;
    l->stage[FP] = fp;
    l->serial[VP] = vp ? vp->serial : 0;
    l->serial[FP] = fp ? fp->serial : 0;
    memcpy(l->ff_key, key, sizeof(l->ff_key));
    l->name = p;
    l->prog = prog;
    if (!vp || !fp)
        l->ff = mglCompatFFBridge(ctx, key, p, prog);
    l->loc_local[VP] = mglGetUniformLocation(ctx, p, "mgl_arbVL");
    l->loc_env[VP] = mglGetUniformLocation(ctx, p, "mgl_arbVE");
    l->loc_local[FP] = mglGetUniformLocation(ctx, p, "mgl_arbFL");
    l->loc_env[FP] = mglGetUniformLocation(ctx, p, "mgl_arbFE");
    l->written = C->arb_serial - 1;

    for (int u = 0; u < 16; u++)
    {
        char name[32];
        snprintf(name, sizeof(name), "mgl_arbS%d", u);
        GLint loc = mglGetUniformLocation(ctx, p, name);
        if (loc >= 0)
            mglProgramUniform1i(ctx, p, loc, u);
    }
    STATE(error) = err;

out:
    free(vs);
    free(fs);
    return l;
}

// ARB_vertex_program 2.14.1, ARB_fragment_program 3.11.1: an enabled stage
// whose program has no valid string can't draw
bool mglCompatArbInvalid(GLMContext ctx)
{
    for (int s = 0; ctx->compat && s < 2; s++)
        if (C->arb_enabled[s] && (current(ctx, s) == NULL || current(ctx, s)->glsl == NULL))
            return true;
    return false;
}

Program *mglCompatArbProgram(GLMContext ctx, GLenum mode)
{
    MGLArbProgram *vp = NULL, *fp = NULL;
    MGLArbLink *l;

    if (ctx->compat == NULL || !(C->arb_enabled[VP] || C->arb_enabled[FP]))
        return NULL;

    if (C->arb_enabled[VP])
        vp = current(ctx, VP);
    if (C->arb_enabled[FP])
        fp = current(ctx, FP);
    if (vp && vp->glsl == NULL)
        vp = NULL;
    if (fp && fp->glsl == NULL)
        fp = NULL;
    if (vp == NULL && fp == NULL)
        return NULL;

    uint8_t key[sizeof(((MGLArbLink *)0)->ff_key)] = { 0 };

    if (!vp || !fp)
        mglCompatFFBridgeKey(ctx, mode, vp == NULL, key);

    for (l = C->arb_links; l; l = l->next)
        if (l->stage[VP] == vp && l->stage[FP] == fp && !memcmp(l->ff_key, key, sizeof(key)) &&
            (!vp || l->serial[VP] == vp->serial) && (!fp || l->serial[FP] == fp->serial))
            break;

    if (l == NULL)
    {
        l = link(ctx, vp, fp, key);
        if (l == NULL)
            return NULL;
        l->next = C->arb_links;
        C->arb_links = l;
    }

    if (l->written != C->arb_serial)
    {
        for (int s = 0; s < 2; s++)
        {
            MGLArbProgram *p = l->stage[s];
            if (p == NULL)
                continue;
            if (l->loc_local[s] >= 0 && p->nlocal)
                mglProgramUniform4fv(ctx, l->name, l->loc_local[s], p->nlocal, &p->local[0][0]);
            if (l->loc_env[s] >= 0 && p->nenv)
                mglProgramUniform4fv(ctx, l->name, l->loc_env[s], p->nenv, &C->arb_env[s][0][0]);
        }
        l->written = C->arb_serial;
    }

    if (l->ff)
        mglCompatFFBridgeWrite(ctx, l->ff);
    C->arb_ff_vertex = vp ? NULL : l->prog;

    return l->prog;
}

void mglCompatFreeArb(GLMContext ctx)
{
    MGLArbLink *l = C->arb_links, *next;

    for (; l; l = next)
    {
        next = l->next;
        mglDeleteProgram(ctx, l->name);
        free(l->ff);
        free(l);
    }
    C->arb_links = NULL;

    for (GLuint i = 0; i < C->arb_objects_cap; i++)
        if (C->arb_objects[i])
        {
            free(C->arb_objects[i]->text);
            free(C->arb_objects[i]->glsl);
            free(C->arb_objects[i]);
        }
    free(C->arb_objects);
    C->arb_objects = NULL;
    C->arb_objects_cap = 0;

    for (int s = 0; s < 2; s++)
        if (C->arb_default[s])
        {
            free(C->arb_default[s]->text);
            free(C->arb_default[s]->glsl);
            free(C->arb_default[s]);
            C->arb_default[s] = NULL;
        }
    free(C->arb_error);
    C->arb_error = NULL;
}

#endif /* MGL_COMPAT_CONTEXTS */
