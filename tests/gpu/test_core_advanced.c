/*
 * test_core_advanced.c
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
 * Core GL 4.5 techniques end to end: compute shaders feeding draws, compressed
 * and gathered textures, queries, debug output and per-pixel shading effects.
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#include "mgl_test.h"
#include "harness.h"

static const char *QUAD_VS =
    "#version 450 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "out vec2 p;\n"
    "void main() { p = pos; gl_Position = vec4(pos, 0.0, 1.0); }\n";

static GLuint buildProgram(const char *vs, const char *fs)
{
    char log[2048] = { 0 };
    GLuint prog = mgl_build_program(vs, fs, log, sizeof log);

    CHECK_MSG(prog != 0, "program did not link: %s", log);

    return prog;
}

static GLuint buildCompute(const char *cs)
{
    char log[2048] = { 0 };
    GLuint prog = mgl_build_compute_program(cs, log, sizeof log);

    CHECK_MSG(prog != 0, "compute program did not link: %s", log);

    return prog;
}

// centre of pixel i of n, in NDC
static float ndc(int i, int n)
{
    return ((float)i + 0.5f) / (float)n * 2.0f - 1.0f;
}

static int toByte(float f)
{
    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;

    return (int)lrintf(f * 255.0f);
}

static void normalize3(float v[3])
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

    v[0] /= l; v[1] /= l; v[2] /= l;
}

static float dot3(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Draws prog over a w x h RGBA8 target and returns its pixels (caller frees).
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

/* ---------- compute ---------- */

// Prefix sum with shared memory and barrier()
REAL_GPU_TEST(core_advanced, shared_memory_prefix_sum_is_exact)
{
    static const char *CS =
        "#version 450 core\n"
        "layout(local_size_x = 1024) in;\n"
        "layout(binding = 0) coherent buffer block1 { float input_data[]; };\n"
        "layout(binding = 1) coherent buffer block2 { float output_data[]; };\n"
        "shared float shared_data[gl_WorkGroupSize.x * 2];\n"
        "void main(void) {\n"
        "    uint id = gl_LocalInvocationID.x;\n"
        "    uint rd_id;\n"
        "    uint wr_id;\n"
        "    uint mask;\n"
        "    const uint steps = uint(log2(gl_WorkGroupSize.x)) + 1;\n"
        "    uint step = 0;\n"
        "    shared_data[id * 2] = input_data[id * 2];\n"
        "    shared_data[id * 2 + 1] = input_data[id * 2 + 1];\n"
        "    barrier();\n"
        "    memoryBarrierShared();\n"
        "    for (step = 0; step < steps; step++) {\n"
        "        mask = (1 << step) - 1;\n"
        "        rd_id = ((id >> step) << (step + 1)) + mask;\n"
        "        wr_id = rd_id + 1 + (id & mask);\n"
        "        shared_data[wr_id] += shared_data[rd_id];\n"
        "        barrier();\n"
        "        memoryBarrierShared();\n"
        "    }\n"
        "    output_data[id * 2] = shared_data[id * 2];\n"
        "    output_data[id * 2 + 1] = shared_data[id * 2 + 1];\n"
        "}\n";
    enum { N = 2048 };
    static float in[N], out[N];
    GLuint prog, buf[2];
    float sum = 0.0f;
    int bad = 0, first = -1;

    prog = buildCompute(CS);
    if (!prog) return;

    for (int i = 0; i < N; i++)
        in[i] = (float)((i * 7) % 11);
    memset(out, 0, sizeof out);

    glCreateBuffers(2, buf);
    glNamedBufferData(buf[0], sizeof in, in, GL_STATIC_DRAW);
    glNamedBufferData(buf[1], sizeof out, out, GL_DYNAMIC_COPY);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf[0]);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, buf[1]);

    glUseProgram(prog);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetNamedBufferSubData(buf[1], 0, sizeof out, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // inclusive sums; every value is a small integer, so exact in float
    for (int i = 0; i < N; i++)
    {
        sum += in[i];
        if (out[i] != sum && bad++ == 0)
            first = i;
    }
    CHECK_MSG(bad == 0, "%d wrong sums, first at %d: got %g, want %g", bad, first,
              first >= 0 ? out[first] : 0.0, first >= 0 ? (double)sum : 0.0);

    glUseProgram(0);
    glDeleteBuffers(2, buf);
    glDeleteProgram(prog);
}

// 2D prefix sum (summed-area table): the row pass writes transposed, run twice
REAL_GPU_TEST(core_advanced, two_transposing_passes_build_a_summed_area_table)
{
    static const char *CS =
        "#version 450 core\n"
        "layout(local_size_x = 16) in;\n"
        "shared float shared_data[gl_WorkGroupSize.x * 2];\n"
        "layout(binding = 0, r32f) readonly uniform image2D input_image;\n"
        "layout(binding = 1, r32f) writeonly uniform image2D output_image;\n"
        "void main(void) {\n"
        "    uint id = gl_LocalInvocationID.x;\n"
        "    uint rd_id;\n"
        "    uint wr_id;\n"
        "    uint mask;\n"
        "    ivec2 P = ivec2(id * 2, gl_WorkGroupID.x);\n"
        "    const uint steps = uint(log2(gl_WorkGroupSize.x)) + 1;\n"
        "    uint step = 0;\n"
        "    shared_data[id * 2] = imageLoad(input_image, P).r;\n"
        "    shared_data[id * 2 + 1] = imageLoad(input_image, P + ivec2(1, 0)).r;\n"
        "    barrier();\n"
        "    memoryBarrierShared();\n"
        "    for (step = 0; step < steps; step++) {\n"
        "        mask = (1 << step) - 1;\n"
        "        rd_id = ((id >> step) << (step + 1)) + mask;\n"
        "        wr_id = rd_id + 1 + (id & mask);\n"
        "        shared_data[wr_id] += shared_data[rd_id];\n"
        "        barrier();\n"
        "        memoryBarrierShared();\n"
        "    }\n"
        "    imageStore(output_image, P.yx, vec4(shared_data[id * 2]));\n"
        "    imageStore(output_image, P.yx + ivec2(0, 1), vec4(shared_data[id * 2 + 1]));\n"
        "}\n";
    enum { S = 32 };
    static float in[S * S], got[S * S];
    GLuint prog, tex[3];
    int bad = 0, fx = -1, fy = -1;
    float fwant = 0.0f;

    prog = buildCompute(CS);
    if (!prog) return;

    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++)
            in[y * S + x] = (float)((x + 2 * y) % 4);

    glCreateTextures(GL_TEXTURE_2D, 3, tex);
    for (int i = 0; i < 3; i++)
        glTextureStorage2D(tex[i], 1, GL_R32F, S, S);
    glTextureSubImage2D(tex[0], 0, 0, 0, S, S, GL_RED, GL_FLOAT, in);

    glUseProgram(prog);
    glBindImageTexture(0, tex[0], 0, GL_FALSE, 0, GL_READ_ONLY, GL_R32F);
    glBindImageTexture(1, tex[1], 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R32F);
    glDispatchCompute(S, 1, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glBindImageTexture(0, tex[1], 0, GL_FALSE, 0, GL_READ_ONLY, GL_R32F);
    glBindImageTexture(1, tex[2], 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R32F);
    glDispatchCompute(S, 1, 1);
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);

    memset(got, 0, sizeof got);
    glGetTextureImage(tex[2], 0, GL_RED, GL_FLOAT, sizeof got, got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // got(x, y) = sum of in over [0..x] x [0..y]
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++)
        {
            float want = 0.0f;

            for (int j = 0; j <= y; j++)
                for (int i = 0; i <= x; i++)
                    want += in[j * S + i];

            if (got[y * S + x] != want && bad++ == 0)
            {
                fx = x; fy = y; fwant = want;
            }
        }
    CHECK_MSG(bad == 0, "%d wrong table entries, first at (%d,%d): got %g, want %g", bad, fx, fy,
              bad ? got[fy * S + fx] : 0.0, (double)fwant);

    glUseProgram(0);
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R32F);
    glBindImageTexture(1, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R32F);
    glDeleteTextures(3, tex);
    glDeleteProgram(prog);
}

