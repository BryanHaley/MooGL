/*
 * test_shading_techniques.cpp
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
 * GLSL 4.00 shading techniques end to end: uniform blocks, lighting, normal and
 * cube maps, projected textures, image passes, centroid sampling, geometry and
 * tessellation shader effects and filtered shadow lookups.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "mgl_test.h"
#include "harness.h"

static const char *QUAD_VS =
    "#version 400\n"
    "layout(location = 0) in vec2 VertexPosition;\n"
    "out vec2 TexCoord;\n"
    "void main() {\n"
    "    TexCoord = VertexPosition * 0.5 + 0.5;\n"
    "    gl_Position = vec4(VertexPosition, 0.0, 1.0);\n"
    "}\n";

static GLuint compileStage(GLenum type, const char *src)
{
    GLuint sh = glCreateShader(type);
    GLint ok = 0;

    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char log[2048] = { 0 };

        glGetShaderInfoLog(sh, sizeof log, NULL, log);
        CHECK_MSG(0, "shader 0x%x did not compile: %s", type, log);
        glDeleteShader(sh);
        return 0;
    }

    return sh;
}

// Any stage may be NULL. xfb names the varyings to record, if any.
static GLuint linkStages(const char *vs, const char *tcs, const char *tes, const char *gs,
                         const char *fs, const char *const *xfb, int nxfb)
{
    const char *srcs[5] = { vs, tcs, tes, gs, fs };
    const GLenum types[5] = { GL_VERTEX_SHADER, GL_TESS_CONTROL_SHADER, GL_TESS_EVALUATION_SHADER,
                              GL_GEOMETRY_SHADER, GL_FRAGMENT_SHADER };
    GLuint shaders[5] = { 0 };
    GLuint prog = glCreateProgram();
    GLint ok = 0;
    bool failed = false;

    for (int i = 0; i < 5; i++)
    {
        if (!srcs[i]) continue;
        shaders[i] = compileStage(types[i], srcs[i]);
        if (!shaders[i]) failed = true;
        else glAttachShader(prog, shaders[i]);
    }
    if (!failed)
    {
        if (nxfb)
            glTransformFeedbackVaryings(prog, nxfb, xfb, GL_INTERLEAVED_ATTRIBS);
        glLinkProgram(prog);
        glGetProgramiv(prog, GL_LINK_STATUS, &ok);
        if (!ok)
        {
            char log[2048] = { 0 };

            glGetProgramInfoLog(prog, sizeof log, NULL, log);
            CHECK_MSG(0, "program did not link: %s", log);
        }
    }
    for (int i = 0; i < 5; i++)
        if (shaders[i]) glDeleteShader(shaders[i]);
    if (failed || !ok)
    {
        glDeleteProgram(prog);
        return 0;
    }

    return prog;
}

static GLuint buildProgram(const char *vs, const char *fs)
{
    return linkStages(vs, NULL, NULL, NULL, fs, NULL, 0);
}

// centre of pixel i of n, in NDC
static float ndc(int i, int n)
{
    return ((float)i + 0.5f) / (float)n * 2.0f - 1.0f;
}

static int toByte(float f)
{
    return (int)lrintf(glm::clamp(f, 0.0f, 1.0f) * 255.0f);
}

// Pixel checks that report only the first few misses of a test.
static int badPixels;

static void expectRGB(const unsigned char *px, int w, int x, int y, glm::vec3 want, int tol)
{
    const unsigned char *c = px + (y * w + x) * 4;
    int wr = toByte(want.r), wg = toByte(want.g), wb = toByte(want.b);

    if (abs(c[0] - wr) <= tol && abs(c[1] - wg) <= tol && abs(c[2] - wb) <= tol)
        return;
    if (badPixels++ < 4)
        CHECK_MSG(0, "pixel %d,%d is %u,%u,%u, want %d,%d,%d", x, y, c[0], c[1], c[2], wr, wg, wb);
}

static void endPixels(void)
{
    CHECK_MSG(badPixels == 0, "%d pixels were wrong", badPixels);
    badPixels = 0;
}

// Draws a full-viewport quad with prog into a new w x h RGBA8 target; returns its pixels.
static unsigned char *drawQuad(GLuint prog, int w, int h)
{
    MGLTestTarget t;
    GLuint vao, vbo;
    GLint unit0 = 0;
    unsigned char *px;

    // making the target binds its texture on unit 0
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &unit0);
    if (!mgl_target_create(&t, w, h, GL_RGBA8, 0))
        return NULL;
    glBindTexture(GL_TEXTURE_2D, (GLuint)unit0);

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    px = mgl_read_rgba8(&t);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);

    return px;
}

static float smoothstepf(float e0, float e1, float x)
{
    float t = glm::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);

    return t * t * (3.0f - 2.0f * t);
}

/* ---------- uniform blocks ---------- */

// Uniform block in the default shared layout, filled by queried offsets
GPU_TEST(shading, shared_layout_block_is_filled_through_queried_offsets)
{
    static const char *FS =
        "#version 400\n"
        "in vec2 TexCoord;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "uniform BlobSettings {\n"
        "    vec4 InnerColor;\n"
        "    vec4 OuterColor;\n"
        "    float RadiusInner;\n"
        "    float RadiusOuter;\n"
        "} Blob;\n"
        "void main() {\n"
        "    float dx = TexCoord.x - 0.5;\n"
        "    float dy = TexCoord.y - 0.5;\n"
        "    float dist = sqrt(dx * dx + dy * dy);\n"
        "    FragColor = mix(Blob.InnerColor, Blob.OuterColor,\n"
        "                    smoothstep(Blob.RadiusInner, Blob.RadiusOuter, dist));\n"
        "}\n";
    static const char *names[4] = {
        "BlobSettings.InnerColor", "BlobSettings.OuterColor",
        "BlobSettings.RadiusInner", "BlobSettings.RadiusOuter",
    };
    const glm::vec4 inner(1.0f, 1.0f, 0.75f, 1.0f), outer(0.1f, 0.2f, 0.3f, 1.0f);
    const float radii[2] = { 0.25f, 0.45f };
    GLuint indices[4] = { 0 };
    GLint offsets[4] = { 0 }, blockSize = 0;
    GLuint prog, block, ubo;
    unsigned char *px;

    prog = buildProgram(QUAD_VS, FS);
    if (!prog) return;

    block = glGetUniformBlockIndex(prog, "BlobSettings");
    CHECK(block != GL_INVALID_INDEX);
    glGetActiveUniformBlockiv(prog, block, GL_UNIFORM_BLOCK_DATA_SIZE, &blockSize);
    CHECK_MSG(blockSize >= 40, "block size %d is below its 40 bytes of members", blockSize);
    glGetUniformIndices(prog, 4, names, indices);
    for (int i = 0; i < 4; i++)
        CHECK_MSG(indices[i] != GL_INVALID_INDEX, "%s has no index", names[i]);
    glGetActiveUniformsiv(prog, 4, indices, GL_UNIFORM_OFFSET, offsets);
    if (blockSize < 40 || mgl_test_failures)
    {
        glDeleteProgram(prog);
        return;
    }

    std::vector<unsigned char> data((size_t)blockSize, 0);
    memcpy(&data[(size_t)offsets[0]], glm::value_ptr(inner), 16);
    memcpy(&data[(size_t)offsets[1]], glm::value_ptr(outer), 16);
    memcpy(&data[(size_t)offsets[2]], &radii[0], 4);
    memcpy(&data[(size_t)offsets[3]], &radii[1], 4);

    glGenBuffers(1, &ubo);
    glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    glBufferData(GL_UNIFORM_BUFFER, blockSize, data.data(), GL_DYNAMIC_DRAW);
    glUniformBlockBinding(prog, block, 1);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, ubo);

    px = drawQuad(prog, 32, 32);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    for (int y = 0; px && y < 32; y++)
        for (int x = 0; x < 32; x++)
        {
            float dx = ((float)x + 0.5f) / 32.0f - 0.5f, dy = ((float)y + 0.5f) / 32.0f - 0.5f;
            float f = smoothstepf(radii[0], radii[1], sqrtf(dx * dx + dy * dy));

            expectRGB(px, 32, x, y, glm::vec3(glm::mix(inner, outer, f)), 3);
        }
    endPixels();
    free(px);

    glBindBufferBase(GL_UNIFORM_BUFFER, 1, 0);
    glDeleteBuffers(1, &ubo);
    glDeleteProgram(prog);
}

