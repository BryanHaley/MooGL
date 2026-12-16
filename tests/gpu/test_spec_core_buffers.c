/*
 * test_spec_core_buffers.c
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
 * Buffer object rules from chapter 6 of the GL 4.6 core spec that other test
 * files do not already check: object state before and after storage, mapping
 * and unmapping, indexed binding limits and queries, clearing, copying,
 * reading back and invalidating, the errors these raise, and the buffer
 * binding defaults and limits from chapter 23.
 */

#include <stdint.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"

static GLuint newBuffer(GLenum target, GLsizeiptr size, const void *data)
{
    GLuint b = 0;

    glGenBuffers(1, &b);
    glBindBuffer(target, b);
    glBufferData(target, size, data, GL_STATIC_DRAW);
    return b;
}

static GLuint newStorage(GLenum target, GLsizeiptr size, const void *data, GLbitfield flags)
{
    GLuint b = 0;

    glGenBuffers(1, &b);
    glBindBuffer(target, b);
    glBufferStorage(target, size, data, flags);
    return b;
}

static GLint bufInt(GLenum target, GLenum pname)
{
    GLint v = -12345;

    glGetBufferParameteriv(target, pname, &v);
    return v;
}

static GLint64 bufInt64(GLenum target, GLenum pname)
{
    GLint64 v = -12345;

    glGetBufferParameteri64v(target, pname, &v);
    return v;
}

static const char *VS_QUAD =
    "#version 460 core\n"
    "layout(location = 0) in vec2 p;\n"
    "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";

// Draws the second vec4 of the block at uniform binding 0.
static const char *FS_BLOCK =
    "#version 460 core\n"
    "layout(std140, binding = 0) uniform U { vec4 a; vec4 b; };\n"
    "out vec4 o;\n"
    "void main() { o = b; }\n";