// Flocking: a compute shader ping-pongs two SSBOs that are then instanced vertex attributes
REAL_GPU_TEST(core_advanced, compute_written_buffer_feeds_instanced_attributes)
{
    static const char *CS =
        "#version 450 core\n"
        "layout(local_size_x = 4) in;\n"
        "uniform float rule2_weight = 0.125;\n"
        "uniform float rule4_weight = 0.25;\n"
        "uniform float timestep = 0.5;\n"
        "struct flock_member { vec3 position; vec3 velocity; };\n"
        "layout(std430, binding = 0) buffer members_in { flock_member member[]; } input_data;\n"
        "layout(std430, binding = 1) buffer members_out { flock_member member[]; } output_data;\n"
        "shared flock_member shared_member[gl_WorkGroupSize.x];\n"
        "void main(void) {\n"
        "    uint i, j;\n"
        "    int global_id = int(gl_GlobalInvocationID.x);\n"
        "    int local_id = int(gl_LocalInvocationID.x);\n"
        "    flock_member me = input_data.member[global_id];\n"
        "    flock_member new_me;\n"
        "    vec3 acceleration = vec3(0.0);\n"
        "    vec3 flock_center = vec3(0.0);\n"
        "    for (i = 0; i < gl_NumWorkGroups.x; i++) {\n"
        "        flock_member them = input_data.member[i * gl_WorkGroupSize.x + local_id];\n"
        "        shared_member[local_id] = them;\n"
        "        memoryBarrierShared();\n"
        "        barrier();\n"
        "        for (j = 0; j < gl_WorkGroupSize.x; j++) {\n"
        "            them = shared_member[j];\n"
        "            flock_center += them.position;\n"
        "            if (i * gl_WorkGroupSize.x + j != global_id)\n"
        "                acceleration += (them.velocity - me.velocity) * rule2_weight;\n"
        "        }\n"
        "        barrier();\n"
        "    }\n"
        "    flock_center /= float(gl_NumWorkGroups.x * gl_WorkGroupSize.x);\n"
        "    acceleration += (flock_center - me.position) * rule4_weight;\n"
        "    new_me.position = me.position + me.velocity * timestep;\n"
        "    new_me.velocity = me.velocity + acceleration * timestep;\n"
        "    output_data.member[global_id] = new_me;\n"
        "}\n";
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 corner;\n"
        "layout(location = 2) in vec3 bird_position;\n"
        "layout(location = 3) in vec3 bird_velocity;\n"
        "out VS_OUT { flat vec4 color; } vs_out;\n"
        "void main(void) {\n"
        "    gl_Position = vec4(bird_position.xy + corner * 0.09375, 0.0, 1.0);\n"
        "    vs_out.color = vec4(float(gl_InstanceID + 1) * 28.0 / 255.0, 0.5 + bird_velocity.x, 0.0, 1.0);\n"
        "}\n";
    static const char *FS =
        "#version 450 core\n"
        "in VS_OUT { flat vec4 color; } fs_in;\n"
        "layout(location = 0) out vec4 color;\n"
        "void main(void) { color = fs_in.color; }\n";
    // std430 layout of flock_member: vec3, pad, vec3, pad
    typedef struct { float p[3], pad0, v[3], pad1; } Member;
    static const float startP[8][2] = {
        { -0.75f, -0.5f }, { -0.25f, -0.75f }, { 0.25f, -0.5f }, { 0.75f, -0.75f },
        { -0.75f, 0.5f }, { -0.25f, 0.75f }, { 0.25f, 0.5f }, { 0.75f, 0.75f },
    };
    static const float startV[8][2] = {
        { 0.125f, 0.0625f }, { 0.0f, 0.125f }, { -0.0625f, 0.0f }, { -0.125f, 0.0625f },
        { 0.0625f, -0.125f }, { 0.0f, -0.0625f }, { 0.125f, 0.0f }, { -0.0625f, -0.125f },
    };
    static const float corners[8] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    Member want[8], got[8];
    MGLTestTarget t;
    GLuint cprog, rprog, buf[2], vbo, vao;
    unsigned char *px;

    cprog = buildCompute(CS);
    rprog = buildProgram(VS, FS);
    if (!cprog || !rprog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0))
    {
        glDeleteProgram(cprog);
        glDeleteProgram(rprog);
        return;
    }

    memset(want, 0, sizeof want);
    for (int i = 0; i < 8; i++)
    {
        want[i].p[0] = startP[i][0]; want[i].p[1] = startP[i][1];
        want[i].v[0] = startV[i][0]; want[i].v[1] = startV[i][1];
    }

    glCreateBuffers(2, buf);
    glNamedBufferStorage(buf[0], sizeof want, want, 0);
    glNamedBufferStorage(buf[1], sizeof want, NULL, 0);

    // same rules on the CPU; every value is a short binary fraction, so exact
    for (int it = 0; it < 2; it++)
    {
        Member next[8];
        float c[3] = { 0, 0, 0 };

        memset(next, 0, sizeof next);
        for (int i = 0; i < 8; i++)
            for (int k = 0; k < 3; k++)
                c[k] += want[i].p[k];
        for (int i = 0; i < 8; i++)
            for (int k = 0; k < 3; k++)
            {
                float acc = 0.0f;

                for (int j = 0; j < 8; j++)
                    if (j != i)
                        acc += (want[j].v[k] - want[i].v[k]) * 0.125f;
                acc += (c[k] / 8.0f - want[i].p[k]) * 0.25f;
                next[i].p[k] = want[i].p[k] + want[i].v[k] * 0.5f;
                next[i].v[k] = want[i].v[k] + acc * 0.5f;
            }
        memcpy(want, next, sizeof want);
    }

    glUseProgram(cprog);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf[0]);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, buf[1]);
    glDispatchCompute(2, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf[1]);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, buf[0]);
    glDispatchCompute(2, 1, 1);
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    glCreateBuffers(1, &vbo);
    glNamedBufferStorage(vbo, sizeof corners, corners, 0);
    glCreateVertexArrays(1, &vao);
    glVertexArrayVertexBuffer(vao, 0, vbo, 0, 2 * sizeof(float));
    glVertexArrayAttribFormat(vao, 0, 2, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(vao, 0, 0);
    glEnableVertexArrayAttrib(vao, 0);
    glVertexArrayVertexBuffer(vao, 1, buf[0], 0, sizeof(Member));
    glVertexArrayBindingDivisor(vao, 1, 1);
    glVertexArrayAttribFormat(vao, 2, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribFormat(vao, 3, 3, GL_FLOAT, GL_FALSE, 16);
    glVertexArrayAttribBinding(vao, 2, 1);
    glVertexArrayAttribBinding(vao, 3, 1);
    glEnableVertexArrayAttrib(vao, 2);
    glEnableVertexArrayAttrib(vao, 3);

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(rprog);
    glBindVertexArray(vao);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 8);
    px = mgl_read_rgba8(&t);

    memset(got, 0, sizeof got);
    glGetNamedBufferSubData(buf[0], 0, sizeof got, got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 8; i++)
        for (int k = 0; k < 3; k++)
            CHECK_MSG(got[i].p[k] == want[i].p[k] && got[i].v[k] == want[i].v[k],
                      "member %d axis %d: position %g velocity %g, want %g %g",
                      i, k, got[i].p[k], got[i].v[k], want[i].p[k], want[i].v[k]);

    for (int i = 0; i < 8 && px; i++)
    {
        int x = (int)floorf((want[i].p[0] + 1.0f) * 16.0f);
        int y = (int)floorf((want[i].p[1] + 1.0f) * 16.0f);
        int r = (i + 1) * 28, g = toByte(0.5f + want[i].v[0]);
        unsigned char c[4];

        mgl_pixel_at(px, &t, x, y, c);
        CHECK_MSG(abs(c[0] - r) <= 2 && abs(c[1] - g) <= 2 && c[2] == 0,
                  "bird %d at pixel (%d,%d): read %u,%u,%u, want %d,%d,0", i, x, y, c[0], c[1], c[2], r, g);
    }
    free(px);

    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(2, buf);
    glDeleteProgram(cprog);
    glDeleteProgram(rprog);
    mgl_target_destroy(&t);
}

