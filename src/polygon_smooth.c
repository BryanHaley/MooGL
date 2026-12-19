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
 * polygon_smooth.c
 * MGL
 *
 * Polygons Metal can't rasterize as GL says.
 *
 * GL_POLYGON_SMOOTH (GL 4.6 14.6.3 and 17.1). Metal has no polygon
 * antialiasing, so a smooth triangle draws on a copy of its program with a
 * geometry stage that grows it to every pixel it touches, and a fragment
 * stage that scales the colour's alpha by how much of the pixel it covers.
 *
 * Polygon mode GL_POINT with culling (14.6.4): MGLRenderer.m draws the
 * vertices as points, which Metal never culls, so a culled draw goes through
 * a geometry stage that culls each triangle first.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glm_context.h"
#include "mgl_log.h"

char *mglSmoothPolygonGeometry(const char *vs_src);
char *mglCulledPointsGeometry(const char *vs_src);
Program *mglMakeGeometryTwinWithFragment(GLMContext ctx, Program *p, char *gs, char *fs);
Program **mglTwinSlot(GLMContext ctx, Program *p, int kind, GLuint **serial);
void mglDropGeometryTwin(GLMContext ctx, Program **twin, GLuint *serial);
void programUniformWrite(GLMContext ctx, Program *pptr, GLint location, const void *ptr, GLsizei size);
#ifdef MGL_COMPAT_CONTEXTS
void mglCompatWriteBuiltins(GLMContext ctx, Program *prog);
#endif

static bool ident(char c)
{
    return isalnum((unsigned char)c) || c == '_';
}

// where "void main(" starts a definition, or -1
static long mainAt(const char *src)
{
    for (const char *s = strstr(src, "main"); s; s = strstr(s + 4, "main"))
    {
        const char *v = s, *p = s + 4;

        if ((s > src && ident(s[-1])) || ident(p[0]))
            continue;

        while (v > src && isspace((unsigned char)v[-1]))
            v--;
        if (v - src < 4 || strncmp(v - 4, "void", 4) || (v - 4 > src && ident(v[-5])))
            continue;

        while (isspace((unsigned char)*p))
            p++;
        if (*p != '(')
            continue;
        while (*p && *p != ')')
            p++;
        if (*p == ')')
            p++;
        while (isspace((unsigned char)*p))
            p++;
        if (*p == '{')
            return (long)(v - 4 - src);
    }

    return -1;
}

// the fragment stage with colour 0's alpha scaled by the coverage
static char *smoothFragment(Program *p)
{
    const char *src = p->stage_src[_FRAGMENT_SHADER];
    SpirvResourceList *outs = &p->spirv_resources_list[_FRAGMENT_SHADER][SPVC_RESOURCE_TYPE_STAGE_OUTPUT];
    const SpirvResource *colour = NULL;
    char target[160], *fs;
    long at;

    if (src == NULL || p->unit_src[_FRAGMENT_SHADER][0])
        return NULL;

    for (GLuint i = 0; i < outs->count; i++)
    {
        const char *n = outs->list[i].name;

        if (n && mglFragDataLocationOf(p, n) == 0 && mglFragDataIndexOf(p, n) == 0)
            colour = &outs->list[i];
    }

    // integer colours have no alpha to scale
    if (colour == NULL || (colour->gl_type != GL_FLOAT_VEC4 && colour->gl_type != 0))
        return NULL;

    snprintf(target, sizeof(target), "%s%s.a", colour->name, colour->array_size > 1 ? "[0]" : "");

    at = mainAt(src);
    if (at < 0)
        return NULL;

    size_t len = strlen(src) + strlen(target) + 512;
    fs = (char *)malloc(len);
    if (fs == NULL)
        return NULL;

    // "void main" becomes "void mglSmoothMain", and a new main scales the alpha
    snprintf(fs, len,
             "%.*snoperspective in vec3 mglSmoothEdge;\n"
             "void mglSmoothMain%s\n"
             "void main()\n{\n"
             "    mglSmoothMain();\n"
             "    vec3 mglCover = clamp(mglSmoothEdge + 0.5, 0.0, 1.0);\n"
             "    %s *= mglCover.x * mglCover.y * mglCover.z;\n"
             "}\n",
             (int)at, src, strstr(src + at, "main") + 4, target);

    return fs;
}

