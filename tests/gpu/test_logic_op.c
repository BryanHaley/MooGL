/*
 * test_logic_op.c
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
 * GL 4.6 17.3.9: the logical operation on fixed-point and integer colour
 * buffers.
 */

#include "mgl_test.h"
#include "harness.h"

static const GLenum kOps[16] = {
    GL_CLEAR, GL_AND, GL_AND_REVERSE, GL_COPY, GL_AND_INVERTED, GL_NOOP, GL_XOR, GL_OR,
    GL_NOR, GL_EQUIV, GL_INVERT, GL_OR_REVERSE, GL_COPY_INVERTED, GL_OR_INVERTED, GL_NAND, GL_SET,
};

static GLuint logicOf(GLenum op, GLuint s, GLuint d)
{
    switch (op)
    {
        case GL_CLEAR:          return 0;
        case GL_AND:            return s & d;
        case GL_AND_REVERSE:    return s & ~d;
        case GL_COPY:           return s;
        case GL_AND_INVERTED:   return ~s & d;
        case GL_NOOP:           return d;
        case GL_XOR:            return s ^ d;
        case GL_OR:             return s | d;
        case GL_NOR:            return ~(s | d);
        case GL_EQUIV:          return ~(s ^ d);
        case GL_INVERT:         return ~d;
        case GL_OR_REVERSE:     return s | ~d;
        case GL_COPY_INVERTED:  return ~s;
        case GL_OR_INVERTED:    return ~s | d;
        case GL_NAND:           return ~(s & d);
        default:                return 0xFFFFFFFFu;
    }
}

static const char *kVs =
    "#version 460 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";

static const char *kFsFloat =
    "#version 460 core\n"
    "uniform vec4 c;\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = c; }\n";

static const char *kFsTwo =
    "#version 460 core\n"
    "uniform vec4 c;\n"
    "uniform uvec4 u;\n"
    "layout(location = 0) out vec4 o0;\n"
    "layout(location = 1) out uvec4 o1;\n"
    "void main() { o0 = c; o1 = u; }\n";

// Each op in its own 4-pixel column, drawn over the same destination
REAL_GPU_TEST(logic_op, every_op_combines_the_source_and_destination_bits)
{
    static const GLubyte s[4] = { 0x0F, 0x33, 0x55, 0xFF }, d[4] = { 0x3C, 0x0F, 0xAA, 0x00 };
    GLfloat dst[4], src[4];
    GLubyte px[64 * 4 * 4];
    MGLTestTarget t;
    char log[1024];
    GLuint vao, p = mgl_build_program(kVs, kFsFloat, log, sizeof log);

    CHECK_MSG(p, "%s", log);
    if (!p || !mgl_target_create(&t, 64, 4, GL_RGBA8, 0))
        return;
    for (int i = 0; i < 4; i++)
    {
        dst[i] = d[i] / 255.0f;
        src[i] = s[i] / 255.0f;
    }

    vao = mgl_fullscreen_quad(NULL);
    glUseProgram(p);
    glUniform4fv(glGetUniformLocation(p, "c"), 1, src);
    glClearBufferfv(GL_COLOR, 0, dst);
    glEnable(GL_COLOR_LOGIC_OP);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_SCISSOR_TEST);
    for (int i = 0; i < 16; i++)
    {
        glLogicOp(kOps[i]);
        glScissor(i * 4, 0, 4, 4);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_COPY);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glReadPixels(0, 0, 64, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
    for (int i = 0; i < 16; i++)
        for (int c = 0; c < 4; c++)
        {
            GLubyte want = (GLubyte)logicOf(kOps[i], s[c], d[c]);
            GLubyte got = px[(64 + i * 4 + 1) * 4 + c];

            CHECK_MSG(got == want, "op 0x%x channel %d: got 0x%02x, want 0x%02x", kOps[i], c, got, want);
        }

    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(p);
    mgl_target_destroy(&t);
}

// 10-bit and 2-bit channels keep their own widths, and an integer buffer
// next to it takes the op on its own bits
REAL_GPU_TEST(logic_op, packed_and_integer_buffers_use_their_own_bit_widths)
{
    static const GLuint s10[4] = { 0x2AA, 0x0F0, 0x3FF, 1 }, d10[4] = { 0x155, 0x3C3, 0x001, 2 };
    static const GLuint su[4] = { 0xF0F0F0F0u, 0x12345678u, 0, 0xFFFFFFFFu };
    static const GLuint du[4] = { 0x0FF00FF0u, 0xFFFF0000u, 0xDEADBEEFu, 0x80000001u };
    static const GLenum ops[3] = { GL_XOR, GL_NOR, GL_OR_INVERTED };
    static const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    GLuint fbo, tex[2], vao;
    char log[1024];
    GLuint p = mgl_build_program(kVs, kFsTwo, log, sizeof log);

    CHECK_MSG(p, "%s", log);
    if (!p)
        return;

    glGenTextures(2, tex);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGB10_A2, 4, 4);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32UI, 4, 4);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[0], 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, tex[1], 0);
    glDrawBuffers(2, bufs);
    glViewport(0, 0, 4, 4);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    vao = mgl_fullscreen_quad(NULL);
    glUseProgram(p);
    {
        GLfloat c[4] = { s10[0] / 1023.0f, s10[1] / 1023.0f, s10[2] / 1023.0f, s10[3] / 3.0f };

        glUniform4fv(glGetUniformLocation(p, "c"), 1, c);
        glUniform4uiv(glGetUniformLocation(p, "u"), 1, su);
    }
    glEnable(GL_COLOR_LOGIC_OP);

    for (int i = 0; i < 3; i++)
    {
        GLfloat c10[4] = { d10[0] / 1023.0f, d10[1] / 1023.0f, d10[2] / 1023.0f, d10[3] / 3.0f };
        GLuint packed = 0, got[4];

        glClearBufferfv(GL_COLOR, 0, c10);
        glClearBufferuiv(GL_COLOR, 1, du);
        glLogicOp(ops[i]);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, &packed);
        for (int c = 0; c < 4; c++)
        {
            GLuint mask = c < 3 ? 0x3FF : 0x3;
            GLuint want = logicOf(ops[i], s10[c], d10[c]) & mask;
            GLuint have = (packed >> (c * 10)) & mask;

            CHECK_MSG(have == want, "op 0x%x RGB10_A2 channel %d: got 0x%x, want 0x%x", ops[i], c, have, want);
        }

        glReadBuffer(GL_COLOR_ATTACHMENT1);
        glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, got);
        for (int c = 0; c < 4; c++)
            CHECK_MSG(got[c] == logicOf(ops[i], su[c], du[c]), "op 0x%x RGBA32UI channel %d: got 0x%x, want 0x%x",
                      ops[i], c, got[c], logicOf(ops[i], su[c], du[c]));
    }

    glDisable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_COPY);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(p);
}