// Compute culling: kept draws are packed with an atomic counter that becomes the draw count
GPU_TEST(core_advanced, compute_culled_commands_draw_through_a_gpu_count)
{
    static const char *CS =
        "#version 450 core\n"
        "layout(local_size_x = 8) in;\n"
        "struct CandidateDraw { vec3 sphereCenter; float sphereRadius;\n"
        "                       uint firstVertex; uint vertexCount; uint pad0; uint pad1; };\n"
        "layout(binding = 0, std430) buffer CandidateDraws { CandidateDraw draw[]; };\n"
        "struct DrawArraysIndirectCommand { uint vertexCount; uint instanceCount;\n"
        "                                   uint firstVertex; uint baseInstance; };\n"
        "layout(binding = 1, std430) writeonly buffer OutputDraws { DrawArraysIndirectCommand command[]; };\n"
        "layout(binding = 0, offset = 0) uniform atomic_uint commandCounter;\n"
        "uniform mat4 view_proj_matrix = mat4(1.0);\n"
        "void main(void) {\n"
        "    const CandidateDraw thisDraw = draw[gl_GlobalInvocationID.x];\n"
        "    vec4 position = view_proj_matrix * vec4(thisDraw.sphereCenter, 1.0);\n"
        "    if ((abs(position.x) - thisDraw.sphereRadius) < (position.w * 1.0) &&\n"
        "        (abs(position.y) - thisDraw.sphereRadius) < (position.w * 1.0)) {\n"
        "        uint outDrawIndex = atomicCounterIncrement(commandCounter);\n"
        "        command[outDrawIndex].vertexCount = thisDraw.vertexCount;\n"
        "        command[outDrawIndex].instanceCount = 1;\n"
        "        command[outDrawIndex].firstVertex = thisDraw.firstVertex;\n"
        "        command[outDrawIndex].baseInstance = uint(gl_GlobalInvocationID.x);\n"
        "    }\n"
        "}\n";
    static const char *VS =
        "#version 450 core\n"
        "#extension GL_ARB_shader_draw_parameters : require\n"
        "layout(location = 0) in vec2 corner;\n"
        "struct CandidateDraw { vec3 sphereCenter; float sphereRadius;\n"
        "                       uint firstVertex; uint vertexCount; uint pad0; uint pad1; };\n"
        "layout(binding = 0, std430) readonly buffer CandidateDraws { CandidateDraw draw[]; };\n"
        "flat out vec4 col;\n"
        "void main(void) {\n"
        "    int id = gl_BaseInstanceARB;\n"
        "    gl_Position = vec4(draw[id].sphereCenter.xy + corner * 0.125, 0.0, 1.0);\n"
        "    col = vec4(float(id + 1) * 0.125, 1.0 - float(id) * 0.125, 0.5, 1.0);\n"
        "}\n";
    static const char *FS =
        "#version 450 core\n"
        "flat in vec4 col;\n"
        "out vec4 o;\n"
        "void main(void) { o = col; }\n";
    typedef struct { float c[3], r; GLuint first, count, pad0, pad1; } Candidate;
    // 0-3 inside; 4 and 5 are culled by their small radius but their quads
    // would still reach the right and bottom edges; 6 and 7 are far outside
    static const Candidate cand[8] = {
        { { -0.75f, 0.5f, 0 }, 0.1f, 0, 6, 0, 0 }, { { -0.25f, 0.5f, 0 }, 0.1f, 0, 6, 0, 0 },
        { { 0.25f, 0.5f, 0 }, 0.1f, 0, 6, 0, 0 },  { { 0.75f, 0.5f, 0 }, 0.1f, 0, 6, 0, 0 },
        { { 1.05f, 0.0f, 0 }, 0.02f, 0, 6, 0, 0 }, { { 0.0f, -1.05f, 0 }, 0.02f, 0, 6, 0, 0 },
        { { -1.5f, 0.0f, 0 }, 0.1f, 0, 6, 0, 0 },  { { 0.0f, 1.5f, 0 }, 0.1f, 0, 6, 0, 0 },
    };
    static const float quad[12] = { -1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1 };
    GLuint cmds[8 * 4], counter = 0, seen = 0;
    MGLTestTarget t;
    GLuint cprog, dprog, cbuf, obuf, abuf, vbo, vao;
    unsigned char *px;

    cprog = buildCompute(CS);
    dprog = buildProgram(VS, FS);
    if (!cprog || !dprog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0))
    {
        glDeleteProgram(cprog);
        glDeleteProgram(dprog);
        return;
    }

    glCreateBuffers(1, &cbuf);
    glNamedBufferStorage(cbuf, sizeof cand, cand, 0);
    glCreateBuffers(1, &obuf);
    glNamedBufferStorage(obuf, sizeof cmds, NULL, GL_DYNAMIC_STORAGE_BIT);
    glCreateBuffers(1, &abuf);
    glNamedBufferStorage(abuf, 16, NULL, GL_DYNAMIC_STORAGE_BIT);

    glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 0, abuf);
    glClearBufferSubData(GL_ATOMIC_COUNTER_BUFFER, GL_R32UI, 0, sizeof(GLuint),
                         GL_RED_INTEGER, GL_UNSIGNED_INT, NULL);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, cbuf);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, obuf);
    glUseProgram(cprog);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_COMMAND_BARRIER_BIT);

    glCreateBuffers(1, &vbo);
    glNamedBufferStorage(vbo, sizeof quad, quad, 0);
    glCreateVertexArrays(1, &vao);
    glVertexArrayVertexBuffer(vao, 0, vbo, 0, 2 * sizeof(float));
    glVertexArrayAttribFormat(vao, 0, 2, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(vao, 0, 0);
    glEnableVertexArrayAttrib(vao, 0);

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindVertexArray(vao);
    glUseProgram(dprog);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, obuf);
    glBindBuffer(GL_PARAMETER_BUFFER, abuf);
    glMultiDrawArraysIndirectCount(GL_TRIANGLES, 0, 0, 8, 0);
    px = mgl_read_rgba8(&t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetNamedBufferSubData(abuf, 0, sizeof counter, &counter);
    glGetNamedBufferSubData(obuf, 0, sizeof cmds, cmds);
    CHECK_EQ_UINT(counter, 4);

    for (GLuint i = 0; i < counter && i < 8; i++)
    {
        GLuint b = cmds[i * 4 + 3];

        CHECK_MSG(cmds[i * 4] == 6 && cmds[i * 4 + 1] == 1 && cmds[i * 4 + 2] == 0 && b < 4,
                  "command %u is {%u, %u, %u, %u}", i, cmds[i * 4], cmds[i * 4 + 1], cmds[i * 4 + 2], b);
        if (b < 32)
            seen |= 1u << b;
    }
    CHECK_EQ_UINT(seen, 0xF);

    for (int i = 0; i < 4 && px; i++)
    {
        unsigned char c[4];
        int x = (int)floorf((cand[i].c[0] + 1.0f) * 16.0f), y = (int)floorf((cand[i].c[1] + 1.0f) * 16.0f);

        mgl_pixel_at(px, &t, x, y, c);
        CHECK_MSG(abs(c[0] - toByte((i + 1) * 0.125f)) <= 2 && abs(c[1] - toByte(1.0f - i * 0.125f)) <= 2,
                  "kept draw %d at (%d,%d) read %u,%u,%u", i, x, y, c[0], c[1], c[2]);
    }
    if (px)
    {
        unsigned char right[4], bottom[4];

        mgl_pixel_at(px, &t, 31, 16, right);
        mgl_pixel_at(px, &t, 16, 0, bottom);
        CHECK_MSG(right[3] == 0 && bottom[3] == 0, "culled draws were drawn: right %u, bottom %u",
                  right[3], bottom[3]);
    }
    free(px);

    glUseProgram(0);
    glBindVertexArray(0);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindBuffer(GL_PARAMETER_BUFFER, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &cbuf);
    glDeleteBuffers(1, &obuf);
    glDeleteBuffers(1, &abuf);
    glDeleteProgram(cprog);
    glDeleteProgram(dprog);
    mgl_target_destroy(&t);
}

/* ---------- textures ---------- */

// Packs one RGTC1 block: two endpoints, then 3-bit codes for texels 0..15.
static void packRGTC(GLubyte red0, GLubyte red1, const GLuint entries[16], GLubyte out[8])
{
    GLuint t0 = 0, t1 = 0, x, y;

    for (int i = 0; i < 8; i++)
    {
        t0 += entries[i] << (3 * i);
        t1 += entries[i + 8] << (3 * i);
    }
    x = red0 + (red1 << 8) + (t0 << 16);
    y = (t0 >> 16) + (t1 << 8);
    for (int i = 0; i < 4; i++)
    {
        out[i] = (GLubyte)(x >> (8 * i));
        out[4 + i] = (GLubyte)(y >> (8 * i));
    }
}

// RGTC1 decode from the spec, as a fraction of 255
static float rgtcValue(int red0, int red1, GLuint code)
{
    if (code == 0) return red0 / 255.0f;
    if (code == 1) return red1 / 255.0f;
    if (red0 > red1)
        return (float)((8 - (int)code) * red0 + ((int)code - 1) * red1) / 7.0f / 255.0f;
    if (code == 6) return 0.0f;
    if (code == 7) return 1.0f;

    return (float)((6 - (int)code) * red0 + ((int)code - 1) * red1) / 5.0f / 255.0f;
}

// Hand-packed RGTC1 blocks decode per the spec; a 4x4 block read with four textureGatherOffset calls
GPU_TEST(core_advanced, rgtc_blocks_decode_and_gather_in_block_order)
{
    static const char *CS =
        "#version 450 core\n"
        "layout(local_size_x = 2) in;\n"
        "layout(binding = 0) uniform sampler2D input_image;\n"
        "layout(std430, binding = 0) buffer Out { float gathered[32]; float fetched[32]; };\n"
        "void fetchTexels(uvec2 blockCoord, out float texels[16]) {\n"
        "    vec2 texSize = textureSize(input_image, 0);\n"
        "    vec2 tl = (vec2(blockCoord * 4) + vec2(1.0)) / texSize;\n"
        "    vec4 tx0 = textureGatherOffset(input_image, tl, ivec2(0, 0));\n"
        "    vec4 tx1 = textureGatherOffset(input_image, tl, ivec2(2, 0));\n"
        "    vec4 tx2 = textureGatherOffset(input_image, tl, ivec2(0, 2));\n"
        "    vec4 tx3 = textureGatherOffset(input_image, tl, ivec2(2, 2));\n"
        "    texels[0] = tx0.w; texels[1] = tx0.z; texels[2] = tx1.w; texels[3] = tx1.z;\n"
        "    texels[4] = tx0.x; texels[5] = tx0.y; texels[6] = tx1.x; texels[7] = tx1.y;\n"
        "    texels[8] = tx2.w; texels[9] = tx2.z; texels[10] = tx3.w; texels[11] = tx3.z;\n"
        "    texels[12] = tx2.x; texels[13] = tx2.y; texels[14] = tx3.x; texels[15] = tx3.y;\n"
        "}\n"
        "void main(void) {\n"
        "    float texels[16];\n"
        "    uint b = gl_GlobalInvocationID.x;\n"
        "    fetchTexels(uvec2(b, 0), texels);\n"
        "    for (int i = 0; i < 16; i++) {\n"
        "        gathered[b * 16 + i] = texels[i];\n"
        "        fetched[b * 16 + i] = texelFetch(input_image, ivec2(b * 4 + i % 4, i / 4), 0).r;\n"
        "    }\n"
        "}\n";
    // block 0: red0 > red1, eight levels; block 1: red0 <= red1, six levels plus 0 and 1
    static const int ends[2][2] = { { 200, 60 }, { 40, 220 } };
    GLuint entries[2][16];
    GLubyte blocks[16];
    float out[64];
    GLuint prog, tex, buf;

    prog = buildCompute(CS);
    if (!prog) return;

    for (int i = 0; i < 16; i++)
    {
        entries[0][i] = (GLuint)(i % 8);
        entries[1][i] = (GLuint)((i * 3 + 1) % 8);
    }
    packRGTC(200, 60, entries[0], blocks);
    packRGTC(40, 220, entries[1], blocks + 8);

    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_COMPRESSED_RED_RGTC1, 8, 4);
    glCompressedTextureSubImage2D(tex, 0, 0, 0, 8, 4, GL_COMPRESSED_RED_RGTC1, sizeof blocks, blocks);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTextureUnit(0, tex);

    memset(out, 0, sizeof out);
    glCreateBuffers(1, &buf);
    glNamedBufferStorage(buf, sizeof out, out, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf);

    glUseProgram(prog);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetNamedBufferSubData(buf, 0, sizeof out, out);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // the GPU decoder rounds the blend weights (9/64 for 1/7)
    for (int b = 0; b < 2; b++)
        for (int i = 0; i < 16; i++)
        {
            float want = rgtcValue(ends[b][0], ends[b][1], entries[b][i]);

            CHECK_MSG(fabsf(out[32 + b * 16 + i] - want) <= 2.0f / 255.0f,
                      "block %d texel %d fetched %g, want %g (code %u)", b, i,
                      out[32 + b * 16 + i], want, entries[b][i]);
            CHECK_MSG(fabsf(out[b * 16 + i] - want) <= 2.0f / 255.0f,
                      "block %d texel %d gathered %g, want %g (code %u)", b, i,
                      out[b * 16 + i], want, entries[b][i]);
        }

    glUseProgram(0);
    glBindTextureUnit(0, 0);
    glDeleteBuffers(1, &buf);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
}