/* ---------- lighting ---------- */

struct Light {
    glm::vec4 position;
    glm::vec3 intensity;
    glm::vec3 direction;
    float cutoff;   // degrees, 0 for no spot
    float exponent;
};

// Point, directional and spot lights from a struct array, halfway-vector
// specular, a function with out parameters and distance fog, per fragment
GPU_TEST(shading, point_directional_and_spot_lights_from_a_struct_array)
{
    static const char *VS =
        "#version 400\n"
        "layout(location = 0) in vec2 VertexPosition;\n"
        "out vec3 Position;\n"
        "void main() {\n"
        "    Position = vec3(VertexPosition, -1.0);\n"
        "    gl_Position = vec4(VertexPosition, 0.0, 1.0);\n"
        "}\n";
    static const char *FS =
        "#version 400\n"
        "struct LightInfo {\n"
        "    vec4 Position;\n"
        "    vec3 Intensity;\n"
        "    vec3 Direction;\n"
        "    float Cutoff;\n"
        "    float Exponent;\n"
        "};\n"
        "uniform LightInfo Lights[3];\n"
        "struct FogInfo { float MaxDist; float MinDist; vec3 Color; };\n"
        "uniform FogInfo Fog;\n"
        "uniform vec3 Ka;\n"
        "uniform vec3 Kd;\n"
        "uniform vec3 Ks;\n"
        "uniform float Shininess;\n"
        "in vec3 Position;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "void lightVector(int i, out vec3 s, out float spot) {\n"
        "    if (Lights[i].Position.w == 0.0)\n"
        "        s = normalize(Lights[i].Position.xyz);\n"
        "    else\n"
        "        s = normalize(Lights[i].Position.xyz - Position);\n"
        "    spot = 1.0;\n"
        "    if (Lights[i].Cutoff > 0.0) {\n"
        "        vec3 d = normalize(Lights[i].Direction);\n"
        "        float angle = acos(dot(-s, d));\n"
        "        spot = angle < radians(Lights[i].Cutoff) ? pow(dot(-s, d), Lights[i].Exponent) : 0.0;\n"
        "    }\n"
        "}\n"
        "void main() {\n"
        "    vec3 n = vec3(0.0, 0.0, 1.0);\n"
        "    vec3 v = normalize(-Position);\n"
        "    vec3 color = Ka;\n"
        "    for (int i = 0; i < 3; i++) {\n"
        "        vec3 s;\n"
        "        float spot;\n"
        "        lightVector(i, s, spot);\n"
        "        vec3 h = normalize(v + s);\n"
        "        color += spot * Lights[i].Intensity *\n"
        "                 (Kd * max(dot(s, n), 0.0) + Ks * pow(max(dot(h, n), 0.0), Shininess));\n"
        "    }\n"
        "    float fogFactor = clamp((Fog.MaxDist - length(Position)) / (Fog.MaxDist - Fog.MinDist), 0.0, 1.0);\n"
        "    FragColor = vec4(mix(Fog.Color, color, fogFactor), 1.0);\n"
        "}\n";
    const Light lights[3] = {
        { glm::vec4(0.5f, 0.5f, 0.0f, 1.0f), glm::vec3(0.5f, 0.2f, 0.1f), glm::vec3(0.0f), 0.0f, 0.0f },
        { glm::vec4(0.3f, 0.4f, 1.0f, 0.0f), glm::vec3(0.1f, 0.3f, 0.1f), glm::vec3(0.0f), 0.0f, 0.0f },
        { glm::vec4(-0.5f, -0.5f, 0.0f, 1.0f), glm::vec3(0.1f, 0.1f, 0.5f), glm::vec3(0.0f, 0.0f, -1.0f), 30.0f, 4.0f },
    };
    const glm::vec3 ka(0.05f), kd(0.8f), ks(0.3f), fogColor(0.2f, 0.0f, 0.4f);
    const float shininess = 8.0f, fogMax = 2.0f, fogMin = 1.0f;
    GLuint prog;
    unsigned char *px;
    char name[64];

    prog = buildProgram(VS, FS);
    if (!prog) return;

    glUseProgram(prog);
    for (int i = 0; i < 3; i++)
    {
        snprintf(name, sizeof name, "Lights[%d].Position", i);
        glUniform4fv(glGetUniformLocation(prog, name), 1, glm::value_ptr(lights[i].position));
        snprintf(name, sizeof name, "Lights[%d].Intensity", i);
        glUniform3fv(glGetUniformLocation(prog, name), 1, glm::value_ptr(lights[i].intensity));
        snprintf(name, sizeof name, "Lights[%d].Direction", i);
        glUniform3fv(glGetUniformLocation(prog, name), 1, glm::value_ptr(lights[i].direction));
        snprintf(name, sizeof name, "Lights[%d].Cutoff", i);
        glUniform1f(glGetUniformLocation(prog, name), lights[i].cutoff);
        snprintf(name, sizeof name, "Lights[%d].Exponent", i);
        glUniform1f(glGetUniformLocation(prog, name), lights[i].exponent);
    }
    CHECK(glGetUniformLocation(prog, "Lights[2].Cutoff") >= 0);
    glUniform3fv(glGetUniformLocation(prog, "Ka"), 1, glm::value_ptr(ka));
    glUniform3fv(glGetUniformLocation(prog, "Kd"), 1, glm::value_ptr(kd));
    glUniform3fv(glGetUniformLocation(prog, "Ks"), 1, glm::value_ptr(ks));
    glUniform1f(glGetUniformLocation(prog, "Shininess"), shininess);
    glUniform1f(glGetUniformLocation(prog, "Fog.MaxDist"), fogMax);
    glUniform1f(glGetUniformLocation(prog, "Fog.MinDist"), fogMin);
    glUniform3fv(glGetUniformLocation(prog, "Fog.Color"), 1, glm::value_ptr(fogColor));

    px = drawQuad(prog, 32, 32);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    for (int y = 0; px && y < 32; y++)
        for (int x = 0; x < 32; x++)
        {
            glm::vec3 p(ndc(x, 32), ndc(y, 32), -1.0f), n(0.0f, 0.0f, 1.0f);
            glm::vec3 v = glm::normalize(-p), color = ka;
            bool nearCutoff = false;

            for (int i = 0; i < 3; i++)
            {
                const Light &l = lights[i];
                glm::vec3 s = l.position.w == 0.0f ? glm::normalize(glm::vec3(l.position))
                                                   : glm::normalize(glm::vec3(l.position) - p);
                float spot = 1.0f;

                if (l.cutoff > 0.0f)
                {
                    float c = glm::dot(-s, glm::normalize(l.direction));
                    float angle = acosf(c), limit = glm::radians(l.cutoff);

                    nearCutoff |= fabsf(angle - limit) < 0.03f;
                    spot = angle < limit ? powf(c, l.exponent) : 0.0f;
                }
                glm::vec3 h = glm::normalize(v + s);
                color += spot * l.intensity * (kd * glm::max(glm::dot(s, n), 0.0f) +
                                               ks * powf(glm::max(glm::dot(h, n), 0.0f), shininess));
            }
            if (nearCutoff) continue;
            float fog = glm::clamp((fogMax - glm::length(p)) / (fogMax - fogMin), 0.0f, 1.0f);
            expectRGB(px, 32, x, y, glm::mix(fogColor, color, fog), 3);
        }
    endPixels();
    free(px);

    glDeleteProgram(prog);
}

/* ---------- textures ---------- */

// Normal map read in a tangent frame built from a tangent attribute and its handedness
GPU_TEST(shading, normal_map_is_read_in_the_frame_of_the_tangent_attribute)
{
    static const char *VS =
        "#version 400\n"
        "layout(location = 0) in vec2 VertexPosition;\n"
        "layout(location = 1) in vec3 VertexNormal;\n"
        "layout(location = 2) in vec2 VertexTexCoord;\n"
        "layout(location = 3) in vec4 VertexTangent;\n"
        "uniform vec3 LightDirection;\n"
        "out vec3 LightDir;\n"
        "out vec2 TexCoord;\n"
        "void main() {\n"
        "    vec3 norm = normalize(VertexNormal);\n"
        "    vec3 tang = normalize(VertexTangent.xyz);\n"
        "    vec3 binormal = normalize(cross(norm, tang)) * VertexTangent.w;\n"
        "    mat3 toObjectLocal = mat3(tang.x, binormal.x, norm.x,\n"
        "                              tang.y, binormal.y, norm.y,\n"
        "                              tang.z, binormal.z, norm.z);\n"
        "    LightDir = toObjectLocal * LightDirection;\n"
        "    TexCoord = VertexTexCoord;\n"
        "    gl_Position = vec4(VertexPosition, 0.0, 1.0);\n"
        "}\n";
    static const char *FS =
        "#version 400\n"
        "in vec3 LightDir;\n"
        "in vec2 TexCoord;\n"
        "uniform sampler2D NormalMapTex;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "void main() {\n"
        "    vec3 normal = 2.0 * texture(NormalMapTex, TexCoord).xyz - 1.0;\n"
        "    FragColor = vec4(vec3(max(dot(normalize(LightDir), normal), 0.0)), 1.0);\n"
        "}\n";
    // tangent-space normals of the 2x2 map, bottom row first
    const glm::vec3 normals[4] = {
        glm::vec3(0.6f, 0.0f, 0.8f), glm::vec3(0.0f, 0.6f, 0.8f),
        glm::vec3(-0.6f, 0.0f, 0.8f), glm::vec3(0.0f, -0.6f, 0.8f),
    };
    const glm::vec3 light(0.48f, 0.36f, 0.8f), normal(0.0f, 0.0f, 1.0f), tangent(0.0f, 1.0f, 0.0f);
    unsigned char texels[16];
    float verts[12 * 11];
    MGLTestTarget t;
    GLuint prog, tex, vao, vbo;
    unsigned char *px;

    prog = buildProgram(VS, FS);
    if (!prog) return;

    for (int i = 0; i < 4; i++)
    {
        for (int c = 0; c < 3; c++)
            texels[i * 4 + c] = (unsigned char)lrintf((normals[i][c] * 0.5f + 0.5f) * 255.0f);
        texels[i * 4 + 3] = 255;
    }

    // left quad has a right-handed frame (w = 1), right quad a mirrored one (w = -1)
    static const float corners[6][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 0, 1 } };
    for (int q = 0; q < 2; q++)
        for (int i = 0; i < 6; i++)
        {
            float *v = verts + (q * 6 + i) * 11;

            v[0] = (float)q - 1.0f + corners[i][0];
            v[1] = corners[i][1] * 2.0f - 1.0f;
            v[2] = normal.x; v[3] = normal.y; v[4] = normal.z;
            v[5] = corners[i][0]; v[6] = corners[i][1];
            v[7] = tangent.x; v[8] = tangent.y; v[9] = tangent.z;
            v[10] = q == 0 ? 1.0f : -1.0f;
        }

    glActiveTexture(GL_TEXTURE0);
    if (!mgl_target_create(&t, 32, 16, GL_RGBA8, 0))
    {
        glDeleteProgram(prog);
        return;
    }
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 11 * sizeof(float), (void *)0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 11 * sizeof(float), (void *)(2 * sizeof(float)));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 11 * sizeof(float), (void *)(5 * sizeof(float)));
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 11 * sizeof(float), (void *)(7 * sizeof(float)));
    for (int i = 0; i < 4; i++)
        glEnableVertexAttribArray((GLuint)i);

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "NormalMapTex"), 0);
    glUniform3fv(glGetUniformLocation(prog, "LightDirection"), 1, glm::value_ptr(light));
    glDrawArrays(GL_TRIANGLES, 0, 12);
    px = mgl_read_rgba8(&t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int q = 0; px && q < 2; q++)
    {
        glm::vec3 b = glm::cross(normal, tangent) * (q == 0 ? 1.0f : -1.0f);
        glm::vec3 lt(glm::dot(light, tangent), glm::dot(light, b), glm::dot(light, normal));

        for (int ty = 0; ty < 2; ty++)
            for (int tx = 0; tx < 2; tx++)
            {
                const unsigned char *n8 = texels + (ty * 2 + tx) * 4;
                glm::vec3 nm(n8[0] / 255.0f * 2.0f - 1.0f, n8[1] / 255.0f * 2.0f - 1.0f,
                             n8[2] / 255.0f * 2.0f - 1.0f);

                expectRGB(px, 32, q * 16 + tx * 8 + 4, ty * 8 + 4,
                          glm::vec3(glm::max(glm::dot(lt, nm), 0.0f)), 3);
            }
    }
    endPixels();
    free(px);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteTextures(1, &tex);
    mgl_target_destroy(&t);
    glDeleteProgram(prog);
}