// Draws a full quad with FS_BLOCK and returns the centre pixel.
static int drawBlockColour(unsigned char out[4])
{
    MGLTestTarget t;
    GLuint prog, vao, vbo;
    unsigned char *px;
    char log[512];

    prog = mgl_build_program(VS_QUAD, FS_BLOCK, log, sizeof log);
    CHECK_MSG(prog != 0, "program did not build: %s", log);
    if (!prog) return 0;

    if (!mgl_target_create(&t, 16, 16, GL_RGBA8, 0))
    {
        glDeleteProgram(prog);
        return 0;
    }

    mgl_target_bind(&t);
    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    px = mgl_read_rgba8(&t);
    if (px) mgl_pixel_at(px, &t, 8, 8, out);
    free(px);

    glUseProgram(0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    mgl_target_destroy(&t);
    return px != NULL;
}

/* ---------- 6.1 creating and binding ---------- */

// GL 4.6 core 6: a generated name has no object until it is first bound.
GPU_TEST(spec_core_buffers, a_generated_name_is_a_buffer_only_after_binding)
{
    GLuint b = 0;

    glGenBuffers(1, &b);
    CHECK_EQ_INT(glIsBuffer(b), GL_FALSE);
    CHECK_EQ_INT(glIsBuffer(0), GL_FALSE);
    glBindBuffer(GL_ARRAY_BUFFER, b);
    CHECK_EQ_INT(glIsBuffer(b), GL_TRUE);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteBuffers(1, &b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 6: unused names and zero are skipped; a negative count is an error.
GPU_TEST(spec_core_buffers, delete_buffers_skips_unused_names_and_rejects_negative_n)
{
    GLuint names[3] = { 0, 60001u, 0 };

    glGenBuffers(1, &names[2]);
    glDeleteBuffers(3, names);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteBuffers(-1, names);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

// GL 4.6 core 6.1, table 6.2: the state of a buffer nothing has been stored in.
GPU_TEST(spec_core_buffers, a_new_buffer_has_the_table_6_2_state)
{
    GLuint b = 0;
    void *p = (void *)1;

    glGenBuffers(1, &b);
    glBindBuffer(GL_COPY_WRITE_BUFFER, b);

    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_SIZE), 0);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_ACCESS), GL_READ_WRITE);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_ACCESS_FLAGS), 0);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_IMMUTABLE_STORAGE), GL_FALSE);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAPPED), GL_FALSE);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_OFFSET), 0);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_LENGTH), 0);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_STORAGE_FLAGS), 0);
    glGetBufferPointerv(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_POINTER, &p);
    CHECK(p == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.1: an unknown target is INVALID_ENUM.
GPU_TEST(spec_core_buffers, bind_buffer_rejects_an_unknown_target)
{
    GLuint b = 0;

    glGenBuffers(1, &b);
    glBindBuffer(GL_TEXTURE_2D, b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.1: buffers made on any target are the same kind of object.
GPU_TEST(spec_core_buffers, a_buffer_made_on_one_target_works_on_another)
{
    static const GLuint src[4] = { 1, 2, 3, 4 };
    GLuint got[4] = { 0 };
    GLuint b = newBuffer(GL_PIXEL_UNPACK_BUFFER, sizeof src, src);

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glBindBuffer(GL_UNIFORM_BUFFER, b);
    CHECK_EQ_INT(bufInt(GL_UNIFORM_BUFFER, GL_BUFFER_SIZE), (GLint)sizeof src);
    glGetBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof got, got);
    CHECK(memcmp(got, src, sizeof src) == 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.1: deleting a bound buffer resets the context's bindings to zero.
GPU_TEST(spec_core_buffers, deleting_a_bound_buffer_resets_its_bindings_to_zero)
{
    GLuint b = newBuffer(GL_COPY_READ_BUFFER, 64, NULL);
    GLint v = -1;

    glBindBuffer(GL_UNIFORM_BUFFER, b);
    glBindBufferBase(GL_UNIFORM_BUFFER, 2, b);
    glDeleteBuffers(1, &b);

    glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 2, &v);
    CHECK_EQ_INT(v, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 6.1: queries and updates through a target bound to zero fail.
GPU_TEST(spec_core_buffers, a_target_bound_to_zero_has_no_buffer_state)
{
    GLint v = 0;
    void *p = NULL;
    GLubyte bytes[4] = { 0 };

    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glGetBufferParameteriv(GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetBufferPointerv(GL_COPY_READ_BUFFER, GL_BUFFER_MAP_POINTER, &p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glGetBufferSubData(GL_COPY_READ_BUFFER, 0, 4, bytes);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBufferStorage(GL_COPY_READ_BUFFER, 4, NULL, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK(glMapBufferRange(GL_COPY_READ_BUFFER, 0, 4, GL_MAP_READ_BIT) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(glUnmapBuffer(GL_COPY_READ_BUFFER), GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glFlushMappedBufferRange(GL_COPY_READ_BUFFER, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
}

/* ---------- 6.1.1 indexed targets ---------- */

// GL 4.6 core 6.1.1: BindBufferBase also sets the general binding;
// BindBuffersBase leaves it alone.
GPU_TEST(spec_core_buffers, bind_buffer_base_sets_the_general_binding_and_bind_buffers_base_does_not)
{
    GLuint b[2];
    GLint v = -1;

    // BindBufferBase makes the object; BindBuffersBase needs one that exists
    glGenBuffers(1, &b[0]);
    glCreateBuffers(1, &b[1]);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, b[0]);
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, (GLint)b[0]);
    CHECK_EQ_INT(glIsBuffer(b[0]), GL_TRUE);

    glBindBuffersBase(GL_SHADER_STORAGE_BUFFER, 4, 1, &b[1]);
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING, &v);
    CHECK_EQ_INT(v, (GLint)b[0]);
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, 4, &v);
    CHECK_EQ_INT(v, (GLint)b[1]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffersBase(GL_SHADER_STORAGE_BUFFER, 3, 2, NULL);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glDeleteBuffers(2, b);
}

// GL 4.6 core 6.7.1: a range binding reports its offset and size; a base
// binding and an empty index report zero.
GPU_TEST(spec_core_buffers, uniform_binding_start_and_size_follow_the_bind)
{
    GLuint b = newBuffer(GL_UNIFORM_BUFFER, 1024, NULL);
    GLint align = 0, name = -1;
    GLint64 v = -1;

    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &align);
    glBindBufferRange(GL_UNIFORM_BUFFER, 1, b, align, 64);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glGetInteger64i_v(GL_UNIFORM_BUFFER_START, 1, &v);
    CHECK_EQ_INT(v, align);
    glGetInteger64i_v(GL_UNIFORM_BUFFER_SIZE, 1, &v);
    CHECK_EQ_INT(v, 64);

    glBindBufferBase(GL_UNIFORM_BUFFER, 1, b);
    glGetInteger64i_v(GL_UNIFORM_BUFFER_START, 1, &v);
    CHECK_EQ_INT(v, 0);
    glGetInteger64i_v(GL_UNIFORM_BUFFER_SIZE, 1, &v);
    CHECK_EQ_INT(v, 0);

    glBindBufferBase(GL_UNIFORM_BUFFER, 1, 0);
    glGetInteger64i_v(GL_UNIFORM_BUFFER_START, 1, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 1, &name);
    CHECK_EQ_INT(name, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.1.1: BindBufferRange checks target, index, offset and size.
GPU_TEST(spec_core_buffers, bind_buffer_range_checks_its_arguments)
{
    GLuint b = newBuffer(GL_UNIFORM_BUFFER, 1024, NULL);
    GLint max_ubo = 0, align = 0;

    glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &max_ubo);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &align);

    glBindBufferRange(GL_ARRAY_BUFFER, 0, b, 0, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glBindBufferBase(GL_ARRAY_BUFFER, 0, b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glBindBufferRange(GL_UNIFORM_BUFFER, (GLuint)max_ubo, b, 0, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindBufferBase(GL_UNIFORM_BUFFER, (GLuint)max_ubo, b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, b, -align, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, b, 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, b, 0, -16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    if (align > 1)
    {
        glBindBufferRange(GL_UNIFORM_BUFFER, 0, b, align + align / 2, 16);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    }

    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core table 6.5: transform feedback offsets and sizes, and atomic
// counter offsets, must be multiples of 4.
GPU_TEST(spec_core_buffers, feedback_and_atomic_ranges_need_multiples_of_four)
{
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, 256, NULL);

    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, b, 2, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, b, 0, 14);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, b, 4, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBufferRange(GL_ATOMIC_COUNTER_BUFFER, 0, b, 2, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindBufferRange(GL_ATOMIC_COUNTER_BUFFER, 0, b, 4, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 0, 0);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 0);
    glBindBuffer(GL_ATOMIC_COUNTER_BUFFER, 0);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.1.1: BindBuffersRange checks count and range per binding; a
// bad entry leaves only its own binding alone.
GPU_TEST(spec_core_buffers, bind_buffers_range_checks_count_and_each_range)
{
    GLuint b = newBuffer(GL_UNIFORM_BUFFER, 1024, NULL);
    GLuint bufs[2] = { b, b };
    GLintptr offs[2] = { 0, 0 };
    GLsizeiptr sizes[2] = { 0, 64 };
    GLint max_ubo = 0, v = -1;

    glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &max_ubo);

    glBindBuffersRange(GL_UNIFORM_BUFFER, 0, -1, bufs, offs, sizes);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBindBuffersRange(GL_UNIFORM_BUFFER, (GLuint)max_ubo - 1, 2, NULL, NULL, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // the first entry has size 0
    glBindBuffersRange(GL_UNIFORM_BUFFER, 0, 2, bufs, offs, sizes);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 0, &v);
    CHECK_EQ_INT(v, 0);
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 1, &v);
    CHECK_EQ_INT(v, (GLint)b);

    offs[0] = -256;
    sizes[0] = 64;
    glBindBuffersRange(GL_UNIFORM_BUFFER, 0, 1, bufs, offs, sizes);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glBindBuffersRange(GL_UNIFORM_BUFFER, 0, 2, NULL, NULL, NULL);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.7.1: indexed binding queries past the binding count fail.
GPU_TEST(spec_core_buffers, indexed_binding_queries_past_the_limit_are_invalid_value)
{
    GLint max_ubo = 0, max_xfb = 0, v = 0;
    GLint64 v64 = 0;

    glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &max_ubo);
    glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_BUFFERS, &max_xfb);

    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, (GLuint)max_ubo, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetInteger64i_v(GL_UNIFORM_BUFFER_START, (GLuint)max_ubo, &v64);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetInteger64i_v(GL_TRANSFORM_FEEDBACK_BUFFER_SIZE, (GLuint)max_xfb, &v64);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, (GLuint)max_ubo - 1, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core 6.1.1: a base binding covers the whole buffer as it is when
// used, so storage made bigger after binding is read in full.
GPU_TEST(spec_core_buffers, a_base_binding_reads_storage_respecified_after_binding)
{
    static const float first[4] = { 1, 0, 0, 1 };
    static const float both[8] = { 1, 0, 0, 1, 0, 1, 0, 1 };
    unsigned char px[4] = { 0 };
    GLuint b = newBuffer(GL_UNIFORM_BUFFER, sizeof first, first);

    glBindBufferBase(GL_UNIFORM_BUFFER, 0, b);
    glBufferData(GL_UNIFORM_BUFFER, sizeof both, both, GL_DYNAMIC_DRAW);

    if (drawBlockColour(px))
        CHECK_MSG(px[0] < 8 && px[1] > 247 && px[2] < 8,
                  "draw read %d %d %d, want green", px[0], px[1], px[2]);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBufferBase(GL_UNIFORM_BUFFER, 0, 0);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

/* ---------- 6.2 data stores ---------- */

// GL 4.6 core 6.2, table 6.3: state after BufferData.
GPU_TEST(spec_core_buffers, buffer_data_makes_a_mutable_store_with_all_storage_flags)
{
    GLuint b = 0;

    glGenBuffers(1, &b);
    glBindBuffer(GL_COPY_WRITE_BUFFER, b);
    glBufferData(GL_COPY_WRITE_BUFFER, 48, NULL, GL_STREAM_READ);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_SIZE), 48);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_USAGE), GL_STREAM_READ);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_IMMUTABLE_STORAGE), GL_FALSE);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_STORAGE_FLAGS),
                 GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_DYNAMIC_STORAGE_BIT);

    // size zero is legal and a store may be respecified
    glBufferData(GL_COPY_WRITE_BUFFER, 0, NULL, GL_STATIC_COPY);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_SIZE), 0);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_USAGE), GL_STATIC_COPY);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.2, table 6.3: BufferStorage reports DYNAMIC_DRAW and its flags.
