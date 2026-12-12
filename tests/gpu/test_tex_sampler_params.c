/*
 * test_tex_sampler_params.c
 * MGL
 *
 * Texture and sampler parameter setters, including the integer variants.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "mgl_test.h"
#include "harness.h"

/* ---------- glCreateSamplers, glBindSamplers ---------- */

GPU_TEST(tex_sampler_params, create_and_bind_samplers)
{
    GLuint s[3] = { 0 };

    glCreateSamplers(3, s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK(s[0] != 0 && s[1] != 0 && s[2] != 0);
    CHECK(s[0] != s[1] && s[1] != s[2] && s[0] != s[2]);

    CHECK_EQ_INT(glIsSampler(s[0]), GL_TRUE);

    // bind all three at once
    glBindSamplers(0, 3, s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 3; i++)
    {
        GLint bound = -1;
        glGetIntegeri_v(GL_SAMPLER_BINDING, i, &bound);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(bound, (GLint)s[i]);
    }

    // unbind with NULL
    glBindSamplers(0, 3, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 3; i++)
    {
        GLint bound = -2;
        glGetIntegeri_v(GL_SAMPLER_BINDING, i, &bound);
        CHECK_EQ_INT(bound, 0);
    }

    // first + count exceeds limit
    glBindSamplers(999999, 1, s);
    // spec: GL_INVALID_OPERATION when first+count exceeds TEXTURE_UNITS
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // negative count
    glBindSamplers(0, -1, s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    // negative n for CreateSamplers
    glCreateSamplers(-1, s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteSamplers(3, s);
}

/* ---------- glSamplerParameterfv, glSamplerParameteriv ---------- */

GPU_TEST(tex_sampler_params, sampler_parameter_fv_and_iv)
{
    GLuint s = 0;

    glCreateSamplers(1, &s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // set border color via fv
    glSamplerParameterfv(s, GL_TEXTURE_BORDER_COLOR,
                         (const GLfloat[]){ 0.25f, 0.5f, 0.75f, 1.0f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLfloat got[4] = { -1, -1, -1, -1 };
        glGetSamplerParameterfv(s, GL_TEXTURE_BORDER_COLOR, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_NEAR(got[0], 0.25f, 1e-5f);
        CHECK_NEAR(got[1], 0.50f, 1e-5f);
        CHECK_NEAR(got[2], 0.75f, 1e-5f);
        CHECK_NEAR(got[3], 1.00f, 1e-5f);
    }

    // set scalar via fv (one-element array)
    glSamplerParameterfv(s, GL_TEXTURE_MIN_LOD,
                         (const GLfloat[]){ -500.0f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLfloat got = 9999.0f;
        glGetSamplerParameterfv(s, GL_TEXTURE_MIN_LOD, &got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_NEAR(got, -500.0f, 1e-5f);
    }

    // set scalar via iv
    glSamplerParameteriv(s, GL_TEXTURE_MAX_LOD, (const GLint[]){ 500 });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLint got = -1;
        glGetSamplerParameteriv(s, GL_TEXTURE_MAX_LOD, &got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(got, 500);
    }

    // set wrap mode via iv
    glSamplerParameteriv(s, GL_TEXTURE_WRAP_S, (const GLint[]){ GL_MIRRORED_REPEAT });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLint got = -1;
        glGetSamplerParameteriv(s, GL_TEXTURE_WRAP_S, &got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(got, GL_MIRRORED_REPEAT);
    }

    // invalid pname
    glSamplerParameterfv(s, 0x9999, (const GLfloat[]){ 0.0f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glSamplerParameteriv(s, 0x9999, (const GLint[]){ 0 });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    // invalid sampler name
    glSamplerParameterfv(999999, GL_TEXTURE_MIN_LOD, (const GLfloat[]){ 0.0f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteSamplers(1, &s);
}

/* ---------- glSamplerParameterIiv, glSamplerParameterIuiv ---------- */

GPU_TEST(tex_sampler_params, sampler_parameter_iiv_and_iuiv)
{
    GLuint s = 0;
    GLint  iiv[4]  = { -1, -2, -3, -4 };
    GLuint iuiv[4] = { 10, 20, 30, 40 };

    glCreateSamplers(1, &s);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // set border color via Iiv (signed integer)
    glSamplerParameterIiv(s, GL_TEXTURE_BORDER_COLOR, iiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLint got[4] = { 0 };
        glGetSamplerParameterIiv(s, GL_TEXTURE_BORDER_COLOR, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(got[0], -1);
        CHECK_EQ_INT(got[1], -2);
        CHECK_EQ_INT(got[2], -3);
        CHECK_EQ_INT(got[3], -4);
    }

    // set border color via Iuiv (unsigned integer)
    glSamplerParameterIuiv(s, GL_TEXTURE_BORDER_COLOR, iuiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLuint got[4] = { 0 };
        glGetSamplerParameterIuiv(s, GL_TEXTURE_BORDER_COLOR, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_UINT(got[0], 10u);
        CHECK_EQ_UINT(got[1], 20u);
        CHECK_EQ_UINT(got[2], 30u);
        CHECK_EQ_UINT(got[3], 40u);
    }

    // invalid pname for Iiv
    glSamplerParameterIiv(s, 0x9999, iiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    // invalid pname for Iuiv
    glSamplerParameterIuiv(s, 0x9999, iuiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    // invalid sampler name
    glSamplerParameterIiv(999999, GL_TEXTURE_BORDER_COLOR, iiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glSamplerParameterIuiv(999999, GL_TEXTURE_BORDER_COLOR, iuiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteSamplers(1, &s);
}

/* ---------- glTexParameterfv, glTexParameterIiv, glTexParameterIuiv ---------- */

GPU_TEST(tex_sampler_params, tex_parameter_bound_set_and_get)
{
    GLuint t = 0;

    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // set border color via glTexParameterfv
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR,
                     (const GLfloat[]){ 0.1f, 0.2f, 0.3f, 0.4f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLfloat got[4] = { -1, -1, -1, -1 };
        glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_NEAR(got[0], 0.1f, 1e-5f);
        CHECK_NEAR(got[1], 0.2f, 1e-5f);
        CHECK_NEAR(got[2], 0.3f, 1e-5f);
        CHECK_NEAR(got[3], 0.4f, 1e-5f);
    }

    // set a scalar via glTexParameterfv (lod bias)
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS,
                     (const GLfloat[]){ 1.5f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLfloat got = 9999.0f;
        glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, &got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_NEAR(got, 1.5f, 1e-5f);
    }

    // set a scalar via glTexParameterfv (min filter, an integer enum)
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                     (const GLfloat[]){ (GLfloat)GL_LINEAR });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLint got = -1;
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(got, GL_LINEAR);
    }

    // set border color via glTexParameterIiv
    glTexParameterIiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR,
                      (const GLint[]){ -5, -6, -7, -8 });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLint got[4] = { 0 };
        glGetTexParameterIiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        // SPEC: should read back -5, -6, -7, -8
        // MGL's getTexParameterIiv is a stub that returns 0 -> will FAIL
        CHECK_EQ_INT(got[0], -5);
    }

    // set border color via glTexParameterIuiv
    glTexParameterIuiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR,
                       (const GLuint[]){ 50, 60, 70, 80 });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLuint got[4] = { 0 };
        glGetTexParameterIuiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        // SPEC: should read back 50, 60, 70, 80
        // MGL's getTexParameterIuiv is a stub that returns 0 -> will FAIL
        CHECK_EQ_UINT(got[0], 50u);
    }

    // errors: invalid target
    glTexParameterfv(0x9999, GL_TEXTURE_BORDER_COLOR,
                     (const GLfloat[]){ 0.0f, 0.0f, 0.0f, 0.0f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    // errors: invalid pname
    glTexParameterfv(GL_TEXTURE_2D, 0x9999,
                     (const GLfloat[]){ 0.0f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    // texture 0 is the default texture, which takes parameters like any other
    glBindTexture(GL_TEXTURE_2D, 0);
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR,
                     (const GLfloat[]){ 0.0f, 0.0f, 0.0f, 0.0f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteTextures(1, &t);
}

/* ---------- glTextureParameterf, glTextureParameterfv, glTextureParameteri,
             glTextureParameteriv  (direct state access) ---------- */

GPU_TEST(tex_sampler_params, texture_parameter_dsa_f_and_i)
{
    GLuint t = 0;

    glGenTextures(1, &t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // generated but never bound, so not a texture yet
    glTextureParameterf(t, GL_TEXTURE_LOD_BIAS, 2.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK(!glIsTexture(t));

    glBindTexture(GL_TEXTURE_2D, t);

    // set via glTextureParameterf (scalar float)
    glTextureParameterf(t, GL_TEXTURE_LOD_BIAS, 2.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // set via glTextureParameteri (scalar int)
    glTextureParameteri(t, GL_TEXTURE_BASE_LEVEL, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    {
        GLfloat got = 9999.0f;
        glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, &got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_NEAR(got, 2.0f, 1e-5f);
    }

    {
        GLint got = -1;
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, &got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(got, 1);
    }

    // invalid texture name
    glTextureParameterf(999999, GL_TEXTURE_LOD_BIAS, 1.0f);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glTextureParameteri(999999, GL_TEXTURE_BASE_LEVEL, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteTextures(1, &t);
}

GPU_TEST(tex_sampler_params, texture_parameter_dsa_fv_and_iv)
{
    GLuint t = 0;

    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // set border color via glTextureParameterfv
    glTextureParameterfv(t, GL_TEXTURE_BORDER_COLOR,
                         (const GLfloat[]){ 0.5f, 0.6f, 0.7f, 0.8f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // set swizzle via glTextureParameteriv
    glTextureParameteriv(t, GL_TEXTURE_SWIZZLE_RGBA,
                         (const GLint[]){ GL_ZERO, GL_ONE, GL_RED, GL_GREEN });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindTexture(GL_TEXTURE_2D, t);

    {
        GLfloat got[4] = { -1, -1, -1, -1 };
        glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_NEAR(got[0], 0.5f, 1e-5f);
        CHECK_NEAR(got[1], 0.6f, 1e-5f);
        CHECK_NEAR(got[2], 0.7f, 1e-5f);
        CHECK_NEAR(got[3], 0.8f, 1e-5f);
    }

    {
        GLint got = -1;
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, &got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(got, GL_ZERO);
    }

    {
        GLint got = -1;
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, &got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(got, GL_ONE);
    }

    // invalid texture name
    glTextureParameterfv(999999, GL_TEXTURE_BORDER_COLOR,
                         (const GLfloat[]){ 0.0f, 0.0f, 0.0f, 0.0f });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glTextureParameteriv(999999, GL_TEXTURE_SWIZZLE_RGBA,
                         (const GLint[]){ GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA });
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteTextures(1, &t);
}

/* ---------- glTextureParameterIiv, glTextureParameterIuiv ---------- */

GPU_TEST(tex_sampler_params, texture_parameter_dsa_iiv_and_iuiv)
{
    GLuint t = 0;
    GLint  iiv[4]  = { -10, -20, -30, -40 };
    GLuint iuiv[4] = { 100, 200, 300, 400 };

    glGenTextures(1, &t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindTexture(GL_TEXTURE_2D, t);

    // one border colour, whichever call set it last
    {
        GLint got[4] = { 0 };
        glTextureParameterIiv(t, GL_TEXTURE_BORDER_COLOR, iiv);
        glGetTexParameterIiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_INT(got[0], -10);
    }

    {
        GLuint got[4] = { 0 };
        glTextureParameterIuiv(t, GL_TEXTURE_BORDER_COLOR, iuiv);
        glGetTexParameterIuiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_EQ_UINT(got[0], 100u);
    }

    // invalid pname
    glTextureParameterIiv(t, 0x9999, iiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glTextureParameterIuiv(t, 0x9999, iuiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    // invalid texture name
    glTextureParameterIiv(999999, GL_TEXTURE_BORDER_COLOR, iiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glTextureParameterIuiv(999999, GL_TEXTURE_BORDER_COLOR, iuiv);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glDeleteTextures(1, &t);
}

/* GL 3.3 allows GL_ZERO and GL_ONE as swizzle sources. Neither reached Metal,
   so a swizzle of GL_ONE handed back the original component instead of 1.0. */
static void set_swizzle(void)
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_ZERO);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
}

static void swizzle_case(int after_first_use);

/* Metal fixes a texture's swizzle when the texture is made, so a swizzle set
   after it has already been sampled needs a new view of the same storage. */
GPU_TEST(tex_sampler_params, swizzle_set_after_first_use_takes_effect)
{
    swizzle_case(1);
}

GPU_TEST(tex_sampler_params, swizzle_accepts_zero_and_one)
{
    swizzle_case(0);
}

static void swizzle_case(int after_first_use)
{
    static const char *VS =
        "#version 460 core\n"
        "void main(){vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));"
        "gl_Position=vec4(p[gl_VertexID],0,1);}\n";
    static const char *FS =
        "#version 460 core\n"
        "uniform sampler2D s;out vec4 o;void main(){o=texelFetch(s,ivec2(0),0);}\n";

    GLubyte px[4] = {0x10, 0x20, 0x30, 0x40};
    GLubyte out[4 * 4 * 4];
    GLuint tex = 0, rt = 0, fb = 0, vao = 0;
    GLint ok = 0;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    if (!after_first_use)
        set_swizzle();

    glGenTextures(1, &rt);
    glBindTexture(GL_TEXTURE_2D, rt);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt, 0);

    GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER);
    GLuint p = glCreateProgram();

    glShaderSource(v, 1, &VS, NULL); glCompileShader(v);
    glShaderSource(f, 1, &FS, NULL); glCompileShader(f);
    glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK_EQ_INT(GL_TRUE, ok);

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "s"), 0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glViewport(0, 0, 4, 4);
    mgl_drain_errors();

    if (after_first_use)
    {
        glDrawArrays(GL_TRIANGLES, 0, 3);   /* sample once with the default */

        set_swizzle();
    }

    glDrawArrays(GL_TRIANGLES, 0, 3);

    memset(out, 0xAB, sizeof out);
    glReadPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK_EQ_UINT(GL_NO_ERROR, glGetError());

    CHECK_EQ_INT(0x30, out[0]);   /* R <- blue  */
    CHECK_EQ_INT(0x00, out[1]);   /* G <- zero  */
    CHECK_EQ_INT(0x10, out[2]);   /* B <- red   */
    CHECK_EQ_INT(0xFF, out[3]);   /* A <- one   */

    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    glDeleteVertexArrays(1, &vao);
    glDeleteFramebuffers(1, &fb);
    glDeleteTextures(1, &rt);
    glDeleteTextures(1, &tex);
}

/* Only those six enums name a swizzle source. Anything else is INVALID_ENUM,
   and MGL used to take whatever it was handed. */
GPU_TEST(tex_sampler_params, swizzle_rejects_values_that_are_not_channels)
{
    static const GLenum pnames[4] = {
        GL_TEXTURE_SWIZZLE_R, GL_TEXTURE_SWIZZLE_G,
        GL_TEXTURE_SWIZZLE_B, GL_TEXTURE_SWIZZLE_A
    };
    static const GLint bad[4] = { GL_DEPTH_COMPONENT, GL_RGB, -1, 2 };
    static const GLint good[6] = { GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA, GL_ZERO, GL_ONE };
    GLuint tex = 0;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    mgl_drain_errors();

    for (int i = 0; i < 4; i++)
    {
        for (int j = 0; j < 6; j++)
        {
            glTexParameteri(GL_TEXTURE_2D, pnames[i], good[j]);
            CHECK_EQ_UINT(GL_NO_ERROR, mgl_drain_errors());
        }

        for (int j = 0; j < 4; j++)
        {
            glTexParameteri(GL_TEXTURE_2D, pnames[i], bad[j]);
            CHECK_EQ_UINT(GL_INVALID_ENUM, mgl_drain_errors());
        }
    }

    for (int i = 0; i < 4; i++)
    {
        for (int j = 0; j < 4; j++)
        {
            GLint param[4] = { GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA };

            param[i] = bad[j];
            glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, param);
            CHECK_EQ_UINT(GL_INVALID_ENUM, mgl_drain_errors());
        }
    }

    /* a rejected value must not have landed */
    {
        GLint sw[4] = { 0, 0, 0, 0 };
        GLint defaults[4] = { GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA };

        glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, defaults);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_ZERO);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, -1);
        CHECK_EQ_UINT(GL_INVALID_ENUM, mgl_drain_errors());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_RED);
        mgl_drain_errors();

        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, sw);
        CHECK_EQ_UINT((unsigned)GL_RED,   (unsigned)sw[0]);
        CHECK_EQ_UINT((unsigned)GL_GREEN, (unsigned)sw[1]);
        CHECK_EQ_UINT((unsigned)GL_BLUE,  (unsigned)sw[2]);
        CHECK_EQ_UINT((unsigned)GL_ALPHA, (unsigned)sw[3]);
    }

    glDeleteTextures(1, &tex);
}

// Metal samplers have three fixed border colours; anything else, and any
// integer border, comes from MGL's own per-texture values in the shader
GPU_TEST(tex_sampler_params, integer_border_colour_reaches_the_shader)
{
    static const char *VS =
        "#version 410\n"
        "layout(location = 0) in vec2 p;\n"
        "out vec2 uv;\n"
        "void main() { uv = p * 1.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 410\n"
        "uniform isampler2D t;\n"
        "in vec2 uv;\n"
        "out vec4 o;\n"
        "void main() { o = vec4(texture(t, uv)) / 255.0; }\n";
    static const GLint texels[4] = { 7, 7, 7, 7 };
    static const GLint border[4] = { 255, 0, 0, 0 };
    MGLTestTarget target;
    GLuint prog, tex, vbo, vao;
    unsigned char *px, in[4], out[4];
    char log[1024];

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "did not build: %s", log);
    if (!prog || !mgl_target_create(&target, 8, 8, GL_RGBA8, 0)) return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32I, 2, 2, 0, GL_RED_INTEGER, GL_INT, texels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    glTexParameterIiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "t"), 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&target);
    mgl_pixel_at(px, &target, 4, 4, in);   // uv near 0.5
    mgl_pixel_at(px, &target, 0, 0, out);  // uv below 0
    free(px);

    CHECK_MSG(in[0] == 7, "inside read %d, want 7", in[0]);
    CHECK_MSG(out[0] == 255, "outside read %d, want the border 255", out[0]);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
    mgl_target_destroy(&target);
}

// A sampler handed down through two helper functions keeps its border colour
GPU_TEST(tex_sampler_params, border_survives_nested_helper_calls)
{
    static const char *cs =
        "#version 450\nlayout(local_size_x = 1) in;\n"
        "layout(binding = 0) uniform sampler3D vox;\n"
        "layout(std430, binding = 0) buffer O { vec4 o; };\n"
        "vec4 inner(sampler3D s, vec3 p) { return textureLod(s, p, 0.0); }\n"
        "vec4 outer(sampler3D s, vec3 p) { return inner(s, p) + inner(s, p * 0.5); }\n"
        "void main() { o = outer(vox, vec3(-1.0)); }\n";
    static const GLfloat border[4] = { 0.25f, 0.5f, 0.75f, 1.0f };
    GLubyte white[4] = { 255, 255, 255, 255 };
    char log[2048] = "";
    GLuint prog = mgl_build_compute_program(cs, log, sizeof log);
    GLuint tex, buf;
    GLfloat out[4] = { 0 };

    CHECK_MSG(prog, "did not build: %s", log);
    if (!prog)
        return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_3D, tex);
    glTexStorage3D(GL_TEXTURE_3D, 1, GL_RGBA8, 1, 1, 1);
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, white);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_BORDER);
    glTexParameterfv(GL_TEXTURE_3D, GL_TEXTURE_BORDER_COLOR, border);

    glGenBuffers(1, &buf);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof out, out, GL_DYNAMIC_DRAW);
    glUseProgram(prog);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof out, out);

    CHECK_MSG(fabsf(out[0] - 0.5f) < 0.02f && fabsf(out[1] - 1.0f) < 0.02f && fabsf(out[2] - 1.5f) < 0.02f,
              "read %g %g %g, want twice the border 0.5 1 1.5", out[0], out[1], out[2]);

    glUseProgram(0);
    glDeleteBuffers(1, &buf);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
}

// Draws with two textures in a sampler array, each with its own border
// colour, and checks that sampling outside element 1 reads element 1's border
static void arrayBorderCase(const char *fs)
{
    static const char *VS =
        "#version 410\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const GLfloat border[2][4] = { { 0.25f, 0.5f, 0.75f, 1.0f }, { 0.75f, 0.25f, 0.5f, 1.0f } };
    static const GLint units[2] = { 0, 1 };
    GLubyte white[4] = { 255, 255, 255, 255 };
    MGLTestTarget target;
    GLuint prog, tex[2], vbo, vao;
    unsigned char *px, c[4];
    char log[2048] = "";

    prog = mgl_build_program(VS, fs, log, sizeof log);
    CHECK_MSG(prog != 0, "did not build: %s", log);
    if (!prog || !mgl_target_create(&target, 4, 4, GL_RGBA8, 0)) return;

    glGenTextures(2, tex);
    for (int i = 0; i < 2; i++)
    {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border[i]);
    }
    glActiveTexture(GL_TEXTURE0);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glUniform1iv(glGetUniformLocation(prog, "a"), 2, units);
    glUniform1i(glGetUniformLocation(prog, "which"), 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&target);
    mgl_pixel_at(px, &target, 2, 2, c);
    free(px);

    CHECK_MSG(abs(c[0] - 191) <= 2 && abs(c[1] - 64) <= 2 && abs(c[2] - 128) <= 2,
              "read %d %d %d, want element 1's border 191 64 128", c[0], c[1], c[2]);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteTextures(2, tex);
    glDeleteProgram(prog);
    mgl_target_destroy(&target);
}

GPU_TEST(tex_sampler_params, each_element_of_a_sampler_array_has_its_own_border)
{
    arrayBorderCase(
        "#version 410\n"
        "uniform sampler2D a[2];\n"
        "uniform int which;\n"
        "out vec4 o;\n"
        "void main() { if (which == 0) o = texture(a[0], vec2(-1.0)); else o = texture(a[1], vec2(-1.0)); }\n");
}

// A helper that reads the array itself hands one element on to another helper
GPU_TEST(tex_sampler_params, a_helper_passes_on_one_element_of_a_sampler_array)
{
    arrayBorderCase(
        "#version 410\n"
        "uniform sampler2D a[2];\n"
        "uniform int which;\n"
        "out vec4 o;\n"
        "vec4 inner(sampler2D s, vec2 p) { if (which > 5) return vec4(0.0); return texture(s, p); }\n"
        "vec4 pick(int i, vec2 p) { if (i == 0) return inner(a[0], p); return inner(a[1], p); }\n"
        "void main() { o = pick(which, vec2(-1.0)); }\n");
}

GPU_TEST(tex_sampler_params, a_helper_takes_a_whole_sampler_array)
{
    arrayBorderCase(
        "#version 410\n"
        "uniform sampler2D a[2];\n"
        "uniform int which;\n"
        "out vec4 o;\n"
        "vec4 inner(sampler2D s, vec2 p) { if (which > 5) return vec4(0.0); return texture(s, p); }\n"
        "vec4 pick(sampler2D s[2], int i, vec2 p) { if (i == 0) return inner(s[0], p); return inner(s[1], p); }\n"
        "void main() { o = pick(a, which, vec2(-1.0)); }\n");
}

// Each texel a gather reads past a clamp-to-border edge is the border colour
GPU_TEST(tex_sampler_params, gather_texels_outside_take_the_border)
{
    static const char *cs =
        "#version 430\nlayout(local_size_x = 1) in;\n"
        "uniform isampler2D t;\n"
        "layout(std430, binding = 0) buffer O { ivec4 o[3]; };\n"
        "void main() { o[0] = textureGather(t, vec2(0.0), 0); o[1] = textureGatherOffset(t, vec2(0.0), ivec2(1, 1), 0);\n"
        "  o[2] = textureGatherOffsets(t, vec2(0.0), ivec2[4](ivec2(0), ivec2(1, 1), ivec2(-1, 0), ivec2(1, 0)), 1); }\n";
    static const GLfloat border[4] = { -1.0f, -1.0f, -1.0f, -1.0f };
    static const GLint want[12] = { -1, 0, -1, -1,  0, 1, 1, 0,  -1, 0, -1, -1 };
    GLint texels[4 * 4 * 4], out[12] = { 0 };
    char log[1024] = "";
    GLuint p = mgl_build_compute_program(cs, log, sizeof log), tex, smp, buf;

    CHECK_MSG(p != 0, "did not build: %s", log);
    if (!p)
        return;

    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
        {
            GLint *t = &texels[(y * 4 + x) * 4];
            t[0] = x; t[1] = y; t[2] = t[3] = 0;
        }

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32I, 4, 4, 0, GL_RGBA_INTEGER, GL_INT, texels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenSamplers(1, &smp);
    glBindSampler(0, smp);
    glSamplerParameteri(smp, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glSamplerParameteri(smp, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glSamplerParameteri(smp, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glSamplerParameteri(smp, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    glSamplerParameterfv(smp, GL_TEXTURE_BORDER_COLOR, border);

    glGenBuffers(1, &buf);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof out, out, GL_DYNAMIC_DRAW);
    glUseProgram(p);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof out, out);

    for (int g = 0; g < 3; g++)
        CHECK_MSG(!memcmp(&out[g * 4], &want[g * 4], 4 * sizeof(GLint)), "gather %d read %d %d %d %d, want %d %d %d %d", g,
                  out[g * 4], out[g * 4 + 1], out[g * 4 + 2], out[g * 4 + 3],
                  want[g * 4], want[g * 4 + 1], want[g * 4 + 2], want[g * 4 + 3]);

    // the same border, set on the texture
    glBindSampler(0, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof out, out);
    CHECK_MSG(!memcmp(out, want, 4 * sizeof(GLint)), "texture border gather read %d %d %d %d, want -1 0 -1 -1",
              out[0], out[1], out[2], out[3]);

    glUseProgram(0);
    glBindSampler(0, 0);
    glDeleteSamplers(1, &smp);
    glDeleteBuffers(1, &buf);
    glDeleteTextures(1, &tex);
    glDeleteProgram(p);
}

// GL_TEXTURE_LOD_BIAS moves an implicit level of detail; a draw at one texel
// a pixel with a bias of one reads level one
GPU_TEST(tex_sampler_params, texture_lod_bias_moves_the_level)
{
    static const char *VS =
        "#version 410\n"
        "layout(location = 0) in vec2 p;\n"
        "out vec2 uv;\n"
        "void main() { uv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 410\n"
        "uniform sampler2D t;\n"
        "in vec2 uv;\n"
        "out vec4 o;\n"
        "void main() { o = texture(t, uv); }\n";
    static GLubyte red[8 * 8 * 4], green[4 * 4 * 4];
    MGLTestTarget target;
    GLuint prog, tex, vbo, vao;
    unsigned char *px, c[4];
    char log[1024];

    for (int i = 0; i < 8 * 8; i++) { red[i * 4] = 255; red[i * 4 + 3] = 255; }
    for (int i = 0; i < 4 * 4; i++) { green[i * 4 + 1] = 255; green[i * 4 + 3] = 255; }

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "did not build: %s", log);
    if (!prog || !mgl_target_create(&target, 8, 8, GL_RGBA8, 0)) return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 2, GL_RGBA8, 8, 8);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 8, 8, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexSubImage2D(GL_TEXTURE_2D, 1, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, green);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "t"), 0);

    for (int bias = 0; bias < 2; bias++)
    {
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, (GLfloat)bias);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        px = mgl_read_rgba8(&target);
        mgl_pixel_at(px, &target, 3, 3, c);
        free(px);
        CHECK_MSG(bias ? c[1] == 255 : c[0] == 255, "bias %d read %d %d %d", bias, c[0], c[1], c[2]);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
    mgl_target_destroy(&target);
}

// GL_TEXTURE_MIN_LOD keeps a draw at one texel a pixel off level zero
GPU_TEST(tex_sampler_params, min_lod_keeps_a_draw_off_level_zero)
{
    static const char *VS =
        "#version 410\n"
        "layout(location = 0) in vec2 p;\n"
        "out vec2 uv;\n"
        "void main() { uv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 410\n"
        "uniform sampler2D t;\n"
        "in vec2 uv;\n"
        "out vec4 o;\n"
        "void main() { o = texture(t, uv); }\n";
    static GLubyte red[8 * 8 * 4], green[4 * 4 * 4];
    MGLTestTarget target;
    GLuint prog, tex, vbo, vao;
    unsigned char *px, c[4];
    char log[1024];

    for (int i = 0; i < 8 * 8; i++) { red[i * 4] = 255; red[i * 4 + 3] = 255; }
    for (int i = 0; i < 4 * 4; i++) { green[i * 4 + 1] = 255; green[i * 4 + 3] = 255; }

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "did not build: %s", log);
    if (!prog || !mgl_target_create(&target, 8, 8, GL_RGBA8, 0)) return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 2, GL_RGBA8, 8, 8);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 8, 8, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexSubImage2D(GL_TEXTURE_2D, 1, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, green);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "t"), 0);

    for (int bias = 0; bias < 2; bias++)
    {
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_LOD, (GLfloat)bias);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        px = mgl_read_rgba8(&target);
        mgl_pixel_at(px, &target, 3, 3, c);
        free(px);
        CHECK_MSG(bias ? c[1] == 255 : c[0] == 255, "min lod %d read %d %d %d", bias, c[0], c[1], c[2]);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
    mgl_target_destroy(&target);
}

// with GL_TEXTURE_CUBE_MAP_SEAMLESS off, a linear sample at a face edge stays on its face
GPU_TEST(tex_sampler_params, cube_edges_are_not_seamless_by_default)
{
    static const char *VS =
        "#version 410\n"
        "layout(location = 0) in vec2 p;\n"
        "out vec2 uv;\n"
        "void main() { uv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 410\n"
        "uniform samplerCube t;\n"
        "in vec2 uv;\n"
        "out vec4 o;\n"
        "void main() { o = textureLod(t, normalize(vec3(1.0, uv)), 0.0); }\n";
    static GLubyte face[4 * 4 * 4];
    MGLTestTarget target;
    GLuint prog, tex, vbo, vao;
    unsigned char *px, c[4];
    char log[1024];

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "did not build: %s", log);
    if (!prog || !mgl_target_create(&target, 4, 4, GL_RGBA8, 0)) return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_CUBE_MAP, tex);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, 1, GL_RGBA8, 4, 4);

    for (int f = 0; f < 6; f++)
    {
        for (int i = 0; i < 16; i++) { face[i * 4] = (GLubyte)(f * 40); face[i * 4 + 3] = 255; }
        glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, face);
    }

    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    px = mgl_read_rgba8(&target);

    // the top right pixel looks close to the +Y and +Z edges of +X
    mgl_pixel_at(px, &target, 3, 3, c);
    free(px);
    CHECK_MSG(c[0] == 0, "+X edge read %d, want 0", c[0]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
    mgl_target_destroy(&target);
}