static int cubeFace(glm::vec3 d)
{
    glm::vec3 a = glm::abs(d);

    if (a.x >= a.y && a.x >= a.z) return d.x > 0 ? 0 : 1;
    if (a.y >= a.z) return d.y > 0 ? 2 : 3;
    return d.z > 0 ? 4 : 5;
}

// Refraction and reflection through a cube map, mixed by a reflection factor
GPU_TEST(shading, refraction_bends_the_cube_map_lookup_by_the_index_ratio)
{
    static const char *FS =
        "#version 400\n"
        "uniform samplerCube CubeMapTex;\n"
        "uniform vec3 Views[4];\n"
        "uniform vec3 Normals[4];\n"
        "uniform float Etas[4];\n"
        "uniform float ReflectionFactor;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "void main() {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec3 n = normalize(Normals[i]);\n"
        "    vec3 v = normalize(Views[i]);\n"
        "    vec4 reflectColor = texture(CubeMapTex, reflect(v, n));\n"
        "    vec4 refractColor = texture(CubeMapTex, refract(v, n, Etas[i]));\n"
        "    FragColor = mix(refractColor, reflectColor, ReflectionFactor);\n"
        "}\n";
    static const GLubyte faceColor[6][4] = {
        { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 },
        { 255, 255, 0, 255 }, { 0, 255, 255, 255 }, { 255, 0, 255, 255 },
    };
    const glm::vec3 views[4] = {
        glm::vec3(0, 0, -1), glm::vec3(2, 0, -1), glm::vec3(2, 0, -1), glm::vec3(0, 0, -1),
    };
    const glm::vec3 normals[4] = {
        glm::vec3(0, 0, 1), glm::vec3(0, 0, 1), glm::vec3(0, 0, 1), glm::vec3(0, 1, 1),
    };
    // eta 1 keeps the ray on +X; eta 0.5 bends the same ray onto -Z
    const float etas[4] = { 0.66f, 1.0f, 0.5f, 0.9f };
    const float factor = 0.25f;
    GLubyte face[2 * 2 * 4];
    GLuint prog, tex;
    unsigned char *px;

    prog = buildProgram(QUAD_VS, FS);
    if (!prog) return;

    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_CUBE_MAP, tex);
    for (int f = 0; f < 6; f++)
    {
        for (int i = 0; i < 4; i++)
            memcpy(face + i * 4, faceColor[f], 4);
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f, 0, GL_RGBA8, 2, 2, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, face);
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "CubeMapTex"), 0);
    glUniform3fv(glGetUniformLocation(prog, "Views"), 4, glm::value_ptr(views[0]));
    glUniform3fv(glGetUniformLocation(prog, "Normals"), 4, glm::value_ptr(normals[0]));
    glUniform1fv(glGetUniformLocation(prog, "Etas"), 4, etas);
    glUniform1f(glGetUniformLocation(prog, "ReflectionFactor"), factor);
    px = drawQuad(prog, 4, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; px && i < 4; i++)
    {
        glm::vec3 n = glm::normalize(normals[i]), v = glm::normalize(views[i]);
        const GLubyte *refl = faceColor[cubeFace(glm::reflect(v, n))];
        const GLubyte *refr = faceColor[cubeFace(glm::refract(v, n, etas[i]))];
        glm::vec3 want = glm::mix(glm::vec3(refr[0], refr[1], refr[2]),
                                  glm::vec3(refl[0], refl[1], refl[2]), factor) / 255.0f;

        expectRGB(px, 4, i, 0, want, 3);
    }
    endPixels();
    free(px);

    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
}