// Bitmap font: an R8UI character grid picks layers of a glyph array, origin at the top left
GPU_TEST(core_advanced, character_grid_selects_glyph_layers)
{
    static const char *VS =
        "#version 450 core\n"
        "void main(void) {\n"
        "    const vec4 vertices[] = vec4[](vec4(-1.0, -1.0, 0.5, 1.0), vec4(1.0, -1.0, 0.5, 1.0),\n"
        "                                   vec4(-1.0, 1.0, 0.5, 1.0), vec4(1.0, 1.0, 0.5, 1.0));\n"
        "    gl_Position = vertices[gl_VertexID];\n"
        "}\n";
    static const char *FS =
        "#version 450 core\n"
        "layout(origin_upper_left) in vec4 gl_FragCoord;\n"
        "layout(location = 0) out vec4 o_color;\n"
        "layout(binding = 0) uniform usampler2D text_buffer;\n"
        "layout(binding = 1) uniform usampler2DArray font_texture;\n"
        "void main(void) {\n"
        "    ivec2 frag_coord = ivec2(gl_FragCoord.xy);\n"
        "    ivec2 char_size = textureSize(font_texture, 0).xy;\n"
        "    ivec2 char_location = frag_coord / char_size;\n"
        "    ivec2 texel_coord = frag_coord % char_size;\n"
        "    uint character = texelFetch(text_buffer, char_location, 0).x;\n"
        "    o_color = vec4(texelFetch(font_texture, ivec3(texel_coord, character), 0).xxxx) / 255.0;\n"
        "}\n";
    enum { CW = 4, CH = 4, COLS = 4, ROWS = 2, LAYERS = 4, W = COLS * CW, H = ROWS * CH };
    static const GLubyte text[ROWS * COLS] = { 3, 0, 2, 1,  1, 2, 3, 0 };
    GLubyte font[LAYERS * CH * CW];
    MGLTestTarget t;
    GLuint prog, tex[2], vao;
    unsigned char *px;
    int bad = 0;

    prog = buildProgram(VS, FS);
    if (!prog || !mgl_target_create(&t, W, H, GL_RGBA8, 0))
    {
        glDeleteProgram(prog);
        return;
    }

    for (int l = 0; l < LAYERS; l++)
        for (int y = 0; y < CH; y++)
            for (int x = 0; x < CW; x++)
                font[(l * CH + y) * CW + x] = (GLubyte)(l * 60 + x * 12 + y * 3);

    glCreateTextures(GL_TEXTURE_2D, 1, &tex[0]);
    glTextureStorage2D(tex[0], 1, GL_R8UI, COLS, ROWS);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(tex[0], 0, 0, 0, COLS, ROWS, GL_RED_INTEGER, GL_UNSIGNED_BYTE, text);
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &tex[1]);
    glTextureStorage3D(tex[1], 1, GL_R8UI, CW, CH, LAYERS);
    glTextureSubImage3D(tex[1], 0, 0, 0, 0, CW, CH, LAYERS, GL_RED_INTEGER, GL_UNSIGNED_BYTE, font);
    for (int i = 0; i < 2; i++)
    {
        glTextureParameteri(tex[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(tex[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTextureUnit((GLuint)i, tex[i]);
    }

    glCreateVertexArrays(1, &vao);
    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    px = mgl_read_rgba8(&t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int y = 0; y < H && px; y++)
        for (int x = 0; x < W; x++)
        {
            int top = H - 1 - y;
            int ch = text[(top / CH) * COLS + x / CW];
            int want = font[(ch * CH + top % CH) * CW + x % CW];
            unsigned char c[4];

            mgl_pixel_at(px, &t, x, y, c);
            if (abs(c[0] - want) > 1 && bad++ == 0)
                CHECK_MSG(0, "pixel (%d,%d) from the top-left read %u, want %d (char %d)", x, top, c[0], want, ch);
        }
    CHECK_EQ_INT(bad, 0);
    free(px);

    glUseProgram(0);
    glBindVertexArray(0);
    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteTextures(2, tex);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// Cube map: six faces loaded one by one, picked by direction and by reflect()
GPU_TEST(core_advanced, cube_map_faces_follow_direction_and_reflection)
{
    static const char *FS =
        "#version 450 core\n"
        "layout(binding = 0) uniform samplerCube tex_cubemap;\n"
        "uniform vec3 dirs[6];\n"
        "uniform vec3 views[2];\n"
        "uniform vec3 normals[2];\n"
        "out vec4 color;\n"
        "void main(void) {\n"
        "    int i = int(gl_FragCoord.x);\n"
        "    vec3 r = i < 6 ? dirs[i] : reflect(views[i - 6], normalize(normals[i - 6]));\n"
        "    color = texture(tex_cubemap, r);\n"
        "}\n";
    static const GLubyte faceColor[6][4] = {
        { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 },
        { 255, 255, 0, 255 }, { 0, 255, 255, 255 }, { 255, 0, 255, 255 },
    };
    // +X, -X, +Y, -Y, +Z, -Z, each a little off the axis
    static const float dirs[18] = {
        1.0f, 0.3f, -0.2f,  -1.0f, -0.2f, 0.3f,  0.2f, 1.0f, -0.3f,
        -0.3f, -1.0f, 0.2f,  0.3f, -0.2f, 1.0f,  -0.2f, 0.3f, -1.0f,
    };
    // reflect((0.5,-1,0), +Y) = (0.5,1,0): +Y; reflect((0,0,-1), (1,0,1)/sqrt2) = (1,0,0): +X
    static const float views[6] = { 0.5f, -1.0f, 0.0f,  0.0f, 0.0f, -1.0f };
    static const float normals[6] = { 0.0f, 1.0f, 0.0f,  1.0f, 0.0f, 1.0f };
    static const int wantFace[8] = { 0, 1, 2, 3, 4, 5, 2, 0 };
    GLubyte face[2 * 2 * 4];
    GLuint prog, tex;
    unsigned char *px;

    prog = buildProgram(QUAD_VS, FS);
    if (!prog) return;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_CUBE_MAP, tex);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, 1, GL_RGBA8, 2, 2);
    for (int f = 0; f < 6; f++)
    {
        for (int i = 0; i < 4; i++)
            memcpy(face + i * 4, faceColor[f], 4);
        glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, 0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, face);
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glUseProgram(prog);
    glUniform3fv(glGetUniformLocation(prog, "dirs"), 6, dirs);
    glUniform3fv(glGetUniformLocation(prog, "views"), 2, views);
    glUniform3fv(glGetUniformLocation(prog, "normals"), 2, normals);
    px = drawQuad(prog, 8, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int i = 0; i < 8 && px; i++)
    {
        const GLubyte *w = faceColor[wantFace[i]];
        const unsigned char *c = px + i * 4;

        CHECK_MSG(c[0] == w[0] && c[1] == w[1] && c[2] == w[2],
                  "column %d read %u,%u,%u, want face %d", i, c[0], c[1], c[2], wantFace[i]);
    }
    free(px);

    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
}

/* ---------- queries and debug output ---------- */

// Occlusion queries behind a partial occluder; the result becomes available on its own
REAL_GPU_TEST(core_advanced, occlusion_queries_count_only_unoccluded_samples)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "uniform vec4 rect;\n"
        "uniform float z;\n"
        "void main() { gl_Position = vec4(mix(rect.xy, rect.zw, pos * 0.5 + 0.5), z, 1.0); }\n";
    static const char *FS =
        "#version 450 core\n"
        "out vec4 o;\n"
        "void main() { o = vec4(1.0); }\n";
    MGLTestTarget t;
    GLuint prog, vao, vbo, q[3];
    GLuint avail = 0, samples = 0, anyHidden = 7, anyPartial = 0;
    GLint rect, z;
    clock_t start;

    prog = buildProgram(VS, FS);
    if (!prog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 1))
    {
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    glClearColor(0, 0, 0, 0);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    rect = glGetUniformLocation(prog, "rect");
    z = glGetUniformLocation(prog, "z");

    // the occluder covers the left half, in front
    glUniform4f(rect, -1, -1, 0, 1);
    glUniform1f(z, -0.5f);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glGenQueries(3, q);
    glDepthMask(GL_FALSE);
    glUniform1f(z, 0.5f);
    glUniform4f(rect, -1, -1, 1, 1);
    glBeginQuery(GL_SAMPLES_PASSED, q[0]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_SAMPLES_PASSED);

    glUniform4f(rect, -1, -1, 0, 1);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, q[1]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_ANY_SAMPLES_PASSED);

    glUniform4f(rect, -0.5f, -1, 0.5f, 1);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, q[2]);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_ANY_SAMPLES_PASSED);

    glFlush();
    start = clock();
    do
        glGetQueryObjectuiv(q[0], GL_QUERY_RESULT_AVAILABLE, &avail);
    while (!avail && (double)(clock() - start) < 5.0 * CLOCKS_PER_SEC);
    CHECK_MSG(avail == GL_TRUE, "query result never became available");

    glGetQueryObjectuiv(q[0], GL_QUERY_RESULT, &samples);
    glGetQueryObjectuiv(q[1], GL_QUERY_RESULT, &anyHidden);
    glGetQueryObjectuiv(q[2], GL_QUERY_RESULT, &anyPartial);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // only the right half, 16 x 32, is in front of the occluder
    CHECK_EQ_UINT(samples, 16 * 32);
    CHECK_EQ_UINT(anyHidden, GL_FALSE);
    CHECK_EQ_UINT(anyPartial, GL_TRUE);

    glUseProgram(0);
    glDisable(GL_DEPTH_TEST);
    glDeleteQueries(3, q);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// Timer queries around real work, and timestamps on both sides of it
