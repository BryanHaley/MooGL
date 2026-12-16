/*
 * test_spec_compat_special.c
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
 * Rules from chapter 21 of the GL 4.6 compatibility spec, checked in a
 * compatibility context: display lists, evaluators, selection, feedback,
 * the attribute stacks, hints and their queries, plus a few things the
 * compatibility profile still allows that core does not.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"
#include "legacy_gl.h"

#ifndef MGL_NO_COMPAT_PROFILE

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);
extern void glMapGrid1f(GLint un, GLfloat u1, GLfloat u2);
extern void glEvalMesh1(GLenum mode, GLint i1, GLint i2);
extern void glEvalCoord1f(GLfloat u);
extern void glEvalPoint1(GLint i);
extern void glEvalPoint2(GLint i, GLint j);
extern void glPassThrough(GLfloat token);
extern void glClientActiveTexture(GLenum unit);
extern void glGetClipPlane(GLenum plane, GLdouble *equation);
extern void glGetTexEnviv(GLenum target, GLenum pname, GLint *params);
extern void glGetTexGeniv(GLenum coord, GLenum pname, GLint *params);
extern void glLineStipple(GLint factor, GLushort pattern);
extern void glPolygonStipple(const GLubyte *mask);
extern void glGetPolygonStipple(GLubyte *mask);
extern void glPixelTransferf(GLenum pname, GLfloat param);
extern void glClearAccum(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
extern void glGetLightfv(GLenum light, GLenum pname, GLfloat *params);
extern void glGetMaterialfv(GLenum face, GLenum pname, GLfloat *params);

#define W 32
#define H 32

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
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return c;
}

static void closeCompat(GLMContext c, MGLTestTarget *t)
{
    mgl_target_destroy(t);
    MGLsetCurrentContext(was);
    destroyGLMContext(c);
}

#define OPEN(t) \
    GLMContext c = openCompat(&t); \
    CHECK(c != NULL); \
    if (!c) \
        return

#define CHECK_ERR(want, what) \
    do { GLenum _e = glGetError(); CHECK_MSG(_e == (want), "%s: error 0x%x, want 0x%x", what, _e, (want)); } while (0)

#define NEAR(a, b) (abs((int)(a) - (int)(b)) <= 3)
#define IS(p, r, g, b) (NEAR((p)[0], r) && NEAR((p)[1], g) && NEAR((p)[2], b))
#define FEQ(a, b) (fabsf((GLfloat)(a) - (GLfloat)(b)) < 1e-3f)

static GLint geti(GLenum pname)
{
    GLint v = -12345;

    glGetIntegerv(pname, &v);
    return v;
}

static GLfloat getf(GLenum pname)
{
    GLfloat v = -12345;

    glGetFloatv(pname, &v);
    return v;
}

static void pixel(const MGLTestTarget *t, int x, int y, unsigned char out[4])
{
    unsigned char *px = mgl_read_rgba8(t);

    memset(out, 0, 4);
    if (px)
        mgl_pixel_at(px, t, x, y, out);
    free(px);
}

// x translation of the modelview matrix
static GLfloat modelviewX(void)
{
    GLfloat m[16] = { 0 };

    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    return m[12];
}

static void point3(GLfloat x, GLfloat y, GLfloat z)
{
    glBegin(GL_POINTS);
    glVertex3f(x, y, z);
    glEnd();
}

// Counts the feedback items with the given token, or -1 if the buffer does
// not parse. vsize is the values per vertex.
static int feedbackItems(const GLfloat *fb, int n, int vsize, GLenum token)
{
    int i = 0, count = 0;

    while (i < n)
    {
        GLenum tok = (GLenum)fb[i];
        int len;

        switch (tok)
        {
            case GL_PASS_THROUGH_TOKEN: len = 2; break;
            case GL_POINT_TOKEN: case GL_BITMAP_TOKEN: case GL_DRAW_PIXEL_TOKEN: case GL_COPY_PIXEL_TOKEN:
                len = 1 + vsize; break;
            case GL_LINE_TOKEN: case GL_LINE_RESET_TOKEN: len = 1 + 2 * vsize; break;
            case GL_POLYGON_TOKEN: len = i + 1 < n ? 2 + (int)fb[i + 1] * vsize : 2; break;
            default: return -1;
        }

        if (tok == token)
            count++;
        i += len;
    }

    return i == n ? count : -1;
}

// a flat patch over the whole viewport, z = 0
static void fullScreenPatch(void)
{
    static const GLfloat corners[2][2][3] = {
        { { -1, -1, 0 }, { -1, 1, 0 } },
        { {  1, -1, 0 }, {  1, 1, 0 } },
    };

    glMap2f(GL_MAP2_VERTEX_3, 0, 1, 6, 2, 0, 1, 3, 2, &corners[0][0][0]);
}

// --- display lists (compatibility 21.4) ----------------------------------------

GPU_TEST(spec_compat_special, list_commands_report_their_errors)
{
    MGLTestTarget t;
    GLubyte one = 1;
    OPEN(t);

    glNewList(0, GL_COMPILE);
    CHECK_ERR(GL_INVALID_VALUE, "glNewList(0)");
    glNewList(1, GL_RENDER);
    CHECK_ERR(GL_INVALID_ENUM, "glNewList with a bad mode");
    glEndList();
    CHECK_ERR(GL_INVALID_OPERATION, "glEndList without glNewList");

    glNewList(1, GL_COMPILE);
    glNewList(2, GL_COMPILE);
    CHECK_ERR(GL_INVALID_OPERATION, "glNewList inside glNewList");
    glEndList();
    CHECK_ERR(GL_NO_ERROR, "glEndList");

    glGenLists(-1);
    CHECK_ERR(GL_INVALID_VALUE, "glGenLists(-1)");
    glDeleteLists(1, -1);
    CHECK_ERR(GL_INVALID_VALUE, "glDeleteLists range -1");
    glCallLists(-1, GL_UNSIGNED_BYTE, &one);
    CHECK_ERR(GL_INVALID_VALUE, "glCallLists(-1)");
    glCallList(0);
    CHECK_ERR(GL_INVALID_VALUE, "glCallList(0)");

    glDeleteLists(1, 1);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, list_index_mode_and_base_are_queryable)
{
    MGLTestTarget t;
    OPEN(t);

    CHECK_EQ_INT(geti(GL_LIST_INDEX), 0);
    CHECK_EQ_INT(geti(GL_LIST_MODE), 0);
    CHECK_EQ_INT(geti(GL_LIST_BASE), 0);
    CHECK_MSG(geti(GL_MAX_LIST_NESTING) >= 64, "GL_MAX_LIST_NESTING %d", geti(GL_MAX_LIST_NESTING));

    glNewList(7, GL_COMPILE_AND_EXECUTE);
    CHECK_EQ_INT(geti(GL_LIST_INDEX), 7);
    CHECK_EQ_INT(geti(GL_LIST_MODE), GL_COMPILE_AND_EXECUTE);
    glEndList();
    CHECK_EQ_INT(geti(GL_LIST_INDEX), 0);

    glListBase(5);
    CHECK_EQ_INT(geti(GL_LIST_BASE), 5);
    glListBase(0);
    CHECK_ERR(GL_NO_ERROR, "queries");

    glDeleteLists(7, 1);
    closeCompat(c, &t);
}

// GenLists hands out unused names as empty lists; NewList names a list only at EndList
GPU_TEST(spec_compat_special, gen_lists_makes_empty_lists_and_new_list_names_one_at_end_list)
{
    MGLTestTarget t;
    GLuint a, b;
    OPEN(t);

    CHECK_EQ_UINT(glGenLists(0), 0);

    a = glGenLists(1);
    CHECK(a != 0 && glIsList(a));
    glNewList(a + 2, GL_COMPILE);
    CHECK_MSG(!glIsList(a + 2), "list %u exists before glEndList", a + 2);
    glEndList();
    CHECK(glIsList(a + 2));

    b = glGenLists(3);
    CHECK_MSG(b != 0 && (a < b || a > b + 2) && (a + 2 < b || a + 2 > b + 2), "glGenLists(3) gave %u, used %u and %u",
              b, a, a + 2);
    CHECK(glIsList(b) && glIsList(b + 1) && glIsList(b + 2));

    // an empty list does nothing; an unused name is ignored
    glLoadIdentity();
    glCallList(b);
    glCallList(100000);
    CHECK(modelviewX() == 0);

    // deleting unused names is ignored, a range of zero does nothing
    glDeleteLists(b, 0);
    CHECK(glIsList(b));
    glDeleteLists(b, 1000);
    CHECK(!glIsList(b) && !glIsList(b + 2));
    CHECK_ERR(GL_NO_ERROR, "gen and delete");

    glDeleteLists(a, 3);
    closeCompat(c, &t);
}

static void translateList(GLuint name)
{
    glNewList(name, GL_COMPILE);
    glTranslatef((GLfloat)name, 0, 0);
    glEndList();
}

static GLfloat callListsX(GLuint base, GLsizei n, GLenum type, const void *lists)
{
    glLoadIdentity();
    glListBase(base);
    glCallLists(n, type, lists);
    glListBase(0);
    return modelviewX();
}

// each list n moves x by n, so the x translation says which lists ran
GPU_TEST(spec_compat_special, call_lists_reads_offsets_of_every_type_and_adds_the_base)
{
    static const GLuint names[] = { 2, 3, 4, 5, 6, 7, 8, 258, 259, 260 };
    static const GLubyte ub[] = { 2 }, ub3[] = { 2, 3, 4 }, missing[] = { 99 };
    static const GLbyte sb[] = { -2 };
    static const GLshort ss[] = { -5 };
    static const GLushort us[] = { 3 };
    static const GLint si[] = { -4 };
    static const GLuint ui[] = { 7 };
    static const GLfloat fl[] = { 2.7f };
    static const GLubyte b2[] = { 1, 2 }, b3[] = { 0, 1, 3 }, b4[] = { 0, 0, 1, 4 };
    MGLTestTarget t;
    GLfloat x;
    OPEN(t);

    for (int i = 0; i < (int)(sizeof names / sizeof names[0]); i++)
        translateList(names[i]);

#define CALLS(base, n, type, data, want)                                                     \
    x = callListsX(base, n, type, data);                                                     \
    CHECK_MSG(x == (want), "%s: ran lists adding to %g, want %g", #type, x, (GLfloat)(want))

    CALLS(0, 1, GL_UNSIGNED_BYTE, ub, 2);
    CALLS(10, 1, GL_BYTE, sb, 8);
    CALLS(10, 1, GL_SHORT, ss, 5);
    CALLS(0, 1, GL_UNSIGNED_SHORT, us, 3);
    CALLS(10, 1, GL_INT, si, 6);
    CALLS(0, 1, GL_UNSIGNED_INT, ui, 7);
    CALLS(0, 1, GL_FLOAT, fl, 2);
    CALLS(0, 1, GL_2_BYTES, b2, 258);
    CALLS(0, 1, GL_3_BYTES, b3, 259);
    CALLS(0, 1, GL_4_BYTES, b4, 260);
    CALLS(0, 3, GL_UNSIGNED_BYTE, ub3, 9);
    CALLS(0, 1, GL_UNSIGNED_BYTE, missing, 0);
    CALLS(0, 0, GL_UNSIGNED_BYTE, ub, 0);
#undef CALLS
    CHECK_ERR(GL_NO_ERROR, "glCallLists");

    for (int i = 0; i < (int)(sizeof names / sizeof names[0]); i++)
        glDeleteLists(names[i], 1);
    glLoadIdentity();
    closeCompat(c, &t);
}

// "floating-point values are truncated to negative infinity"
GPU_TEST(spec_compat_special, call_lists_float_offsets_round_toward_negative_infinity)
{
    static const GLfloat neg[] = { -0.5f };
    MGLTestTarget t;
    GLfloat x;
    OPEN(t);

    translateList(3);
    translateList(4);
    x = callListsX(4, 1, GL_FLOAT, neg);
    CHECK_MSG(x == 3, "base 4 plus -0.5 ran lists adding to %g, want list 3", x);

    glDeleteLists(3, 2);
    glLoadIdentity();
    closeCompat(c, &t);
}

// CallList inside a list is stored as the call, not the called list's commands
GPU_TEST(spec_compat_special, a_call_list_in_a_list_runs_the_called_list_as_it_is_then)
{
    MGLTestTarget t;
    GLuint a;
    OPEN(t);

    a = glGenLists(2);
    glNewList(a, GL_COMPILE);
    glTranslatef(1, 0, 0);
    glEndList();

    glLoadIdentity();
    glNewList(a + 1, GL_COMPILE_AND_EXECUTE);
    glCallList(a);
    glEndList();
    CHECK_MSG(modelviewX() == 1, "compile and execute ran it to %g", modelviewX());

    glNewList(a, GL_COMPILE);
    glTranslatef(5, 0, 0);
    glEndList();
    glLoadIdentity();
    glCallList(a + 1);
    CHECK_MSG(modelviewX() == 5, "the outer list ran %g, want the new inner list's 5", modelviewX());
    CHECK_ERR(GL_NO_ERROR, "nested lists");

    glDeleteLists(a, 2);
    glLoadIdentity();
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, a_list_calling_itself_stops_at_max_list_nesting)
{
    MGLTestTarget t;
    GLuint l;
    GLint max;
    OPEN(t);

    max = geti(GL_MAX_LIST_NESTING);
    l = glGenLists(1);
    glNewList(l, GL_COMPILE);
    glTranslatef(1, 0, 0);
    glCallList(l);
    glEndList();

    glLoadIdentity();
    glCallList(l);
    CHECK_MSG(modelviewX() == (GLfloat)max, "ran %g levels, GL_MAX_LIST_NESTING is %d", modelviewX(), max);
    CHECK_ERR(GL_NO_ERROR, "recursion");

    glDeleteLists(l, 1);
    glLoadIdentity();
    closeCompat(c, &t);
}

// compatibility 21.4.1: these run at once and are not compiled
GPU_TEST(spec_compat_special, commands_not_usable_in_lists_run_at_once_while_compiling)
{
    MGLTestTarget t;
    GLuint l, gone, made, buf = 0;
    GLfloat color[4];
    OPEN(t);

    gone = glGenLists(1);
    l = glGenLists(1);
    glColor3f(1, 0, 0);

    glNewList(l, GL_COMPILE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    CHECK_EQ_INT(geti(GL_UNPACK_ALIGNMENT), 1);
    glEnableClientState(GL_COLOR_ARRAY);
    CHECK(glIsEnabled(GL_COLOR_ARRAY));
    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    CHECK_EQ_INT(geti(GL_CLIENT_ATTRIB_STACK_DEPTH), 1);
    glPopClientAttrib();
    made = glGenLists(1);
    CHECK(made != 0 && glIsList(made));
    glDeleteLists(gone, 1);
    CHECK(!glIsList(gone));
    glGenBuffers(1, &buf);
    CHECK(buf != 0);
    // compiled, not run
    glColor3f(0, 0, 1);
    glGetFloatv(GL_CURRENT_COLOR, color);
    CHECK_MSG(color[0] == 1 && color[2] == 0, "glColor ran while compiling: %g %g %g", color[0], color[1], color[2]);
    glEndList();

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glDisableClientState(GL_COLOR_ARRAY);
    glCallList(l);
    CHECK_EQ_INT(geti(GL_UNPACK_ALIGNMENT), 4);
    CHECK(!glIsEnabled(GL_COLOR_ARRAY));
    CHECK_EQ_INT(geti(GL_CLIENT_ATTRIB_STACK_DEPTH), 0);
    glGetFloatv(GL_CURRENT_COLOR, color);
    CHECK_MSG(color[0] == 0 && color[2] == 1, "the list's glColor gave %g %g %g", color[0], color[1], color[2]);
    CHECK_ERR(GL_NO_ERROR, "immediate commands");

    glDeleteBuffers(1, &buf);
    glDeleteLists(l, 1);
    glDeleteLists(made, 1);
    closeCompat(c, &t);
}

// Appendix B corollary 9: errors in a compiled list come when it is called
GPU_TEST(spec_compat_special, errors_in_a_compiled_list_come_when_it_is_called)
{
    MGLTestTarget t;
    GLuint l;
    OPEN(t);

    l = glGenLists(2);
    glNewList(l, GL_COMPILE);
    glEnable(0xBEEF);
    glEndList();
    CHECK_ERR(GL_NO_ERROR, "compiling glEnable(bad)");
    glCallList(l);
    CHECK_ERR(GL_INVALID_ENUM, "calling the glEnable(bad) list");

    glNewList(l + 1, GL_COMPILE);
    glMapGrid2f(0, 0, 1, 1, 0, 1);
    glEndList();
    CHECK_ERR(GL_NO_ERROR, "compiling glMapGrid2f(0, ...)");
    glCallList(l + 1);
    CHECK_ERR(GL_INVALID_VALUE, "calling the glMapGrid2f(0, ...) list");

    glDeleteLists(l, 2);
    closeCompat(c, &t);
}

// TexImage2D is compiled like any other command, with its pixels read at compile time
GPU_TEST(spec_compat_special, tex_image_in_a_compiled_list_waits_for_call_list)
{
    static const GLubyte red[4] = { 255, 0, 0, 255 };
    GLubyte green[4] = { 0, 255, 0, 255 }, got[4] = { 0 };
    MGLTestTarget t;
    GLuint tex, l;
    OPEN(t);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);

    l = glGenLists(1);
    glNewList(l, GL_COMPILE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, green);
    glEndList();
    green[1] = 0;
    green[2] = 255;

    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, got);
    CHECK_MSG(got[0] == 255 && got[1] == 0, "compiling changed the texture to %d %d %d", got[0], got[1], got[2]);
    glCallList(l);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, got);
    CHECK_MSG(got[0] == 0 && got[1] == 255 && got[2] == 0, "after glCallList %d %d %d, want the green read at compile",
              got[0], got[1], got[2]);
    CHECK_ERR(GL_NO_ERROR, "listed glTexImage2D");

    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(1, &tex);
    glDeleteLists(l, 1);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, instanced_draws_are_an_error_while_compiling)
{
    MGLTestTarget t;
    GLuint l;
    OPEN(t);

    l = glGenLists(1);
    glNewList(l, GL_COMPILE);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 3, 2);
    CHECK_ERR(GL_INVALID_OPERATION, "glDrawArraysInstanced while compiling");
    glEndList();

    glDeleteLists(l, 1);
    closeCompat(c, &t);
}

// client vertex arrays are read when the draw is compiled
GPU_TEST(spec_compat_special, a_list_keeps_client_array_vertices_from_compile_time)
{
    GLfloat verts[8] = { -1, -1, 0, -1, 0, 1, -1, 1 };
    unsigned char left[4], right[4];
    MGLTestTarget t;
    GLuint l;
    OPEN(t);

    glColor3f(1, 1, 0);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, verts);
    l = glGenLists(1);
    glNewList(l, GL_COMPILE);
    glDrawArrays(GL_QUADS, 0, 4);
    glEndList();

    // the right half now, and the arrays off
    for (int i = 0; i < 8; i += 2)
        verts[i] += 1;
    glDisableClientState(GL_VERTEX_ARRAY);

    glCallList(l);
    pixel(&t, 8, 16, left);
    pixel(&t, 24, 16, right);
    CHECK_MSG(IS(left, 255, 255, 0), "left half %d %d %d", left[0], left[1], left[2]);
    CHECK_MSG(IS(right, 0, 0, 0), "right half %d %d %d", right[0], right[1], right[2]);
    CHECK_ERR(GL_NO_ERROR, "listed client arrays");

    glDeleteLists(l, 1);
    closeCompat(c, &t);
}

// --- evaluators (compatibility 21.1) ----------------------------------------------

GPU_TEST(spec_compat_special, map_commands_report_their_errors_and_change_nothing)
{
    static GLfloat pts[64 * 4 * 4];
    MGLTestTarget t;
    GLint max, order[2] = { 0, 0 };
    OPEN(t);

    max = geti(GL_MAX_EVAL_ORDER);
    CHECK_MSG(max >= 8 && max <= 64, "GL_MAX_EVAL_ORDER %d", max);
    if (max > 64)
        max = 63;

    glMap1f(GL_MAP2_VERTEX_3, 0, 1, 3, 2, pts);
    CHECK_ERR(GL_INVALID_ENUM, "glMap1f with a 2D target");
    glMap2f(GL_MAP1_VERTEX_3, 0, 1, 6, 2, 0, 1, 3, 2, pts);
    CHECK_ERR(GL_INVALID_ENUM, "glMap2f with a 1D target");
    glMap1f(GL_MAP1_VERTEX_3, 0, 1, 3, 0, pts);
    CHECK_ERR(GL_INVALID_VALUE, "order 0");
    glMap1f(GL_MAP1_VERTEX_3, 0, 1, 3, max + 1, pts);
    CHECK_ERR(GL_INVALID_VALUE, "order past GL_MAX_EVAL_ORDER");
    glMap1f(GL_MAP1_VERTEX_3, 0, 1, 2, 2, pts);
    CHECK_ERR(GL_INVALID_VALUE, "stride under k");
    glMap1f(GL_MAP1_VERTEX_3, 1, 1, 3, 2, pts);
    CHECK_ERR(GL_INVALID_VALUE, "u1 == u2");
    glMap2f(GL_MAP2_VERTEX_3, 0, 1, 6, 2, 0.5f, 0.5f, 3, 2, pts);
    CHECK_ERR(GL_INVALID_VALUE, "v1 == v2");
    glMap2f(GL_MAP2_VERTEX_3, 0, 1, 6, 2, 0, 1, 3, 0, pts);
    CHECK_ERR(GL_INVALID_VALUE, "vorder 0");

    glActiveTexture(GL_TEXTURE1);
    glMap1f(GL_MAP1_VERTEX_3, 0, 1, 3, 2, pts);
    CHECK_ERR(GL_INVALID_OPERATION, "glMap1f with GL_TEXTURE1 active");
    glMap2f(GL_MAP2_VERTEX_3, 0, 1, 6, 2, 0, 1, 3, 2, pts);
    CHECK_ERR(GL_INVALID_OPERATION, "glMap2f with GL_TEXTURE1 active");
    glActiveTexture(GL_TEXTURE0);

    glGetMapiv(GL_MAP1_VERTEX_3, GL_ORDER, order);
    CHECK_EQ_INT(order[0], 1);
    glGetMapiv(GL_MAP2_VERTEX_3, GL_ORDER, order);
    CHECK(order[0] == 1 && order[1] == 1);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, grid_mesh_and_get_map_report_their_errors)
{
    MGLTestTarget t;
    GLfloat v[4];
    OPEN(t);

    glMapGrid1f(0, 0, 1);
    CHECK_ERR(GL_INVALID_VALUE, "glMapGrid1f(0)");
    glMapGrid2f(1, 0, 1, 0, 0, 1);
    CHECK_ERR(GL_INVALID_VALUE, "glMapGrid2f vn 0");
    glEvalMesh1(GL_FILL, 0, 1);
    CHECK_ERR(GL_INVALID_ENUM, "glEvalMesh1(GL_FILL)");
    glEvalMesh2(GL_TRIANGLES, 0, 1, 0, 1);
    CHECK_ERR(GL_INVALID_ENUM, "glEvalMesh2 with a bad mode");
    glGetMapfv(GL_MAP1_VERTEX_3, GL_TEXTURE_2D, v);
    CHECK_ERR(GL_INVALID_ENUM, "glGetMapfv bad query");
    glGetMapfv(GL_TEXTURE_2D, GL_ORDER, v);
    CHECK_ERR(GL_INVALID_ENUM, "glGetMapfv bad target");

    CHECK_EQ_INT(geti(GL_MAP1_GRID_SEGMENTS), 1);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, evaluator_state_starts_as_the_spec_says)
{
    MGLTestTarget t;
    GLfloat v[4], g[4];
    GLint o[2];
    OPEN(t);

    glGetMapiv(GL_MAP1_COLOR_4, GL_ORDER, o);
    CHECK_EQ_INT(o[0], 1);
    glGetMapiv(GL_MAP2_TEXTURE_COORD_2, GL_ORDER, o);
    CHECK(o[0] == 1 && o[1] == 1);

    glGetMapfv(GL_MAP1_COLOR_4, GL_COEFF, v);
    CHECK_MSG(v[0] == 1 && v[1] == 1 && v[2] == 1 && v[3] == 1, "color map %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetMapfv(GL_MAP2_NORMAL, GL_COEFF, v);
    CHECK_MSG(v[0] == 0 && v[1] == 0 && v[2] == 1, "normal map %g %g %g", v[0], v[1], v[2]);
    glGetMapfv(GL_MAP1_VERTEX_4, GL_COEFF, v);
    CHECK_MSG(v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 1, "vertex 4 map %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetMapfv(GL_MAP1_TEXTURE_COORD_4, GL_COEFF, v);
    CHECK_MSG(v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 1, "texture 4 map %g %g %g %g", v[0], v[1], v[2], v[3]);
    glGetMapfv(GL_MAP2_VERTEX_3, GL_DOMAIN, v);
    CHECK(v[0] == 0 && v[1] == 1 && v[2] == 0 && v[3] == 1);

    CHECK_EQ_INT(geti(GL_MAP1_GRID_SEGMENTS), 1);
    glGetIntegerv(GL_MAP2_GRID_SEGMENTS, o);
    CHECK(o[0] == 1 && o[1] == 1);
    glGetFloatv(GL_MAP1_GRID_DOMAIN, g);
    CHECK(g[0] == 0 && g[1] == 1);
    glGetFloatv(GL_MAP2_GRID_DOMAIN, g);
    CHECK(g[0] == 0 && g[1] == 1 && g[2] == 0 && g[3] == 1);
    CHECK(!glIsEnabled(GL_AUTO_NORMAL) && !glIsEnabled(GL_MAP1_VERTEX_3) && !glIsEnabled(GL_MAP2_COLOR_4));
    CHECK_ERR(GL_NO_ERROR, "evaluator queries");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, get_map_returns_the_control_points_domain_and_order)
{
    // stride 5: the last two values of each block are not part of the map
    static const GLfloat pts[3][5] = { { 1, 2, 3, 99, 99 }, { 4, 5, 6, 99, 99 }, { 7, 8, 9.6f, 99, 99 } };
    MGLTestTarget t;
    GLfloat v[9], d[2];
    GLint o = 0, iv[9];
    OPEN(t);

    glMap1f(GL_MAP1_VERTEX_3, 2, 4, 5, 3, &pts[0][0]);
    glGetMapiv(GL_MAP1_VERTEX_3, GL_ORDER, &o);
    CHECK_EQ_INT(o, 3);
    glGetMapfv(GL_MAP1_VERTEX_3, GL_DOMAIN, d);
    CHECK(d[0] == 2 && d[1] == 4);
    glGetMapfv(GL_MAP1_VERTEX_3, GL_COEFF, v);
    for (int i = 0; i < 9; i++)
        CHECK_MSG(FEQ(v[i], pts[i / 3][i % 3]), "coefficient %d is %g, want %g", i, v[i], pts[i / 3][i % 3]);
    glGetMapiv(GL_MAP1_VERTEX_3, GL_COEFF, iv);
    CHECK_MSG(iv[8] == 10, "integer coefficient %d, want 9.6 rounded to 10", iv[8]);
    CHECK_ERR(GL_NO_ERROR, "glGetMap");

    closeCompat(c, &t);
}

// evaluated values feed the vertex; the current ones stay
GPU_TEST(spec_compat_special, eval_coord_uses_the_enabled_maps_and_keeps_the_current_values)
{
    static const GLfloat vtx[2][3] = { { -1, -0.5f, 0 }, { 1, 0.5f, 0 } };
    static const GLfloat col[2][4] = { { 1, 0, 0, 1 }, { 0, 0, 1, 1 } };
    static const GLfloat tc1[1] = { 0.9f }, tc2[2] = { 0.25f, 0.75f };
    // u = 5 of 0..10 is the middle: window (16, 16, 0.5)
    static const GLfloat want[12] = { GL_POINT_TOKEN, 16, 16, 0.5f, 0.5f, 0, 0.5f, 1, 0.25f, 0.75f, 0, 1 };
    MGLTestTarget t;
    GLfloat fb[32], cur[4];
    GLint n;
    OPEN(t);

    glMap1f(GL_MAP1_VERTEX_3, 0, 10, 3, 2, &vtx[0][0]);
    glMap1f(GL_MAP1_COLOR_4, 0, 10, 4, 2, &col[0][0]);
    glMap1f(GL_MAP1_TEXTURE_COORD_1, 0, 10, 1, 1, tc1);
    glMap1f(GL_MAP1_TEXTURE_COORD_2, 0, 10, 2, 1, tc2);
    glEnable(GL_MAP1_VERTEX_3);
    glEnable(GL_MAP1_COLOR_4);
    glEnable(GL_MAP1_TEXTURE_COORD_1);
    glEnable(GL_MAP1_TEXTURE_COORD_2);
    glColor4f(0, 1, 0, 1);
    glTexCoord2f(0.5f, 0.5f);

    glFeedbackBuffer(32, GL_3D_COLOR_TEXTURE, fb);
    glRenderMode(GL_FEEDBACK);
    glBegin(GL_POINTS);
    glEvalCoord1f(5);
    glEnd();
    n = glRenderMode(GL_RENDER);

    CHECK_EQ_INT(n, 12);
    for (int i = 0; i < 12 && n == 12; i++)
        CHECK_MSG(FEQ(fb[i], want[i]), "value %d is %g, want %g", i, fb[i], want[i]);

    glGetFloatv(GL_CURRENT_COLOR, cur);
    CHECK_MSG(cur[0] == 0 && cur[1] == 1 && cur[2] == 0, "current colour %g %g %g", cur[0], cur[1], cur[2]);
    glGetFloatv(GL_CURRENT_TEXTURE_COORDS, cur);
    CHECK_MSG(cur[0] == 0.5f && cur[1] == 0.5f, "current texture coords %g %g", cur[0], cur[1]);
    CHECK_ERR(GL_NO_ERROR, "glEvalCoord1f");

    glDisable(GL_MAP1_VERTEX_3);
    glDisable(GL_MAP1_COLOR_4);
    glDisable(GL_MAP1_TEXTURE_COORD_1);
    glDisable(GL_MAP1_TEXTURE_COORD_2);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, evaluation_without_a_vertex_map_does_nothing)
{
    MGLTestTarget t;
    GLfloat fb[32];
    GLint n;
    OPEN(t);

    glEnable(GL_MAP1_COLOR_4);
    glEnable(GL_MAP2_COLOR_4);
    glFeedbackBuffer(32, GL_2D, fb);
    glRenderMode(GL_FEEDBACK);
    glBegin(GL_POINTS);
    glEvalCoord1f(0.5f);
    glEvalCoord2f(0.5f, 0.5f);
    glEnd();
    glEvalMesh2(GL_FILL, 0, 1, 0, 1);
    n = glRenderMode(GL_RENDER);
    CHECK_EQ_INT(n, 0);
    CHECK_ERR(GL_NO_ERROR, "evaluation without a vertex map");

    glDisable(GL_MAP1_COLOR_4);
    glDisable(GL_MAP2_COLOR_4);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, eval_point1_and_eval_mesh1_walk_the_grid)
{
    static const GLfloat line[2][3] = { { -1, 0, 0 }, { 1, 0, 0 } };
    // EvalPoint1(1) of 4: x 8; EvalMesh1 points 1..3: x 8, 16, 24;
    // EvalMesh1 lines over the grid 0.5..1: x 16, 24, 32
    static const GLfloat want[22] = {
        GL_POINT_TOKEN, 8, 16,
        GL_POINT_TOKEN, 8, 16, GL_POINT_TOKEN, 16, 16, GL_POINT_TOKEN, 24, 16,
        GL_LINE_RESET_TOKEN, 16, 16, 24, 16, GL_LINE_TOKEN, 24, 16, 32, 16,
    };
    MGLTestTarget t;
    GLfloat fb[64];
    GLint n;
    OPEN(t);

    glMap1f(GL_MAP1_VERTEX_3, 0, 1, 3, 2, &line[0][0]);
    glEnable(GL_MAP1_VERTEX_3);
    glFeedbackBuffer(64, GL_2D, fb);
    glRenderMode(GL_FEEDBACK);

    glMapGrid1f(4, 0, 1);
    glBegin(GL_POINTS);
    glEvalPoint1(1);
    glEnd();
    glEvalMesh1(GL_POINT, 1, 3);
    glMapGrid1f(2, 0.5f, 1);
    glEvalMesh1(GL_LINE, 0, 2);
    n = glRenderMode(GL_RENDER);

    CHECK_EQ_INT(n, 22);
    for (int i = 0; i < 22 && n == 22; i++)
        CHECK_MSG(FEQ(fb[i], want[i]), "value %d is %g, want %g", i, fb[i], want[i]);
    CHECK_ERR(GL_NO_ERROR, "1D grid");

    glDisable(GL_MAP1_VERTEX_3);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, eval_mesh2_points_lines_and_fill_walk_the_grid)
{
    MGLTestTarget t;
    GLfloat fb[256];
    GLint n;
    OPEN(t);

    fullScreenPatch();
    glEnable(GL_MAP2_VERTEX_3);
    glFeedbackBuffer(256, GL_2D, fb);

    // nine points, u across first: (0,0) (16,0) (32,0) (0,16) ...
    glRenderMode(GL_FEEDBACK);
    glMapGrid2f(2, 0, 1, 2, 0, 1);
    glEvalMesh2(GL_POINT, 0, 2, 0, 2);
    glBegin(GL_POINTS);
    glEvalPoint2(2, 0);
    glEnd();
    n = glRenderMode(GL_RENDER);
    CHECK_EQ_INT(n, 30);
    if (n == 30)
    {
        CHECK_EQ_INT(feedbackItems(fb, n, 2, GL_POINT_TOKEN), 10);
        CHECK_MSG(FEQ(fb[4], 16) && FEQ(fb[5], 0), "second point %g %g, want 16 0", fb[4], fb[5]);
        CHECK_MSG(FEQ(fb[10], 0) && FEQ(fb[11], 16), "fourth point %g %g, want 0 16", fb[10], fb[11]);
        CHECK_MSG(FEQ(fb[28], 32) && FEQ(fb[29], 0), "glEvalPoint2(2, 0) %g %g, want 32 0", fb[28], fb[29]);
    }

    // one cell: two strips each way, one segment each
    glRenderMode(GL_FEEDBACK);
    glMapGrid2f(1, 0, 1, 1, 0, 1);
    glEvalMesh2(GL_LINE, 0, 1, 0, 1);
    n = glRenderMode(GL_RENDER);
    CHECK_MSG(feedbackItems(fb, n, 2, GL_LINE_RESET_TOKEN) == 4 && feedbackItems(fb, n, 2, GL_LINE_TOKEN) == 0,
              "glEvalMesh2(GL_LINE) gave %d values", n);

    glRenderMode(GL_FEEDBACK);
    glEvalMesh2(GL_FILL, 0, 1, 0, 1);
    n = glRenderMode(GL_RENDER);
    CHECK_MSG(n > 0 && feedbackItems(fb, n, 2, GL_POLYGON_TOKEN) >= 1 && feedbackItems(fb, n, 2, GL_LINE_TOKEN) == 0,
              "glEvalMesh2(GL_FILL) gave %d values", n);
    CHECK_ERR(GL_NO_ERROR, "2D grid");

    glDisable(GL_MAP2_VERTEX_3);
    closeCompat(c, &t);
}

// without GL_AUTO_NORMAL, an enabled normal map gives the normal
GPU_TEST(spec_compat_special, a_normal_map_lights_an_evaluated_patch_without_auto_normal)
{
    static const GLfloat up[3] = { 0, 0, 1 };
    MGLTestTarget t;
    unsigned char lit[4];
    GLfloat normal[4];
    OPEN(t);

    glNormal3f(0, 0, -1);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    fullScreenPatch();
    glMap2f(GL_MAP2_NORMAL, 0, 1, 3, 1, 0, 1, 3, 1, up);
    glEnable(GL_MAP2_VERTEX_3);
    glEnable(GL_MAP2_NORMAL);
    glMapGrid2f(1, 0, 1, 1, 0, 1);
    glEvalMesh2(GL_FILL, 0, 1, 0, 1);

    // diffuse 0.8 plus ambient 0.04
    pixel(&t, 16, 16, lit);
    CHECK_MSG(lit[0] > 180, "lit %d %d %d", lit[0], lit[1], lit[2]);
    glGetFloatv(GL_CURRENT_NORMAL, normal);
    CHECK_MSG(normal[2] == -1, "current normal z %g", normal[2]);
    CHECK_ERR(GL_NO_ERROR, "normal map");

    glDisable(GL_MAP2_VERTEX_3);
    glDisable(GL_MAP2_NORMAL);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHTING);
    closeCompat(c, &t);
}

// --- selection (compatibility 21.2) ---------------------------------------------

GPU_TEST(spec_compat_special, render_mode_and_buffer_commands_report_their_errors)
{
    MGLTestTarget t;
    GLuint sel[16];
    GLfloat fb[16];
    OPEN(t);

    CHECK_EQ_INT(geti(GL_RENDER_MODE), GL_RENDER);
    glRenderMode(GL_SELECT);
    CHECK_ERR(GL_INVALID_OPERATION, "GL_SELECT before glSelectBuffer");
    glRenderMode(GL_FEEDBACK);
    CHECK_ERR(GL_INVALID_OPERATION, "GL_FEEDBACK before glFeedbackBuffer");
    CHECK_EQ_INT(geti(GL_RENDER_MODE), GL_RENDER);
    glRenderMode(0x1234);
    CHECK_ERR(GL_INVALID_ENUM, "glRenderMode(bad)");

    glSelectBuffer(-1, sel);
    CHECK_ERR(GL_INVALID_VALUE, "glSelectBuffer(-1)");
    glFeedbackBuffer(-1, GL_2D, fb);
    CHECK_ERR(GL_INVALID_VALUE, "glFeedbackBuffer(-1)");
    glFeedbackBuffer(16, GL_RGBA, fb);
    CHECK_ERR(GL_INVALID_ENUM, "glFeedbackBuffer bad type");

    glSelectBuffer(16, sel);
    glRenderMode(GL_SELECT);
    CHECK_EQ_INT(geti(GL_RENDER_MODE), GL_SELECT);
    glSelectBuffer(16, sel);
    CHECK_ERR(GL_INVALID_OPERATION, "glSelectBuffer in selection mode");
    glRenderMode(GL_RENDER);

    glFeedbackBuffer(16, GL_2D, fb);
    glRenderMode(GL_FEEDBACK);
    CHECK_EQ_INT(geti(GL_RENDER_MODE), GL_FEEDBACK);
    glFeedbackBuffer(16, GL_2D, fb);
    CHECK_ERR(GL_INVALID_OPERATION, "glFeedbackBuffer in feedback mode");
    glRenderMode(GL_RENDER);
    CHECK_ERR(GL_NO_ERROR, "leaving feedback mode");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, the_name_stack_reports_underflow_overflow_and_an_empty_load)
{
    MGLTestTarget t;
    GLuint sel[16];
    GLint max;
    OPEN(t);

    max = geti(GL_MAX_NAME_STACK_DEPTH);
    CHECK_MSG(max >= 64 && max < 100000, "GL_MAX_NAME_STACK_DEPTH %d", max);

    glSelectBuffer(16, sel);
    glRenderMode(GL_SELECT);
    glLoadName(1);
    CHECK_ERR(GL_INVALID_OPERATION, "glLoadName on an empty stack");
    glPopName();
    CHECK_ERR(GL_STACK_UNDERFLOW, "glPopName on an empty stack");

    for (GLint i = 0; i < max && i < 100000; i++)
        glPushName((GLuint)i);
    CHECK_ERR(GL_NO_ERROR, "filling the name stack");
    CHECK_EQ_INT(geti(GL_NAME_STACK_DEPTH), max);
    glPushName(1);
    CHECK_ERR(GL_STACK_OVERFLOW, "glPushName on a full stack");
    CHECK_EQ_INT(geti(GL_NAME_STACK_DEPTH), max);

    // glRenderMode empties the stack
    glRenderMode(GL_RENDER);
    glRenderMode(GL_SELECT);
    CHECK_EQ_INT(geti(GL_NAME_STACK_DEPTH), 0);
    glRenderMode(GL_RENDER);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, name_stack_commands_do_nothing_outside_selection_mode)
{
    MGLTestTarget t;
    OPEN(t);

    glPushName(3);
    CHECK_ERR(GL_NO_ERROR, "glPushName in render mode");
    CHECK_EQ_INT(geti(GL_NAME_STACK_DEPTH), 0);
    glPopName();
    CHECK_ERR(GL_NO_ERROR, "glPopName in render mode");
    glLoadName(4);
    CHECK_ERR(GL_NO_ERROR, "glLoadName in render mode");
    glInitNames();
    CHECK_ERR(GL_NO_ERROR, "glInitNames in render mode");

    closeCompat(c, &t);
}

// A hit record goes out at the next stack change after a hit, with the
// window depths scaled by 2^32 - 1
GPU_TEST(spec_compat_special, hit_records_merge_hits_until_the_name_stack_changes)
{
    static const GLuint want[7] = { 0, 0, 0, 1, 0, 0xFFFFFFFFu, 1 };
    MGLTestTarget t;
    GLuint sel[32];
    GLint hits;
    OPEN(t);

    memset(sel, 0, sizeof sel);
    glSelectBuffer(32, sel);
    glRenderMode(GL_SELECT);
    // a hit with nothing on the stack
    point3(0, 0, -1);
    glPushName(1);
    // two hits, one record: depths 1 and 0
    point3(0, 0, 1);
    point3(0.5f, 0.5f, -1);
    glLoadName(2);
    // no hit, no record
    glLoadName(3);
    glPopName();
    hits = glRenderMode(GL_RENDER);

    CHECK_EQ_INT(hits, 2);
    for (int i = 0; i < 7 && hits == 2; i++)
        CHECK_MSG(sel[i] == want[i], "word %d is 0x%x, want 0x%x", i, sel[i], want[i]);
    CHECK_ERR(GL_NO_ERROR, "selection");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, selection_overflow_returns_minus_one_and_writes_what_fits)
{
    MGLTestTarget t;
    GLuint sel[8];
    GLint hits;
    OPEN(t);

    for (int i = 0; i < 8; i++)
        sel[i] = 0xDEAD;

    // two records of four words in room for five
    glSelectBuffer(5, sel);
    glRenderMode(GL_SELECT);
    glPushName(1);
    point3(0, 0, 0);
    glLoadName(2);
    point3(0, 0, 0);
    hits = glRenderMode(GL_RENDER);

    CHECK_EQ_INT(hits, -1);
    CHECK_MSG(sel[0] == 1 && sel[3] == 1, "first record %u .. %u", sel[0], sel[3]);
    CHECK_MSG(sel[4] == 1, "the part of the second record that fits is 0x%x, want its name count 1", sel[4]);
    CHECK_MSG(sel[5] == 0xDEAD, "wrote past the buffer size: 0x%x", sel[5]);

    // the overflow flag is cleared
    glRenderMode(GL_SELECT);
    glPushName(7);
    point3(0, 0, 0);
    hits = glRenderMode(GL_RENDER);
    CHECK_EQ_INT(hits, 1);
    CHECK_ERR(GL_NO_ERROR, "overflow");

    closeCompat(c, &t);
}

// culled polygons make no hit; the polygon mode does not matter
GPU_TEST(spec_compat_special, selection_skips_culled_polygons_and_ignores_polygon_mode)
{
    MGLTestTarget t;
    GLuint sel[16];
    GLint hits;
    OPEN(t);

    memset(sel, 0, sizeof sel);
    glSelectBuffer(16, sel);
    glRenderMode(GL_SELECT);
    glPushName(1);

    glEnable(GL_CULL_FACE);
    glBegin(GL_TRIANGLES);
    glVertex2f(-0.5f, -0.5f); glVertex2f(0, 0.5f); glVertex2f(0.5f, -0.5f);
    glEnd();
    glDisable(GL_CULL_FACE);
    glLoadName(2);

    // edges all outside the view volume, inside it filled
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glBegin(GL_QUADS);
    glVertex2f(-3, -3); glVertex2f(3, -3); glVertex2f(3, 3); glVertex2f(-3, 3);
    glEnd();
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    hits = glRenderMode(GL_RENDER);

    CHECK_EQ_INT(hits, 1);
    if (hits == 1)
        CHECK_MSG(sel[3] == 2, "hit for name %u, want 2", sel[3]);
    CHECK_ERR(GL_NO_ERROR, "culling and polygon mode");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, raster_pos_and_window_pos_make_hits)
{
    static const GLuint want[8] = { 1, 0, 0, 2, 1, 0, 0, 3 };
    MGLTestTarget t;
    GLuint sel[16];
    GLint hits;
    OPEN(t);

    memset(sel, 0, sizeof sel);
    glSelectBuffer(16, sel);
    glRenderMode(GL_SELECT);
    glPushName(1);
    glRasterPos2f(5, 5);
    glLoadName(2);
    glRasterPos3f(0, 0, -1);
    glLoadName(3);
    glWindowPos2i(3, 3);
    hits = glRenderMode(GL_RENDER);

    CHECK_EQ_INT(hits, 2);
    for (int i = 0; i < 8 && hits == 2; i++)
        CHECK_MSG(sel[i] == want[i], "word %d is 0x%x, want 0x%x", i, sel[i], want[i]);
    CHECK_ERR(GL_NO_ERROR, "raster positions");

    closeCompat(c, &t);
}

// --- feedback (compatibility 21.3) ---------------------------------------------

GPU_TEST(spec_compat_special, feedback_vertex_size_follows_the_type)
{
    static const GLenum types[5] = { GL_2D, GL_3D, GL_3D_COLOR, GL_3D_COLOR_TEXTURE, GL_4D_COLOR_TEXTURE };
    static const int sizes[5] = { 2, 3, 7, 11, 12 };
    // (0, 1, 0, 2) is window (16, 24, 0.5) with clip w 2
    static const GLfloat want[13] = { GL_POINT_TOKEN, 16, 24, 0.5f, 2, 0, 1, 0, 1, 0.25f, 0.5f, 0, 1 };
    MGLTestTarget t;
    GLfloat fb[32];
    GLint n;
    OPEN(t);

    glColor4f(0, 1, 0, 1);
    glTexCoord2f(0.25f, 0.5f);
    for (int i = 0; i < 5; i++)
    {
        memset(fb, 0, sizeof fb);
        glFeedbackBuffer(32, types[i], fb);
        CHECK_EQ_INT(geti(GL_FEEDBACK_BUFFER_TYPE), (GLint)types[i]);
        glRenderMode(GL_FEEDBACK);
        glBegin(GL_POINTS);
        glVertex4f(0, 1, 0, 2);
        glEnd();
        n = glRenderMode(GL_RENDER);
        CHECK_MSG(n == 1 + sizes[i], "type 0x%x gave %d values, want %d", types[i], n, 1 + sizes[i]);
    }

    // the last was GL_4D_COLOR_TEXTURE
    for (int i = 0; i < 13 && n == 13; i++)
        CHECK_MSG(FEQ(fb[i], want[i]), "GL_4D_COLOR_TEXTURE value %d is %g, want %g", i, fb[i], want[i]);
    CHECK_ERR(GL_NO_ERROR, "feedback types");

    closeCompat(c, &t);
}

// a strip resets the line stipple once, independent lines every segment
GPU_TEST(spec_compat_special, feedback_marks_line_stipple_resets)
{
    static const GLfloat want[10] = { GL_LINE_RESET_TOKEN, 8, 8, 16, 8, GL_LINE_TOKEN, 16, 8, 16, 16 };
    MGLTestTarget t;
    GLfloat fb[32];
    GLint n;
    OPEN(t);

    glFeedbackBuffer(32, GL_2D, fb);
    glRenderMode(GL_FEEDBACK);
    glBegin(GL_LINE_STRIP);
    glVertex2f(-0.5f, -0.5f); glVertex2f(0, -0.5f); glVertex2f(0, 0);
    glEnd();
    n = glRenderMode(GL_RENDER);
    CHECK_EQ_INT(n, 10);
    for (int i = 0; i < 10 && n == 10; i++)
        CHECK_MSG(FEQ(fb[i], want[i]), "strip value %d is %g, want %g", i, fb[i], want[i]);

    glRenderMode(GL_FEEDBACK);
    glBegin(GL_LINES);
    glVertex2f(-0.5f, -0.5f); glVertex2f(0, -0.5f);
    glVertex2f(0, 0); glVertex2f(0.5f, 0);
    glEnd();
    n = glRenderMode(GL_RENDER);
    CHECK_MSG(n == 10 && feedbackItems(fb, n, 2, GL_LINE_RESET_TOKEN) == 2, "independent lines: %d values, first 0x%x",
              n, (GLenum)fb[0]);
    CHECK_ERR(GL_NO_ERROR, "line feedback");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, feedback_gives_bitmap_and_pixel_tokens_at_a_valid_raster_position)
{
    static const GLfloat want[9] = { GL_BITMAP_TOKEN, 16, 16, GL_DRAW_PIXEL_TOKEN, 16, 16, GL_COPY_PIXEL_TOKEN, 16, 16 };
    static const GLubyte px[4] = { 255, 255, 255, 255 }, bits[1] = { 0x80 };
    MGLTestTarget t;
    GLfloat fb[32];
    GLint n;
    OPEN(t);

    glFeedbackBuffer(32, GL_2D, fb);
    glRenderMode(GL_FEEDBACK);
    glRasterPos2f(0, 0);
    glBitmap(1, 1, 0, 0, 0, 0, bits);
    glDrawPixels(1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glCopyPixels(0, 0, 1, 1, GL_COLOR);
    // an invalid raster position gives nothing
    glRasterPos2f(3, 3);
    glBitmap(1, 1, 0, 0, 0, 0, bits);
    glDrawPixels(1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    n = glRenderMode(GL_RENDER);

    CHECK_EQ_INT(n, 9);
    for (int i = 0; i < 9 && n == 9; i++)
        CHECK_MSG(FEQ(fb[i], want[i]), "value %d is %g, want %g", i, fb[i], want[i]);
    CHECK_ERR(GL_NO_ERROR, "raster feedback");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, feedback_overflow_returns_minus_one_and_stays_in_the_buffer)
{
    MGLTestTarget t;
    GLfloat fb[8];
    GLint n;
    OPEN(t);

    for (int i = 0; i < 8; i++)
        fb[i] = -7;

    // a 3D point is four values; the pass-through does not fit
    glFeedbackBuffer(4, GL_3D, fb);
    glRenderMode(GL_FEEDBACK);
    point3(0, 0, 0);
    glPassThrough(9);
    n = glRenderMode(GL_RENDER);
    CHECK_EQ_INT(n, -1);
    CHECK_MSG(fb[0] == GL_POINT_TOKEN && FEQ(fb[1], 16), "point %g %g", fb[0], fb[1]);
    CHECK_MSG(fb[4] == -7, "wrote past the buffer size: %g", fb[4]);

    // the overflow flag is cleared
    glRenderMode(GL_FEEDBACK);
    glPassThrough(1);
    n = glRenderMode(GL_RENDER);
    CHECK_EQ_INT(n, 2);
    CHECK_ERR(GL_NO_ERROR, "feedback overflow");

    closeCompat(c, &t);
}

// feedback comes after culling and the polygon mode
GPU_TEST(spec_compat_special, feedback_follows_culling_and_the_polygon_mode)
{
    MGLTestTarget t;
    GLfloat fb[64];
    GLint n;
    OPEN(t);

    glFeedbackBuffer(64, GL_2D, fb);

    glRenderMode(GL_FEEDBACK);
    glEnable(GL_CULL_FACE);
    glBegin(GL_TRIANGLES);
    glVertex2f(-0.5f, -0.5f); glVertex2f(0, 0.5f); glVertex2f(0.5f, -0.5f);
    glEnd();
    glDisable(GL_CULL_FACE);
    n = glRenderMode(GL_RENDER);
    CHECK_MSG(n == 0, "a culled triangle gave %d values", n);

    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glRenderMode(GL_FEEDBACK);
    glBegin(GL_TRIANGLES);
    glVertex2f(-0.5f, -0.5f); glVertex2f(0.5f, -0.5f); glVertex2f(0, 0.5f);
    glEnd();
    n = glRenderMode(GL_RENDER);
    CHECK_MSG(n == 15 && feedbackItems(fb, n, 2, GL_LINE_TOKEN) + feedbackItems(fb, n, 2, GL_LINE_RESET_TOKEN) == 3,
              "GL_LINE triangle: %d values, first token 0x%x, want three lines", n, n > 0 ? (GLenum)fb[0] : 0);

    glPolygonMode(GL_FRONT_AND_BACK, GL_POINT);
    glRenderMode(GL_FEEDBACK);
    glBegin(GL_TRIANGLES);
    glVertex2f(-0.5f, -0.5f); glVertex2f(0.5f, -0.5f); glVertex2f(0, 0.5f);
    glEnd();
    n = glRenderMode(GL_RENDER);
    CHECK_MSG(n == 9 && feedbackItems(fb, n, 2, GL_POINT_TOKEN) == 3,
              "GL_POINT triangle: %d values, first token 0x%x, want three points", n, n > 0 ? (GLenum)fb[0] : 0);

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    CHECK_ERR(GL_NO_ERROR, "polygon feedback");
    closeCompat(c, &t);
}

// the colour fed back is the lit one
GPU_TEST(spec_compat_special, feedback_returns_the_lit_colour)
{
    MGLTestTarget t;
    GLfloat fb[16];
    GLint n;
    OPEN(t);

    // no lights on: global ambient 0.2 times material ambient 0.2, alpha from the diffuse 1
    glEnable(GL_LIGHTING);
    glColor4f(1, 0, 0, 1);
    glFeedbackBuffer(16, GL_3D_COLOR, fb);
    glRenderMode(GL_FEEDBACK);
    point3(0, 0, 0);
    n = glRenderMode(GL_RENDER);
    glDisable(GL_LIGHTING);

    CHECK_EQ_INT(n, 8);
    if (n == 8)
        CHECK_MSG(fabsf(fb[4] - 0.04f) < 0.01f && fabsf(fb[5] - 0.04f) < 0.01f && fabsf(fb[6] - 0.04f) < 0.01f &&
                  FEQ(fb[7], 1), "colour %g %g %g %g, want 0.04 0.04 0.04 1", fb[4], fb[5], fb[6], fb[7]);

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, pass_through_and_buffer_queries_follow_the_mode)
{
    MGLTestTarget t;
    GLuint sel[8];
    GLfloat fb[8];
    void *p = NULL;
    OPEN(t);

    glPassThrough(3);
    CHECK_ERR(GL_NO_ERROR, "glPassThrough in render mode");

    glFeedbackBuffer(8, GL_3D, fb);
    CHECK_EQ_INT(geti(GL_FEEDBACK_BUFFER_SIZE), 8);
    CHECK_EQ_INT(geti(GL_FEEDBACK_BUFFER_TYPE), GL_3D);
    glGetPointerv(GL_FEEDBACK_BUFFER_POINTER, &p);
    CHECK(p == (void *)fb);

    glSelectBuffer(6, sel);
    CHECK_EQ_INT(geti(GL_SELECTION_BUFFER_SIZE), 6);
    glGetPointerv(GL_SELECTION_BUFFER_POINTER, &p);
    CHECK(p == (void *)sel);

    glRenderMode(GL_FEEDBACK);
    glBegin(GL_POINTS);
    glPassThrough(1);
    glEnd();
    CHECK_ERR(GL_INVALID_OPERATION, "glPassThrough between glBegin and glEnd");
    CHECK_EQ_INT(glRenderMode(GL_RENDER), 0);

    closeCompat(c, &t);
}

// --- attribute stacks (compatibility 21.6) ---------------------------------------

GPU_TEST(spec_compat_special, attribute_stacks_overflow_and_underflow_at_their_depths)
{
    MGLTestTarget t;
    GLint max, cmax;
    OPEN(t);

    max = geti(GL_MAX_ATTRIB_STACK_DEPTH);
    cmax = geti(GL_MAX_CLIENT_ATTRIB_STACK_DEPTH);
    CHECK_MSG(max >= 16 && max <= 1024, "GL_MAX_ATTRIB_STACK_DEPTH %d", max);
    CHECK_MSG(cmax >= 16 && cmax <= 1024, "GL_MAX_CLIENT_ATTRIB_STACK_DEPTH %d", cmax);
    CHECK_EQ_INT(geti(GL_ATTRIB_STACK_DEPTH), 0);

    for (GLint i = 0; i < max && i < 1024; i++)
        glPushAttrib(GL_ALL_ATTRIB_BITS);
    CHECK_ERR(GL_NO_ERROR, "filling the attribute stack");
    CHECK_EQ_INT(geti(GL_ATTRIB_STACK_DEPTH), max);
    glPushAttrib(GL_CURRENT_BIT);
    CHECK_ERR(GL_STACK_OVERFLOW, "glPushAttrib on a full stack");
    CHECK_EQ_INT(geti(GL_ATTRIB_STACK_DEPTH), max);
    for (GLint i = 0; i < max && i < 1024; i++)
        glPopAttrib();

    for (GLint i = 0; i < cmax && i < 1024; i++)
        glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);
    CHECK_EQ_INT(geti(GL_CLIENT_ATTRIB_STACK_DEPTH), cmax);
    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    CHECK_ERR(GL_STACK_OVERFLOW, "glPushClientAttrib on a full stack");
    for (GLint i = 0; i < cmax && i < 1024; i++)
        glPopClientAttrib();
    CHECK_EQ_INT(geti(GL_CLIENT_ATTRIB_STACK_DEPTH), 0);
    glPopClientAttrib();
    CHECK_ERR(GL_STACK_UNDERFLOW, "glPopClientAttrib on an empty stack");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, color_buffer_bit_restores_blend_mask_clear_alpha_and_logic_op)
{
    MGLTestTarget t;
    GLfloat clear[4];
    GLboolean mask[4];
    OPEN(t);

    glClearColor(0.25f, 0.5f, 0.75f, 1);
    glPushAttrib(GL_COLOR_BUFFER_BIT);
    glClearColor(1, 1, 1, 1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColorMask(GL_FALSE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_XOR);
    glDepthFunc(GL_GREATER);
    glPopAttrib();

    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    CHECK(clear[0] == 0.25f && clear[2] == 0.75f);
    CHECK(mask[0] == GL_TRUE);
    CHECK(!glIsEnabled(GL_BLEND) && !glIsEnabled(GL_ALPHA_TEST) && !glIsEnabled(GL_COLOR_LOGIC_OP));
    CHECK_EQ_INT(geti(GL_BLEND_SRC_RGB), GL_ONE);
    CHECK_EQ_INT(geti(GL_ALPHA_TEST_FUNC), GL_ALWAYS);
    CHECK_EQ_INT(geti(GL_LOGIC_OP_MODE), GL_COPY);
    // not in the group
    CHECK_EQ_INT(geti(GL_DEPTH_FUNC), GL_GREATER);
    CHECK_ERR(GL_NO_ERROR, "GL_COLOR_BUFFER_BIT");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, depth_and_stencil_bits_restore_their_own_groups)
{
    static const GLenum stencil[] = { GL_STENCIL_FUNC, GL_STENCIL_REF, GL_STENCIL_VALUE_MASK, GL_STENCIL_FAIL,
                                      GL_STENCIL_PASS_DEPTH_PASS, GL_STENCIL_WRITEMASK, GL_STENCIL_CLEAR_VALUE };
    GLint before[7];
    MGLTestTarget t;
    OPEN(t);

    glPushAttrib(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_GEQUAL);
    glDepthMask(GL_FALSE);
    glClearDepth(0.25);
    glStencilFunc(GL_NEVER, 1, 0xF);
    glPopAttrib();
    CHECK(!glIsEnabled(GL_DEPTH_TEST));
    CHECK_EQ_INT(geti(GL_DEPTH_FUNC), GL_LESS);
    CHECK_EQ_INT(geti(GL_DEPTH_WRITEMASK), GL_TRUE);
    CHECK(getf(GL_DEPTH_CLEAR_VALUE) == 1);
    CHECK_EQ_INT(geti(GL_STENCIL_FUNC), GL_NEVER);

    for (int i = 0; i < 7; i++)
        before[i] = geti(stencil[i]);
    glPushAttrib(GL_STENCIL_BUFFER_BIT);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 5, 0x3);
    glStencilOp(GL_INCR, GL_DECR, GL_INVERT);
    glStencilMask(0x7);
    glClearStencil(3);
    glDepthFunc(GL_EQUAL);
    glPopAttrib();
    CHECK(!glIsEnabled(GL_STENCIL_TEST));
    for (int i = 0; i < 7; i++)
        CHECK_MSG(geti(stencil[i]) == before[i], "stencil state 0x%x is %d, want %d", stencil[i], geti(stencil[i]),
                  before[i]);
    CHECK_EQ_INT(geti(GL_DEPTH_FUNC), GL_EQUAL);
    CHECK_ERR(GL_NO_ERROR, "depth and stencil bits");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, viewport_and_scissor_bits_restore_their_own_groups)
{
    MGLTestTarget t;
    GLint v[4];
    GLfloat r[2];
    OPEN(t);

    glPushAttrib(GL_VIEWPORT_BIT);
    glViewport(1, 2, 3, 4);
    glDepthRange(0.25, 0.75);
    glScissor(1, 1, 2, 2);
    glPopAttrib();
    glGetIntegerv(GL_VIEWPORT, v);
    glGetFloatv(GL_DEPTH_RANGE, r);
    CHECK_MSG(v[0] == 0 && v[1] == 0 && v[2] == W && v[3] == H, "viewport %d %d %d %d", v[0], v[1], v[2], v[3]);
    CHECK_MSG(r[0] == 0 && r[1] == 1, "depth range %g %g", r[0], r[1]);
    glGetIntegerv(GL_SCISSOR_BOX, v);
    CHECK_MSG(v[0] == 1 && v[2] == 2, "scissor box %d %d %d %d", v[0], v[1], v[2], v[3]);

    glPushAttrib(GL_SCISSOR_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(5, 5, 5, 5);
    glViewport(0, 0, 16, 16);
    glPopAttrib();
    CHECK(!glIsEnabled(GL_SCISSOR_TEST));
    glGetIntegerv(GL_SCISSOR_BOX, v);
    CHECK_MSG(v[0] == 1 && v[2] == 2, "scissor box %d %d %d %d", v[0], v[1], v[2], v[3]);
    glGetIntegerv(GL_VIEWPORT, v);
    CHECK_EQ_INT(v[2], 16);
    CHECK_ERR(GL_NO_ERROR, "viewport and scissor bits");

    glViewport(0, 0, W, H);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, polygon_line_and_point_bits_restore_their_own_groups)
{
    MGLTestTarget t;
    GLint pm[2];
    OPEN(t);

    glPushAttrib(GL_POLYGON_BIT);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    glFrontFace(GL_CW);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glPolygonOffset(2, 3);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glLineWidth(3);
    glPopAttrib();
    glGetIntegerv(GL_POLYGON_MODE, pm);
    CHECK(!glIsEnabled(GL_CULL_FACE) && !glIsEnabled(GL_POLYGON_OFFSET_FILL));
    CHECK_EQ_INT(geti(GL_CULL_FACE_MODE), GL_BACK);
    CHECK_EQ_INT(geti(GL_FRONT_FACE), GL_CCW);
    CHECK(pm[0] == GL_FILL && pm[1] == GL_FILL);
    CHECK(getf(GL_POLYGON_OFFSET_FACTOR) == 0 && getf(GL_POLYGON_OFFSET_UNITS) == 0);
    CHECK(getf(GL_LINE_WIDTH) == 3);

    glPushAttrib(GL_LINE_BIT);
    glLineWidth(4);
    glLineStipple(2, 0xF0F0);
    glEnable(GL_LINE_STIPPLE);
    glEnable(GL_LINE_SMOOTH);
    glPointSize(5);
    glPopAttrib();
    CHECK(getf(GL_LINE_WIDTH) == 3);
    CHECK_EQ_INT(geti(GL_LINE_STIPPLE_PATTERN), 0xFFFF);
    CHECK_EQ_INT(geti(GL_LINE_STIPPLE_REPEAT), 1);
    CHECK(!glIsEnabled(GL_LINE_STIPPLE) && !glIsEnabled(GL_LINE_SMOOTH));
    CHECK(getf(GL_POINT_SIZE) == 5);

    glPushAttrib(GL_POINT_BIT);
    glPointSize(7);
    glEnable(GL_POINT_SMOOTH);
    glPopAttrib();
    CHECK(getf(GL_POINT_SIZE) == 5);
    CHECK(!glIsEnabled(GL_POINT_SMOOTH));
    CHECK_ERR(GL_NO_ERROR, "polygon, line and point bits");

    glLineWidth(1);
    glPointSize(1);
    closeCompat(c, &t);
}

// the matrices themselves are never pushed
GPU_TEST(spec_compat_special, transform_bit_restores_matrix_mode_normalize_and_clip_planes_not_matrices)
{
    static const GLdouble plane[4] = { 1, 0, 0, 0.5 };
    MGLTestTarget t;
    GLdouble eq[4] = { 9, 9, 9, 9 };
    GLfloat m[16];
    OPEN(t);

    glMatrixMode(GL_MODELVIEW);
    glPushAttrib(GL_TRANSFORM_BIT);
    glMatrixMode(GL_PROJECTION);
    glTranslatef(3, 0, 0);
    glEnable(GL_NORMALIZE);
    glEnable(GL_RESCALE_NORMAL);
    glClipPlane(GL_CLIP_PLANE0, plane);
    glEnable(GL_CLIP_PLANE0);
    glPopAttrib();

    CHECK_EQ_INT(geti(GL_MATRIX_MODE), GL_MODELVIEW);
    CHECK(!glIsEnabled(GL_NORMALIZE) && !glIsEnabled(GL_RESCALE_NORMAL) && !glIsEnabled(GL_CLIP_PLANE0));
    glGetClipPlane(GL_CLIP_PLANE0, eq);
    CHECK_MSG(eq[0] == 0 && eq[3] == 0, "clip plane %g %g %g %g", eq[0], eq[1], eq[2], eq[3]);
    glGetFloatv(GL_PROJECTION_MATRIX, m);
    CHECK_MSG(m[12] == 3, "projection x translation %g, want 3 kept", m[12]);
    CHECK_ERR(GL_NO_ERROR, "GL_TRANSFORM_BIT");

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, hint_bit_restores_every_hint)
{
    static const GLenum hints[] = { GL_PERSPECTIVE_CORRECTION_HINT, GL_POINT_SMOOTH_HINT, GL_LINE_SMOOTH_HINT,
                                    GL_POLYGON_SMOOTH_HINT, GL_FOG_HINT, GL_GENERATE_MIPMAP_HINT,
                                    GL_TEXTURE_COMPRESSION_HINT, GL_FRAGMENT_SHADER_DERIVATIVE_HINT };
    MGLTestTarget t;
    OPEN(t);

    glPushAttrib(GL_HINT_BIT);
    for (int i = 0; i < 8; i++)
        glHint(hints[i], GL_NICEST);
    glPopAttrib();
    for (int i = 0; i < 8; i++)
        CHECK_MSG(geti(hints[i]) == GL_DONT_CARE, "hint 0x%x is 0x%x after the pop", hints[i], geti(hints[i]));
    CHECK_ERR(GL_NO_ERROR, "GL_HINT_BIT");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, list_and_eval_bits_restore_their_own_groups)
{
    MGLTestTarget t;
    GLfloat g[4];
    GLint s[2];
    OPEN(t);

    glPushAttrib(GL_LIST_BIT);
    glListBase(9);
    glMapGrid1f(5, 0, 2);
    glPopAttrib();
    CHECK_EQ_INT(geti(GL_LIST_BASE), 0);
    CHECK_EQ_INT(geti(GL_MAP1_GRID_SEGMENTS), 5);

    glPushAttrib(GL_EVAL_BIT);
    glMapGrid1f(7, 1, 3);
    glMapGrid2f(3, 0, 1, 4, 0, 1);
    glEnable(GL_AUTO_NORMAL);
    glEnable(GL_MAP1_COLOR_4);
    glListBase(4);
    glPopAttrib();
    glGetFloatv(GL_MAP1_GRID_DOMAIN, g);
    glGetIntegerv(GL_MAP2_GRID_SEGMENTS, s);
    CHECK_EQ_INT(geti(GL_MAP1_GRID_SEGMENTS), 5);
    CHECK(g[0] == 0 && g[1] == 2);
    CHECK(s[0] == 1 && s[1] == 1);
    CHECK(!glIsEnabled(GL_AUTO_NORMAL) && !glIsEnabled(GL_MAP1_COLOR_4));
    CHECK_EQ_INT(geti(GL_LIST_BASE), 4);
    CHECK_ERR(GL_NO_ERROR, "list and eval bits");

    glListBase(0);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, lighting_bit_restores_lights_materials_and_the_light_model)
{
    static const GLfloat red[4] = { 1, 0, 0, 1 }, grey[4] = { 0.5f, 0.5f, 0.5f, 1 };
    MGLTestTarget t;
    GLfloat v[4];
    OPEN(t);

    glPushAttrib(GL_LIGHTING_BIT);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, red);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, red);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, grey);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    glEnable(GL_LIGHT0);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT, GL_EMISSION);
    glPopAttrib();

    glGetLightfv(GL_LIGHT0, GL_DIFFUSE, v);
    CHECK_MSG(v[1] == 1, "light 0 diffuse %g %g %g", v[0], v[1], v[2]);
    glGetMaterialfv(GL_FRONT, GL_DIFFUSE, v);
    CHECK_MSG(FEQ(v[0], 0.8f) && FEQ(v[1], 0.8f), "material diffuse %g %g %g", v[0], v[1], v[2]);
    glGetFloatv(GL_LIGHT_MODEL_AMBIENT, v);
    CHECK(FEQ(v[0], 0.2f));
    CHECK_EQ_INT(geti(GL_LIGHT_MODEL_TWO_SIDE), GL_FALSE);
    CHECK(!glIsEnabled(GL_LIGHT0) && !glIsEnabled(GL_COLOR_MATERIAL));
    CHECK_EQ_INT(geti(GL_COLOR_MATERIAL_PARAMETER), GL_AMBIENT_AND_DIFFUSE);
    CHECK_ERR(GL_NO_ERROR, "GL_LIGHTING_BIT");

    closeCompat(c, &t);
}

// bindings and enables go back first, then the bound texture's own parameters
GPU_TEST(spec_compat_special, texture_bit_restores_bindings_environment_and_texture_parameters)
{
    MGLTestTarget t;
    GLuint tex[3];
    GLint v = 0;
    OPEN(t);

    glGenTextures(3, tex);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

    glPushAttrib(GL_TEXTURE_BIT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
    glBindTexture(GL_TEXTURE_2D, tex[2]);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glPopAttrib();

    CHECK_EQ_INT(geti(GL_ACTIVE_TEXTURE), GL_TEXTURE0);
    CHECK_EQ_INT(geti(GL_TEXTURE_BINDING_2D), (GLint)tex[0]);
    glGetTexEnviv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, &v);
    CHECK_EQ_INT(v, GL_MODULATE);
    glGetTexGeniv(GL_S, GL_TEXTURE_GEN_MODE, &v);
    CHECK_EQ_INT(v, GL_EYE_LINEAR);
    glActiveTexture(GL_TEXTURE1);
    CHECK_EQ_INT(geti(GL_TEXTURE_BINDING_2D), (GLint)tex[1]);
    glActiveTexture(GL_TEXTURE0);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &v);
    CHECK_MSG(v == GL_NEAREST, "bound texture's min filter 0x%x, want GL_NEAREST back", v);
    CHECK_ERR(GL_NO_ERROR, "GL_TEXTURE_BIT");

    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteTextures(3, tex);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, current_bit_restores_normal_tex_coord_raster_position_and_edge_flag)
{
    MGLTestTarget t;
    GLfloat n[4], tc[4], rp[4];
    GLboolean edge = GL_FALSE;
    OPEN(t);

    glRasterPos2f(0, 0);
    glPushAttrib(GL_CURRENT_BIT);
    glNormal3f(1, 0, 0);
    glTexCoord2f(0.5f, 0.25f);
    glRasterPos2f(0.5f, 0.5f);
    glEdgeFlag(GL_FALSE);
    glPopAttrib();

    glGetFloatv(GL_CURRENT_NORMAL, n);
    glGetFloatv(GL_CURRENT_TEXTURE_COORDS, tc);
    glGetFloatv(GL_CURRENT_RASTER_POSITION, rp);
    glGetBooleanv(GL_EDGE_FLAG, &edge);
    CHECK_MSG(n[0] == 0 && n[2] == 1, "normal %g %g %g", n[0], n[1], n[2]);
    CHECK_MSG(tc[0] == 0 && tc[1] == 0 && tc[3] == 1, "texture coords %g %g %g %g", tc[0], tc[1], tc[2], tc[3]);
    CHECK_MSG(FEQ(rp[0], 16) && FEQ(rp[1], 16), "raster position %g %g", rp[0], rp[1]);
    CHECK(edge == GL_TRUE);
    CHECK_ERR(GL_NO_ERROR, "GL_CURRENT_BIT");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, pixel_mode_multisample_accum_and_stipple_bits_restore_their_groups)
{
    MGLTestTarget t;
    GLubyte before[128], zero[128], after[128];
    GLfloat v[4];
    GLboolean inv = GL_TRUE;
    OPEN(t);

    glPushAttrib(GL_PIXEL_MODE_BIT);
    glPixelZoom(2, 3);
    glPixelTransferf(GL_RED_SCALE, 0.5f);
    glPixelTransferf(GL_GREEN_BIAS, 0.25f);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPopAttrib();
    CHECK(getf(GL_ZOOM_X) == 1 && getf(GL_ZOOM_Y) == 1);
    CHECK(getf(GL_RED_SCALE) == 1 && getf(GL_GREEN_BIAS) == 0);
    CHECK_EQ_INT(geti(GL_UNPACK_ALIGNMENT), 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    glPushAttrib(GL_MULTISAMPLE_BIT);
    glSampleCoverage(0.5f, GL_TRUE);
    glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glClearAccum(0.1f, 0.2f, 0.3f, 0.4f);
    glPopAttrib();
    glGetBooleanv(GL_SAMPLE_COVERAGE_INVERT, &inv);
    CHECK(getf(GL_SAMPLE_COVERAGE_VALUE) == 1 && inv == GL_FALSE);
    CHECK(!glIsEnabled(GL_SAMPLE_ALPHA_TO_COVERAGE));

    glPushAttrib(GL_ACCUM_BUFFER_BIT);
    glClearAccum(1, 1, 1, 1);
    glPopAttrib();
    glGetFloatv(GL_ACCUM_CLEAR_VALUE, v);
    CHECK_MSG(FEQ(v[0], 0.1f) && FEQ(v[3], 0.4f), "accum clear %g %g %g %g", v[0], v[1], v[2], v[3]);

    memset(zero, 0, sizeof zero);
    glGetPolygonStipple(before);
    glPushAttrib(GL_POLYGON_STIPPLE_BIT);
    glPolygonStipple(zero);
    glEnable(GL_POLYGON_STIPPLE);
    glPopAttrib();
    glGetPolygonStipple(after);
    CHECK(memcmp(before, after, sizeof before) == 0 && before[0] == 0xFF);
    CHECK(glIsEnabled(GL_POLYGON_STIPPLE));
    glDisable(GL_POLYGON_STIPPLE);
    CHECK_ERR(GL_NO_ERROR, "pixel mode, multisample, accum and stipple bits");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, enable_bit_restores_compatibility_enables_on_every_unit)
{
    static const GLenum caps[] = { GL_TEXTURE_2D, GL_TEXTURE_GEN_S, GL_LIGHT1, GL_CLIP_PLANE0, GL_LINE_STIPPLE,
                                   GL_AUTO_NORMAL, GL_MAP1_VERTEX_3, GL_FOG, GL_NORMALIZE, GL_POINT_SMOOTH,
                                   GL_COLOR_MATERIAL, GL_ALPHA_TEST };
    MGLTestTarget t;
    OPEN(t);

    glPushAttrib(GL_ENABLE_BIT);
    for (int i = 0; i < (int)(sizeof caps / sizeof caps[0]); i++)
        glEnable(caps[i]);
    glActiveTexture(GL_TEXTURE1);
    glEnable(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE0);
    glShadeModel(GL_FLAT);
    glPopAttrib();

    for (int i = 0; i < (int)(sizeof caps / sizeof caps[0]); i++)
        CHECK_MSG(!glIsEnabled(caps[i]), "0x%x still on", caps[i]);
    glActiveTexture(GL_TEXTURE1);
    CHECK_MSG(!glIsEnabled(GL_TEXTURE_2D), "unit 1 GL_TEXTURE_2D still on");
    glActiveTexture(GL_TEXTURE0);
    CHECK_EQ_INT(geti(GL_SHADE_MODEL), GL_FLAT);
    CHECK_ERR(GL_NO_ERROR, "GL_ENABLE_BIT");

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, client_pixel_store_bit_restores_pack_and_unpack_only)
{
    MGLTestTarget t;
    OPEN(t);

    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 7);
    glPixelStorei(GL_PACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_SKIP_ROWS, 3);
    glEnableClientState(GL_VERTEX_ARRAY);
    glPopClientAttrib();

    CHECK_EQ_INT(geti(GL_UNPACK_ALIGNMENT), 4);
    CHECK_EQ_INT(geti(GL_UNPACK_ROW_LENGTH), 0);
    CHECK_EQ_INT(geti(GL_PACK_ALIGNMENT), 4);
    CHECK_EQ_INT(geti(GL_PACK_SKIP_ROWS), 0);
    CHECK(glIsEnabled(GL_VERTEX_ARRAY));
    CHECK_ERR(GL_NO_ERROR, "GL_CLIENT_PIXEL_STORE_BIT");

    glDisableClientState(GL_VERTEX_ARRAY);
    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, client_vertex_array_bit_restores_arrays_pointers_and_bindings)
{
    static const GLfloat verts[9] = { 0 };
    MGLTestTarget t;
    GLuint buf;
    void *p = (void *)1;
    OPEN(t);

    glGenBuffers(1, &buf);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(3, GL_FLOAT, 12, verts);
    glEnableClientState(GL_NORMAL_ARRAY);
    glClientActiveTexture(GL_TEXTURE1);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPopClientAttrib();

    CHECK(!glIsEnabled(GL_VERTEX_ARRAY) && !glIsEnabled(GL_NORMAL_ARRAY));
    glGetPointerv(GL_VERTEX_ARRAY_POINTER, &p);
    CHECK(p == NULL);
    CHECK_EQ_INT(geti(GL_VERTEX_ARRAY_STRIDE), 0);
    CHECK_EQ_INT(geti(GL_CLIENT_ACTIVE_TEXTURE), GL_TEXTURE0);
    glClientActiveTexture(GL_TEXTURE1);
    CHECK_MSG(!glIsEnabled(GL_TEXTURE_COORD_ARRAY), "unit 1 texture coordinate array still on");
    glClientActiveTexture(GL_TEXTURE0);
    CHECK_EQ_INT(geti(GL_ARRAY_BUFFER_BINDING), 0);
    CHECK_EQ_INT(geti(GL_UNPACK_ALIGNMENT), 2);
    CHECK_ERR(GL_NO_ERROR, "GL_CLIENT_VERTEX_ARRAY_BIT");

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glDeleteBuffers(1, &buf);
    closeCompat(c, &t);
}

// --- hints (compatibility 21.5) ---------------------------------------------------

GPU_TEST(spec_compat_special, hints_start_dont_care_take_a_mode_and_reject_bad_ones)
{
    static const GLenum hints[] = { GL_PERSPECTIVE_CORRECTION_HINT, GL_POINT_SMOOTH_HINT, GL_LINE_SMOOTH_HINT,
                                    GL_POLYGON_SMOOTH_HINT, GL_FOG_HINT, GL_GENERATE_MIPMAP_HINT,
                                    GL_TEXTURE_COMPRESSION_HINT, GL_FRAGMENT_SHADER_DERIVATIVE_HINT };
    MGLTestTarget t;
    OPEN(t);

    for (int i = 0; i < 8; i++)
    {
        CHECK_MSG(geti(hints[i]) == GL_DONT_CARE, "hint 0x%x starts 0x%x", hints[i], geti(hints[i]));
        glHint(hints[i], i & 1 ? GL_FASTEST : GL_NICEST);
        CHECK_MSG(geti(hints[i]) == (GLint)(i & 1 ? GL_FASTEST : GL_NICEST), "hint 0x%x reads 0x%x", hints[i],
                  geti(hints[i]));
    }
    CHECK_ERR(GL_NO_ERROR, "setting hints");

    glHint(GL_FOG_HINT, GL_LINEAR);
    CHECK_ERR(GL_INVALID_ENUM, "glHint with a bad mode");
    CHECK_EQ_INT(geti(GL_FOG_HINT), GL_NICEST);
    glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_LINEAR);
    CHECK_ERR(GL_INVALID_ENUM, "glHint(GL_PERSPECTIVE_CORRECTION_HINT) with a bad mode");
    glHint(0x1234, GL_NICEST);
    CHECK_ERR(GL_INVALID_ENUM, "glHint with a bad target");

    closeCompat(c, &t);
}

// --- what compatibility still allows ----------------------------------------------

// compatibility 10.1 and 10.3.1: polygons and quad strips draw through a
// program from client memory on vertex array zero
GPU_TEST(spec_compat_special, a_program_draws_polygons_and_quad_strips_from_client_memory)
{
    static const char *vs =
        "#version 330 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
    static const char *fs =
        "#version 330 core\n"
        "out vec4 color;\n"
        "void main() { color = vec4(1.0, 0.0, 1.0, 1.0); }\n";
    // bottom left as a five-sided polygon, bottom right as a quad strip
    static const GLfloat poly[10] = { -1, -1, 0, -1, 0, 0, -0.5f, 0, -1, 0 };
    static const GLfloat strip[8] = { 0, -1, 1, -1, 0, 0, 1, 0 };
    static const GLfloat top[8] = { -1, 0, 0, 0, 0, 1, -1, 1 };
    static const GLubyte idx[4] = { 0, 1, 2, 3 };
    MGLTestTarget t;
    unsigned char a[4], b[4], d[4], none[4];
    char log[512] = "";
    GLuint prog;
    OPEN(t);

    prog = mgl_build_program(vs, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "program: %s", log);
    if (prog)
    {
        glUseProgram(prog);
        CHECK_EQ_INT(geti(GL_VERTEX_ARRAY_BINDING), 0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, poly);
        glDrawArrays(GL_POLYGON, 0, 5);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, strip);
        glDrawArrays(GL_QUAD_STRIP, 0, 4);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, top);
        glDrawElements(GL_POLYGON, 4, GL_UNSIGNED_BYTE, idx);
        CHECK_ERR(GL_NO_ERROR, "drawing");

        pixel(&t, 4, 4, a);
        pixel(&t, 27, 4, b);
        pixel(&t, 4, 27, d);
        pixel(&t, 24, 24, none);
        CHECK_MSG(IS(a, 255, 0, 255), "GL_POLYGON %d %d %d", a[0], a[1], a[2]);
        CHECK_MSG(IS(b, 255, 0, 255), "GL_QUAD_STRIP %d %d %d", b[0], b[1], b[2]);
        CHECK_MSG(IS(d, 255, 0, 255), "indexed GL_POLYGON %d %d %d", d[0], d[1], d[2]);
        CHECK_MSG(IS(none, 0, 0, 0), "top right %d %d %d", none[0], none[1], none[2]);

        glDisableVertexAttribArray(0);
        glUseProgram(0);
        glDeleteProgram(prog);
    }

    closeCompat(c, &t);
}

GPU_TEST(spec_compat_special, compatibility_enables_are_accepted_and_read_back)
{
    static const GLenum caps[] = { GL_ALPHA_TEST, GL_TEXTURE_1D, GL_TEXTURE_2D, GL_TEXTURE_GEN_S, GL_LIGHTING,
                                   GL_LIGHT1, GL_COLOR_MATERIAL, GL_NORMALIZE, GL_RESCALE_NORMAL, GL_FOG,
                                   GL_POINT_SMOOTH, GL_LINE_STIPPLE, GL_POLYGON_STIPPLE, GL_AUTO_NORMAL,
                                   GL_MAP2_VERTEX_3, GL_POINT_SPRITE, GL_COLOR_SUM, GL_CLIP_PLANE0 };
    static const GLenum arrays[] = { GL_VERTEX_ARRAY, GL_NORMAL_ARRAY, GL_COLOR_ARRAY, GL_TEXTURE_COORD_ARRAY };
    MGLTestTarget t;
    GLboolean b;
    OPEN(t);

    for (int i = 0; i < (int)(sizeof caps / sizeof caps[0]); i++)
    {
        CHECK_MSG(!glIsEnabled(caps[i]), "0x%x starts on", caps[i]);
        glEnable(caps[i]);
        b = GL_FALSE;
        glGetBooleanv(caps[i], &b);
        CHECK_MSG(glIsEnabled(caps[i]) && b, "0x%x did not turn on", caps[i]);
        glDisable(caps[i]);
        CHECK_MSG(!glIsEnabled(caps[i]), "0x%x did not turn off", caps[i]);
    }
    for (int i = 0; i < 4; i++)
    {
        glEnableClientState(arrays[i]);
        CHECK_MSG(glIsEnabled(arrays[i]), "array 0x%x did not turn on", arrays[i]);
        glDisableClientState(arrays[i]);
    }
    CHECK_ERR(GL_NO_ERROR, "compatibility enables");

    closeCompat(c, &t);
}

#endif /* MGL_NO_COMPAT_PROFILE */