// Projected texture: textureProj divides by q, the border hides what falls
// outside, and nothing is projected behind the projector
GPU_TEST(shading, projected_texture_divides_by_q_and_skips_behind_the_projector)
{
    static const char *VS =
        "#version 400\n"
        "layout(location = 0) in vec2 VertexPosition;\n"
        "uniform mat4 ProjectorMatrix;\n"
        "out vec4 ProjTexCoord;\n"
        "void main() {\n"
        "    ProjTexCoord = ProjectorMatrix * vec4(VertexPosition, 0.0, 1.0);\n"
        "    gl_Position = vec4(VertexPosition, 0.0, 1.0);\n"
        "}\n";
    static const char *FS =
        "#version 400\n"
        "in vec4 ProjTexCoord;\n"
        "uniform sampler2D ProjectorTex;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "void main() {\n"
        "    vec4 projTexColor = vec4(0.0);\n"
        "    if (ProjTexCoord.z > 0.0)\n"
        "        projTexColor = textureProj(ProjectorTex, ProjTexCoord);\n"
        "    FragColor = vec4(projTexColor.rgb, 1.0);\n"
        "}\n";
    // s = 0.6x + 0.5, t = 0.6y + 0.5, z = y, q = 1 + 0.4x
    glm::mat4 m(0.0f);
    unsigned char texels[4 * 4 * 4];
    GLuint prog, tex;
    unsigned char *px;

    m[0][0] = 0.6f; m[0][3] = 0.4f;
    m[1][1] = 0.6f; m[1][2] = 1.0f;
    m[3][0] = 0.5f; m[3][1] = 0.5f; m[3][3] = 1.0f;

    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++)
        {
            unsigned char *c = texels + (j * 4 + i) * 4;

            c[0] = (unsigned char)(40 + 60 * i);
            c[1] = (unsigned char)(40 + 60 * j);
            c[2] = (unsigned char)(250 - 30 * (i + j));
            c[3] = 255;
        }

    prog = buildProgram(VS, FS);
    if (!prog) return;

    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);

    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "ProjectorTex"), 0);
    glUniformMatrix4fv(glGetUniformLocation(prog, "ProjectorMatrix"), 1, GL_FALSE, glm::value_ptr(m));
    px = drawQuad(prog, 32, 32);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    int projected = 0, border = 0;
    for (int y = 0; px && y < 32; y++)
        for (int x = 0; x < 32; x++)
        {
            glm::vec4 p = m * glm::vec4(ndc(x, 32), ndc(y, 32), 0.0f, 1.0f);
            float s = p.x / p.w * 4.0f, t = p.y / p.w * 4.0f;
            glm::vec3 want(0.0f);

            if (p.z > 0.0f)
            {
                // too close to a texel edge to call
                if (fabsf(s - roundf(s)) < 0.05f || fabsf(t - roundf(t)) < 0.05f)
                    continue;
                if (s >= 0.0f && s < 4.0f && t >= 0.0f && t < 4.0f)
                {
                    const unsigned char *c = texels + ((int)t * 4 + (int)s) * 4;

                    want = glm::vec3(c[0], c[1], c[2]) / 255.0f;
                    projected++;
                }
                else
                    border++;
            }
            expectRGB(px, 32, x, y, want, 2);
        }
    CHECK(projected > 50 && border > 20);
    endPixels();
    free(px);

    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
}

/* ---------- image passes ---------- */

static float luma(const float *c)
{
    return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
}