GPU_TEST(core_advanced, timer_queries_measure_work_between_timestamps)
{
    static const char *FS =
        "#version 450 core\n"
        "in vec2 p;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float s = 0.0;\n"
        "    for (int i = 0; i < 64; i++) s += sin(p.x * float(i)) * cos(p.y * float(i));\n"
        "    o = vec4(s * 0.001 + 0.5);\n"
        "}\n";
    MGLTestTarget t;
    GLuint prog, vao, vbo, q[3];
    GLint bitsElapsed = 0, bitsStamp = 0;
    GLuint64 elapsed = 0, t0 = 0, t1 = 0;

    glGetQueryiv(GL_TIME_ELAPSED, GL_QUERY_COUNTER_BITS, &bitsElapsed);
    glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bitsStamp);
    CHECK_MSG(bitsElapsed >= 30 && bitsStamp >= 30, "counter bits: elapsed %d, timestamp %d",
              bitsElapsed, bitsStamp);

    prog = buildProgram(QUAD_VS, FS);
    if (!prog || !mgl_target_create(&t, 64, 64, GL_RGBA8, 0))
    {
        glDeleteProgram(prog);
        return;
    }

    mgl_target_bind(&t);
    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glGenQueries(3, q);

    glQueryCounter(q[0], GL_TIMESTAMP);
    glBeginQuery(GL_TIME_ELAPSED, q[1]);
    for (int i = 0; i < 20; i++)
        glDrawArrays(GL_TRIANGLES, 0, 6);
    glEndQuery(GL_TIME_ELAPSED);
    glQueryCounter(q[2], GL_TIMESTAMP);

    glGetQueryObjectui64v(q[1], GL_QUERY_RESULT, &elapsed);
    glGetQueryObjectui64v(q[0], GL_QUERY_RESULT, &t0);
    glGetQueryObjectui64v(q[2], GL_QUERY_RESULT, &t1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_MSG(elapsed > 0, "20 draws took %llu ns", (unsigned long long)elapsed);
    CHECK_MSG(t1 > t0, "timestamps %llu then %llu", (unsigned long long)t0, (unsigned long long)t1);

    glUseProgram(0);
    glDeleteQueries(3, q);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

typedef struct { int calls; GLenum source, type; int seenBeforeReturn; } DebugLog;

static void APIENTRY recordDebug(GLenum source, GLenum type, GLuint id, GLenum severity,
                                 GLsizei length, const GLchar *message, const void *user)
{
    DebugLog *log = (DebugLog *)user;

    (void)id; (void)severity; (void)length; (void)message;
    if (type != GL_DEBUG_TYPE_ERROR)
        return;
    log->calls++;
    log->source = source;
    log->type = type;
}

// A GL error reaches the debug callback before the failing call returns
GPU_TEST(core_advanced, debug_callback_reports_an_api_error_synchronously)
{
    DebugLog log;

    memset(&log, 0, sizeof log);
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, NULL, GL_TRUE);
    glDebugMessageCallback(recordDebug, &log);

    glBindBuffer(0x1234, 0);
    log.seenBeforeReturn = log.calls;

    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);
    CHECK_MSG(log.seenBeforeReturn >= 1, "the callback was not called before glBindBuffer returned");
    CHECK_EQ_UINT(log.source, GL_DEBUG_SOURCE_API);
    CHECK_EQ_UINT(log.type, GL_DEBUG_TYPE_ERROR);

    glDebugMessageCallback(NULL, NULL);
    glDisable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDisable(GL_DEBUG_OUTPUT);
    mgl_drain_errors();
}

// GL 4.6 20.2: every error raises a debug message, the transform feedback
// binding's included
GPU_TEST(core_advanced, a_transform_feedback_binding_error_reaches_the_debug_callback)
{
    DebugLog log;
    GLuint tf;

    memset(&log, 0, sizeof log);
    glGenTransformFeedbacks(1, &tf);
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, NULL, GL_TRUE);
    glDebugMessageCallback(recordDebug, &log);

    glBindTransformFeedback(0x1234, tf);
    CHECK_EQ_UINT(glGetError(), GL_INVALID_ENUM);
    CHECK_EQ_INT(log.calls, 1);

    glDebugMessageCallback(NULL, NULL);
    glDisable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDisable(GL_DEBUG_OUTPUT);
    glDeleteTransformFeedbacks(1, &tf);
    mgl_drain_errors();
}

/* ---------- shading ---------- */

static const char *LIGHT_VS =
    "#version 450 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "uniform vec3 light_pos = vec3(1.0, 1.0, 2.0);\n"
    "out VS_OUT { vec3 N; vec3 L; vec3 V; } vs_out;\n"
    "void main(void) {\n"
    "    vec3 P = vec3(pos, 0.0);\n"
    "    vs_out.N = vec3(pos * 0.7, 1.0);\n"
    "    vs_out.L = light_pos - P;\n"
    "    vs_out.V = vec3(0.0, 0.0, 3.0) - P;\n"
    "    gl_Position = vec4(pos, 0.0, 1.0);\n"
    "}\n";

// The same N, L, V the vertex shader above gives at the centre of pixel (x, y)
static void lightVectors(int x, int y, int w, int h, float N[3], float L[3], float V[3])
{
    float px = ndc(x, w), py = ndc(y, h);

    N[0] = px * 0.7f; N[1] = py * 0.7f; N[2] = 1.0f;
    L[0] = 1.0f - px; L[1] = 1.0f - py; L[2] = 2.0f;
    V[0] = -px; V[1] = -py; V[2] = 3.0f;
    normalize3(N);
    normalize3(L);
    normalize3(V);
}

// Blinn-Phong per fragment: normalize, max, dot, pow
GPU_TEST(core_advanced, blinn_phong_fragment_shader_matches_the_formula)
{
    static const char *FS =
        "#version 450 core\n"
        "layout(location = 0) out vec4 color;\n"
        "in VS_OUT { vec3 N; vec3 L; vec3 V; } fs_in;\n"
        "uniform vec3 diffuse_albedo = vec3(0.5, 0.2, 0.7);\n"
        "uniform vec3 specular_albedo = vec3(0.7);\n"
        "uniform float specular_power = 128.0;\n"
        "void main(void) {\n"
        "    vec3 N = normalize(fs_in.N);\n"
        "    vec3 L = normalize(fs_in.L);\n"
        "    vec3 V = normalize(fs_in.V);\n"
        "    vec3 H = normalize(L + V);\n"
        "    vec3 diffuse = max(dot(N, L), 0.0) * diffuse_albedo;\n"
        "    vec3 specular = pow(max(dot(N, H), 0.0), specular_power) * specular_albedo;\n"
        "    color = vec4(diffuse + specular, 1.0);\n"
        "}\n";
    static const float albedo[3] = { 0.5f, 0.2f, 0.7f };
    enum { W = 32, H = 32 };
    GLuint prog;
    unsigned char *px;
    int bad = 0;

    prog = buildProgram(LIGHT_VS, FS);
    if (!prog) return;

    px = drawQuad(prog, W, H);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int y = 0; y < H && px; y++)
        for (int x = 0; x < W; x++)
        {
            float N[3], L[3], V[3], Hv[3], diff, spec;
            const unsigned char *c = px + (y * W + x) * 4;

            lightVectors(x, y, W, H, N, L, V);
            Hv[0] = L[0] + V[0]; Hv[1] = L[1] + V[1]; Hv[2] = L[2] + V[2];
            normalize3(Hv);
            diff = fmaxf(dot3(N, L), 0.0f);
            spec = powf(fmaxf(dot3(N, Hv), 0.0f), 128.0f) * 0.7f;

            for (int k = 0; k < 3; k++)
            {
                int want = toByte(diff * albedo[k] + spec);

                if (abs(c[k] - want) > 3 && bad++ == 0)
                    CHECK_MSG(0, "pixel (%d,%d) channel %d read %u, want %d", x, y, k, c[k], want);
            }
        }
    CHECK_EQ_INT(bad, 0);
    free(px);
    glDeleteProgram(prog);
}