// A border colour Metal's sampler cannot hold, with linear filtering: at the
// edge the filter takes half the edge texel and half the border, exactly, at
// level 0, at a smaller mip level and in a rectangle texture.
GPU_TEST(tex_sampler_params, linear_filtering_blends_an_exact_border)
{
    static const char *cs =
        "#version 450\nlayout(local_size_x = 1) in;\n"
        "layout(binding = 0) uniform sampler2D t;\n"
        "layout(binding = 1) uniform sampler2D m;\n"
        "layout(binding = 2) uniform sampler2DRect r;\n"
        "layout(std430, binding = 0) buffer O { vec4 o[4]; };\n"
        "void main() {\n"
        "    o[0] = textureLod(t, vec2(-0.5, 0.5), 0.0);\n"
        "    o[1] = textureLod(t, vec2(0.0, 0.5), 0.0);\n"
        "    o[2] = textureLod(m, vec2(0.0, 0.5), 1.0);\n"
        "    o[3] = texture(r, vec2(0.0, 0.5));\n"
        "}\n";
    static const GLfloat border[4] = { 0.25f, 0.5f, 0.75f, 1.0f };
    static const GLubyte red[8 * 4] = {
        255, 0, 0, 255,  255, 0, 0, 255,  255, 0, 0, 255,  255, 0, 0, 255,
        255, 0, 0, 255,  255, 0, 0, 255,  255, 0, 0, 255,  255, 0, 0, 255 };
    // half red, half border
    static const GLfloat edge[4] = { 0.625f, 0.25f, 0.375f, 1.0f };
    char log[2048] = "";
    GLuint prog = mgl_build_compute_program(cs, log, sizeof log);
    GLuint tex[3], buf;
    GLenum targets[3] = { GL_TEXTURE_2D, GL_TEXTURE_2D, GL_TEXTURE_RECTANGLE };
    GLfloat out[4][4] = { { 0 } };

    CHECK_MSG(prog, "did not build: %s", log);
    if (!prog)
        return;

    glGenTextures(3, tex);
    for (int i = 0; i < 3; i++)
    {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(targets[i], tex[i]);
        glTexParameteri(targets[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(targets[i], GL_TEXTURE_MIN_FILTER, i == 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glTexParameteri(targets[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(targets[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        glTexParameterfv(targets[i], GL_TEXTURE_BORDER_COLOR, border);
    }

    // 2x1, then 4x2 with a 2x1 level 1, then a 2x1 rectangle
    glActiveTexture(GL_TEXTURE0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glActiveTexture(GL_TEXTURE1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 2, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexImage2D(GL_TEXTURE_2D, 2, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glActiveTexture(GL_TEXTURE2);
    glTexImage2D(GL_TEXTURE_RECTANGLE, 0, GL_RGBA8, 2, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glActiveTexture(GL_TEXTURE0);

    glGenBuffers(1, &buf);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof out, out, GL_DYNAMIC_DRAW);
    glUseProgram(prog);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof out, out);

    static const char *what[4] = { "outside", "at the edge", "at the edge of level 1", "at a rectangle's edge" };
    for (int k = 0; k < 4; k++)
    {
        const GLfloat *want = k == 0 ? border : edge;
        int ok = 1;

        for (int c = 0; c < 4; c++)
            ok = ok && fabsf(out[k][c] - want[c]) < 0.01f;
        CHECK_MSG(ok, "%s read %g %g %g %g, want %g %g %g %g", what[k], out[k][0], out[k][1], out[k][2],
                  out[k][3], want[0], want[1], want[2], want[3]);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glDeleteBuffers(1, &buf);
    glDeleteTextures(3, tex);
    glDeleteProgram(prog);
}

// Metal has 16 sampler slots a stage; Iris's composite passes sample more
GPU_TEST(tex_sampler_params, a_shader_samples_twenty_textures)
{
    enum { N = 20 };
    static const char *VS =
        "#version 410\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 410\n"
        "uniform sampler2D t0, t1, t2, t3, t4, t5, t6, t7, t8, t9,\n"
        "                  t10, t11, t12, t13, t14, t15, t16, t17, t18, t19;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    vec2 uv = vec2(0.5);\n"
        "    vec4 v[20] = vec4[20](texture(t0, uv), texture(t1, uv), texture(t2, uv), texture(t3, uv),\n"
        "        texture(t4, uv), texture(t5, uv), texture(t6, uv), texture(t7, uv), texture(t8, uv),\n"
        "        texture(t9, uv), texture(t10, uv), texture(t11, uv), texture(t12, uv), texture(t13, uv),\n"
        "        texture(t14, uv), texture(t15, uv), texture(t16, uv), texture(t17, uv), texture(t18, uv),\n"
        "        texture(t19, uv));\n"
        "    o = v[int(gl_FragCoord.x)];\n"
        "}\n";
    MGLTestTarget target;
    GLuint prog, tex[N], vbo, vao;
    GLint units = 0;
    unsigned char *px, c[4];
    char log[1024], name[8];

    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &units);
    CHECK_MSG(units >= N, "GL_MAX_TEXTURE_IMAGE_UNITS is %d", units);

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "did not build: %s", log);
    if (!prog || !mgl_target_create(&target, N, 1, GL_RGBA8, 0)) return;

    glUseProgram(prog);
    glGenTextures(N, tex);
    for (int i = 0; i < N; i++)
    {
        GLubyte texel[4] = { (GLubyte)(10 * i + 5), (GLubyte)(250 - 10 * i), 0, 255 };

        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, i & 1 ? GL_LINEAR : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, i & 1 ? GL_LINEAR : GL_NEAREST);
        snprintf(name, sizeof name, "t%d", i);
        glUniform1i(glGetUniformLocation(prog, name), i);
    }
    glActiveTexture(GL_TEXTURE0);

    vao = mgl_fullscreen_quad(&vbo);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    px = mgl_read_rgba8(&target);

    for (int i = 0; i < N; i++)
    {
        mgl_pixel_at(px, &target, i, 0, c);
        CHECK_MSG(c[0] == 10 * i + 5 && c[1] == 250 - 10 * i, "texture %d read %d %d", i, c[0], c[1]);
    }
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteTextures(N, tex);
    glDeleteProgram(prog);
    mgl_target_destroy(&target);
}

// Desktop drivers give 192 units, 32 for each of six stages, and programs
// written for them park textures on the high ones
GPU_TEST(tex_sampler_params, a_shader_samples_a_texture_on_unit_159)
{
    enum { UNIT = 159 };
    static const char *VS =
        "#version 410\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 410\n"
        "uniform sampler2D t;\n"
        "out vec4 o;\n"
        "void main() { o = texture(t, vec2(0.5)); }\n";
    static const GLubyte texel[4] = { 40, 80, 120, 255 };
    MGLTestTarget target;
    GLuint prog, tex, smp, vbo, vao;
    GLint units = 0, bound = -1;
    unsigned char *px, c[4];
    char log[1024];

    glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &units);
    CHECK_MSG(units >= 192, "GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS is %d", units);

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "did not build: %s", log);
    if (!prog || !mgl_target_create(&target, 2, 2, GL_RGBA8, 0)) return;

    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_RGBA8, 1, 1);
    glTextureSubImage2D(tex, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, texel);
    glBindTextureUnit(UNIT, tex);
    glGenSamplers(1, &smp);
    glSamplerParameteri(smp, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glSamplerParameteri(smp, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindSampler(UNIT, smp);
    glActiveTexture(GL_TEXTURE0 + UNIT);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    glActiveTexture(GL_TEXTURE0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(bound, (GLint)tex);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "t"), UNIT);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    px = mgl_read_rgba8(&target);
    mgl_pixel_at(px, &target, 1, 1, c);
    free(px);
    CHECK_MSG(c[0] == 40 && c[1] == 80 && c[2] == 120, "read %d %d %d, want 40 80 120", c[0], c[1], c[2]);

    glBindSampler(UNIT, 0);
    glBindTextureUnit(UNIT, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteSamplers(1, &smp);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
    mgl_target_destroy(&target);
}

// the same with textures of several kinds, an array, and an image beside them
GPU_TEST(tex_sampler_params, a_shader_samples_twenty_textures_of_mixed_kinds)
{
    static const char *VS =
        "#version 430\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS =
        "#version 430\n"
        "uniform sampler3D v0;\n"
        "uniform usampler2D u0;\n"
        "uniform sampler2D a[4];\n"
        "uniform sampler2DShadow sh;\n"
        "uniform sampler2D t0, t1, t2, t3, t4, t5, t6, t7, t8, t9, t10, t11;\n"
        "uniform isampler3D i0;\n"
        "layout(rgba8) uniform readonly image2D img;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    vec2 uv = vec2(0.5);\n"
        "    int k = int(gl_FragCoord.x);\n"
        "    float r = 0.0;\n"
        "    if (k == 0) r = texture(v0, vec3(0.5)).r;\n"
        "    else if (k == 1) r = float(texture(u0, uv).r) / 255.0;\n"
        "    else if (k < 6) r = texture(a[k - 2], uv).r;\n"
        "    else if (k == 6) r = texture(sh, vec3(uv, 0.5)) * 0.5;\n"
        "    else if (k == 7) r = texture(t0, uv).r;\n"
        "    else if (k == 8) r = texture(t1, uv).r;\n"
        "    else if (k == 9) r = texture(t2, uv).r;\n"
        "    else if (k == 10) r = texture(t3, uv).r;\n"
        "    else if (k == 11) r = texture(t4, uv).r;\n"
        "    else if (k == 12) r = texture(t5, uv).r;\n"
        "    else if (k == 13) r = texture(t6, uv).r;\n"
        "    else if (k == 14) r = texture(t7, uv).r;\n"
        "    else if (k == 15) r = texture(t8, uv).r;\n"
        "    else if (k == 16) r = texture(t9, uv).r;\n"
        "    else if (k == 17) r = texture(t10, uv).r;\n"
        "    else if (k == 18) r = texture(t11, uv).r;\n"
        "    else if (k == 19) r = float(texture(i0, vec3(0.5)).r) / 255.0;\n"
        "    else r = imageLoad(img, ivec2(0)).r;\n"
        "    o = vec4(r, 0.0, 0.0, 1.0);\n"
        "}\n";
    enum { N = 21 };
    MGLTestTarget target;
    GLuint prog, tex[N], vbo, vao;
    unsigned char *px, c[4];
    char log[2048];
    GLubyte want[N];
    int unit = 0;

    prog = mgl_build_program(VS, FS, log, sizeof log);
    CHECK_MSG(prog != 0, "did not build: %s", log);
    if (!prog || !mgl_target_create(&target, N, 1, GL_RGBA8, 0)) return;

    glUseProgram(prog);
    glGenTextures(N, tex);
    for (int k = 0; k < N; k++)
    {
        GLubyte v = (GLubyte)(10 * k + 7);
        GLubyte texel[4] = { v, 0, 0, 255 };

        want[k] = k == 6 ? 128 : v;
        glActiveTexture(GL_TEXTURE0 + (GLenum)k);
        if (k == 0)
        {
            glBindTexture(GL_TEXTURE_3D, tex[k]);
            glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 1, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);
            glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glUniform1i(glGetUniformLocation(prog, "v0"), k);
        }
        else if (k == 1)
        {
            glBindTexture(GL_TEXTURE_2D, tex[k]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, 1, 1, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, texel);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glUniform1i(glGetUniformLocation(prog, "u0"), k);
        }
        else if (k == 6)
        {
            GLfloat d = 1.0f;

            glBindTexture(GL_TEXTURE_2D, tex[k]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, 1, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
            glUniform1i(glGetUniformLocation(prog, "sh"), k);
        }
        else if (k == 19)
        {
            GLbyte itexel[4] = { (GLbyte)(v > 127 ? 127 : v), 0, 0, 1 };

            want[k] = (GLubyte)itexel[0];
            glBindTexture(GL_TEXTURE_3D, tex[k]);
            glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8I, 1, 1, 1, 0, GL_RGBA_INTEGER, GL_BYTE, itexel);
            glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glUniform1i(glGetUniformLocation(prog, "i0"), k);
        }
        else if (k == 20)
        {
            glBindTexture(GL_TEXTURE_2D, tex[k]);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, texel);
            glBindImageTexture(0, tex[k], 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
            glUniform1i(glGetUniformLocation(prog, "img"), 0);
        }
        else
        {
            char name[8];

            glBindTexture(GL_TEXTURE_2D, tex[k]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            if (k < 6)
                snprintf(name, sizeof name, "a[%d]", k - 2);
            else
                snprintf(name, sizeof name, "t%d", k - 7);
            glUniform1i(glGetUniformLocation(prog, name), k);
        }
        unit++;
    }
    glActiveTexture(GL_TEXTURE0);
    (void)unit;

    vao = mgl_fullscreen_quad(&vbo);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    px = mgl_read_rgba8(&target);

    for (int k = 0; k < N; k++)
    {
        mgl_pixel_at(px, &target, k, 0, c);
        CHECK_MSG(c[0] >= want[k] - 1 && c[0] <= want[k] + 1, "slot %d read %d, want %d", k, c[0], want[k]);
    }
    free(px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteTextures(N, tex);
    glDeleteProgram(prog);
    mgl_target_destroy(&target);
}