GPU_TEST(spec_core_buffers, buffer_storage_reports_dynamic_draw_and_its_own_flags)
{
    GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_CLIENT_STORAGE_BIT;
    GLuint b = newStorage(GL_COPY_WRITE_BUFFER, 64, NULL, flags);

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_USAGE), GL_DYNAMIC_DRAW);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_STORAGE_FLAGS), (GLint)flags);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_ACCESS), GL_READ_WRITE);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAPPED), GL_FALSE);

    glBufferData(GL_COPY_WRITE_BUFFER, 16, NULL, GL_STATIC_DRAW);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_SIZE), 64);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.2: persistent needs read or write; coherent needs persistent.
GPU_TEST(spec_core_buffers, buffer_storage_checks_persistent_and_coherent_pairs)
{
    GLuint b = 0;

    glGenBuffers(1, &b);
    glBindBuffer(GL_COPY_WRITE_BUFFER, b);

    glBufferStorage(GL_COPY_WRITE_BUFFER, 64, NULL, GL_MAP_PERSISTENT_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBufferStorage(GL_COPY_WRITE_BUFFER, 64, NULL,
                    GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT | GL_DYNAMIC_STORAGE_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBufferStorage(GL_COPY_WRITE_BUFFER, 64, NULL, GL_MAP_READ_BIT | GL_MAP_COHERENT_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_IMMUTABLE_STORAGE), GL_FALSE);

    glBufferStorage(GL_COPY_WRITE_BUFFER, 64, NULL,
                    GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.2: without DYNAMIC_STORAGE_BIT, copies and clears still write.
GPU_TEST(spec_core_buffers, a_store_without_dynamic_bit_still_takes_copies_and_clears)
{
    static const GLuint src[4] = { 10, 20, 30, 40 };
    static const GLuint zero[4] = { 0, 0, 0, 0 };
    GLuint fill = 7, got[4] = { 0 };
    GLuint s = newBuffer(GL_COPY_READ_BUFFER, sizeof src, src);
    GLuint d = newStorage(GL_COPY_WRITE_BUFFER, sizeof src, zero, 0);

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_R32UI, 12, 4, GL_RED_INTEGER,
                         GL_UNSIGNED_INT, &fill);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetBufferSubData(GL_COPY_WRITE_BUFFER, 0, sizeof got, got);
    CHECK_EQ_UINT(got[0], 10);
    CHECK_EQ_UINT(got[1], 20);
    CHECK_EQ_UINT(got[2], 0);
    CHECK_EQ_UINT(got[3], 7);

    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &s);
    glDeleteBuffers(1, &d);
}

// GL 4.6 core 6.2: BufferSubData checks its target and a negative size.
GPU_TEST(spec_core_buffers, buffer_sub_data_rejects_bad_target_and_negative_size)
{
    GLubyte bytes[8] = { 0 };
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, 64, NULL);

    glBufferSubData(GL_TEXTURE_2D, 0, 4, bytes);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glBufferSubData(GL_COPY_WRITE_BUFFER, 0, -4, bytes);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBufferSubData(GL_COPY_WRITE_BUFFER, 60, 8, bytes);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glBufferSubData(GL_COPY_WRITE_BUFFER, 56, 8, bytes);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.2: respecifying a mapped buffer's store unmaps it first.
GPU_TEST(spec_core_buffers, buffer_data_on_a_mapped_buffer_unmaps_it)
{
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, 64, NULL);
    void *p = (void *)1;

    CHECK(glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 64, GL_MAP_WRITE_BIT) != NULL);
    glBufferData(GL_COPY_WRITE_BUFFER, 32, NULL, GL_STATIC_DRAW);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAPPED), GL_FALSE);
    glGetBufferPointerv(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_POINTER, &p);
    CHECK(p == NULL);

    // a mapped buffer may also simply be deleted
    CHECK(glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 32, GL_MAP_READ_BIT) != NULL);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