// Toon shading: N.L picks a band of a 1D ramp texture
GPU_TEST(core_advanced, toon_shading_picks_ramp_bands_by_lighting)
{
    static const char *FS =
        "#version 450 core\n"
        "layout(binding = 0) uniform sampler1D tex_toon;\n"
        "in VS_OUT { vec3 N; vec3 L; vec3 V; } fs_in;\n"
        "out vec4 color;\n"
        "void main(void) {\n"
        "    vec3 N = normalize(fs_in.N);\n"
        "    vec3 L = normalize(fs_in.L);\n"
        "    float tc = pow(max(0.0, dot(N, L)), 5.0);\n"
        "    color = texture(tex_toon, tc) * (tc * 0.8 + 0.2);\n"
        "}\n";
    static const GLubyte ramp[4][4] = {
        { 68, 0, 0, 255 }, { 136, 0, 0, 255 }, { 204, 0, 0, 255 }, { 255, 0, 0, 255 },
    };
    enum { W = 32, H = 32 };
    GLuint prog, tex;
    unsigned char *px;
    int bad = 0, checked = 0, bands = 0;

    prog = buildProgram(LIGHT_VS, FS);
    if (!prog) return;

    glCreateTextures(GL_TEXTURE_1D, 1, &tex);
    glTextureStorage1D(tex, 1, GL_RGBA8, 4);
    glTextureSubImage1D(tex, 0, 0, 4, GL_RGBA, GL_UNSIGNED_BYTE, ramp);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glBindTextureUnit(0, tex);

    px = drawQuad(prog, W, H);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int y = 0; y < H && px; y++)
        for (int x = 0; x < W; x++)
        {
            float N[3], L[3], V[3], tc, u;
            int band;
            const unsigned char *c = px + (y * W + x) * 4;

            lightVectors(x, y, W, H, N, L, V);
            tc = powf(fmaxf(0.0f, dot3(N, L)), 5.0f);
            u = tc * 4.0f;
            band = (int)floorf(u);
            if (band > 3) band = 3;
            // skip pixels next to a band edge
            if (band < 3 && (u - floorf(u) < 0.02f || u - floorf(u) > 0.98f))
                continue;
            checked++;
            bands |= 1 << band;

            for (int k = 0; k < 4; k++)
            {
                int want = toByte(ramp[band][k] / 255.0f * (tc * 0.8f + 0.2f));

                if (abs(c[k] - want) > 3 && bad++ == 0)
                    CHECK_MSG(0, "pixel (%d,%d) channel %d read %u, want %d (band %d)", x, y, k, c[k], want, band);
            }
        }
    CHECK_EQ_INT(bad, 0);
    CHECK_MSG(checked > W * H / 2 && (bands & (bands - 1)) != 0,
              "only %d pixels checked, bands seen 0x%x", checked, bands);
    free(px);

    glBindTextureUnit(0, 0);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
}

// Shadow map: depth-only FBO, polygon offset, sampler2DShadow read with textureProj
GPU_TEST(core_advanced, shadow_map_lookup_separates_lit_from_shadowed)
{
    static const char *DEPTH_VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "uniform vec4 rect;\n"
        "uniform float z;\n"
        "void main() { gl_Position = vec4(mix(rect.xy, rect.zw, pos * 0.5 + 0.5), z, 1.0); }\n";
    static const char *DEPTH_FS =
        "#version 450 core\n"
        "void main() { }\n";
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "uniform mat4 shadow_matrix;\n"
        "out VS_OUT { vec4 shadow_coord; } vs_out;\n"
        "void main(void) {\n"
        "    vec4 position = vec4(pos, 0.25, 1.0);\n"
        "    gl_Position = position;\n"
        "    vs_out.shadow_coord = shadow_matrix * position;\n"
        "}\n";
    static const char *FS =
        "#version 450 core\n"
        "layout(location = 0) out vec4 color;\n"
        "layout(binding = 0) uniform sampler2DShadow shadow_tex;\n"
        "in VS_OUT { vec4 shadow_coord; } fs_in;\n"
        "void main(void) { color = textureProj(shadow_tex, fs_in.shadow_coord) * vec4(1.0); }\n";
    // scale-bias to [0,1], times 2 so textureProj has a w to divide by
    static const GLfloat shadowMatrix[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        1.0f, 1.0f, 1.0f, 2.0f,
    };
    MGLTestTarget t;
    GLuint dprog, prog, shadowFbo, shadowTex, vao, vbo;
    GLint rect, z;
    unsigned char *px;

    dprog = buildProgram(DEPTH_VS, DEPTH_FS);
    prog = buildProgram(VS, FS);
    if (!dprog || !prog || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0))
    {
        glDeleteProgram(dprog);
        glDeleteProgram(prog);
        return;
    }

    glGenFramebuffers(1, &shadowFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo);
    glGenTextures(1, &shadowTex);
    glBindTexture(GL_TEXTURE_2D, shadowTex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_DEPTH_COMPONENT32F, 32, 32);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowTex, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    // light pass: the receiver (depth 0.625) pushed back by polygon offset,
    // and an occluder over the left half at depth 0.25
    glViewport(0, 0, 32, 32);
    glClearDepth(1.0);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 64.0f);
    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(dprog);
    rect = glGetUniformLocation(dprog, "rect");
    z = glGetUniformLocation(dprog, "z");
    glUniform4f(rect, -1, -1, 1, 1);
    glUniform1f(z, 0.25f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUniform4f(rect, -1, -1, 0, 1);
    glUniform1f(z, -0.5f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_DEPTH_TEST);

    // camera pass from the light's view, the receiver at the same depth
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindTextureUnit(0, shadowTex);
    mgl_target_bind(&t);
    glClearColor(0.5f, 0.5f, 0.5f, 0.5f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glUniformMatrix4fv(glGetUniformLocation(prog, "shadow_matrix"), 1, GL_FALSE, shadowMatrix);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    px = mgl_read_rgba8(&t);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    if (px)
    {
        unsigned char shadowed[4], lit[4];

        mgl_pixel_at(px, &t, 8, 16, shadowed);
        mgl_pixel_at(px, &t, 24, 16, lit);
        CHECK_MSG(shadowed[0] == 0 && shadowed[3] == 0, "shadowed pixel read %u,%u", shadowed[0], shadowed[3]);
        CHECK_MSG(lit[0] == 255 && lit[3] == 255, "lit pixel read %u,%u (no polygon offset?)", lit[0], lit[3]);
    }
    free(px);

    glUseProgram(0);
    glBindTextureUnit(0, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteFramebuffers(1, &shadowFbo);
    glDeleteTextures(1, &shadowTex);
    glDeleteProgram(dprog);
    glDeleteProgram(prog);
    mgl_target_destroy(&t);
}

// G-buffer: packHalf2x16 into RGBA32UI, then unpacked from a usampler2D with texelFetch
GPU_TEST(core_advanced, gbuffer_packs_halves_and_unpacks_them_exactly)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "out VS_OUT { vec3 ws_coords; vec3 normal; flat uint material_id; } vs_out;\n"
        "void main(void) {\n"
        "    vs_out.ws_coords = vec3(1.5, -2.0, 3.0);\n"
        "    vs_out.normal = vec3(0.5, -1.0, 2.0);\n"
        "    vs_out.material_id = 7u;\n"
        "    gl_Position = vec4(pos, 0.0, 1.0);\n"
        "}\n";
    static const char *FS =
        "#version 450 core\n"
        "layout(location = 0) out uvec4 color0;\n"
        "layout(location = 1) out vec4 color1;\n"
        "in VS_OUT { vec3 ws_coords; vec3 normal; flat uint material_id; } fs_in;\n"
        "uniform vec3 color = vec3(0.25, 0.5, 0.75);\n"
        "void main(void) {\n"
        "    uvec4 outvec0 = uvec4(0);\n"
        "    vec4 outvec1 = vec4(0);\n"
        "    outvec0.x = packHalf2x16(color.xy);\n"
        "    outvec0.y = packHalf2x16(vec2(color.z, fs_in.normal.x));\n"
        "    outvec0.z = packHalf2x16(fs_in.normal.yz);\n"
        "    outvec0.w = fs_in.material_id;\n"
        "    outvec1.xyz = fs_in.ws_coords;\n"
        "    outvec1.w = 60.0;\n"
        "    color0 = outvec0;\n"
        "    color1 = outvec1;\n"
        "}\n";
    static const char *RESOLVE_FS =
        "#version 450 core\n"
        "layout(binding = 0) uniform usampler2D gbuf_tex0;\n"
        "layout(binding = 1) uniform sampler2D gbuf_tex1;\n"
        "layout(location = 0) out vec4 out_color;\n"
        "layout(location = 1) out vec4 out_normal;\n"
        "struct fragment_info_t { vec3 color; vec3 normal; float specular_power; vec3 ws_coord; uint material_id; };\n"
        "void unpackGBuffer(ivec2 coord, out fragment_info_t fragment) {\n"
        "    uvec4 data0 = texelFetch(gbuf_tex0, ivec2(coord), 0);\n"
        "    vec4 data1 = texelFetch(gbuf_tex1, ivec2(coord), 0);\n"
        "    vec2 temp;\n"
        "    temp = unpackHalf2x16(data0.y);\n"
        "    fragment.color = vec3(unpackHalf2x16(data0.x), temp.x);\n"
        "    fragment.normal = normalize(vec3(temp.y, unpackHalf2x16(data0.z)));\n"
        "    fragment.material_id = data0.w;\n"
        "    fragment.ws_coord = data1.xyz;\n"
        "    fragment.specular_power = data1.w;\n"
        "}\n"
        "void main(void) {\n"
        "    fragment_info_t f;\n"
        "    unpackGBuffer(ivec2(gl_FragCoord.xy), f);\n"
        "    out_color = vec4(f.color, float(f.material_id));\n"
        "    out_normal = vec4(f.normal, f.specular_power + f.ws_coord.x + f.ws_coord.y + f.ws_coord.z);\n"
        "}\n";
    static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    // half floats: 0.25 0x3400, 0.5 0x3800, 0.75 0x3A00, -1 0xBC00, 2 0x4000
    static const GLuint wantPacked[4] = { 0x38003400u, 0x38003A00u, 0x4000BC00u, 7u };
    const float nl = sqrtf(0.25f + 1.0f + 4.0f);
    GLuint gprog, rprog, fbo[2], gtex[3], otex[2], vao, vbo;
    GLuint packed[4] = { 0 };
    GLfloat ws[4] = { 0 }, col[4] = { 0 }, nrm[4] = { 0 };

    gprog = buildProgram(VS, FS);
    rprog = buildProgram(QUAD_VS, RESOLVE_FS);
    if (!gprog || !rprog)
    {
        glDeleteProgram(gprog);
        glDeleteProgram(rprog);
        return;
    }

    glCreateTextures(GL_TEXTURE_2D, 3, gtex);
    glTextureStorage2D(gtex[0], 1, GL_RGBA32UI, 8, 8);
    glTextureStorage2D(gtex[1], 1, GL_RGBA32F, 8, 8);
    glTextureStorage2D(gtex[2], 1, GL_DEPTH_COMPONENT32F, 8, 8);
    glCreateTextures(GL_TEXTURE_2D, 2, otex);
    for (int i = 0; i < 2; i++)
    {
        glTextureParameteri(gtex[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(gtex[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTextureStorage2D(otex[i], 1, GL_RGBA32F, 8, 8);
    }

    glGenFramebuffers(2, fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, gtex[0], 0);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, gtex[1], 0);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, gtex[2], 0);
    glDrawBuffers(2, bufs);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    glViewport(0, 0, 8, 8);
    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(gprog);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(3, 4, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, packed);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    glReadPixels(3, 4, 1, 1, GL_RGBA, GL_FLOAT, ws);
    for (int i = 0; i < 4; i++)
        CHECK_MSG(packed[i] == wantPacked[i], "packed word %d is 0x%08x, want 0x%08x", i, packed[i], wantPacked[i]);
    CHECK_MSG(ws[0] == 1.5f && ws[1] == -2.0f && ws[2] == 3.0f && ws[3] == 60.0f,
              "float attachment holds %g %g %g %g", ws[0], ws[1], ws[2], ws[3]);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo[1]);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, otex[0], 0);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, otex[1], 0);
    glDrawBuffers(2, bufs);
    glBindTextureUnit(0, gtex[0]);
    glBindTextureUnit(1, gtex[1]);
    glUseProgram(rprog);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(3, 4, 1, 1, GL_RGBA, GL_FLOAT, col);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    glReadPixels(3, 4, 1, 1, GL_RGBA, GL_FLOAT, nrm);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_MSG(col[0] == 0.25f && col[1] == 0.5f && col[2] == 0.75f && col[3] == 7.0f,
              "unpacked colour %g %g %g, material %g", col[0], col[1], col[2], col[3]);
    CHECK_MSG(fabsf(nrm[0] - 0.5f / nl) < 1e-5f && fabsf(nrm[1] + 1.0f / nl) < 1e-5f &&
              fabsf(nrm[2] - 2.0f / nl) < 1e-5f && nrm[3] == 62.5f,
              "unpacked normal %g %g %g, power + position %g", nrm[0], nrm[1], nrm[2], nrm[3]);

    glUseProgram(0);
    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(2, fbo);
    glDeleteTextures(3, gtex);
    glDeleteTextures(2, otex);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(gprog);
    glDeleteProgram(rprog);
}