void mglSmoothEnter(GLMContext ctx, GLenum mode, MglSmoothDraw *sd)
{
    Program *p = STATE(program);
    TransformFeedback *tf = STATE(transform_feedback);

    sd->was = NULL;

    // 14.6.6: multisample rasterization replaces it; 14.6.4: only filled polygons
    if (!STATE(caps.polygon_smooth) || STATE_VAR(polygon_mode) != GL_FILL ||
        (mode != GL_TRIANGLES && mode != GL_TRIANGLE_STRIP && mode != GL_TRIANGLE_FAN) ||
        (STATE(caps.multisample) && mglDrawFramebufferSamples(ctx) > 0))
        return;

    // a stage of its own already decides what is drawn
    if (p == NULL || !p->executable || p->stage_src[_VERTEX_SHADER] == NULL || mglProgramHasGeometry(p) ||
        p->tess.active || mglProgramIsMesh(p) || mglProgramCulls(p) || (tf && tf->active))
        return;

    GLenum err = STATE(error);

    ctx->error_suppress++;

    GLuint *serial;
    Program **slot = mglTwinSlot(ctx, p, MGL_TWIN_SMOOTH, &serial);

    if (slot && *serial != p->link_serial)
    {
        char *fs = smoothFragment(p);
        char *gs = fs ? mglSmoothPolygonGeometry(p->stage_pp_src[_VERTEX_SHADER] ? p->stage_pp_src[_VERTEX_SHADER]
                                                                                  : p->stage_src[_VERTEX_SHADER])
                      : NULL;

        mglDropGeometryTwin(ctx, slot, serial);
        *slot = gs ? mglMakeGeometryTwinWithFragment(ctx, p, gs, fs) : NULL;
        if (gs == NULL)
            free(fs);
        *serial = p->link_serial;

        if (*slot == NULL)
            MGL_ERR("MGL Error: program %u could not draw smooth polygons; it draws them aliased\n", p->name);
    }

    Program *twin = slot ? *slot : NULL;

    if (twin)
    {
        ViewportRect *vp = &STATE(viewport[0]);
        GLfloat half[4] = { vp->w * 0.5f, vp->h * 0.5f, 0, 0 };

        // until the draw is done, the twin's name finds the twin
        sd->in_hand = ctx->twin_in_hand;
        ctx->twin_in_hand = twin;
        mglCopyProgramState(ctx, p, twin);
#ifdef MGL_COMPAT_CONTEXTS
        if (ctx->compat)
            mglCompatWriteBuiltins(ctx, twin);
#endif
        ctx->uniform_setter = 0;
        programUniformWrite(ctx, twin, mglFindUniformByName(twin, "mglSmooth"), half, sizeof half);

        sd->was = p;
        STATE(program) = twin;
        STATE(dirty_bits) |= DIRTY_PROGRAM;
    }

    ctx->error_suppress--;
    STATE(error) = err;
}

void mglCulledPointsEnter(GLMContext ctx, GLenum mode, MglSmoothDraw *sd)
{
    Program *p = STATE(program);
    TransformFeedback *tf = STATE(transform_feedback);

    sd->was = NULL;

    if (STATE_VAR(polygon_mode) != GL_POINT || !STATE(caps.cull_face) ||
        (mode != GL_TRIANGLES && mode != GL_TRIANGLE_STRIP && mode != GL_TRIANGLE_FAN))
        return;

    if (p == NULL || !p->executable || p->stage_src[_VERTEX_SHADER] == NULL || mglProgramHasGeometry(p) ||
        p->tess.active || mglProgramIsMesh(p) || mglProgramCulls(p) || (tf && tf->active))
        return;

    GLenum err = STATE(error);

    ctx->error_suppress++;

    GLuint *serial;
    Program **slot = mglTwinSlot(ctx, p, MGL_TWIN_POINTS, &serial);

    if (slot && *serial != p->link_serial)
    {
        char *gs = mglCulledPointsGeometry(p->stage_pp_src[_VERTEX_SHADER] ? p->stage_pp_src[_VERTEX_SHADER]
                                                                           : p->stage_src[_VERTEX_SHADER]);

        mglDropGeometryTwin(ctx, slot, serial);
        *slot = gs ? mglMakeGeometryTwinWithFragment(ctx, p, gs, NULL) : NULL;
        if (*slot)
            (*slot)->point_twin = GL_TRUE;
        *serial = p->link_serial;

        if (*slot == NULL)
            MGL_ERR("MGL Error: program %u could not cull triangles drawn as points; they draw unculled\n", p->name);
    }

    Program *twin = slot ? *slot : NULL;

    if (twin)
    {
        GLfloat cull[4] = { 1.0f, (GLfloat)STATE_VAR(cull_face_mode), STATE_VAR(front_face) == GL_CW ? 1.0f : 0.0f, 0 };

        sd->in_hand = ctx->twin_in_hand;
        ctx->twin_in_hand = twin;
        mglCopyProgramState(ctx, p, twin);
#ifdef MGL_COMPAT_CONTEXTS
        if (ctx->compat)
            mglCompatWriteBuiltins(ctx, twin);
#endif
        ctx->uniform_setter = 0;
        programUniformWrite(ctx, twin, mglFindUniformByName(twin, "mglPointCull"), cull, sizeof cull);

        sd->was = p;
        STATE(program) = twin;
        STATE(dirty_bits) |= DIRTY_PROGRAM;
    }

    ctx->error_suppress--;
    STATE(error) = err;
}

void mglSmoothLeave(GLMContext ctx, MglSmoothDraw *sd)
{
    if (sd->was == NULL)
        return;

    STATE(program) = sd->was;
    STATE(dirty_bits) |= DIRTY_PROGRAM;
    ctx->twin_in_hand = sd->in_hand;
}