/* ---------- 6.2.1 clearing ---------- */

// GL 4.6 core 6.2.1: NULL data fills with zeros; float data converts to a
// normalized format.
GPU_TEST(spec_core_buffers, clear_buffer_fills_zeros_for_null_and_converts_floats)
{
    static const GLubyte ones[8] = { 9, 9, 9, 9, 9, 9, 9, 9 };
    static const float colour[4] = { 1.0f, 0.0f, 1.0f, 0.0f };
    GLubyte got[8] = { 0 };
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, sizeof ones, ones);

    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_R8UI, 2, 2, GL_RED_INTEGER,
                         GL_UNSIGNED_BYTE, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_RGBA8, 4, 4, GL_RGBA, GL_FLOAT, colour);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetBufferSubData(GL_COPY_WRITE_BUFFER, 0, sizeof got, got);
    CHECK_EQ_UINT(got[0], 9);
    CHECK_EQ_UINT(got[1], 9);
    CHECK_EQ_UINT(got[2], 0);
    CHECK_EQ_UINT(got[3], 0);
    CHECK_EQ_UINT(got[4], 255);
    CHECK_EQ_UINT(got[5], 0);
    CHECK_EQ_UINT(got[6], 255);
    CHECK_EQ_UINT(got[7], 0);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.2.1: the error list of ClearBufferSubData.