static int juliaFloat(float zx, float zy, float cx, float cy, int maxIt)
{
    int it = 0;

    while (it < maxIt && zx * zx + zy * zy < 4.0f)
    {
        float nx = zx * zx - zy * zy;
        float ny = 2.0f * zx * zy;

        zx = nx + cx;
        zy = ny + cy;
        it++;
    }

    return it;
}

static int juliaDouble(double zx, double zy, double cx, double cy, int maxIt)
{
    int it = 0;

    while (it < maxIt && zx * zx + zy * zy < 4.0)
    {
        double nx = zx * zx - zy * zy;
        double ny = 2.0 * zx * zy;

        zx = nx + cx;
        zy = ny + cy;
        it++;
    }

    return it;
}

// Julia set: a loop that ends early, coloured from a 1D gradient texture
GPU_TEST(core_advanced, julia_iterations_pick_gradient_colours)
{
    static const char *FS =
        "#version 450 core\n"
        "in vec2 p;\n"
        "uniform vec2 c;\n"
        "uniform sampler1D tex_gradient;\n"
        "uniform int max_iterations;\n"
        "out vec4 output_color;\n"
        "void main(void) {\n"
        "    int iterations = 0;\n"
        "    vec2 z = p * 1.5;\n"
        "    const float threshold_squared = 4.0;\n"
        "    while (iterations < max_iterations && dot(z, z) < threshold_squared) {\n"
        "        vec2 z_squared;\n"
        "        z_squared.x = z.x * z.x - z.y * z.y;\n"
        "        z_squared.y = 2.0 * z.x * z.y;\n"
        "        z = z_squared + c;\n"
        "        iterations++;\n"
        "    }\n"
        "    if (iterations == max_iterations)\n"
        "        output_color = vec4(0.0, 0.0, 0.0, 0.0);\n"
        "    else\n"
        "        output_color = texture(tex_gradient, float(iterations) / float(max_iterations));\n"
        "}\n";
    enum { W = 32, H = 32, MAXIT = 16 };
    const float cx = -0.8f, cy = 0.156f, e = 1e-4f;
    GLubyte gradient[MAXIT][4];
    GLuint prog, tex;
    unsigned char *px;
    int bad = 0, checked = 0, counts = 0;

    prog = buildProgram(QUAD_VS, FS);
    if (!prog) return;

    for (int i = 0; i < MAXIT; i++)
    {
        gradient[i][0] = (GLubyte)(i * 16);
        gradient[i][1] = (GLubyte)(255 - i * 16);
        gradient[i][2] = (GLubyte)(64 + i * 8);
        gradient[i][3] = 255;
    }
    glCreateTextures(GL_TEXTURE_1D, 1, &tex);
    glTextureStorage1D(tex, 1, GL_RGBA8, MAXIT);
    glTextureSubImage1D(tex, 0, 0, MAXIT, GL_RGBA, GL_UNSIGNED_BYTE, gradient);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTextureUnit(0, tex);

    glUseProgram(prog);
    glUniform2f(glGetUniformLocation(prog, "c"), cx, cy);
    glUniform1i(glGetUniformLocation(prog, "tex_gradient"), 0);
    glUniform1i(glGetUniformLocation(prog, "max_iterations"), MAXIT);
    px = drawQuad(prog, W, H);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    // only pixels whose count does not move under rounding or a small nudge
    for (int y = 0; y < H && px; y++)
        for (int x = 0; x < W; x++)
        {
            float zx = ndc(x, W) * 1.5f, zy = ndc(y, H) * 1.5f;
            int it = juliaFloat(zx, zy, cx, cy, MAXIT);
            const unsigned char *c = px + (y * W + x) * 4;
            unsigned char want[4] = { 0, 0, 0, 0 };

            if (juliaDouble(zx, zy, cx, cy, MAXIT) != it ||
                juliaFloat(zx + e, zy, cx, cy, MAXIT) != it || juliaFloat(zx - e, zy, cx, cy, MAXIT) != it ||
                juliaFloat(zx, zy + e, cx, cy, MAXIT) != it || juliaFloat(zx, zy - e, cx, cy, MAXIT) != it)
                continue;
            checked++;
            counts |= 1 << it;
            if (it < MAXIT)
                memcpy(want, gradient[it], 4);
            if ((c[0] != want[0] || c[1] != want[1] || c[2] != want[2] || c[3] != want[3]) && bad++ == 0)
                CHECK_MSG(0, "pixel (%d,%d) read %u,%u,%u,%u, want %d iterations: %u,%u,%u,%u", x, y,
                          c[0], c[1], c[2], c[3], it, want[0], want[1], want[2], want[3]);
        }
    CHECK_EQ_INT(bad, 0);
    CHECK_MSG(checked > W * H / 2 && __builtin_popcount(counts) >= 4,
              "only %d pixels checked, iteration counts seen 0x%x", checked, counts);
    free(px);

    glUseProgram(0);
    glBindTextureUnit(0, 0);
    glDeleteTextures(1, &tex);
    glDeleteProgram(prog);
}