// One program whose passes a subroutine picks: draw the scene to a texture,
// then a Sobel edge pass, and a separable Gaussian blur over two passes
GPU_TEST(shading, subroutine_passes_detect_edges_and_blur_in_two_directions)
{
    static const char *FS =
        "#version 400\n"
        "in vec2 TexCoord;\n"
        "uniform sampler2D Texture0;\n"
        "uniform int Width;\n"
        "uniform int Height;\n"
        "uniform float EdgeThreshold;\n"
        "uniform float PixOffset[5] = float[](0.0, 1.0, 2.0, 3.0, 4.0);\n"
        "uniform float Weight[5];\n"
        "subroutine vec4 RenderPassType();\n"
        "subroutine uniform RenderPassType RenderPass;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "float luma(vec3 c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }\n"
        "subroutine(RenderPassType) vec4 drawScene() {\n"
        "    bool inside = all(greaterThan(TexCoord, vec2(0.25))) && all(lessThan(TexCoord, vec2(0.75)));\n"
        "    return inside ? vec4(1.0, 0.6, 0.2, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);\n"
        "}\n"
        "subroutine(RenderPassType) vec4 detectEdges() {\n"
        "    float dx = 1.0 / float(Width);\n"
        "    float dy = 1.0 / float(Height);\n"
        "    float s00 = luma(texture(Texture0, TexCoord + vec2(-dx, dy)).rgb);\n"
        "    float s10 = luma(texture(Texture0, TexCoord + vec2(-dx, 0.0)).rgb);\n"
        "    float s20 = luma(texture(Texture0, TexCoord + vec2(-dx, -dy)).rgb);\n"
        "    float s01 = luma(texture(Texture0, TexCoord + vec2(0.0, dy)).rgb);\n"
        "    float s21 = luma(texture(Texture0, TexCoord + vec2(0.0, -dy)).rgb);\n"
        "    float s02 = luma(texture(Texture0, TexCoord + vec2(dx, dy)).rgb);\n"
        "    float s12 = luma(texture(Texture0, TexCoord + vec2(dx, 0.0)).rgb);\n"
        "    float s22 = luma(texture(Texture0, TexCoord + vec2(dx, -dy)).rgb);\n"
        "    float sx = s00 + 2.0 * s10 + s20 - (s02 + 2.0 * s12 + s22);\n"
        "    float sy = s00 + 2.0 * s01 + s02 - (s20 + 2.0 * s21 + s22);\n"
        "    float g = sx * sx + sy * sy;\n"
        "    return g > EdgeThreshold ? vec4(1.0) : vec4(0.0, 0.0, 0.0, 1.0);\n"
        "}\n"
        "subroutine(RenderPassType) vec4 blurVertical() {\n"
        "    float dy = 1.0 / float(Height);\n"
        "    vec4 sum = texture(Texture0, TexCoord) * Weight[0];\n"
        "    for (int i = 1; i < 5; i++) {\n"
        "        sum += texture(Texture0, TexCoord + vec2(0.0, PixOffset[i]) * dy) * Weight[i];\n"
        "        sum += texture(Texture0, TexCoord - vec2(0.0, PixOffset[i]) * dy) * Weight[i];\n"
        "    }\n"
        "    return sum;\n"
        "}\n"
        "subroutine(RenderPassType) vec4 blurHorizontal() {\n"
        "    float dx = 1.0 / float(Width);\n"
        "    vec4 sum = texture(Texture0, TexCoord) * Weight[0];\n"
        "    for (int i = 1; i < 5; i++) {\n"
        "        sum += texture(Texture0, TexCoord + vec2(PixOffset[i], 0.0) * dx) * Weight[i];\n"
        "        sum += texture(Texture0, TexCoord - vec2(PixOffset[i], 0.0) * dx) * Weight[i];\n"
        "    }\n"
        "    return sum;\n"
        "}\n"
        "void main() { FragColor = RenderPass(); }\n";
    enum { N = 32 };
    static const char *passNames[4] = { "drawScene", "detectEdges", "blurVertical", "blurHorizontal" };
    const float threshold = 0.1f;
    float weights[5], total = 0.0f;
    GLuint passes[4];
    MGLTestTarget scene, half, out;
    GLuint prog, vao, vbo;
    unsigned char *edges = NULL, *blurred = NULL;

    // sigma squared 4, normalised so the 9 taps sum to one
    for (int i = 0; i < 5; i++)
    {
        weights[i] = expf(-(float)(i * i) / 8.0f);
        total += i == 0 ? weights[i] : 2.0f * weights[i];
    }
    for (int i = 0; i < 5; i++)
        weights[i] /= total;

    prog = buildProgram(QUAD_VS, FS);
    if (!prog) return;
    for (int i = 0; i < 4; i++)
    {
        passes[i] = glGetSubroutineIndex(prog, GL_FRAGMENT_SHADER, passNames[i]);
        CHECK_MSG(passes[i] != GL_INVALID_INDEX, "no subroutine %s", passNames[i]);
    }
    glActiveTexture(GL_TEXTURE0);
    if (mgl_test_failures || !mgl_target_create(&scene, N, N, GL_RGBA8, 0) ||
        !mgl_target_create(&half, N, N, GL_RGBA8, 0) || !mgl_target_create(&out, N, N, GL_RGBA8, 0))
    {
        glDeleteProgram(prog);
        return;
    }
    glBindTexture(GL_TEXTURE_2D, scene.color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, half.color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "Texture0"), 0);
    glUniform1i(glGetUniformLocation(prog, "Width"), N);
    glUniform1i(glGetUniformLocation(prog, "Height"), N);
    glUniform1f(glGetUniformLocation(prog, "EdgeThreshold"), threshold);
    glUniform1fv(glGetUniformLocation(prog, "Weight"), 5, weights);

    // scene, then edges of it
    mgl_target_bind(&scene);
    glUniformSubroutinesuiv(GL_FRAGMENT_SHADER, 1, &passes[0]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    mgl_target_bind(&out);
    glBindTexture(GL_TEXTURE_2D, scene.color);
    glUniformSubroutinesuiv(GL_FRAGMENT_SHADER, 1, &passes[1]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    edges = mgl_read_rgba8(&out);

    // vertical blur into a second texture, horizontal blur of that
    mgl_target_bind(&half);
    glUniformSubroutinesuiv(GL_FRAGMENT_SHADER, 1, &passes[2]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    mgl_target_bind(&out);
    glBindTexture(GL_TEXTURE_2D, half.color);
    glUniformSubroutinesuiv(GL_FRAGMENT_SHADER, 1, &passes[3]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    blurred = mgl_read_rgba8(&out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    static float img[N][N][3], mid[N][N][3];
    const float square[3] = { 1.0f, 0.6f, 0.2f };
    auto at = [](int i) { return i < 0 ? 0 : (i >= N ? N - 1 : i); };

    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
            for (int c = 0; c < 3; c++)
                img[y][x][c] = (x >= 8 && x < 24 && y >= 8 && y < 24) ? square[c] : 0.0f;

    int edgeCount = 0;
    for (int y = 0; edges && y < N; y++)
        for (int x = 0; x < N; x++)
        {
            auto l = [&](int dx, int dy) { return luma(img[at(y + dy)][at(x + dx)]); };
            float sx = l(-1, 1) + 2.0f * l(-1, 0) + l(-1, -1) - (l(1, 1) + 2.0f * l(1, 0) + l(1, -1));
            float sy = l(-1, 1) + 2.0f * l(0, 1) + l(1, 1) - (l(-1, -1) + 2.0f * l(0, -1) + l(1, -1));
            bool edge = sx * sx + sy * sy > threshold;

            edgeCount += edge;
            expectRGB(edges, N, x, y, glm::vec3(edge ? 1.0f : 0.0f), 1);
        }
    CHECK(edgeCount > 0);
    endPixels();

    // the vertical pass lands in an 8-bit texture, so round it like one
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
            for (int c = 0; c < 3; c++)
            {
                float s = img[y][x][c] * weights[0];

                for (int i = 1; i < 5; i++)
                    s += (img[at(y + i)][x][c] + img[at(y - i)][x][c]) * weights[i];
                mid[y][x][c] = (float)toByte(s) / 255.0f;
            }
    for (int y = 0; blurred && y < N; y++)
        for (int x = 0; x < N; x++)
        {
            glm::vec3 want;

            for (int c = 0; c < 3; c++)
            {
                float s = mid[y][x][c] * weights[0];

                for (int i = 1; i < 5; i++)
                    s += (mid[y][at(x + i)][c] + mid[y][at(x - i)][c]) * weights[i];
                want[c] = s;
            }
            expectRGB(blurred, N, x, y, want, 2);
        }
    endPixels();
    free(edges);
    free(blurred);

    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&scene);
    mgl_target_destroy(&half);
    mgl_target_destroy(&out);
    glDeleteProgram(prog);
}

// Centroid inputs stay inside the primitive's range on partly covered MSAA pixels
REAL_GPU_TEST(shading, centroid_input_stays_in_range_on_partly_covered_pixels)
{
    static const char *VS =
        "#version 400\n"
        "layout(location = 0) in vec2 VertexPosition;\n"
        "layout(location = 1) in vec2 VertexTexCoord;\n"
        "centroid out vec2 TexCoord;\n"
        "void main() {\n"
        "    TexCoord = VertexTexCoord;\n"
        "    gl_Position = vec4(VertexPosition, 0.0, 1.0);\n"
        "}\n";
    static const char *FS =
        "#version 400\n"
        "centroid in vec2 TexCoord;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "void main() {\n"
        "    vec3 color = vec3(0.0, 0.0, 1.0);\n"
        "    if (TexCoord.s > 1.001)\n"
        "        color = vec3(1.0, 1.0, 0.0);\n"
        "    FragColor = vec4(color, 1.0);\n"
        "}\n";
    // s is 1 along the slanted edge A-B and falls to 0 at C
    static const float verts[3][4] = {
        { -1.0f, -0.9f, 1.0f, 0.0f },
        { 1.0f, 0.7f, 1.0f, 0.0f },
        { -1.0f, 3.0f, 0.0f, 0.0f },
    };
    MGLTestTarget t;
    GLuint prog, msFbo, msRb, vao, vbo;
    GLint samples = 0;
    unsigned char *px;

    prog = buildProgram(VS, FS);
    if (!prog) return;
    glActiveTexture(GL_TEXTURE0);
    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        glDeleteProgram(prog);
        return;
    }

    glGenRenderbuffers(1, &msRb);
    glBindRenderbuffer(GL_RENDERBUFFER, msRb);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, 16, 16);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_SAMPLES, &samples);
    CHECK_MSG(samples >= 4, "renderbuffer has %d samples", samples);
    glGenFramebuffers(1, &msFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, msFbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msRb);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void *)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void *)(2 * sizeof(float)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);

    glViewport(0, 0, 16, 16);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_MULTISAMPLE);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, msFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, t.fbo);
    glBlitFramebuffer(0, 0, 16, 16, 0, 0, 16, 16, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    px = mgl_read_rgba8(&t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    int partial = 0, full = 0;
    for (int i = 0; px && i < 16 * 16; i++)
    {
        const unsigned char *c = px + i * 4;

        if (c[0] != 0 && badPixels++ < 4)
            CHECK_MSG(0, "pixel %d,%d got s > 1 (%u,%u,%u)", i % 16, i / 16, c[0], c[1], c[2]);
        partial += c[2] > 20 && c[2] < 235;
        full += c[2] >= 254;
    }
    endPixels();
    CHECK_MSG(partial > 4 && full > 20, "%d partly and %d fully covered pixels", partial, full);
    free(px);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &msFbo);
    glDeleteRenderbuffers(1, &msRb);
    mgl_target_destroy(&t);
    glDeleteProgram(prog);
}