GPU_TEST(spec_core_buffers, clear_buffer_sub_data_checks_format_range_and_mapping)
{
    GLuint v = 0;
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, 64, NULL);

    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_RGBA, 0, 16, GL_RGBA,
                         GL_UNSIGNED_BYTE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_R32UI, 2, 8, GL_RED_INTEGER,
                         GL_UNSIGNED_INT, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_R32UI, 0, 6, GL_RED_INTEGER,
                         GL_UNSIGNED_INT, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_R32UI, 60, 8, GL_RED_INTEGER,
                         GL_UNSIGNED_INT, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_R32UI, -4, 8, GL_RED_INTEGER,
                         GL_UNSIGNED_INT, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_R32UI, 0, 8, GL_RED_INTEGER,
                         GL_TEXTURE_2D, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    // a mapped range refuses the clear unless the map is persistent
    glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 16, GL_MAP_READ_BIT);
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_R32UI, 0, 8, GL_RED_INTEGER,
                         GL_UNSIGNED_INT, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);

    // zero bound is INVALID_VALUE here, not INVALID_OPERATION
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_R32UI, 0, 8, GL_RED_INTEGER,
                         GL_UNSIGNED_INT, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteBuffers(1, &b);
}

/* ---------- 6.3 mapping ---------- */

// GL 4.6 core 6.3, table 6.4: a map sets the mapping state; unmap resets it.
GPU_TEST(spec_core_buffers, map_buffer_range_sets_and_unmap_clears_the_mapping_state)
{
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, 256, NULL);
    GLbitfield access = GL_MAP_WRITE_BIT | GL_MAP_FLUSH_EXPLICIT_BIT;
    void *p, *q = NULL;

    p = glMapBufferRange(GL_COPY_WRITE_BUFFER, 64, 96, access);
    CHECK(p != NULL);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAPPED), GL_TRUE);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_ACCESS_FLAGS), (GLint)access);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_ACCESS), GL_WRITE_ONLY);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_OFFSET), 64);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_LENGTH), 96);
    glGetBufferPointerv(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_POINTER, &q);
    CHECK(q == p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_EQ_INT(glUnmapBuffer(GL_COPY_WRITE_BUFFER), GL_TRUE);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAPPED), GL_FALSE);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_ACCESS_FLAGS), 0);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_OFFSET), 0);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_LENGTH), 0);
    glGetBufferPointerv(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_POINTER, &q);
    CHECK(q == NULL);

    // MapBuffer is a whole-buffer MapBufferRange
    glMapBuffer(GL_COPY_WRITE_BUFFER, GL_READ_WRITE);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_ACCESS_FLAGS),
                 GL_MAP_READ_BIT | GL_MAP_WRITE_BIT);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_OFFSET), 0);
    CHECK_EQ_INT(bufInt64(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_LENGTH), 256);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.3: map pointers minus the offset are multiples of
// MIN_MAP_BUFFER_ALIGNMENT, which is at least 64.
GPU_TEST(spec_core_buffers, map_pointers_honour_min_map_buffer_alignment)
{
    GLint align = 0;
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, 512, NULL);
    char *p;

    glGetIntegerv(GL_MIN_MAP_BUFFER_ALIGNMENT, &align);
    CHECK_MSG(align >= 64, "MIN_MAP_BUFFER_ALIGNMENT is %d", align);
    if (align <= 0) align = 64;

    p = (char *)glMapBufferRange(GL_COPY_WRITE_BUFFER, 100, 50, GL_MAP_READ_BIT);
    CHECK(p != NULL);
    if (p) CHECK_MSG(((uintptr_t)(p - 100)) % (uintptr_t)align == 0, "pointer %p", (void *)p);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);

    p = (char *)glMapBuffer(GL_COPY_WRITE_BUFFER, GL_READ_ONLY);
    CHECK(p != NULL);
    if (p) CHECK_MSG(((uintptr_t)p) % (uintptr_t)align == 0, "pointer %p", (void *)p);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.3: access flag combinations that MapBufferRange refuses.