// Ray-sphere test as the fragment shader does it; 0 means no hit
static float raySphere(const float O[3], const float D[3], const float C[3], float r, float *fOut)
{
    float v[3] = { O[0] - C[0], O[1] - C[1], O[2] - C[2] };
    float B = 2.0f * dot3(D, v);
    float Cc = dot3(v, v) - r * r;
    float f = B * B - 4.0f * Cc;
    float t0, t1;

    *fOut = f;
    if (f < 0.0f)
        return 0.0f;
    t0 = -B + sqrtf(f);
    t1 = -B - sqrtf(f);

    return fminf(fmaxf(t0, 0.0f), fmaxf(t1, 0.0f)) * 0.5f;
}

// Ray tracing in a fragment shader: rays from textures, spheres from a uniform block, a plane behind
GPU_TEST(core_advanced, fragment_ray_tracer_shades_the_closest_hit)
{
    static const char *FS =
        "#version 450 core\n"
        "struct ray { vec3 origin; vec3 direction; };\n"
        "struct sphere { vec3 center; float radius; vec4 color; };\n"
        "layout(std140, binding = 1) uniform SPHERES { sphere S[4]; };\n"
        "layout(binding = 0) uniform sampler2D tex_origin;\n"
        "layout(binding = 1) uniform sampler2D tex_direction;\n"
        "uniform int num_spheres;\n"
        "uniform vec4 plane = vec4(0.0, 0.0, 1.0, 1.0);\n"
        "out vec4 color;\n"
        "float intersect_ray_sphere(ray R, sphere S, out vec3 hitpos, out vec3 normal) {\n"
        "    vec3 v = R.origin - S.center;\n"
        "    float B = 2.0 * dot(R.direction, v);\n"
        "    float C = dot(v, v) - S.radius * S.radius;\n"
        "    float B2 = B * B;\n"
        "    float f = B2 - 4.0 * C;\n"
        "    if (f < 0.0) return 0.0;\n"
        "    float t0 = -B + sqrt(f);\n"
        "    float t1 = -B - sqrt(f);\n"
        "    float t = min(max(t0, 0.0), max(t1, 0.0)) * 0.5;\n"
        "    if (t == 0.0) return 0.0;\n"
        "    hitpos = R.origin + t * R.direction;\n"
        "    normal = normalize(hitpos - S.center);\n"
        "    return t;\n"
        "}\n"
        "float intersect_ray_plane(ray R, vec4 P, out vec3 hitpos, out vec3 normal) {\n"
        "    vec3 O = R.origin;\n"
        "    vec3 D = R.direction;\n"
        "    vec3 N = P.xyz;\n"
        "    float d = P.w;\n"
        "    float denom = dot(N, D);\n"
        "    if (denom == 0.0) return 0.0;\n"
        "    float t = -(d + dot(O, N)) / denom;\n"
        "    if (t < 0.0) return 0.0;\n"
        "    hitpos = O + t * D;\n"
        "    normal = N;\n"
        "    return t;\n"
        "}\n"
        "void main(void) {\n"
        "    ray R;\n"
        "    R.origin = texelFetch(tex_origin, ivec2(gl_FragCoord.xy), 0).xyz;\n"
        "    R.direction = normalize(texelFetch(tex_direction, ivec2(gl_FragCoord.xy), 0).xyz);\n"
        "    float min_t = 1000000.0f;\n"
        "    float t;\n"
        "    vec3 hitpos, normal, hit_normal = vec3(0.0);\n"
        "    vec4 hit_color = vec4(0.0);\n"
        "    for (int i = 0; i < num_spheres; i++) {\n"
        "        t = intersect_ray_sphere(R, S[i], hitpos, normal);\n"
        "        if (t != 0.0 && t < min_t) { min_t = t; hit_normal = normal; hit_color = S[i].color; }\n"
        "    }\n"
        "    t = intersect_ray_plane(R, plane, hitpos, normal);\n"
        "    if (t != 0.0 && t < min_t) { min_t = t; hit_normal = normal; hit_color = vec4(0.0, 0.0, 1.0, 1.0); }\n"
        "    color = vec4(hit_color.rgb * (0.25 + 0.75 * max(dot(hit_normal, normalize(vec3(1.0))), 0.0)), 1.0);\n"
        "}\n";
    enum { W = 32, H = 32 };
    // std140: center, radius, color
    static const float spheres[2][8] = {
        { -0.6f, 0.0f, 0.0f, 0.5f,  1.0f, 0.0f, 0.0f, 1.0f },
        { 0.5f, 0.3f, -0.3f, 0.6f,  0.0f, 1.0f, 0.0f, 1.0f },
    };
    static float origin[W * H * 4], direction[W * H * 4];
    GLuint prog, tex[2], ubo;
    unsigned char *px;
    int bad = 0, checked = 0, kinds = 0;
    float Ld[3] = { 1.0f, 1.0f, 1.0f };

    normalize3(Ld);
    prog = buildProgram(QUAD_VS, FS);
    if (!prog) return;

    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
        {
            float *o = origin + (y * W + x) * 4, *d = direction + (y * W + x) * 4;

            o[0] = 0.0f; o[1] = 0.0f; o[2] = 3.0f; o[3] = 0.0f;
            d[0] = ndc(x, W) * 0.6f; d[1] = ndc(y, H) * 0.6f; d[2] = -1.0f; d[3] = 0.0f;
        }

    glCreateTextures(GL_TEXTURE_2D, 2, tex);
    glTextureStorage2D(tex[0], 1, GL_RGBA32F, W, H);
    glTextureStorage2D(tex[1], 1, GL_RGBA32F, W, H);
    glTextureSubImage2D(tex[0], 0, 0, 0, W, H, GL_RGBA, GL_FLOAT, origin);
    glTextureSubImage2D(tex[1], 0, 0, 0, W, H, GL_RGBA, GL_FLOAT, direction);
    for (int i = 0; i < 2; i++)
    {
        glTextureParameteri(tex[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(tex[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTextureUnit((GLuint)i, tex[i]);
    }
    glCreateBuffers(1, &ubo);
    glNamedBufferStorage(ubo, 4 * 8 * sizeof(float), NULL, GL_DYNAMIC_STORAGE_BIT);
    glNamedBufferSubData(ubo, 0, sizeof spheres, spheres);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, ubo);

    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "num_spheres"), 2);
    px = drawQuad(prog, W, H);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    for (int y = 0; y < H && px; y++)
        for (int x = 0; x < W; x++)
        {
            float O[3] = { 0.0f, 0.0f, 3.0f };
            float D[3] = { ndc(x, W) * 0.6f, ndc(y, H) * 0.6f, -1.0f };
            float minT = 1000000.0f, N[3] = { 0, 0, 0 }, col[3] = { 0, 0, 0 };
            float ts[3];
            int near = 0, hit = -1;
            const unsigned char *c = px + (y * W + x) * 4;

            normalize3(D);
            for (int s = 0; s < 2; s++)
            {
                float f, t = raySphere(O, D, spheres[s], spheres[s][3], &f);

                // skip silhouettes
                if (fabsf(f) < 0.05f)
                    near = 1;
                ts[s] = t;
                if (t != 0.0f && t < minT)
                {
                    minT = t;
                    hit = s;
                    for (int k = 0; k < 3; k++)
                    {
                        N[k] = O[k] + t * D[k] - spheres[s][k];
                        col[k] = spheres[s][4 + k];
                    }
                    normalize3(N);
                }
            }
            ts[2] = -(1.0f + O[2]) / D[2];
            if (ts[2] >= 0.0f && ts[2] < minT)
            {
                minT = ts[2];
                hit = 2;
                N[0] = 0; N[1] = 0; N[2] = 1;
                col[0] = 0; col[1] = 0; col[2] = 1;
            }
            // skip where two surfaces are nearly equally close
            for (int s = 0; s < 3; s++)
                if (s != hit && ts[s] > 0.0f && fabsf(ts[s] - minT) < 0.05f)
                    near = 1;
            if (near)
                continue;
            checked++;
            kinds |= 1 << hit;

            for (int k = 0; k < 3; k++)
            {
                int want = toByte(col[k] * (0.25f + 0.75f * fmaxf(dot3(N, Ld), 0.0f)));

                if (abs(c[k] - want) > 3 && bad++ == 0)
                    CHECK_MSG(0, "pixel (%d,%d) channel %d read %u, want %d (surface %d)", x, y, k, c[k], want, hit);
            }
        }
    CHECK_EQ_INT(bad, 0);
    CHECK_MSG(checked > W * H / 2 && kinds == 7, "only %d pixels checked, surfaces seen 0x%x", checked, kinds);
    free(px);

    glUseProgram(0);
    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, 0);
    glDeleteBuffers(1, &ubo);
    glDeleteTextures(2, tex);
    glDeleteProgram(prog);
}