/* ---------- geometry shaders ---------- */

static float edgeDistance(glm::vec2 p, glm::vec2 a, glm::vec2 b)
{
    glm::vec2 e = b - a, d = p - a;

    return fabsf(e.x * d.y - e.y * d.x) / glm::length(e);
}

// Wireframe over a shaded triangle: the geometry shader gives each vertex its
// window-space altitude and noperspective interpolation turns it into the
// distance to each edge, though the vertices have different w
GPU_TEST(shading, wireframe_edge_distances_interpolate_without_perspective)
{
    static const char *VS =
        "#version 400\n"
        "layout(location = 0) in vec4 VertexPosition;\n"
        "void main() { gl_Position = VertexPosition; }\n";
    static const char *GS =
        "#version 400\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 3) out;\n"
        "noperspective out vec3 GEdgeDistance;\n"
        "uniform mat4 ViewportMatrix;\n"
        "void main() {\n"
        "    vec3 p0 = vec3(ViewportMatrix * (gl_in[0].gl_Position / gl_in[0].gl_Position.w));\n"
        "    vec3 p1 = vec3(ViewportMatrix * (gl_in[1].gl_Position / gl_in[1].gl_Position.w));\n"
        "    vec3 p2 = vec3(ViewportMatrix * (gl_in[2].gl_Position / gl_in[2].gl_Position.w));\n"
        "    float a = length(p1 - p2);\n"
        "    float b = length(p2 - p0);\n"
        "    float c = length(p1 - p0);\n"
        "    float alpha = acos((b * b + c * c - a * a) / (2.0 * b * c));\n"
        "    float beta = acos((a * a + c * c - b * b) / (2.0 * a * c));\n"
        "    float ha = abs(c * sin(beta));\n"
        "    float hb = abs(c * sin(alpha));\n"
        "    float hc = abs(b * sin(alpha));\n"
        "    GEdgeDistance = vec3(ha, 0, 0);\n"
        "    gl_Position = gl_in[0].gl_Position;\n"
        "    EmitVertex();\n"
        "    GEdgeDistance = vec3(0, hb, 0);\n"
        "    gl_Position = gl_in[1].gl_Position;\n"
        "    EmitVertex();\n"
        "    GEdgeDistance = vec3(0, 0, hc);\n"
        "    gl_Position = gl_in[2].gl_Position;\n"
        "    EmitVertex();\n"
        "    EndPrimitive();\n"
        "}\n";
    static const char *FS =
        "#version 400\n"
        "noperspective in vec3 GEdgeDistance;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "void main() {\n"
        "    float d = min(min(GEdgeDistance.x, GEdgeDistance.y), GEdgeDistance.z);\n"
        "    FragColor = vec4(d / 16.0, 0.0, 0.0, 1.0);\n"
        "}\n";
    enum { N = 32 };
    const glm::vec2 ndcVerts[3] = { glm::vec2(-0.9f, -0.9f), glm::vec2(0.9f, -0.8f), glm::vec2(-0.6f, 0.9f) };
    const float ws[3] = { 1.0f, 3.0f, 2.0f };
    float clip[3][4];
    glm::vec2 win[3];
    glm::mat4 viewport = glm::translate(glm::mat4(1.0f), glm::vec3(N / 2.0f, N / 2.0f, 0.0f)) *
                         glm::scale(glm::mat4(1.0f), glm::vec3(N / 2.0f, N / 2.0f, 1.0f));
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    unsigned char *px;

    for (int i = 0; i < 3; i++)
    {
        clip[i][0] = ndcVerts[i].x * ws[i];
        clip[i][1] = ndcVerts[i].y * ws[i];
        clip[i][2] = 0.0f;
        clip[i][3] = ws[i];
        win[i] = (ndcVerts[i] + 1.0f) * (N / 2.0f);
    }

    prog = linkStages(VS, NULL, NULL, GS, FS, NULL, 0);
    if (!prog) return;
    glActiveTexture(GL_TEXTURE0);
    if (!mgl_target_create(&t, N, N, GL_RGBA8, 0))
    {
        glDeleteProgram(prog);
        return;
    }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof clip, clip, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glEnableVertexAttribArray(0);

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glUniformMatrix4fv(glGetUniformLocation(prog, "ViewportMatrix"), 1, GL_FALSE, glm::value_ptr(viewport));
    glDrawArrays(GL_TRIANGLES, 0, 3);
    px = mgl_read_rgba8(&t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    int probed = 0;
    for (int y = 0; px && y < N; y++)
        for (int x = 0; x < N; x++)
        {
            glm::vec2 p((float)x + 0.5f, (float)y + 0.5f);
            float da = edgeDistance(p, win[1], win[2]);
            float db = edgeDistance(p, win[2], win[0]);
            float dc = edgeDistance(p, win[0], win[1]);
            // inside when the signed areas agree with the triangle's winding
            glm::vec2 e0 = win[1] - win[0], e1 = win[2] - win[0];
            float area = e0.x * e1.y - e0.y * e1.x;
            auto side = [&](glm::vec2 a, glm::vec2 b) {
                glm::vec2 e = b - a, d = p - a;
                return (e.x * d.y - e.y * d.x) * area > 0.0f;
            };
            float d = fminf(fminf(da, db), dc);

            if (!side(win[0], win[1]) || !side(win[1], win[2]) || !side(win[2], win[0]) || d < 0.75f)
                continue;
            probed++;
            expectRGB(px, N, x, y, glm::vec3(d / 16.0f, 0.0f, 0.0f), 3);
        }
    CHECK(probed > 100);
    endPixels();
    free(px);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    mgl_target_destroy(&t);
    glDeleteProgram(prog);
}

// Silhouette edges: a front-facing triangle grows an edge quad only along the
// edge whose neighbour, read through triangle adjacency, faces away
GPU_TEST(shading, silhouette_quad_grows_only_where_the_adjacent_triangle_faces_away)
{
    static const char *VS =
        "#version 400\n"
        "layout(location = 0) in vec2 VertexPosition;\n"
        "void main() { gl_Position = vec4(VertexPosition, 0.0, 1.0); }\n";
    static const char *GS =
        "#version 400\n"
        "layout(triangles_adjacency) in;\n"
        "layout(triangle_strip, max_vertices = 15) out;\n"
        "flat out int GIsEdge;\n"
        "uniform float EdgeWidth;\n"
        "uniform float PctExtend;\n"
        "bool isFrontFacing(vec3 a, vec3 b, vec3 c) {\n"
        "    return ((a.x * b.y - b.x * a.y) + (b.x * c.y - c.x * b.y) + (c.x * a.y - a.x * c.y)) > 0;\n"
        "}\n"
        "void emitEdgeQuad(vec3 e0, vec3 e1) {\n"
        "    vec2 ext = PctExtend * (e1.xy - e0.xy);\n"
        "    vec2 v = normalize(e1.xy - e0.xy);\n"
        "    vec2 n = vec2(-v.y, v.x) * EdgeWidth;\n"
        "    GIsEdge = 1;\n"
        "    gl_Position = vec4(e0.xy - ext, e0.z, 1.0); EmitVertex();\n"
        "    gl_Position = vec4(e0.xy - n - ext, e0.z, 1.0); EmitVertex();\n"
        "    gl_Position = vec4(e1.xy + ext, e1.z, 1.0); EmitVertex();\n"
        "    gl_Position = vec4(e1.xy - n + ext, e1.z, 1.0); EmitVertex();\n"
        "    EndPrimitive();\n"
        "}\n"
        "void main() {\n"
        "    vec3 p0 = gl_in[0].gl_Position.xyz / gl_in[0].gl_Position.w;\n"
        "    vec3 p1 = gl_in[1].gl_Position.xyz / gl_in[1].gl_Position.w;\n"
        "    vec3 p2 = gl_in[2].gl_Position.xyz / gl_in[2].gl_Position.w;\n"
        "    vec3 p3 = gl_in[3].gl_Position.xyz / gl_in[3].gl_Position.w;\n"
        "    vec3 p4 = gl_in[4].gl_Position.xyz / gl_in[4].gl_Position.w;\n"
        "    vec3 p5 = gl_in[5].gl_Position.xyz / gl_in[5].gl_Position.w;\n"
        "    if (isFrontFacing(p0, p2, p4)) {\n"
        "        if (!isFrontFacing(p0, p1, p2)) emitEdgeQuad(p0, p2);\n"
        "        if (!isFrontFacing(p2, p3, p4)) emitEdgeQuad(p2, p4);\n"
        "        if (!isFrontFacing(p4, p5, p0)) emitEdgeQuad(p4, p0);\n"
        "    }\n"
        "    GIsEdge = 0;\n"
        "    gl_Position = gl_in[0].gl_Position; EmitVertex();\n"
        "    gl_Position = gl_in[2].gl_Position; EmitVertex();\n"
        "    gl_Position = gl_in[4].gl_Position; EmitVertex();\n"
        "    EndPrimitive();\n"
        "}\n";
    static const char *FS =
        "#version 400\n"
        "flat in int GIsEdge;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "void main() {\n"
        "    FragColor = GIsEdge == 1 ? vec4(1.0, 0.0, 0.0, 1.0) : vec4(0.0, 1.0, 0.0, 1.0);\n"
        "}\n";
    // triangle 0-2-4; vertex 1 folds the neighbour over the bottom edge so it
    // faces away, vertices 3 and 5 make front-facing neighbours
    static const float verts[6][2] = {
        { -0.6f, -0.6f }, { 0.0f, -0.2f }, { 0.6f, -0.6f },
        { 0.8f, 0.4f }, { 0.0f, 0.6f }, { -0.8f, 0.4f },
    };
    static const GLuint indices[6] = { 0, 1, 2, 3, 4, 5 };
    enum { N = 32 };
    MGLTestTarget t;
    GLuint prog, vao, vbo, ebo;
    unsigned char *px;

    prog = linkStages(VS, NULL, NULL, GS, FS, NULL, 0);
    if (!prog) return;
    glActiveTexture(GL_TEXTURE0);
    if (!mgl_target_create(&t, N, N, GL_RGBA8, 0))
    {
        glDeleteProgram(prog);
        return;
    }

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glEnableVertexAttribArray(0);
    glGenBuffers(1, &ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof indices, indices, GL_STATIC_DRAW);

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glUniform1f(glGetUniformLocation(prog, "EdgeWidth"), 0.1f);
    glUniform1f(glGetUniformLocation(prog, "PctExtend"), 0.0f);
    glDrawElements(GL_TRIANGLES_ADJACENCY, 6, GL_UNSIGNED_INT, (void *)0);
    px = mgl_read_rgba8(&t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    if (px)
    {
        const glm::vec3 red(1, 0, 0), green(0, 1, 0), black(0);

        // the band y in [-0.7, -0.6] under the bottom edge is pixel row 5
        for (int x = 12; x < 20; x++)
            expectRGB(px, N, x, 5, red, 1);
        expectRGB(px, N, 16, 8, green, 1);
        expectRGB(px, N, 16, 16, green, 1);
        expectRGB(px, N, 16, 3, black, 1);
        // just outside the left and right edges: no quads there
        expectRGB(px, N, 24, 16, black, 1);
        expectRGB(px, N, 7, 16, black, 1);
        expectRGB(px, N, 16, 27, black, 1);
    }
    endPixels();
    free(px);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ebo);
    mgl_target_destroy(&t);
    glDeleteProgram(prog);
}

/* ---------- tessellation ---------- */

// The control shader sets each patch's level from its eye-space depth;
// the recorded isoline vertices show how many segments each patch got
REAL_GPU_TEST(shading, tessellation_level_follows_each_patch_depth)
{
    static const char *VS =
        "#version 400\n"
        "layout(location = 0) in vec3 VertexPosition;\n"
        "void main() { gl_Position = vec4(VertexPosition, 1.0); }\n";
    static const char *TCS =
        "#version 400\n"
        "layout(vertices = 4) out;\n"
        "uniform int MinTessLevel;\n"
        "uniform int MaxTessLevel;\n"
        "uniform float MaxDepth;\n"
        "uniform float MinDepth;\n"
        "uniform mat4 ModelViewMatrix;\n"
        "void main() {\n"
        "    vec4 p = ModelViewMatrix * gl_in[gl_InvocationID].gl_Position;\n"
        "    float depth = clamp((abs(p.z) - MinDepth) / (MaxDepth - MinDepth), 0.0, 1.0);\n"
        "    float tessLevel = mix(float(MaxTessLevel), float(MinTessLevel), depth);\n"
        "    gl_TessLevelOuter[0] = 1.0;\n"
        "    gl_TessLevelOuter[1] = tessLevel;\n"
        "    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
        "}\n";
    static const char *TES =
        "#version 400\n"
        "layout(isolines) in;\n"
        "out vec2 Rec;\n"
        "void main() {\n"
        "    float u = gl_TessCoord.x;\n"
        "    Rec = vec2(float(gl_PrimitiveID), u);\n"
        "    gl_Position = mix(gl_in[0].gl_Position, gl_in[3].gl_Position, u);\n"
        "}\n";
    static const char *const varyings[1] = { "Rec" };
    // the patches sit 1 unit further out than their z, through the model-view translation
    static const float verts[8][3] = {
        { -1, 0, -1 }, { -0.5f, 0, -1 }, { 0.5f, 0, -1 }, { 1, 0, -1 },
        { -1, 0, -7 }, { -0.5f, 0, -7 }, { 0.5f, 0, -7 }, { 1, 0, -7 },
    };
    const int minLevel = 2, maxLevel = 10;
    const float minDepth = 2.0f, maxDepth = 10.0f;
    glm::mat4 modelView = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -1.0f));
    enum { CAP = 64 };
    float out[CAP * 2];
    GLuint prog, vao, vbo, xfb;

    prog = linkStages(VS, TCS, TES, NULL, NULL, varyings, 1);
    if (!prog) return;

    for (int i = 0; i < CAP * 2; i++)
        out[i] = -1.0f;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, (void *)0);
    glEnableVertexAttribArray(0);
    glGenBuffers(1, &xfb);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, xfb);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, sizeof out, out, GL_STATIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, xfb);

    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "MinTessLevel"), minLevel);
    glUniform1i(glGetUniformLocation(prog, "MaxTessLevel"), maxLevel);
    glUniform1f(glGetUniformLocation(prog, "MinDepth"), minDepth);
    glUniform1f(glGetUniformLocation(prog, "MaxDepth"), maxDepth);
    glUniformMatrix4fv(glGetUniformLocation(prog, "ModelViewMatrix"), 1, GL_FALSE, glm::value_ptr(modelView));
    glPatchParameteri(GL_PATCH_VERTICES, 4);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_LINES);
    glDrawArrays(GL_PATCHES, 0, 8);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, sizeof out, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // eye depths 2 and 8 give levels 10 and mix(10, 2, 0.75) = 4
    int want[2], lines[2] = { 0, 0 };
    for (int p = 0; p < 2; p++)
    {
        glm::vec4 e = modelView * glm::vec4(verts[p * 4][0], verts[p * 4][1], verts[p * 4][2], 1.0f);
        float depth = glm::clamp((fabsf(e.z) - minDepth) / (maxDepth - minDepth), 0.0f, 1.0f);

        want[p] = (int)lrintf(glm::mix((float)maxLevel, (float)minLevel, depth));
    }
    int total = want[0] + want[1], bad = 0;
    for (int l = 0; l < total; l++)
    {
        const float *a = out + l * 4, *b = a + 2;
        int patch = (int)lrintf(a[0]);

        if (patch < 0 || patch > 1 || b[0] != a[0])
        {
            if (bad++ < 4)
                CHECK_MSG(0, "line %d has patch ids %g and %g", l, a[0], b[0]);
            continue;
        }
        float n = (float)want[patch];
        float ka = a[1] * n, kb = b[1] * n;

        if (fabsf(ka - roundf(ka)) > 1e-3f || fabsf(kb - roundf(kb)) > 1e-3f || fabsf(fabsf(kb - ka) - 1.0f) > 1e-3f)
            if (bad++ < 4)
                CHECK_MSG(0, "line %d of patch %d runs u %g to %g, want steps of 1/%d", l, patch, a[1], b[1], want[patch]);
        lines[patch]++;
    }
    CHECK_EQ_INT(bad, 0);
    CHECK_EQ_INT(lines[0], want[0]);
    CHECK_EQ_INT(lines[1], want[1]);
    CHECK_MSG(out[total * 4] == -1.0f, "more than %d lines were recorded", total);

    glUseProgram(0);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glDeleteBuffers(1, &xfb);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

