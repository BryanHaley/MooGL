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
 * blend_advanced.c
 * MGL
 *
 * KHR_blend_equation_advanced. Metal has no such blend modes, so the
 * fragment stage reads the colour already in attachment 0 and blends it
 * itself (mglFragmentVariant, program.c).
 */

#include <string.h>
#include <ctype.h>

#include "glm_context.h"

static const struct { GLenum eq; const char *name; } kEquations[] = {
    { 0x9294, "multiply" },   { 0x9295, "screen" },       { 0x9296, "overlay" },
    { 0x9297, "darken" },     { 0x9298, "lighten" },      { 0x9299, "colordodge" },
    { 0x929A, "colorburn" },  { 0x929B, "hardlight" },    { 0x929C, "softlight" },
    { 0x929E, "difference" }, { 0x92A0, "exclusion" },    { 0x92AD, "hsl_hue" },
    { 0x92AE, "hsl_saturation" }, { 0x92AF, "hsl_color" }, { 0x92B0, "hsl_luminosity" },
};
#define EQUATIONS (int)(sizeof kEquations / sizeof kEquations[0])

static int equationIndex(GLenum mode)
{
    for (int i = 0; i < EQUATIONS; i++)
        if (kEquations[i].eq == mode)
            return i;
    return -1;
}

bool mglBlendIsAdvanced(GLenum mode)
{
    return equationIndex(mode) >= 0;
}

// The equations a fragment shader's "layout(blend_support_*) out;" allows,
// one bit each in kEquations order.
uint32_t mglBlendSupportOf(const char *src)
{
    static const char word[] = "blend_support_";
    uint32_t mask = 0;

    for (const char *p = src ? strstr(src, word) : NULL; p; p = strstr(p + 1, word))
    {
        const char *n = p + sizeof word - 1;
        size_t len = 0;

        if (p > src && (isalnum((unsigned char)p[-1]) || p[-1] == '_'))
            continue;
        while (isalnum((unsigned char)n[len]) || n[len] == '_')
            len++;

        if (len == 13 && !strncmp(n, "all_equations", 13))
            mask = (1u << EQUATIONS) - 1;

        for (int i = 0; i < EQUATIONS; i++)
            if (strlen(kEquations[i].name) == len && !strncmp(n, kEquations[i].name, len))
                mask |= 1u << i;
    }

    return mask;
}

static bool blendOn(GLMContext ctx, int i)
{
    return ctx->state.caps.use_blend_i ? ctx->state.caps.blend_i[i] : ctx->state.caps.blend;
}

static GLenum drawBuffer(GLMContext ctx, int i)
{
    Framebuffer *fbo = ctx->state.framebuffer;

    if (fbo)
        return i < fbo->n_draw_buffers ? fbo->draw_buffers[i] : GL_NONE;
    return i == 0 ? ctx->state.default_draw_buffer : GL_NONE;
}

// The advanced equation blending output 0, or 0 when there is none.
GLenum mglAdvancedBlendEquation(GLMContext ctx)
{
    GLenum eq = ctx->state.var.blend_equation_rgb[0];

    if (ctx->state.caps.color_logic_op || !blendOn(ctx, 0) || drawBuffer(ctx, 0) == GL_NONE ||
        !mglBlendIsAdvanced(eq))
        return 0;
    return eq;
}

// KHR_blend_equation_advanced: a draw is an error when a draw buffer blends
// with an advanced equation and output 0 is not the only output drawn, or
// the fragment shader does not allow the equation
bool mglAdvancedBlendDrawOk(GLMContext ctx, Program *fs_prog)
{
    GLenum eq = 0;

    for (int i = 0; i < MAX_COLOR_ATTACHMENTS && eq == 0; i++)
        if (drawBuffer(ctx, i) != GL_NONE && blendOn(ctx, i) &&
            mglBlendIsAdvanced(ctx->state.var.blend_equation_rgb[i]))
            eq = ctx->state.var.blend_equation_rgb[i];

    if (eq == 0)
        return true;

    if (drawBuffer(ctx, 0) == GL_FRONT_AND_BACK)
        return false;

    for (int i = 1; i < MAX_COLOR_ATTACHMENTS; i++)
        if (drawBuffer(ctx, i) != GL_NONE)
            return false;

    return fs_prog && (fs_prog->blend_support >> equationIndex(eq) & 1u);
}

#ifdef MGL_GL_CORE
// Apple GPUs read the attachment in draw order, so there is nothing to wait for
void glBlendBarrierKHR(void)
{
}

void glBlendBarrier(void)
{
}
#endif