GPU_TEST(spec_core_buffers, map_buffer_range_refuses_bad_access_combinations)
{
    static const GLbitfield bad_op[] = {
        GL_MAP_INVALIDATE_RANGE_BIT,
        GL_MAP_READ_BIT | GL_MAP_INVALIDATE_RANGE_BIT,
        GL_MAP_READ_BIT | GL_MAP_INVALIDATE_BUFFER_BIT,
        GL_MAP_READ_BIT | GL_MAP_UNSYNCHRONIZED_BIT,
        GL_MAP_READ_BIT | GL_MAP_FLUSH_EXPLICIT_BIT,
    };
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, 64, NULL);

    for (unsigned i = 0; i < sizeof bad_op / sizeof bad_op[0]; i++)
    {
        void *p = glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 16, bad_op[i]);

        CHECK_MSG(p == NULL, "access 0x%x mapped", bad_op[i]);
        CHECK_MSG(mgl_drain_errors() == GL_INVALID_OPERATION, "access 0x%x", bad_op[i]);
        if (p) glUnmapBuffer(GL_COPY_WRITE_BUFFER);
    }

    CHECK(glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 16, GL_MAP_READ_BIT | 0x10000) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK(glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, -16, GL_MAP_READ_BIT) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    CHECK(glMapBufferRange(GL_TEXTURE_2D, 0, 16, GL_MAP_READ_BIT) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    CHECK_EQ_INT(bufInt(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAPPED), GL_FALSE);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.3: read, write, persistent and coherent must be in the
// storage flags to be asked for.
GPU_TEST(spec_core_buffers, map_access_must_be_allowed_by_the_storage_flags)
{
    GLuint r = newStorage(GL_COPY_READ_BUFFER, 64, NULL, GL_MAP_READ_BIT);
    GLuint w = newStorage(GL_COPY_WRITE_BUFFER, 64, NULL,
                          GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT);

    CHECK(glMapBufferRange(GL_COPY_READ_BUFFER, 0, 16, GL_MAP_WRITE_BIT) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK(glMapBufferRange(GL_COPY_READ_BUFFER, 0, 16,
                           GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK(glMapBuffer(GL_COPY_READ_BUFFER, GL_READ_WRITE) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    CHECK(glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 16, GL_MAP_READ_BIT) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    CHECK(glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 16, GL_MAP_WRITE_BIT |
                           GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT) == NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    CHECK(glMapBufferRange(GL_COPY_READ_BUFFER, 0, 16, GL_MAP_READ_BIT) != NULL);
    CHECK(glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 16,
                           GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT) != NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUnmapBuffer(GL_COPY_READ_BUFFER);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);

    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &r);
    glDeleteBuffers(1, &w);
}

// GL 4.6 core 6.3: an invalidate-range write map changes only that range.
GPU_TEST(spec_core_buffers, an_invalidate_range_map_keeps_bytes_outside_the_range)
{
    static const GLuint init[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    GLuint got[8] = { 0 };
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, sizeof init, init);
    GLuint *p;

    p = (GLuint *)glMapBufferRange(GL_COPY_WRITE_BUFFER, 8, 16,
                                   GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
    CHECK(p != NULL);
    if (p)
    {
        for (int i = 0; i < 4; i++) p[i] = 100 + i;
        CHECK_EQ_INT(glUnmapBuffer(GL_COPY_WRITE_BUFFER), GL_TRUE);
    }

    glGetBufferSubData(GL_COPY_WRITE_BUFFER, 0, sizeof got, got);
    CHECK_EQ_UINT(got[0], 1);
    CHECK_EQ_UINT(got[1], 2);
    CHECK_EQ_UINT(got[2], 100);
    CHECK_EQ_UINT(got[5], 103);
    CHECK_EQ_UINT(got[6], 7);
    CHECK_EQ_UINT(got[7], 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.2: with a coherent persistent map, CPU writes reach later
// draws without unmapping.
GPU_TEST(spec_core_buffers, coherent_persistent_writes_reach_draws_while_mapped)
{
    static const float red[4] = { 1, 0, 0, 1 }, green[4] = { 0, 1, 0, 1 };
    static const float blue[4] = { 0, 0, 1, 1 };
    GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    GLuint b = newStorage(GL_UNIFORM_BUFFER, 32, NULL, flags);
    unsigned char px[4] = { 0 };
    float *p = (float *)glMapBufferRange(GL_UNIFORM_BUFFER, 0, 32, flags);

    CHECK(p != NULL);
    if (p)
    {
        glBindBufferBase(GL_UNIFORM_BUFFER, 0, b);
        memcpy(p, red, 16);
        memcpy(p + 4, green, 16);
        if (drawBlockColour(px))
            CHECK_MSG(px[1] > 247 && px[0] < 8, "first draw read %d %d %d, want green",
                      px[0], px[1], px[2]);

        memcpy(p + 4, blue, 16);
        if (drawBlockColour(px))
            CHECK_MSG(px[2] > 247 && px[1] < 8, "second draw read %d %d %d, want blue",
                      px[0], px[1], px[2]);

        CHECK_EQ_INT(bufInt(GL_UNIFORM_BUFFER, GL_BUFFER_MAPPED), GL_TRUE);
        glBindBuffer(GL_UNIFORM_BUFFER, b);
        glUnmapBuffer(GL_UNIFORM_BUFFER);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindBufferBase(GL_UNIFORM_BUFFER, 0, 0);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.3: a flushed range of a non-coherent persistent map is seen
// by later commands, and the buffer stays usable while mapped.
GPU_TEST(spec_core_buffers, flushed_persistent_writes_reach_a_copy_while_mapped)
{
    GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT;
    GLuint got[4] = { 0 };
    GLuint s = newStorage(GL_COPY_READ_BUFFER, 64, NULL, flags);
    GLuint d = newBuffer(GL_COPY_WRITE_BUFFER, 16, NULL);
    GLuint *p = (GLuint *)glMapBufferRange(GL_COPY_READ_BUFFER, 0, 64,
                                           flags | GL_MAP_FLUSH_EXPLICIT_BIT);

    CHECK(p != NULL);
    if (p)
    {
        for (int i = 0; i < 4; i++) p[8 + i] = 0xA0 + i;
        glFlushMappedBufferRange(GL_COPY_READ_BUFFER, 32, 16);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 32, 0, 16);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        glGetBufferSubData(GL_COPY_WRITE_BUFFER, 0, sizeof got, got);
        CHECK_EQ_UINT(got[0], 0xA0);
        CHECK_EQ_UINT(got[3], 0xA3);

        // persistent maps allow reads and invalidation of the store
        glGetBufferSubData(GL_COPY_READ_BUFFER, 32, sizeof got, got);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        glInvalidateBufferSubData(s, 0, 16);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        glUnmapBuffer(GL_COPY_READ_BUFFER);
    }

    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &s);
    glDeleteBuffers(1, &d);
}

// GL 4.6 core 6.3.1: UnmapBuffer and GetBufferPointerv check target and pname.
GPU_TEST(spec_core_buffers, unmap_and_pointer_queries_check_target_and_pname)
{
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, 16, NULL);
    void *p = NULL;
    GLint v = 0;

    CHECK_EQ_INT(glUnmapBuffer(GL_TEXTURE_2D), GL_FALSE);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetBufferPointerv(GL_TEXTURE_2D, GL_BUFFER_MAP_POINTER, &p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetBufferPointerv(GL_COPY_WRITE_BUFFER, GL_BUFFER_SIZE, &p);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAP_POINTER, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetBufferParameteriv(GL_TEXTURE_2D, GL_BUFFER_SIZE, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

/* ---------- 6.5 to 6.7 invalidate, copy, read back ---------- */

// GL 4.6 core 6.5: InvalidateBufferSubData errors.
GPU_TEST(spec_core_buffers, invalidate_buffer_checks_name_range_and_mapping)
{
    GLuint b = newBuffer(GL_COPY_WRITE_BUFFER, 64, NULL);

    glInvalidateBufferData(0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glInvalidateBufferSubData(60001u, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glInvalidateBufferSubData(b, -4, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glInvalidateBufferSubData(b, 0, -8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glMapBufferRange(GL_COPY_WRITE_BUFFER, 16, 16, GL_MAP_READ_BIT);
    glInvalidateBufferSubData(b, 24, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glInvalidateBufferData(b);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glInvalidateBufferSubData(b, 32, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

// GL 4.6 core 6.6: CopyBufferSubData errors besides overlap.
GPU_TEST(spec_core_buffers, copy_buffer_sub_data_checks_targets_ranges_and_mapping)
{
    GLuint s = newBuffer(GL_COPY_READ_BUFFER, 64, NULL);
    GLuint d = newBuffer(GL_COPY_WRITE_BUFFER, 32, NULL);

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_TEXTURE_2D, 0, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, -4, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, -4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 60, 0, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 28, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glMapBufferRange(GL_COPY_READ_BUFFER, 48, 16, GL_MAP_READ_BIT);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glUnmapBuffer(GL_COPY_READ_BUFFER);
    glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 4, GL_MAP_WRITE_BIT);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 16, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);

    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 4);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glDeleteBuffers(1, &s);
    glDeleteBuffers(1, &d);
}

// GL 4.6 core 6.7: GetBufferSubData errors.
GPU_TEST(spec_core_buffers, get_buffer_sub_data_checks_range_target_and_mapping)
{
    GLubyte got[16];
    GLuint b = newBuffer(GL_COPY_READ_BUFFER, 64, NULL);

    glGetBufferSubData(GL_TEXTURE_2D, 0, 4, got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glGetBufferSubData(GL_COPY_READ_BUFFER, -4, 4, got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetBufferSubData(GL_COPY_READ_BUFFER, 0, -4, got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetBufferSubData(GL_COPY_READ_BUFFER, 56, 16, got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glMapBufferRange(GL_COPY_READ_BUFFER, 32, 16, GL_MAP_READ_BIT);
    glGetBufferSubData(GL_COPY_READ_BUFFER, 0, 4, got);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glUnmapBuffer(GL_COPY_READ_BUFFER);

    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glDeleteBuffers(1, &b);
}

/* ---------- chapter 23 state ---------- */

// GL 4.6 core tables 23.5 to 23.74: every buffer binding starts at zero.
GPU_TEST(spec_core_buffers, every_buffer_binding_starts_at_zero)
{
    static const GLenum generic[] = {
        GL_ARRAY_BUFFER_BINDING, GL_ATOMIC_COUNTER_BUFFER_BINDING,
        GL_COPY_READ_BUFFER_BINDING, GL_COPY_WRITE_BUFFER_BINDING,
        GL_DISPATCH_INDIRECT_BUFFER_BINDING, GL_DRAW_INDIRECT_BUFFER_BINDING,
        GL_PARAMETER_BUFFER_BINDING, GL_PIXEL_PACK_BUFFER_BINDING,
        GL_PIXEL_UNPACK_BUFFER_BINDING, GL_QUERY_BUFFER_BINDING,
        GL_SHADER_STORAGE_BUFFER_BINDING, GL_TEXTURE_BUFFER_BINDING,
        GL_TRANSFORM_FEEDBACK_BUFFER_BINDING, GL_UNIFORM_BUFFER_BINDING,
        GL_ELEMENT_ARRAY_BUFFER_BINDING,
    };
    static const GLenum indexed[][3] = {
        { GL_ATOMIC_COUNTER_BUFFER_BINDING, GL_ATOMIC_COUNTER_BUFFER_START, GL_ATOMIC_COUNTER_BUFFER_SIZE },
        { GL_SHADER_STORAGE_BUFFER_BINDING, GL_SHADER_STORAGE_BUFFER_START, GL_SHADER_STORAGE_BUFFER_SIZE },
        { GL_TRANSFORM_FEEDBACK_BUFFER_BINDING, GL_TRANSFORM_FEEDBACK_BUFFER_START, GL_TRANSFORM_FEEDBACK_BUFFER_SIZE },
        { GL_UNIFORM_BUFFER_BINDING, GL_UNIFORM_BUFFER_START, GL_UNIFORM_BUFFER_SIZE },
    };

    for (unsigned i = 0; i < sizeof generic / sizeof generic[0]; i++)
    {
        GLint v = -1;

        glGetIntegerv(generic[i], &v);
        CHECK_MSG(v == 0, "binding 0x%x starts at %d", generic[i], v);
    }

    for (unsigned i = 0; i < 4; i++)
    {
        GLint v = -1;
        GLint64 s = -1, z = -1;

        glGetIntegeri_v(indexed[i][0], 0, &v);
        glGetInteger64i_v(indexed[i][1], 0, &s);
        glGetInteger64i_v(indexed[i][2], 0, &z);
        CHECK_MSG(v == 0 && s == 0 && z == 0, "indexed 0x%x index 0 starts at %d %lld %lld",
                  indexed[i][0], v, (long long)s, (long long)z);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// GL 4.6 core tables 23.55, 23.63, 23.64, 23.72: buffer limits meet the minimums.
GPU_TEST(spec_core_buffers, buffer_limits_meet_the_spec_minimums)
{
    GLint v = 0;
    GLint64 v64 = 0;

    glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &v);
    CHECK_MSG(v >= 84, "MAX_UNIFORM_BUFFER_BINDINGS %d", v);
    glGetIntegerv(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, &v);
    CHECK_MSG(v >= 8, "MAX_SHADER_STORAGE_BUFFER_BINDINGS %d", v);
    glGetIntegerv(GL_MAX_ATOMIC_COUNTER_BUFFER_BINDINGS, &v);
    CHECK_MSG(v >= 1, "MAX_ATOMIC_COUNTER_BUFFER_BINDINGS %d", v);
    glGetIntegerv(GL_MAX_ATOMIC_COUNTER_BUFFER_SIZE, &v);
    CHECK_MSG(v >= 32, "MAX_ATOMIC_COUNTER_BUFFER_SIZE %d", v);
    glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_BUFFERS, &v);
    CHECK_MSG(v >= 4, "MAX_TRANSFORM_FEEDBACK_BUFFERS %d", v);
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &v64);
    CHECK_MSG(v64 >= (GLint64)1 << 27, "MAX_SHADER_STORAGE_BLOCK_SIZE %lld", (long long)v64);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}