/* ---------- shadows ---------- */

// Percentage-closer filtering: four textureProjOffset comparisons at the
// diagonal neighbours, averaged
GPU_TEST(shading, pcf_averages_four_offset_shadow_comparisons)
{
    static const char *VS =
        "#version 400\n"
        "layout(location = 0) in vec2 VertexPosition;\n"
        "out vec4 ShadowCoord;\n"
        "void main() {\n"
        "    ShadowCoord = vec4((VertexPosition * 0.5 + 0.5) * 2.0, 1.0, 2.0);\n"
        "    gl_Position = vec4(VertexPosition, 0.0, 1.0);\n"
        "}\n";
    static const char *FS =
        "#version 400\n"
        "uniform sampler2DShadow ShadowMap;\n"
        "in vec4 ShadowCoord;\n"
        "layout(location = 0) out vec4 FragColor;\n"
        "void main() {\n"
        "    float sum = 0.0;\n"
        "    sum += textureProjOffset(ShadowMap, ShadowCoord, ivec2(-1, -1));\n"
        "    sum += textureProjOffset(ShadowMap, ShadowCoord, ivec2(-1, 1));\n"
        "    sum += textureProjOffset(ShadowMap, ShadowCoord, ivec2(1, 1));\n"
        "    sum += textureProjOffset(ShadowMap, ShadowCoord, ivec2(1, -1));\n"
        "    FragColor = vec4(vec3(sum * 0.25), 1.0);\n"
        "}\n";
    enum { N = 16 };
    // occluder at depth 0.25 over x < 8, y >= 4; the receiver compares at 0.5
    static float depth[N][N];
    GLuint prog, tex;
    unsigned char *px;

    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
            depth[y][x] = (x < 8 && y >= 4) ? 0.25f : 1.0f;

    prog = buildProgram(VS, FS);
    if (!prog) return;

    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, N, N, 0, GL_DEPTH_COMPONENT, GL_FLOAT, depth);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);

    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "ShadowMap"), 0);
    px = drawQuad(prog, N, N);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    static const int offs[4][2] = { { -1, -1 }, { -1, 1 }, { 1, 1 }, { 1, -1 } };
    int partial = 0;
    for (int y = 0; px && y < N; y++)
        for (int x = 0; x < N; x++)
        {
            float sum = 0.0f;

            for (int i = 0; i < 4; i++)
            {
                int sx = glm::clamp(x + offs[i][0], 0, N - 1), sy = glm::clamp(y + offs[i][1], 0, N - 1);

                sum += 0.5f <= depth[sy][sx] ? 1.0f : 0.0f;
            }
            partial += sum > 0.0f && sum < 4.0f;
            expectRGB(px, N, x, y, glm::vec3(sum * 0.25f), 1);
        }
    CHECK(partial > 10);
    endPixels();
    free(px);

    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
}
