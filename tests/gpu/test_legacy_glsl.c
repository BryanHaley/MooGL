/*
 * test_legacy_glsl.c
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
 * GLSL 1.10 shaders in a compatibility context: built-in state, fixed-function
 * stages around a shader, image effects, procedural patterns, pixel buffers,
 * cube map and multiple render target passes, and float targets.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"
#include "MGLContext.h"
#include "legacy_gl.h"

#ifndef MGL_NO_COMPAT_PROFILE

extern void *CppCreateMGLRendererHeadless(void *glm_ctx);
extern void glPointSize(GLfloat size);
extern void glGenFramebuffersEXT(GLsizei n, GLuint *ids);
extern void glBindFramebufferEXT(GLenum target, GLuint id);
extern void glDeleteFramebuffersEXT(GLsizei n, const GLuint *ids);
extern void glGenRenderbuffersEXT(GLsizei n, GLuint *ids);
extern void glBindRenderbufferEXT(GLenum target, GLuint id);
extern void glDeleteRenderbuffersEXT(GLsizei n, const GLuint *ids);
extern void glRenderbufferStorageEXT(GLenum target, GLenum format, GLsizei w, GLsizei h);
extern void glFramebufferRenderbufferEXT(GLenum target, GLenum attachment, GLenum rbtarget, GLuint rb);
extern void glFramebufferTexture2DEXT(GLenum target, GLenum attachment, GLenum textarget, GLuint tex, GLint level);
extern GLenum glCheckFramebufferStatusEXT(GLenum target);
extern void glGenerateMipmapEXT(GLenum target);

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

static void pixel(const MGLTestTarget *t, int x, int y, unsigned char out[4])
{
    unsigned char *px = mgl_read_rgba8(t);

    memset(out, 0, 4);
    if (px)
        mgl_pixel_at(px, t, x, y, out);
    free(px);
}

#define NEAR(a, b) (fabs((double)(a) - (double)(b)) <= 3.0)
#define IS(p, r, g, b) (NEAR((p)[0], r) && NEAR((p)[1], g) && NEAR((p)[2], b))

// Builds from a vertex and/or fragment shader; either may be NULL.
// attrib, if given, is bound to attribLoc before the link.
static GLuint program(const char *vs, const char *fs, const char *attrib, GLuint attribLoc)
{
    const char *src[2] = { vs, fs };
    const GLenum type[2] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER };
    GLuint p = glCreateProgram();
    GLint ok = GL_FALSE;
    char log[2048] = "";

    for (int i = 0; i < 2; i++)
    {
        if (!src[i])
            continue;
        GLuint sh = glCreateShader(type[i]);
        glShaderSource(sh, 1, &src[i], NULL);
        glCompileShader(sh);
        glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        glGetShaderInfoLog(sh, sizeof log, NULL, log);
        CHECK_MSG(ok == GL_TRUE, "compile: %s", log);
        glAttachShader(p, sh);
        glDeleteShader(sh);
    }
    if (attrib)
        glBindAttribLocation(p, attribLoc, attrib);
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glGetProgramInfoLog(p, sizeof log, NULL, log);
    CHECK_MSG(ok == GL_TRUE, "link: %s", log);
    if (!ok)
    {
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

static const char *colourFs =
    "void main(void) { gl_FragColor = gl_Color; }\n";

static void texturedQuad(void)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1, -1);
    glTexCoord2f(1, 0); glVertex2f(1, -1);
    glTexCoord2f(1, 1); glVertex2f(1, 1);
    glTexCoord2f(0, 1); glVertex2f(-1, 1);
    glEnd();
}

GPU_TEST(legacy_glsl, secondary_colour_reaches_the_fragment_shader)
{
    static const char *vs =
        "void main(void)\n"
        "{\n"
        "    vec4 clipCoord = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
        "    gl_Position = clipCoord;\n"
        "    gl_FrontColor = gl_Color;\n"
        "    vec3 ndc = clipCoord.xyz / clipCoord.w;\n"
        "    gl_FrontSecondaryColor = vec4((ndc * 0.5) + 0.5, 1.0);\n"
        "}\n";
    static const char *fs =
        "void main(void)\n"
        "{\n"
        "    gl_FragColor = mix(gl_Color, vec4(vec3(gl_SecondaryColor), 1.0), 0.5);\n"
        "}\n";
    static const int probes[3][2] = { { 4, 8 }, { 24, 28 }, { 16, 3 } };
    MGLTestTarget t;
    unsigned char p[4];
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    GLuint prog = program(vs, fs, NULL, 0);
    if (prog)
    {
        glUseProgram(prog);
        glColor3f(1, 0, 0);
        glRectf(-1, -1, 1, 1);

        for (int i = 0; i < 3; i++)
        {
            int x = probes[i][0], y = probes[i][1];
            double nx = (x + 0.5) / 16.0 - 1.0, ny = (y + 0.5) / 16.0 - 1.0;
            // half the primary red, half the secondary (ndc / 2 + 1/2); z is 0
            double r = 0.5 + 0.5 * (nx * 0.5 + 0.5), g = 0.5 * (ny * 0.5 + 0.5), b = 0.25;

            pixel(&t, x, y, p);
            CHECK_MSG(IS(p, r * 255, g * 255, b * 255), "at %d,%d got %d %d %d, want %.0f %.0f %.0f",
                      x, y, p[0], p[1], p[2], r * 255, g * 255, b * 255);
        }
        glUseProgram(0);
        glDeleteProgram(prog);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

// No fragment shader: the separate specular goes through fixed-function colour sum.
GPU_TEST(legacy_glsl, shader_lighting_reads_the_eye_space_light_and_material)
{
    static const char *vs =
        "void main(void)\n"
        "{\n"
        "    gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
        "    gl_PointSize = 6.0;\n"
        "    vec3 N = normalize(gl_NormalMatrix * gl_Normal);\n"
        "    vec4 V = gl_ModelViewMatrix * gl_Vertex;\n"
        "    vec3 L = normalize(gl_LightSource[0].position.xyz - V.xyz);\n"
        "    vec3 H = normalize(L + vec3(0.0, 0.0, 1.0));\n"
        "    float NdotL = max(0.0, dot(N, L));\n"
        "    float NdotH = max(0.0, dot(N, H));\n"
        "    gl_FrontColor = gl_FrontMaterial.diffuse * gl_LightSource[0].diffuse * vec4(NdotL);\n"
        "    gl_FrontSecondaryColor = (NdotL > 0.0) ?\n"
        "        gl_FrontMaterial.specular * gl_LightSource[0].specular *\n"
        "            vec4(pow(NdotH, gl_FrontMaterial.shininess)) :\n"
        "        vec4(0.0);\n"
        "}\n";
    static const GLfloat lightPos[4] = { 0, 0, 1, 1 };
    static const GLfloat lightDiff[4] = { 1, 0.5f, 1, 1 }, lightSpec[4] = { 1, 1, 1, 1 };
    static const GLfloat matDiff[4] = { 0.8f, 0.6f, 0.4f, 1 }, matSpec[4] = { 0.5f, 0.5f, 0.5f, 1 };
    MGLTestTarget t;
    unsigned char p[4];
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    // the light is moved by the modelview current when it is set: eye (1, 0, 1)
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glTranslatef(1, 0, 0);
    glLightfv(GL_LIGHT0, GL_POSITION, lightPos);
    glPopMatrix();
    glLightfv(GL_LIGHT0, GL_DIFFUSE, lightDiff);
    glLightfv(GL_LIGHT0, GL_SPECULAR, lightSpec);
    glMaterialfv(GL_FRONT, GL_DIFFUSE, matDiff);
    glMaterialfv(GL_FRONT, GL_SPECULAR, matSpec);
    glMaterialf(GL_FRONT, GL_SHININESS, 8);

    // a vertex at the eye-space origin facing +z
    double ndotl = 1.0 / sqrt(2.0);
    double hx = ndotl, hz = ndotl + 1.0, ndoth = hz / sqrt(hx * hx + hz * hz);
    double spec = 0.5 * pow(ndoth, 8.0);
    double diff[3] = { 0.8 * 1.0 * ndotl, 0.6 * 0.5 * ndotl, 0.4 * 1.0 * ndotl };

    GLuint prog = program(vs, NULL, NULL, 0);
    if (prog)
    {
        glUseProgram(prog);
        glEnable(GL_VERTEX_PROGRAM_POINT_SIZE);
        for (int sum = 0; sum < 2; sum++)
        {
            if (sum)
                glEnable(GL_COLOR_SUM);
            glClear(GL_COLOR_BUFFER_BIT);
            glBegin(GL_POINTS);
            glNormal3f(0, 0, 1);
            glVertex3f(0, 0, 0);
            glEnd();
            pixel(&t, 16, 16, p);
            double r = diff[0] + sum * spec, g = diff[1] + sum * spec, b = diff[2] + sum * spec;
            CHECK_MSG(IS(p, r * 255, g * 255, b * 255), "colour sum %s: got %d %d %d, want %.0f %.0f %.0f",
                      sum ? "on" : "off", p[0], p[1], p[2], r * 255, g * 255, b * 255);
        }
        glDisable(GL_COLOR_SUM);
        glDisable(GL_VERTEX_PROGRAM_POINT_SIZE);
        glUseProgram(0);
        glDeleteProgram(prog);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

GPU_TEST(legacy_glsl, a_shader_fog_coordinate_drives_fixed_function_fog)
{
    static const char *vs =
        "void main(void)\n"
        "{\n"
        "    gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
        "    vec4 V = gl_ModelViewMatrix * gl_Vertex;\n"
        "    gl_FogFragCoord = length(V);\n"
        "    gl_FrontColor = gl_Color;\n"
        "}\n";
    static const GLfloat blue[4] = { 0, 0, 1, 1 };
    MGLTestTarget t;
    unsigned char p[4];
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    glMatrixMode(GL_PROJECTION);
    glOrtho(-1, 1, -1, 1, 0, 10);
    glMatrixMode(GL_MODELVIEW);
    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_EXP2);
    glFogf(GL_FOG_DENSITY, 0.5f);
    glFogfv(GL_FOG_COLOR, blue);

    GLuint prog = program(vs, NULL, NULL, 0);
    if (prog)
    {
        glUseProgram(prog);
        glColor3f(1, 0, 0);
        glBegin(GL_QUADS);
        glVertex3f(-1, -1, -1);
        glVertex3f(1, -1, -1);
        glVertex3f(1, 1, -1);
        glVertex3f(-1, 1, -1);
        glEnd();

        // every corner has length(1, 1, -1, 1) = 2, so f = exp(-(0.5 * 2)^2) everywhere;
        // the eye distance at the centre (1) would give exp(-0.25)
        double f = exp(-1.0);
        pixel(&t, 16, 16, p);
        CHECK_MSG(IS(p, f * 255, 0, (1 - f) * 255), "centre %d %d %d, want %.0f 0 %.0f",
                  p[0], p[1], p[2], f * 255, (1 - f) * 255);
        pixel(&t, 3, 28, p);
        CHECK_MSG(IS(p, f * 255, 0, (1 - f) * 255), "corner %d %d %d, want %.0f 0 %.0f",
                  p[0], p[1], p[2], f * 255, (1 - f) * 255);
        glUseProgram(0);
        glDeleteProgram(prog);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

GPU_TEST(legacy_glsl, shader_point_size_applies_only_while_enabled)
{
    static const char *vs =
        "void main(void)\n"
        "{\n"
        "    gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
        "    vec4 V = gl_ModelViewMatrix * gl_Vertex;\n"
        "    gl_FrontColor = gl_Color;\n"
        "    float ptSize = length(V);\n"
        "    ptSize *= ptSize;\n"
        "    gl_PointSize = 80.0 / ptSize;\n"
        "}\n";
    MGLTestTarget t;
    unsigned char in[4], out[4], mid[4];
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    glMatrixMode(GL_PROJECTION);
    glOrtho(-1, 1, -1, 1, 0, 10);
    glMatrixMode(GL_MODELVIEW);
    // V = (0, 0, -2, 1): 80 / 5 = a 16-pixel point at the centre, pixels 8..23
    glTranslatef(0, 0, -2);
    glPointSize(2);

    GLuint prog = program(vs, colourFs, NULL, 0);
    if (prog)
    {
        glUseProgram(prog);
        glColor3f(0, 1, 0);

        glEnable(GL_VERTEX_PROGRAM_POINT_SIZE);
        glBegin(GL_POINTS);
        glVertex3f(0, 0, 0);
        glEnd();
        pixel(&t, 9, 22, in);
        pixel(&t, 6, 16, out);
        CHECK_MSG(IS(in, 0, 255, 0), "enabled, inside 16: %d %d %d", in[0], in[1], in[2]);
        CHECK_MSG(IS(out, 0, 0, 0), "enabled, outside 16: %d %d %d", out[0], out[1], out[2]);

        // back to glPointSize: 2 pixels, 15..16
        glDisable(GL_VERTEX_PROGRAM_POINT_SIZE);
        glClear(GL_COLOR_BUFFER_BIT);
        glBegin(GL_POINTS);
        glVertex3f(0, 0, 0);
        glEnd();
        pixel(&t, 16, 16, mid);
        pixel(&t, 9, 22, in);
        CHECK_MSG(IS(mid, 0, 255, 0), "disabled, centre: %d %d %d", mid[0], mid[1], mid[2]);
        CHECK_MSG(IS(in, 0, 0, 0), "disabled, 16-size spot: %d %d %d", in[0], in[1], in[2]);

        glUseProgram(0);
        glDeleteProgram(prog);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

GPU_TEST(legacy_glsl, two_matrices_blend_by_a_bound_weight_attribute)
{
    static const char *vs =
        "uniform vec3 squashStretch;\n"
        "uniform mat4 mv2;\n"
        "attribute float weight;\n"
        "void main(void)\n"
        "{\n"
        "    vec4 stretchedCoord = gl_Vertex;\n"
        "    stretchedCoord.xyz *= squashStretch;\n"
        "    vec4 V1 = gl_ModelViewMatrix * stretchedCoord;\n"
        "    vec4 V2 = mv2 * stretchedCoord;\n"
        "    vec4 V = (V1 * weight) + (V2 * (1.0 - weight));\n"
        "    gl_Position = gl_ProjectionMatrix * V;\n"
        "    gl_FrontColor = gl_Color;\n"
        "    gl_PointSize = 4.0;\n"
        "}\n";
    static const GLfloat mv2[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0.5f, 0, 0, 1 };
    MGLTestTarget t;
    unsigned char p[4];
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    GLuint prog = program(vs, colourFs, "weight", 5);
    if (prog)
    {
        CHECK_EQ_INT(glGetAttribLocation(prog, "weight"), 5);
        glUseProgram(prog);
        glUniform3f(glGetUniformLocation(prog, "squashStretch"), 0.5f, 2, 1);
        glUniformMatrix4fv(glGetUniformLocation(prog, "mv2"), 1, GL_FALSE, mv2);
        glEnable(GL_VERTEX_PROGRAM_POINT_SIZE);

        glBegin(GL_POINTS);
        // (-0.5, 0.25) stretched to (-0.25, 0.5); 1/4 of it plus 3/4 of it moved
        // by 0.5 is (0.125, 0.5): window (18, 24)
        glColor3f(1, 0, 0);
        glVertexAttrib1f(5, 0.25f);
        glVertex3f(-0.5f, 0.25f, 0);
        // weight 1 is the modelview alone: (0.25, -0.5), window (20, 8)
        glColor3f(0, 1, 0);
        glVertexAttrib1f(5, 1.0f);
        glVertex3f(0.5f, -0.25f, 0);
        glEnd();

        pixel(&t, 18, 24, p);
        CHECK_MSG(IS(p, 255, 0, 0), "blended point %d %d %d", p[0], p[1], p[2]);
        pixel(&t, 12, 24, p);
        CHECK_MSG(IS(p, 0, 0, 0), "first matrix alone would land at 12,24: %d %d %d", p[0], p[1], p[2]);
        pixel(&t, 21, 24, p);
        CHECK_MSG(IS(p, 0, 0, 0), "second matrix alone would land at 20,24: %d %d %d", p[0], p[1], p[2]);
        pixel(&t, 20, 8, p);
        CHECK_MSG(IS(p, 0, 255, 0), "weight 1 point %d %d %d", p[0], p[1], p[2]);

        glDisable(GL_VERTEX_PROGRAM_POINT_SIZE);
        glUseProgram(0);
        glDeleteProgram(prog);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

REAL_GPU_TEST(legacy_glsl, colour_conversions_and_a_1d_heat_lookup)
{
    static const char *gray =
        "void main(void)\n"
        "{\n"
        "    float gray = dot(gl_Color.rgb, vec3(0.299, 0.587, 0.114));\n"
        "    gl_FragColor = vec4(gray, gray, gray, 1.0);\n"
        "}\n";
    static const char *sepia =
        "void main(void)\n"
        "{\n"
        "    float gray = dot(gl_Color.rgb, vec3(0.299, 0.587, 0.114));\n"
        "    gl_FragColor = vec4(gray * vec3(1.2, 1.0, 0.8), 1.0);\n"
        "}\n";
    static const char *invert =
        "void main(void)\n"
        "{\n"
        "    gl_FragColor.rgb = 1.0 - gl_Color.rgb;\n"
        "    gl_FragColor.a = 1.0;\n"
        "}\n";
    static const char *heat =
        "uniform sampler1D sampler0;\n"
        "void main(void)\n"
        "{\n"
        "    float gray = dot(gl_Color.rgb, vec3(0.299, 0.587, 0.114));\n"
        "    gl_FragColor = texture1D(sampler0, gray);\n"
        "}\n";
    // black, blue, green, yellow, red
    static const GLubyte ramp[5 * 4] = { 0, 0, 0, 255,  0, 0, 255, 255,  0, 255, 0, 255,
                                         255, 255, 0, 255,  255, 0, 0, 255 };
    const char *fs[4] = { gray, sepia, invert, heat };
    static const float rects[4][4] = { { -1, -1, 0, 0 }, { 0, -1, 1, 0 }, { -1, 0, 0, 1 }, { 0, 0, 1, 1 } };
    // input (0.2, 0.6, 0.9): gray = 0.299 * 0.2 + 0.587 * 0.6 + 0.114 * 0.9
    double g = 0.299 * 0.2 + 0.587 * 0.6 + 0.114 * 0.9;
    // gray * 5 = 2.57 picks texel 2, green
    const double want[4][3] = { { g, g, g }, { g * 1.2, g, g * 0.8 }, { 0.8, 0.4, 0.1 }, { 0, 1, 0 } };
    static const int probe[4][2] = { { 8, 8 }, { 24, 8 }, { 8, 24 }, { 24, 24 } };
    MGLTestTarget t;
    unsigned char p[4];
    GLuint tex;
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_1D, tex);
    glTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA8, 5, 0, GL_RGBA, GL_UNSIGNED_BYTE, ramp);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);

    glColor3f(0.2f, 0.6f, 0.9f);
    GLuint progs[4];
    for (int i = 0; i < 4; i++)
    {
        progs[i] = program(NULL, fs[i], NULL, 0);
        if (!progs[i])
            continue;
        glUseProgram(progs[i]);
        if (i == 3)
            glUniform1i(glGetUniformLocation(progs[i], "sampler0"), 0);
        glRectf(rects[i][0], rects[i][1], rects[i][2], rects[i][3]);
    }
    glUseProgram(0);

    for (int i = 0; i < 4; i++)
    {
        if (!progs[i])
            continue;
        pixel(&t, probe[i][0], probe[i][1], p);
        CHECK_MSG(IS(p, want[i][0] * 255, want[i][1] * 255, want[i][2] * 255),
                  "effect %d: got %d %d %d, want %.0f %.0f %.0f", i, p[0], p[1], p[2],
                  want[i][0] * 255, want[i][1] * 255, want[i][2] * 255);
        glDeleteProgram(progs[i]);
    }
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

REAL_GPU_TEST(legacy_glsl, fragment_shader_fog_reads_window_depth_and_the_fog_state)
{
    // left half: exp2 fog from gl_FragCoord.z; right half: the derived fog values
    static const char *fs =
        "void main(void)\n"
        "{\n"
        "    const float e = 2.71828;\n"
        "    float fogFactor = (gl_Fog.density * gl_FragCoord.z);\n"
        "    fogFactor *= fogFactor;\n"
        "    fogFactor = clamp(pow(e, -fogFactor), 0.0, 1.0);\n"
        "    if (gl_FragCoord.x < 16.0)\n"
        "        gl_FragColor = mix(gl_Fog.color, gl_Color, fogFactor);\n"
        "    else\n"
        "        gl_FragColor = vec4(gl_Fog.start, gl_Fog.end * 0.25, gl_Fog.scale, 1.0);\n"
        "}\n";
    static const GLfloat fogColor[4] = { 0.5f, 0.8f, 0.5f, 1 };
    MGLTestTarget t;
    unsigned char p[4];
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    glFogf(GL_FOG_DENSITY, 2);
    glFogfv(GL_FOG_COLOR, fogColor);
    glFogf(GL_FOG_START, 0.2f);
    glFogf(GL_FOG_END, 2.2f);

    GLuint prog = program(NULL, fs, NULL, 0);
    if (prog)
    {
        glUseProgram(prog);
        glColor3f(1, 0, 0);
        // clip z 0.2 is window depth 0.6
        glBegin(GL_QUADS);
        glVertex3f(-1, -1, 0.2f);
        glVertex3f(1, -1, 0.2f);
        glVertex3f(1, 1, 0.2f);
        glVertex3f(-1, 1, 0.2f);
        glEnd();

        double f = pow(2.71828, -(1.2 * 1.2));
        double r = 0.5 * (1 - f) + f, g = 0.8 * (1 - f), b = 0.5 * (1 - f);
        pixel(&t, 8, 16, p);
        CHECK_MSG(IS(p, r * 255, g * 255, b * 255), "fogged %d %d %d, want %.0f %.0f %.0f",
                  p[0], p[1], p[2], r * 255, g * 255, b * 255);
        // start 0.2, end 2.2 / 4, scale 1 / (2.2 - 0.2)
        pixel(&t, 24, 16, p);
        CHECK_MSG(IS(p, 0.2 * 255, 0.55 * 255, 0.5 * 255), "fog state %d %d %d, want 51 140 128",
                  p[0], p[1], p[2]);
        glUseProgram(0);
        glDeleteProgram(prog);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

REAL_GPU_TEST(legacy_glsl, blur_kernel_over_a_copy_of_the_framebuffer)
{
    static const char *fs =
        "uniform sampler2D sampler0;\n"
        "uniform vec2 tc_offset[9];\n"
        "void main(void)\n"
        "{\n"
        "    vec4 sample[9];\n"
        "    for (int i = 0; i < 9; i++)\n"
        "    {\n"
        "        sample[i] = texture2D(sampler0, gl_TexCoord[0].st + tc_offset[i]);\n"
        "    }\n"
        "    gl_FragColor = (sample[0] + (2.0*sample[1]) + sample[2] +\n"
        "                    (2.0*sample[3]) + sample[4] + (2.0*sample[5]) +\n"
        "                    sample[6] + (2.0*sample[7]) + sample[8]) / 13.0;\n"
        "}\n";
    MGLTestTarget t;
    unsigned char p[4];
    GLfloat offsets[18];
    GLuint tex;
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    // one white pixel at 16,16
    glEnable(GL_SCISSOR_TEST);
    glScissor(16, 16, 1, 1);
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, W, H, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    for (int i = 0; i < 9; i++)
    {
        offsets[2 * i] = (float)(i % 3 - 1) / W;
        offsets[2 * i + 1] = (float)(i / 3 - 1) / H;
    }

    GLuint prog = program(NULL, fs, NULL, 0);
    if (prog)
    {
        glUseProgram(prog);
        glUniform1i(glGetUniformLocation(prog, "sampler0"), 0);
        glUniform2fv(glGetUniformLocation(prog, "tc_offset"), 9, offsets);
        glClear(GL_COLOR_BUFFER_BIT);
        texturedQuad();

        // the white texel's weight where it lands: 1 centre, 2 edge, 1 corner, of 13
        static const int probe[5][3] = { { 16, 16, 1 }, { 17, 16, 2 }, { 16, 15, 2 }, { 15, 17, 1 }, { 18, 16, 0 } };
        for (int i = 0; i < 5; i++)
        {
            double v = probe[i][2] * 255.0 / 13.0;
            pixel(&t, probe[i][0], probe[i][1], p);
            CHECK_MSG(IS(p, v, v, v), "at %d,%d got %d %d %d, want %.0f", probe[i][0], probe[i][1],
                      p[0], p[1], p[2], v);
        }
        glUseProgram(0);
        glDeleteProgram(prog);
    }
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

static const char *patternVs =
    "varying vec3 V;\n"
    "void main(void)\n"
    "{\n"
    "    gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
    "    V = gl_Vertex.xyz;\n"
    "}\n";

static const char *checkerFs =
    "varying vec3 V;\n"
    "const vec3 onColor = vec3(1.0, 1.0, 1.0);\n"
    "const vec3 offColor = vec3(0.0, 0.0, 0.0);\n"
    "const int numSquaresPerSide = 8;\n"
    "void main (void)\n"
    "{\n"
    "    vec3 NV = normalize(V);\n"
    "    vec3 onOrOff = ((NV + 1.0) * float(numSquaresPerSide)) / 2.0;\n"
    "    onOrOff = step(1.0, mod(onOrOff, 2.0));\n"
    "    onOrOff.x = step(0.5, mod(onOrOff.x + onOrOff.y + onOrOff.z, 2.0));\n"
    "    vec3 surfColor = mix(offColor, onColor, onOrOff.x);\n"
    "    gl_FragColor = vec4(surfColor, 1.0);\n"
    "}\n";

static const char *starFs =
    "varying vec3 V;\n"
    "const vec3 myRed = vec3(0.6, 0.0, 0.0);\n"
    "const vec3 myYellow = vec3(0.6, 0.5, 0.0);\n"
    "const vec3 myBlue = vec3(0.0, 0.3, 0.6);\n"
    "const vec3 myHalfSpace0 = vec3(0.31, 0.95, 0.0);\n"
    "const vec3 myHalfSpace1 = vec3(-0.81, 0.59, 0.0);\n"
    "const vec3 myHalfSpace2 = vec3(-0.81, -0.59, 0.0);\n"
    "const vec3 myHalfSpace3 = vec3(0.31, -0.95, 0.0);\n"
    "const vec3 myHalfSpace4 = vec3(1.0, 0.0, 0.0);\n"
    "const float stripeThickness = 0.4;\n"
    "const float starSize = 0.2;\n"
    "const float smoothEdgeTol = 0.005;\n"
    "void main (void)\n"
    "{\n"
    "    vec4 distVector;\n"
    "    float distScalar;\n"
    "    vec3 NV = normalize(V);\n"
    "    float myInOut = -3.0;\n"
    "    distVector.x = dot(NV, myHalfSpace0);\n"
    "    distVector.y = dot(NV, myHalfSpace1);\n"
    "    distVector.z = dot(NV, myHalfSpace2);\n"
    "    distVector.w = dot(NV, myHalfSpace3);\n"
    "    distScalar = dot(NV, myHalfSpace4);\n"
    "    distVector += starSize;\n"
    "    distScalar += starSize;\n"
    "    distVector = smoothstep(0.0, smoothEdgeTol, distVector);\n"
    "    distScalar = smoothstep(0.0, smoothEdgeTol, distScalar);\n"
    "    myInOut += dot(distVector, vec4(1.0));\n"
    "    myInOut += distScalar;\n"
    "    myInOut = clamp(myInOut, 0.0, 1.0);\n"
    "    vec3 surfColor = mix(myYellow, myRed, myInOut);\n"
    "    myInOut = smoothstep(0.0, smoothEdgeTol, abs(NV.z) - stripeThickness);\n"
    "    surfColor = mix(myBlue, surfColor, myInOut);\n"
    "    gl_FragColor = vec4(surfColor, 1.0);\n"
    "}\n";

#define PATTERN_Z 0.35

static void patternQuad(void)
{
    glBegin(GL_QUADS);
    glVertex3f(-1, -1, PATTERN_Z);
    glVertex3f(1, -1, PATTERN_Z);
    glVertex3f(1, 1, PATTERN_Z);
    glVertex3f(-1, 1, PATTERN_Z);
    glEnd();
}

static void normalizedAt(int x, int y, double nv[3])
{
    double v[3] = { (x + 0.5) / 16.0 - 1.0, (y + 0.5) / 16.0 - 1.0, PATTERN_Z };
    double len = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

    for (int i = 0; i < 3; i++)
        nv[i] = v[i] / len;
}

// Expected colour, or -1 when the pixel is too near an edge of the pattern to call.
static int checkerAt(int x, int y)
{
    double nv[3];
    int sum = 0;

    normalizedAt(x, y, nv);
    for (int i = 0; i < 3; i++)
    {
        double o = (nv[i] + 1.0) * 4.0;
        if (fabs(o - floor(o + 0.5)) < 0.02)
            return -1;
        sum += ((int)floor(o)) & 1;
    }
    return (sum & 1) ? 255 : 0;
}

// 0 red, 1 yellow, 2 blue, -1 too near an edge
static int starAt(int x, int y)
{
    static const double hs[5][2] = { { 0.31, 0.95 }, { -0.81, 0.59 }, { -0.81, -0.59 }, { 0.31, -0.95 }, { 1, 0 } };
    double nv[3];
    int in = 0;

    normalizedAt(x, y, nv);
    for (int i = 0; i < 5; i++)
    {
        double d = nv[0] * hs[i][0] + nv[1] * hs[i][1] + 0.2;
        if (d > -0.003 && d < 0.008)
            return -1;
        in += d > 0;
    }
    double s = fabs(nv[2]) - 0.4;
    if (s > -0.003 && s < 0.008)
        return -1;
    if (s < 0)
        return 2;
    return in >= 4 ? 0 : 1;
}

GPU_TEST(legacy_glsl, procedural_patterns_follow_the_object_position)
{
    static const int colours[3][3] = { { 153, 0, 0 }, { 153, 128, 0 }, { 0, 77, 153 } };
    MGLTestTarget t;
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    GLuint checker = program(patternVs, checkerFs, NULL, 0);
    if (checker)
    {
        int checked = 0, wrong = 0;
        unsigned char *px;

        glUseProgram(checker);
        patternQuad();
        px = mgl_read_rgba8(&t);
        for (int y = 0; px && y < H; y++)
            for (int x = 0; x < W; x++)
            {
                unsigned char p[4];
                int want = checkerAt(x, y);
                if (want < 0)
                    continue;
                checked++;
                mgl_pixel_at(px, &t, x, y, p);
                if (!IS(p, want, want, want) && wrong++ < 4)
                    CHECK_MSG(0, "checker at %d,%d got %d %d %d, want %d", x, y, p[0], p[1], p[2], want);
            }
        free(px);
        CHECK_MSG(checked > 600, "only %d pixels away from the edges", checked);
        CHECK_EQ_INT(wrong, 0);
        glUseProgram(0);
        glDeleteProgram(checker);
    }

    GLuint star = program(patternVs, starFs, NULL, 0);
    if (star)
    {
        int seen[3] = { 0, 0, 0 }, wrong = 0;
        unsigned char *px;

        glUseProgram(star);
        glClear(GL_COLOR_BUFFER_BIT);
        patternQuad();
        px = mgl_read_rgba8(&t);
        for (int y = 0; px && y < H; y++)
            for (int x = 0; x < W; x++)
            {
                unsigned char p[4];
                int k = starAt(x, y);
                if (k < 0)
                    continue;
                seen[k]++;
                mgl_pixel_at(px, &t, x, y, p);
                if (!IS(p, colours[k][0], colours[k][1], colours[k][2]) && wrong++ < 4)
                    CHECK_MSG(0, "star at %d,%d got %d %d %d, want %d %d %d", x, y, p[0], p[1], p[2],
                              colours[k][0], colours[k][1], colours[k][2]);
            }
        free(px);
        CHECK_MSG(seen[0] && seen[1] && seen[2], "red %d yellow %d blue %d pixels", seen[0], seen[1], seen[2]);
        CHECK_EQ_INT(wrong, 0);
        glUseProgram(0);
        glDeleteProgram(star);
    }
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

REAL_GPU_TEST(legacy_glsl, rgb_pixels_read_into_a_buffer_are_edited_and_become_a_texture)
{
    enum { X0 = 3, Y0 = 2, DW = 5, DH = 3, PITCH = 16 };   // 5 RGB pixels padded to 4 bytes
    MGLTestTarget t;
    GLubyte want[DH][DW][3], got[DH * DW * 4];
    GLuint pbo, tex;
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    glEnable(GL_SCISSOR_TEST);
    for (int j = 0; j < DH; j++)
        for (int i = 0; i < DW; i++)
        {
            want[j][i][0] = (GLubyte)(16 + 40 * i);
            want[j][i][1] = (GLubyte)(200 - 50 * j);
            want[j][i][2] = (GLubyte)(100 + 4 * (i + j));
            glScissor(X0 + i, Y0 + j, 1, 1);
            glClearColor(want[j][i][0] / 255.0f, want[j][i][1] / 255.0f, want[j][i][2] / 255.0f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
    glDisable(GL_SCISSOR_TEST);

    glGenBuffers(1, &pbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    glBufferData(GL_PIXEL_PACK_BUFFER, PITCH * DH, NULL, GL_DYNAMIC_COPY);
    glReadPixels(X0, Y0, DW, DH, GL_RGB, GL_UNSIGNED_BYTE, (void *)0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

    // the same buffer, mapped through the unpack target: check, then divide by 4
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    GLubyte *m = glMapBuffer(GL_PIXEL_UNPACK_BUFFER, GL_READ_WRITE);
    CHECK(m != NULL);
    if (m)
    {
        int bad = 0;
        for (int y = 0; y < DH; y++)
            for (int x = 0; x < DW; x++)
            {
                GLubyte *ptr = m + y * PITCH + x * 3;
                for (int k = 0; k < 3; k++)
                {
                    if (!NEAR(ptr[k], want[y][x][k]) && bad++ < 3)
                        CHECK_MSG(0, "read back %d,%d[%d] = %d, want %d", x, y, k, ptr[k], want[y][x][k]);
                    ptr[k] >>= 2;
                }
            }
        CHECK(glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER) == GL_TRUE);
    }

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, DW, DH, 0, GL_RGB, GL_UNSIGNED_BYTE, (void *)0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

    memset(got, 0, sizeof got);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, got);
    int bad = 0;
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++)
        {
            const GLubyte *g = got + (y * DW + x) * 4;
            int ok = g[3] == 255;
            for (int k = 0; k < 3; k++)
                ok = ok && NEAR(g[k], want[y][x][k] >> 2);
            if (!ok && bad++ < 3)
                CHECK_MSG(0, "texel %d,%d = %d %d %d %d, want %d %d %d 255", x, y, g[0], g[1], g[2], g[3],
                          want[y][x][0] >> 2, want[y][x][1] >> 2, want[y][x][2] >> 2);
        }
    CHECK_EQ_INT(bad, 0);

    glDeleteTextures(1, &tex);
    glDeleteBuffers(1, &pbo);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

REAL_GPU_TEST(legacy_glsl, each_cube_face_drawn_through_a_framebuffer_is_sampled_by_direction)
{
    static const char *fs =
        "uniform samplerCube env;\n"
        "uniform vec3 dir;\n"
        "void main(void)\n"
        "{\n"
        "    gl_FragColor = textureCube(env, dir);\n"
        "}\n";
    // +X red, -X green, +Y blue, -Y yellow, +Z magenta, -Z cyan
    static const float colour[6][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 1, 1, 0 }, { 1, 0, 1 }, { 0, 1, 1 } };
    static const float dirs[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    enum { S = 16 };
    MGLTestTarget t;
    unsigned char p[4];
    GLuint cube, fbo, depth;
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    glGenTextures(1, &cube);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    for (int i = 0; i < 6; i++)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA8, S, S, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenFramebuffersEXT(1, &fbo);
    glBindFramebufferEXT(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffersEXT(1, &depth);
    glBindRenderbufferEXT(GL_RENDERBUFFER, depth);
    glRenderbufferStorageEXT(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, S, S);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);

    glViewport(0, 0, S, S);
    glEnable(GL_DEPTH_TEST);
    for (int i = 0; i < 6; i++)
    {
        glFramebufferTexture2DEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, cube, 0);
        CHECK_EQ_UINT(glCheckFramebufferStatusEXT(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glColor3f(colour[i][0], colour[i][1], colour[i][2]);
        glRectf(-1, -1, 1, 1);
    }
    glDisable(GL_DEPTH_TEST);
    glGenerateMipmapEXT(GL_TEXTURE_CUBE_MAP);

    glBindFramebufferEXT(GL_FRAMEBUFFER, t.fbo);
    glViewport(0, 0, W, H);
    glClear(GL_COLOR_BUFFER_BIT);

    GLuint prog = program(NULL, fs, NULL, 0);
    if (prog)
    {
        glUseProgram(prog);
        glUniform1i(glGetUniformLocation(prog, "env"), 0);
        GLint dirLoc = glGetUniformLocation(prog, "dir");
        // a 3 x 2 grid, one face per cell
        for (int i = 0; i < 6; i++)
        {
            float x0 = -1 + (i % 3) * 2.0f / 3, y0 = -1 + (i / 3) * 1.0f;
            glUniform3fv(dirLoc, 1, dirs[i]);
            glRectf(x0, y0, x0 + 2.0f / 3, y0 + 1);
        }
        for (int i = 0; i < 6; i++)
        {
            int x = 5 + (i % 3) * 32 / 3, y = 8 + (i / 3) * 16;
            pixel(&t, x, y, p);
            CHECK_MSG(IS(p, colour[i][0] * 255, colour[i][1] * 255, colour[i][2] * 255),
                      "face %d at %d,%d: %d %d %d", i, x, y, p[0], p[1], p[2]);
        }
        glUseProgram(0);
        glDeleteProgram(prog);
    }
    glDeleteFramebuffersEXT(1, &fbo);
    glDeleteRenderbuffersEXT(1, &depth);
    glDeleteTextures(1, &cube);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

REAL_GPU_TEST(legacy_glsl, four_frag_data_outputs_reach_four_draw_buffers)
{
    static const char *fs =
        "uniform sampler2D sampler0;\n"
        "uniform vec2 tc_offset[9];\n"
        "void main(void)\n"
        "{\n"
        "    vec4 sample[9];\n"
        "    for (int i = 0; i < 9; i++)\n"
        "    {\n"
        "        sample[i] = texture2D(sampler0, gl_TexCoord[0].st + (tc_offset[i] * 3.0), 3.0);\n"
        "    }\n"
        "    gl_FragData[0] = (sample[0] + (2.0*sample[1]) + sample[2] +\n"
        "                    (2.0*sample[3]) + (2.0*sample[5]) +\n"
        "                    sample[6] + (2.0*sample[7]) + sample[8]) / 12.0;\n"
        "    for (int i = 0; i < 9; i++)\n"
        "    {\n"
        "        sample[i] = texture2D(sampler0, gl_TexCoord[0].st + tc_offset[i]);\n"
        "    }\n"
        "    gl_FragData[1] = (sample[4] * 8.0) -\n"
        "                     (sample[0] + sample[1] + sample[2] +\n"
        "                      sample[3] + sample[5] +\n"
        "                      sample[6] + sample[7] + sample[8]);\n"
        "    gl_FragData[2] = vec4(vec3(dot(sample[4].rgb, vec3(0.3, 0.59, 0.11))), 1.0);\n"
        "    gl_FragData[3] = vec4(vec3(1.0) - sample[4].rgb, 1.0);\n"
        "}\n";
    enum { S = 8 };
    static const GLenum bufs[4] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2,
                                    GL_COLOR_ATTACHMENT3 };
    // levels 1 to 3 each one colour, so the bias shows which level was read
    static const GLubyte levelColour[4][4] = { { 51, 102, 153, 255 }, { 255, 0, 0, 255 }, { 0, 255, 0, 255 },
                                               { 40, 80, 120, 255 } };
    MGLTestTarget t;
    GLuint src, out[4], fbo;
    GLint maxBuffers = 0;
    GLubyte level[S * S * 4];
    GLfloat offsets[18];
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &maxBuffers);
    CHECK(maxBuffers >= 4);

    glGenTextures(1, &src);
    glBindTexture(GL_TEXTURE_2D, src);
    for (int l = 0, n = S; l < 4; l++, n /= 2)
    {
        for (int i = 0; i < n * n; i++)
            memcpy(level + i * 4, levelColour[l], 4);
        // one brighter red texel at 4,4 of the base level
        if (l == 0)
            level[(4 * S + 4) * 4] = 77;
        glTexImage2D(GL_TEXTURE_2D, l, GL_RGBA8, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, level);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glGenTextures(4, out);
    glGenFramebuffersEXT(1, &fbo);
    glBindFramebufferEXT(GL_FRAMEBUFFER, fbo);
    for (int i = 0; i < 4; i++)
    {
        glBindTexture(GL_TEXTURE_2D, out[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, S, S, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glFramebufferTexture2DEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, out[i], 0);
    }
    glBindTexture(GL_TEXTURE_2D, src);
    glDrawBuffers(4, bufs);
    CHECK_EQ_UINT(glCheckFramebufferStatusEXT(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, S, S);
    glClear(GL_COLOR_BUFFER_BIT);

    for (int i = 0; i < 9; i++)
    {
        offsets[2 * i] = (float)(i % 3 - 1) / S;
        offsets[2 * i + 1] = (float)(i / 3 - 1) / S;
    }

    GLuint prog = program(NULL, fs, NULL, 0);
    if (prog)
    {
        unsigned char p[4];

        glUseProgram(prog);
        glUniform1i(glGetUniformLocation(prog, "sampler0"), 0);
        glUniform2fv(glGetUniformLocation(prog, "tc_offset"), 9, offsets);
        texturedQuad();

        // at 4,4: level 3's colour; the edge filter 8 * (77 - 51) in red; gray
        // 0.3 * 77 + 0.59 * 102 + 0.11 * 153; the inverse
        static const struct { int buf, x, y; double r, g, b; } want[] = {
            { 0, 4, 4, 40, 80, 120 },
            { 1, 4, 4, 208, 0, 0 },
            { 2, 4, 4, 100.11, 100.11, 100.11 },
            { 3, 4, 4, 178, 153, 102 },
            { 1, 3, 4, 0, 0, 0 },
            { 2, 3, 4, 92.31, 92.31, 92.31 },
        };
        for (size_t i = 0; i < sizeof want / sizeof want[0]; i++)
        {
            glReadBuffer(GL_COLOR_ATTACHMENT0 + want[i].buf);
            memset(p, 0, 4);
            glReadPixels(want[i].x, want[i].y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
            CHECK_MSG(IS(p, want[i].r, want[i].g, want[i].b), "output %d at %d,%d: %d %d %d, want %.0f %.0f %.0f",
                      want[i].buf, want[i].x, want[i].y, p[0], p[1], p[2], want[i].r, want[i].g, want[i].b);
        }
        glUseProgram(0);
        glDeleteProgram(prog);
    }

    glBindFramebufferEXT(GL_FRAMEBUFFER, t.fbo);
    glDeleteFramebuffersEXT(1, &fbo);
    glDeleteTextures(4, out);
    glDeleteTextures(1, &src);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

REAL_GPU_TEST(legacy_glsl, six_float_textures_add_up_past_one_in_a_float_target)
{
    static const char *fs =
        "uniform bool afterGlow;\n"
        "uniform sampler2D sampler0;\n"
        "uniform sampler2D sampler1;\n"
        "uniform sampler2D sampler2;\n"
        "uniform sampler2D sampler3;\n"
        "uniform sampler2D sampler4;\n"
        "uniform sampler2D sampler5;\n"
        "void main(void)\n"
        "{\n"
        "    vec4 temp;\n"
        "    temp = texture2D(sampler0, gl_TexCoord[0].st);\n"
        "    temp += texture2D(sampler1, gl_TexCoord[0].st);\n"
        "    temp += texture2D(sampler2, gl_TexCoord[0].st);\n"
        "    temp += texture2D(sampler3, gl_TexCoord[0].st);\n"
        "    temp += texture2D(sampler4, gl_TexCoord[0].st);\n"
        "    if (afterGlow)\n"
        "    {\n"
        "        temp *= 0.6;\n"
        "        temp += 0.4 * texture2D(sampler5, gl_TexCoord[0].st);\n"
        "    }\n"
        "    gl_FragColor = temp;\n"
        "}\n";
    static const GLfloat texel[6][4] = {
        { 0.5f, 0.25f, 0.125f, 1 }, { 1, 0.5f, 0, 0.25f }, { 0.75f, 0.25f, 2, 0 },
        { 0.5f, 1.5f, 0.375f, 0.5f }, { 0.25f, 0, 1, 0.25f }, { 2, 4, 0.5f, 1 },
    };
    enum { S = 8 };
    MGLTestTarget t;
    GLuint tex[6], target, fbo;
    GLfloat got[S * S * 4];
    char name[16];
    GLMContext c = openCompat(&t);

    CHECK(c != NULL);
    if (!c)
        return;

    glGenTextures(6, tex);
    for (int i = 0; i < 6; i++)
    {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 1, 1, 0, GL_RGBA, GL_FLOAT, texel[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    glActiveTexture(GL_TEXTURE0);

    glGenTextures(1, &target);
    glBindTexture(GL_TEXTURE_2D, target);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, S, S, 0, GL_RGBA, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, S, S);
    glClear(GL_COLOR_BUFFER_BIT);

    GLuint prog = program(NULL, fs, NULL, 0);
    if (prog)
    {
        glUseProgram(prog);
        for (int i = 0; i < 6; i++)
        {
            snprintf(name, sizeof name, "sampler%d", i);
            glUniform1i(glGetUniformLocation(prog, name), i);
        }
        GLint glow = glGetUniformLocation(prog, "afterGlow");
        glTexCoord2f(0.5f, 0.5f);
        glUniform1i(glow, 0);
        glRectf(-1, -1, 0, 1);
        glUniform1i(glow, 1);
        glRectf(0, -1, 1, 1);

        glReadBuffer(GL_COLOR_ATTACHMENT0);
        memset(got, 0, sizeof got);
        glReadPixels(0, 0, S, S, GL_RGBA, GL_FLOAT, got);
        for (int k = 0; k < 4; k++)
        {
            double sum = 0;
            for (int i = 0; i < 5; i++)
                sum += texel[i][k];
            double glow = 0.6 * sum + 0.4 * texel[5][k];
            float left = got[(4 * S + 1) * 4 + k], right = got[(4 * S + 6) * 4 + k];
            CHECK_MSG(fabs(left - sum) < 1e-3, "plain sum [%d] = %g, want %g", k, left, sum);
            CHECK_MSG(fabs(right - glow) < 1e-3, "with after-glow [%d] = %g, want %g", k, right, glow);
        }
        glUseProgram(0);
        glDeleteProgram(prog);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &target);
    glDeleteTextures(6, tex);
    CHECK_EQ_UINT(glGetError(), GL_NO_ERROR);
    closeCompat(c, &t);
}

#endif /* MGL_NO_COMPAT_PROFILE */
