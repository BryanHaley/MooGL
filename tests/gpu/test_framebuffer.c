/*
 * test_framebuffer.c
 * MGL
 *
 * Renderbuffers and the direct state access framebuffer surface. Almost all of
 * this used to abort on call.
 */

#include "mgl_test.h"
#include "harness.h"

#define FW 64
#define FH 64

/* ---------- renderbuffers ---------- */

GPU_TEST(rbo, storage_and_query_roundtrip)
{
    GLuint rb = 0;
    GLint w = 0, h = 0, fmt = 0;

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, FW, FH);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &w);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &h);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_INTERNAL_FORMAT, &fmt);

    CHECK_EQ_INT(w, FW);
    CHECK_EQ_INT(h, FH);
    CHECK_EQ_UINT(fmt, GL_RGBA8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteRenderbuffers(1, &rb);
}

GPU_TEST(rbo, query_before_storage_is_legal)
{
    GLuint rb = 0;
    GLint w = -1;

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);

    // no storage yet, so the image is 0x0 rather than an error
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &w);
    CHECK_EQ_INT(w, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteRenderbuffers(1, &rb);
}

GPU_TEST(rbo, depth_and_stencil_sizes_report)
{
    GLuint rb = 0;
    GLint d = -1, sten = -1;

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, FW, FH);

    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_DEPTH_SIZE, &d);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_STENCIL_SIZE, &sten);

    CHECK_MSG(d >= 0, "depth size came back %d", d);
    CHECK_MSG(sten >= 0, "stencil size came back %d", sten);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteRenderbuffers(1, &rb);
}

GPU_TEST(rbo, respecifying_storage_replaces_the_image)
{
    GLuint rb = 0;
    GLint w = 0;

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);

    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 16, 16);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 48, 48);

    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &w);
    CHECK_EQ_INT(w, 48);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteRenderbuffers(1, &rb);
}

GPU_TEST(rbo, bad_target_and_size_error)
{
    GLuint rb = 0;

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);

    glRenderbufferStorage(GL_TEXTURE_2D, GL_RGBA8, 16, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, -1, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteRenderbuffers(1, &rb);
}

GPU_TEST(rbo, attaches_to_a_framebuffer_and_clears)
{
    GLuint fbo = 0, rb = 0;
    unsigned char px[16 * 16 * 4];

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 16, 16);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        glDeleteFramebuffers(1, &fbo);
        glDeleteRenderbuffers(1, &rb);
        SKIP("renderbuffer attachment not complete yet");
    }

    glViewport(0, 0, 16, 16);
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    CHECK_MSG(px[1] > 200, "renderbuffer clear gave G = %d, want green", px[1]);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
}

GPU_TEST(rbo, delete_unbinds_and_detaches)
{
    GLuint fbo = 0, rb = 0;

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 16, 16);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);

    glDeleteRenderbuffers(1, &rb);
    CHECK_MSG(glIsRenderbuffer(rb) == GL_FALSE, "renderbuffer %u survived delete", rb);

    // the framebuffer must still be usable with the attachment gone
    glCheckFramebufferStatus(GL_FRAMEBUFFER);
    mgl_drain_errors();

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
}

/* ---------- DSA renderbuffers ---------- */

GPU_TEST(dsa_rbo, create_storage_and_query_without_binding)
{
    GLuint rb = 0;
    GLint w = 0, h = 0;

    glCreateRenderbuffers(1, &rb);
    CHECK_MSG(rb != 0, "glCreateRenderbuffers gave 0");
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glNamedRenderbufferStorage(rb, GL_RGBA8, 32, 24);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedRenderbufferParameteriv(rb, GL_RENDERBUFFER_WIDTH, &w);
    glGetNamedRenderbufferParameteriv(rb, GL_RENDERBUFFER_HEIGHT, &h);

    CHECK_EQ_INT(w, 32);
    CHECK_EQ_INT(h, 24);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteRenderbuffers(1, &rb);
}

GPU_TEST(dsa_rbo, unknown_name_errors)
{
    GLint w = 0;

    glNamedRenderbufferStorage(9999, GL_RGBA8, 16, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGetNamedRenderbufferParameteriv(9999, GL_RENDERBUFFER_WIDTH, &w);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
}

GPU_TEST(dsa_rbo, multisample_storage_accepted)
{
    GLuint rb = 0;
    GLint samples = -1;

    glCreateRenderbuffers(1, &rb);
    glNamedRenderbufferStorageMultisample(rb, 4, GL_RGBA8, 32, 32);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedRenderbufferParameteriv(rb, GL_RENDERBUFFER_SAMPLES, &samples);
    CHECK_MSG(samples >= 0, "samples came back %d", samples);

    glDeleteRenderbuffers(1, &rb);
}

/* ---------- DSA framebuffers ---------- */

GPU_TEST(dsa_fbo, create_attach_and_check_without_binding)
{
    GLuint fbo = 0, tex = 0;
    GLenum status;

    glCreateFramebuffers(1, &fbo);
    CHECK_MSG(fbo != 0, "glCreateFramebuffers gave 0");

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, FW, FH);

    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, tex, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    status = glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER);
    CHECK_MSG(status == GL_FRAMEBUFFER_COMPLETE,
              "named framebuffer status 0x%x, want COMPLETE", status);

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(dsa_fbo, binding_is_left_alone_by_dsa_calls)
{
    GLuint a = 0, b = 0, tex = 0;
    GLint bound = -1;

    glGenFramebuffers(1, &a);
    glCreateFramebuffers(1, &b);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, FW, FH);

    glBindFramebuffer(GL_FRAMEBUFFER, a);

    // operating on b must not disturb the binding to a
    glNamedFramebufferTexture(b, GL_COLOR_ATTACHMENT0, tex, 0);
    glCheckNamedFramebufferStatus(b, GL_FRAMEBUFFER);

    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &bound);
    CHECK_MSG(bound == (GLint)a, "binding moved to %d, expected %u", bound, a);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &a);
    glDeleteFramebuffers(1, &b);
    glDeleteTextures(1, &tex);
    mgl_drain_errors();
}

GPU_TEST(dsa_fbo, named_renderbuffer_attachment)
{
    GLuint fbo = 0, rb = 0;

    glCreateFramebuffers(1, &fbo);
    glCreateRenderbuffers(1, &rb);
    glNamedRenderbufferStorage(rb, GL_RGBA8, 32, 32);

    glNamedFramebufferRenderbuffer(fbo, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
}

GPU_TEST(dsa_fbo, parameters_roundtrip)
{
    GLuint fbo = 0;
    GLint v = 0;

    glCreateFramebuffers(1, &fbo);

    glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_WIDTH, 128);
    glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_HEIGHT, 96);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetNamedFramebufferParameteriv(fbo, GL_FRAMEBUFFER_DEFAULT_WIDTH, &v);
    CHECK_EQ_INT(v, 128);

    glGetNamedFramebufferParameteriv(fbo, GL_FRAMEBUFFER_DEFAULT_HEIGHT, &v);
    CHECK_EQ_INT(v, 96);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_WIDTH, -1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteFramebuffers(1, &fbo);
}

GPU_TEST(dsa_fbo, draw_and_read_buffer_selection)
{
    GLuint fbo = 0, tex = 0;
    static const GLenum bufs[] = { GL_COLOR_ATTACHMENT0 };

    glCreateFramebuffers(1, &fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, FW, FH);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, tex, 0);

    glNamedFramebufferDrawBuffer(fbo, GL_COLOR_ATTACHMENT0);
    mgl_drain_errors();

    glNamedFramebufferDrawBuffers(fbo, 1, bufs);
    mgl_drain_errors();

    glNamedFramebufferReadBuffer(fbo, GL_COLOR_ATTACHMENT0);
    mgl_drain_errors();

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

GPU_TEST(dsa_fbo, unknown_name_errors)
{
    GLint v = 0;

    glNamedFramebufferParameteri(9999, GL_FRAMEBUFFER_DEFAULT_WIDTH, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGetNamedFramebufferParameteriv(9999, GL_FRAMEBUFFER_DEFAULT_WIDTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
}

/* ---------- invalidate ---------- */

GPU_TEST(fbo_invalidate, accepts_valid_input)
{
    MGLTestTarget t;
    static const GLenum att[] = { GL_COLOR_ATTACHMENT0 };

    if (!mgl_target_create(&t, FW, FH, GL_RGBA8, 0)) SKIP("no target");

    mgl_target_bind(&t);

    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, att);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glInvalidateSubFramebuffer(GL_FRAMEBUFFER, 1, att, 0, 0, 8, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    mgl_target_destroy(&t);
}

GPU_TEST(fbo_invalidate, rejects_bad_input)
{
    static const GLenum att[] = { GL_COLOR_ATTACHMENT0 };

    glInvalidateFramebuffer(0x9999, 1, att);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glInvalidateFramebuffer(GL_FRAMEBUFFER, -1, att);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glInvalidateSubFramebuffer(GL_FRAMEBUFFER, 1, att, 0, 0, -1, 8);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
}

/* ---------- attachment queries ---------- */

GPU_TEST(fbo_query, attachment_object_type_and_name)
{
    MGLTestTarget t;
    GLint type = 0, name = 0;

    if (!mgl_target_create(&t, FW, FH, GL_RGBA8, 0)) SKIP("no target");

    mgl_target_bind(&t);

    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);

    CHECK_MSG(type == GL_TEXTURE, "attachment type 0x%x, want GL_TEXTURE", type);
    CHECK_MSG(name == (GLint)t.color, "attachment name %d, want %u", name, t.color);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    mgl_target_destroy(&t);
}

GPU_TEST(fbo_query, default_framebuffer_attachment_is_queryable)
{
    GLint type = -1;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_BACK_LEFT,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);

    CHECK_MSG(type == GL_FRAMEBUFFER_DEFAULT, "default attachment type 0x%x", type);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(fbo_query, framebuffer_parameters_on_bound_object)
{
    GLuint fbo = 0;
    GLint v = 0;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, 64);
    glGetFramebufferParameteriv(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, &v);

    CHECK_EQ_INT(v, 64);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetFramebufferParameteriv(GL_FRAMEBUFFER, 0x9999, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
}

GPU_TEST(fbo_query, bad_framebuffer_target_errors)
{
    GLint v = 0;

    glGetFramebufferParameteriv(0x9999, GL_FRAMEBUFFER_DEFAULT_WIDTH, &v);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glFramebufferParameteri(0x9999, GL_FRAMEBUFFER_DEFAULT_WIDTH, 16);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
}

GPU_TEST(fbo_query, bad_texture_target_errors_not_aborts)
{
    GLuint fbo = 0, tex = 0;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 16, 16);

    // GL_TEXTURE_3D is not a legal textarget for FramebufferTexture2D
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_3D, tex, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

/* Two textures take turns on one framebuffer; each keeps what it was given. */
GPU_TEST(framebuffer, swapped_attachments_keep_their_contents)
{
    GLuint tex[2], fbo = 0;

    glGenTextures(2, tex);

    for (int i = 0; i < 2; i++)
    {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    }

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 8, 8);

    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[0], 0);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[1], 0);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    GLubyte px[4];

    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[0], 0);
    glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 255 && px[1] == 0, "first texture reads %u %u %u", px[0], px[1], px[2]);

    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[1], 0);
    glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 0 && px[1] == 255, "second texture reads %u %u %u", px[0], px[1], px[2]);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
}

/* The same with a draw rather than a clear, the way the base vertex tests do it. */
GPU_TEST(framebuffer, swapped_attachments_keep_what_was_drawn)
{
    static const char *vs =
        "#version 430 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *fs =
        "#version 430 core\n"
        "uniform vec4 c;\n"
        "out vec4 o;\n"
        "void main() { o = c; }\n";
    char log[1024] = "";
    GLuint prog = mgl_build_program(vs, fs, log, sizeof log);

    CHECK_MSG(prog != 0, "program did not build: %s", log);
    if (!prog)
        return;

    GLuint tex[2], fbo = 0, vbo = 0;
    GLuint vao = mgl_fullscreen_quad(&vbo);

    glGenTextures(2, tex);

    for (int i = 0; i < 2; i++)
    {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 8, 8);
    }

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 8, 8);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);

    for (int i = 0; i < 2; i++)
    {
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[i], 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glUniform4f(glGetUniformLocation(prog, "c"), i ? 0.0f : 1.0f, i ? 1.0f : 0.0f, 0.0f, 1.0f);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    GLubyte px[4];

    for (int i = 0; i < 2; i++)
    {
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[i], 0);
        glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
        CHECK_MSG(px[i ? 1 : 0] == 255 && px[i ? 0 : 1] == 0,
                  "texture %d reads %u %u %u", i, px[0], px[1], px[2]);
    }

    glUseProgram(0);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
}

/* ---------- completeness is actually worked out ---------- */

// glCheckFramebufferStatus answered COMPLETE for everything, and read colour
// attachment 0's texture whether or not one was there.

static GLuint tex2D(GLenum internalformat, GLsizei w, GLsizei h)
{
    GLuint t = 0;

    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexStorage2D(GL_TEXTURE_2D, 1, internalformat, w, h);

    return t;
}

GPU_TEST(framebuffer_status, nothing_attached_is_missing_an_attachment)
{
    GLuint fbo = 0;

    glCreateFramebuffers(1, &fbo);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER),
                  GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT);

    // unless the defaults say how big it is
    glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_WIDTH, 16);
    glNamedFramebufferParameteri(fbo, GL_FRAMEBUFFER_DEFAULT_HEIGHT, 16);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    glDeleteFramebuffers(1, &fbo);
}

GPU_TEST(framebuffer_status, a_depth_image_in_a_colour_slot_is_incomplete)
{
    GLuint fbo = 0, depth = tex2D(GL_DEPTH_COMPONENT24, 16, 16);

    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, depth, 0);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER),
                  GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT);

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &depth);
}

GPU_TEST(framebuffer_status, a_layer_past_the_end_is_incomplete)
{
    GLuint fbo = 0, arr = 0;

    glGenTextures(1, &arr);
    glBindTexture(GL_TEXTURE_2D_ARRAY, arr);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 16, 16, 2);

    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTextureLayer(fbo, GL_COLOR_ATTACHMENT0, arr, 0, 1);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    glNamedFramebufferTextureLayer(fbo, GL_COLOR_ATTACHMENT0, arr, 0, 2);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER),
                  GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT);

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &arr);
}

GPU_TEST(framebuffer_status, a_layered_and_a_flat_attachment_do_not_mix)
{
    GLuint fbo = 0, arr = 0, flat = tex2D(GL_RGBA8, 16, 16);

    glGenTextures(1, &arr);
    glBindTexture(GL_TEXTURE_2D_ARRAY, arr);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 16, 16, 2);

    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, arr, 0);   // every layer
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT1, flat, 0);
    CHECK_EQ_UINT(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER),
                  GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS);

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &arr);
    glDeleteTextures(1, &flat);
}

GPU_TEST(framebuffer_status, clearing_an_incomplete_framebuffer_is_an_error_not_a_crash)
{
    GLuint fbo = 0;
    static const GLfloat red[4] = { 1, 0, 0, 1 };

    glCreateFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    glClear(GL_COLOR_BUFFER_BIT);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_FRAMEBUFFER_OPERATION);

    glClearBufferfv(GL_COLOR, 0, red);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_FRAMEBUFFER_OPERATION);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
}

// Metal pairs a packed depth-stencil image only with itself, so depth from
// one image and stencil from another went on to a pipeline Metal's own
// validation aborts the process over. GL lets the driver answer UNSUPPORTED,
// and a draw into it has to be refused.
GPU_TEST(framebuffer_status, depth_and_stencil_from_different_images_are_unsupported)
{
    GLuint fbo = 0, rb[3] = { 0 }, vao, vbo, prog;
    char log[512];

    prog = mgl_build_program("#version 430 core\nlayout(location = 0) in vec2 p;\n"
                             "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n",
                             "#version 430 core\nout vec4 o;\nvoid main() { o = vec4(1.0); }\n",
                             log, sizeof log);

    glGenRenderbuffers(3, rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[0]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 16, 16);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[1]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 16, 16);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[2]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, 16, 16);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb[2]);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_UNSUPPORTED);

    vao = mgl_fullscreen_quad(&vbo);
    glUseProgram(prog);
    glViewport(0, 0, 16, 16);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_FRAMEBUFFER_OPERATION);

    // the same packed image in both slots is fine
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(3, rb);
}

// A renderbuffer deleted while attached to a framebuffer that is not bound
// was freed and left behind in that framebuffer, and the next status check
// read through the dangling pointer.
GPU_TEST(framebuffer_status, deleting_an_attached_renderbuffer_leaves_no_dangling_image)
{
    GLuint fbo = 0, rb = 0;

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 16, 16);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteRenderbuffers(1, &rb);

    // allocations that would reuse the freed memory
    for (int i = 0; i < 64; i++)
    {
        GLuint t = 0;

        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
        glDeleteTextures(1, &t);
    }

    // GL keeps the image alive for a framebuffer that was not bound when it
    // was deleted, so it is still complete -- and still reads real memory
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
    mgl_drain_errors();

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
}

// A texture deleted while attached to the bound framebuffer leaves it, as GL
// says, and the next pass has nothing stale to set up. The pass raised
// GL_INVALID_FRAMEBUFFER_OPERATION, and the next glGetError reported it.
GPU_TEST(framebuffer, deleting_an_attached_texture_detaches_it)
{
    GLuint fbo, tex, status_tex;
    GLint name = -1;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32UI, 16, 16);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glClearBufferuiv(GL_COLOR, 0, (const GLuint[]){ 1, 0, 0, 0 });
    glFinish();

    glDeleteTextures(1, &tex);
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
    CHECK_EQ_INT(name, 0);

    // anything that sets up a pass now
    glGenTextures(1, &status_tex);
    glFinish();
    glDeleteFramebuffers(1, &fbo);
    glFinish();
    glDeleteTextures(1, &status_tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

// A blit naming colour between framebuffers with no colour image leaves the
// colour bit out and still copies depth, GL 4.6 18.3.1. It raised
// GL_INVALID_FRAMEBUFFER_OPERATION and copied nothing.
GPU_TEST(framebuffer, a_blit_without_colour_images_ignores_the_colour_bit)
{
    GLuint fbo[2], rbo[2];
    GLfloat depth = -1.0f;

    glGenFramebuffers(2, fbo);
    glGenRenderbuffers(2, rbo);

    for (int i = 0; i < 2; i++)
    {
        glBindRenderbuffer(GL_RENDERBUFFER, rbo[i]);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 8, 8);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rbo[i]);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glClearDepth(i == 0 ? 0.25 : 1.0);
        glClear(GL_DEPTH_BUFFER_BIT);
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]);
    glBlitFramebuffer(0, 0, 8, 8, 0, 0, 8, 8, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[1]);
    glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
    CHECK_MSG(depth > 0.24f && depth < 0.26f, "depth read %g, want 0.25", depth);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearDepth(1.0);
    glDeleteFramebuffers(2, fbo);
    glDeleteRenderbuffers(2, rbo);
}

// A blit obeys the scissor test, GL 4.6 18.3.1
GPU_TEST(framebuffer, a_blit_obeys_the_scissor)
{
    GLuint fbo[2], tex[2];
    GLubyte inside[4] = { 0 }, outside[4] = { 0 };

    glGenFramebuffers(2, fbo);
    glGenTextures(2, tex);

    for (int i = 0; i < 2; i++)
    {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 8, 8);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[i], 0);
        glClearColor(0.0f, i == 0 ? 1.0f : 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 4, 4);
    glBlitFramebuffer(0, 0, 8, 8, 0, 0, 8, 8, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glDisable(GL_SCISSOR_TEST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[1]);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, inside);
    glReadPixels(6, 6, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, outside);
    CHECK_MSG(inside[1] == 255, "inside the scissor green is %d, want 255", inside[1]);
    CHECK_MSG(outside[1] == 0, "outside the scissor green is %d, want 0", outside[1]);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(0, 0, 0, 0);
    glDeleteFramebuffers(2, fbo);
    glDeleteTextures(2, tex);
}

// GL_CLAMP_READ_COLOR starts as GL_FIXED_ONLY, which clamps a signed
// normalised buffer's colours to [0, 1] when read as floats
GPU_TEST(framebuffer, reads_from_snorm_clamp_by_default)
{
    GLuint fbo, tex;
    GLint mode = 0;
    GLfloat v = 99.0f;

    glGetIntegerv(GL_CLAMP_READ_COLOR, &mode);
    CHECK_EQ_INT(mode, GL_FIXED_ONLY);

    glGenFramebuffers(1, &fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8_SNORM, 4, 4);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glClearColor(-0.5f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glReadPixels(1, 1, 1, 1, GL_RED, GL_FLOAT, &v);
    CHECK_MSG(v == 0.0f, "clamped read gave %g, want 0", v);

    glClampColor(GL_CLAMP_READ_COLOR, GL_FALSE);
    glReadPixels(1, 1, 1, 1, GL_RED, GL_FLOAT, &v);
    CHECK_MSG(v < -0.49f && v > -0.51f, "unclamped read gave %g, want -0.5", v);
    glClampColor(GL_CLAMP_READ_COLOR, GL_FIXED_ONLY);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(0, 0, 0, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// Clearing one level and layer of a mipmapped depth-stencil array must reach
// the texture itself, not just a view of it.
GPU_TEST(framebuffer, depth_stencil_array_layers_clear_into_the_texture)
{
    static const GLint picks[2][2] = { { 0, 0 }, { 1, 0 } };
    static GLuint texels[256 * 256];
    GLuint tex, fbo;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 8, GL_DEPTH24_STENCIL8, 256, 256, 1);
    glCreateFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    for (int k = 0; k < 2; k++)
    {
        GLint level = picks[k][0], layer = picks[k][1], size = 256 >> level, st = -1;
        GLfloat d = -1;

        glNamedFramebufferTextureLayer(fbo, GL_DEPTH_STENCIL_ATTACHMENT, tex, level, layer);
        glClearDepth(0.5);
        glClearStencil(7 + k);
        glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        glReadPixels(0, 0, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
        glReadPixels(0, 0, 1, 1, GL_STENCIL_INDEX, GL_INT, &st);
        CHECK_MSG(st == 7 + k && fabsf(d - 0.5f) < 0.01f, "level %d layer %d read depth %g stencil %d, want 0.5 and %d",
                  level, layer, d, st, 7 + k);

        glGetTexImage(GL_TEXTURE_2D_ARRAY, level, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, texels);
        CHECK_MSG((texels[layer * size * size] & 0xff) == (GLuint)(7 + k),
                  "level %d layer %d holds stencil %u, want %d", level, layer, texels[layer * size * size] & 0xff, 7 + k);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// Blits into and out of the default framebuffer, from a multisampled image
// too, keep the picture the right way up
GPU_TEST(framebuffer, blits_reach_the_default_framebuffer)
{
    for (int ms = 0; ms < 2; ms++)
    {
        GLenum target = ms ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
        GLuint tex[2], fbo[2];
        GLubyte low[4] = { 0 }, high[4] = { 0 };

        glGenTextures(2, tex);
        glGenFramebuffers(2, fbo);
        glBindTexture(target, tex[0]);
        if (ms)
            glTexStorage2DMultisample(target, 2, GL_RGBA8, 32, 32, GL_TRUE);
        else
            glTexStorage2D(target, 1, GL_RGBA8, 32, 32);
        glBindTexture(GL_TEXTURE_2D, tex[1]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 32, 32);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, tex[0], 0);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[1]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[1], 0);

        // red below the middle, green above
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
        glEnable(GL_SCISSOR_TEST);
        glScissor(0, 0, 32, 16);
        glClearColor(1, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glScissor(0, 16, 32, 16);
        glClearColor(0, 1, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);

        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[0]);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, 32, 32, 0, 0, 32, 32, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glReadPixels(8, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, low);
        glReadPixels(8, 28, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, high);
        CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
        CHECK_MSG(low[0] == 255 && low[1] == 0 && high[0] == 0 && high[1] == 255,
                  "samples %d: window read %u,%u low and %u,%u high", ms ? 2 : 1, low[0], low[1], high[0], high[1]);

        // and back out into a texture
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]);
        glBlitFramebuffer(0, 0, 32, 32, 0, 0, 32, 32, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[1]);
        glReadPixels(8, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, low);
        glReadPixels(8, 28, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, high);
        CHECK_MSG(low[0] == 255 && high[1] == 255, "samples %d: copied back %u low and %u high",
                  ms ? 2 : 1, low[0], high[1]);

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(2, fbo);
        glDeleteTextures(2, tex);
    }
    glClearColor(0, 0, 0, 0);
}

// A stretched blit into another format keeps the bottom row at the bottom
GPU_TEST(framebuffer, stretched_blits_keep_rows_in_order)
{
    GLuint tex[2], fbo[2];
    GLubyte low[4] = { 0 }, high[4] = { 0 };

    glGenTextures(2, tex);
    glGenFramebuffers(2, fbo);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 32, 32);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, 64, 64);
    for (int i = 0; i < 2; i++)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[i], 0);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 32, 16);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(0, 16, 32, 16);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]);
    glBlitFramebuffer(0, 0, 32, 32, 0, 0, 64, 64, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo[1]);
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, low);
    glReadPixels(8, 56, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, high);
    CHECK_MSG(low[0] == 255 && low[1] == 0 && high[0] == 0 && high[1] == 255,
              "read %u,%u at the bottom and %u,%u at the top", low[0], low[1], high[0], high[1]);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(2, fbo);
    glDeleteTextures(2, tex);
    glClearColor(0, 0, 0, 0);
}

// Each sample of a multisampled stencil texture keeps the value its own
// draw wrote, through the sample mask, and texelFetch reads it back
GPU_TEST(framebuffer, multisampled_stencil_keeps_each_sample)
{
    static const char *vs =
        "#version 330 core\nlayout(location = 0) in vec2 p;\nvoid main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *fs_any = "#version 330 core\nout vec4 o;\nvoid main() { o = vec4(1.0); }\n";
    static const char *fs_check =
        "#version 330 core\nuniform usampler2DMS s;\nout vec4 o;\n"
        "void main() { o = vec4(float(texelFetch(s, ivec2(0), 0).r), float(texelFetch(s, ivec2(0), 1).r),\n"
        "                       float(texelFetch(s, ivec2(0), 2).r), float(texelFetch(s, ivec2(0), 3).r)) / 255.0; }\n";
    static const GLubyte ref[4] = { 0, 64, 128, 255 };
    char log[1024] = "";
    GLuint draw = mgl_build_program(vs, fs_any, log, sizeof log);
    GLuint check = mgl_build_program(vs, fs_check, log, sizeof log);
    GLuint tex, fbo, vao, vbo;
    MGLTestTarget target;
    GLubyte px[4];
    unsigned char *img;

    CHECK_MSG(draw && check, "did not build: %s", log);
    if (!draw || !check || !mgl_target_create(&target, 2, 2, GL_RGBA8, 0))
        return;

    vao = mgl_fullscreen_quad(&vbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, tex);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_STENCIL_INDEX8, 2, 2, GL_TRUE);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D_MULTISAMPLE, tex, 0);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    glUseProgram(draw);
    glViewport(0, 0, 2, 2);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glEnable(GL_STENCIL_TEST);
    glClearStencil(1);
    glClear(GL_STENCIL_BUFFER_BIT);
    glEnable(GL_SAMPLE_MASK);
    for (int s = 0; s < 4; s++)
    {
        glSampleMaski(0, 1u << s);
        glStencilFunc(GL_ALWAYS, ref[s], ~0u);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glDisable(GL_SAMPLE_MASK);
    glDisable(GL_STENCIL_TEST);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glClearStencil(0);

    mgl_target_bind(&target);
    glUseProgram(check);
    glUniform1i(glGetUniformLocation(check, "s"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    img = mgl_read_rgba8(&target);
    mgl_pixel_at(img, &target, 0, 0, px);
    free(img);
    CHECK_MSG(px[0] == 0 && px[1] == 64 && px[2] == 128 && px[3] == 255,
              "samples read %u %u %u %u, want 0 64 128 255", px[0], px[1], px[2], px[3]);

    glUseProgram(0);
    glSampleMaski(0, ~0u);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(draw);
    glDeleteProgram(check);
    mgl_target_destroy(&target);
}

// gl_FragCoord counts from the bottom left on the default framebuffer too
GPU_TEST(framebuffer, default_framebuffer_frag_coord_from_bottom)
{
    static const char *vs =
        "#version 420 core\nlayout(location = 0) in vec2 p;\nvoid main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *fs =
        "#version 420 core\nout vec4 o;\nvoid main() { o = vec4(gl_FragCoord.xy / 255.0, 0.0, 1.0); }\n";
    char log[512] = "";
    GLuint prog = mgl_build_program(vs, fs, log, sizeof log), vao, vbo;
    GLubyte px[4] = { 0 };

    CHECK_MSG(prog != 0, "did not build: %s", log);
    if (!prog)
        return;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, 8, 8);
    glUseProgram(prog);
    vao = mgl_fullscreen_quad(&vbo);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glReadPixels(3, 5, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 4 && px[1] == 6, "pixel (3, 5) saw gl_FragCoord %u, %u, want 3.5, 5.5", px[0], px[1]);

    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
}

GPU_TEST(framebuffer, a_level_the_texture_lacks_is_incomplete_not_an_error)
{
    GLuint tex, fbo;

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    mgl_drain_errors();

    // 16x16 has levels 0 to 4; 6 is still a level some 2D texture can have
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 6);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT);

    // past log2 of the largest size is an error
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 30);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    // and an immutable texture has only the levels it was given
    GLuint fixed;
    glGenTextures(1, &fixed);
    glBindTexture(GL_TEXTURE_2D, fixed);
    glTexStorage2D(GL_TEXTURE_2D, 2, GL_RGBA8, 16, 16);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fixed, 2);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glDeleteTextures(1, &fixed);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

GPU_TEST(framebuffer, adding_a_level_keeps_what_was_copied)
{
    GLuint src, tex, fbo;
    GLubyte px[4 * 4 * 4] = { 0 };

    glGenTextures(1, &src);
    glBindTexture(GL_TEXTURE_2D, src);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, src, 0);
    glViewport(0, 0, 4, 4);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 4, 4, 0);

    // a new level keeps what was copied into the old one
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 0 && px[1] == 255 && px[3] == 255, "level 0 reads %d %d %d %d", px[0], px[1], px[2], px[3]);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &src);
    glDeleteTextures(1, &tex);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
}

GPU_TEST(framebuffer, a_linear_blit_of_depth_is_an_error)
{
    mgl_drain_errors();
    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 8, 8, GL_DEPTH_BUFFER_BIT, GL_LINEAR);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 8, 8, GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_LINEAR);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
}

GPU_TEST(framebuffer, blits_depth_and_stencil_out_of_the_window)
{
    GLuint tex, fbo, packed[16] = { 0 };

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, 4, 4);
    glClearDepth(0.25);
    glClearStencil(7);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, 4, 4, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, tex, 0);

    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, packed);
    double depth = (packed[0] >> 8) / 16777215.0;
    CHECK_MSG(depth > 0.24 && depth < 0.26 && (packed[0] & 0xff) == 7, "reads depth %f stencil %u", depth,
              packed[0] & 0xff);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    glClearDepth(1.0);
    glClearStencil(0);
}

GPU_TEST(framebuffer, layer_and_default_size_rules)
{
    GLuint tex[2], fbo;
    GLint most = 0;

    glGenTextures(2, tex);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, tex[1]);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, 4, 4, GL_TRUE);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    mgl_drain_errors();

    // only a texture with layers or faces takes a layer
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex[0], 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex[1], 0, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glGetIntegerv(GL_MAX_FRAMEBUFFER_WIDTH, &most);
    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, most);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, most + 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);
    glGetIntegerv(GL_MAX_FRAMEBUFFER_SAMPLES, &most);
    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_SAMPLES, most + 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, tex);
}

static GLuint colorFbo(GLenum target, GLenum internalformat, GLsizei w, GLsizei h, GLuint *tex)
{
    GLuint fbo;

    glGenTextures(1, tex);
    glBindTexture(GL_TEXTURE_2D, *tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, internalformat, w, h);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(target, fbo);
    glFramebufferTexture2D(target, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
    return fbo;
}

GPU_TEST(framebuffer, blit_format_rules_and_mirroring)
{
    GLuint tex[3], fbo[3];
    GLubyte px[4 * 4 * 4];

    fbo[0] = colorFbo(GL_READ_FRAMEBUFFER, GL_RGBA8, 4, 4, &tex[0]);
    fbo[1] = colorFbo(GL_DRAW_FRAMEBUFFER, GL_RGBA8, 4, 4, &tex[1]);

    // the left column of the source red, the rest black
    for (int i = 0; i < 16; i++)
    {
        px[i * 4 + 0] = i % 4 == 0 ? 255 : 0;
        px[i * 4 + 1] = px[i * 4 + 2] = 0;
        px[i * 4 + 3] = 255;
    }
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);

    // a destination given right to left mirrors the copy
    glBlitFramebuffer(0, 0, 4, 4, 4, 0, 0, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[3 * 4] == 255 && px[0] == 0, "right column %d, left column %d", px[3 * 4], px[0]);

    // integer and normalised colour do not mix, and integers are not filtered
    fbo[2] = colorFbo(GL_DRAW_FRAMEBUFFER, GL_RGBA32UI, 4, 4, &tex[2]);
    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[2]);
    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 2, 2, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(3, fbo);
    glDeleteTextures(3, tex);
}

GPU_TEST(framebuffer, scissored_clears_keep_the_earlier_clear)
{
    GLubyte px[8 * 8 * 4];

    // the window's framebuffer
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 2, 2);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(6, 6, 2, 2);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // wholly off the target, so nothing
    glScissor(-20, -20, 10, 10);
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);

    glReadPixels(0, 0, 8, 8, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 255 && px[1] == 0, "corner %d %d %d", px[0], px[1], px[2]);
    CHECK_MSG(px[(4 * 8 + 4) * 4 + 1] == 255 && px[(4 * 8 + 4) * 4 + 2] == 0, "middle %d %d %d",
              px[(4 * 8 + 4) * 4], px[(4 * 8 + 4) * 4 + 1], px[(4 * 8 + 4) * 4 + 2]);
    CHECK_MSG(px[(7 * 8 + 7) * 4 + 2] == 255, "far corner %d %d %d", px[(7 * 8 + 7) * 4],
              px[(7 * 8 + 7) * 4 + 1], px[(7 * 8 + 7) * 4 + 2]);

    glClearColor(0, 0, 0, 0);
}

GPU_TEST(framebuffer, read_and_bind_rules)
{
    GLuint tex, rbo, fbo = 0;
    GLint bound = -1;
    GLubyte px[4];

    glBindFramebuffer(GL_RENDERBUFFER, 0);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_ENUM);
    glDeleteFramebuffers(-1, &fbo);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    // a multisampled framebuffer is read through a blit
    glGenRenderbuffers(1, &rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, rbo);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, 4, 4);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_OPERATION);

    // deleting the bound framebuffer binds the window
    glDeleteFramebuffers(1, &fbo);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &bound);
    CHECK_EQ_INT(bound, 0);

    // too big for any texture
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA8_ETC2_EAC, 16385 * 4, 4, 0, 16385 * 16, NULL);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_INVALID_VALUE);

    glDeleteTextures(1, &tex);
    glDeleteRenderbuffers(1, &rbo);
}

GPU_TEST(framebuffer, rgb_formats_keep_alpha_at_one)
{
    GLuint rbo, fbo;
    GLubyte px[4] = { 0 };
    GLint most = 0, levels = 0;

    glGenRenderbuffers(1, &rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, rbo);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGB8, 4, 4);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo);

    glClearColor(1, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_MSG(px[0] == 255 && px[3] == 255, "reads %d %d %d %d", px[0], px[1], px[2], px[3]);

    // the smallest level a texture could have can be attached
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &most);
    for (GLint m = most; m > 1; m >>= 1)
        levels++;
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, tex, levels);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glClearColor(0, 0, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rbo);
    glDeleteTextures(1, &tex);
}

GPU_TEST(framebuffer, a_depth_only_blit_keeps_the_stencil)
{
    GLuint rb[2], fbo[2];
    GLubyte st = 0;

    glGenRenderbuffers(2, rb);
    glGenFramebuffers(2, fbo);
    for (int i = 0; i < 2; i++)
    {
        glBindRenderbuffer(GL_RENDERBUFFER, rb[i]);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 4, 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb[i]);
        glClearStencil(i ? 7 : 3);
        glClearDepth(i ? 1.0 : 0.25);
        glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]);
    glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[1]);
    glReadPixels(1, 1, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &st);
    CHECK_EQ_INT(st, 7);

    glClearStencil(0);
    glClearDepth(1.0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(2, fbo);
    glDeleteRenderbuffers(2, rb);
}

// a framebuffer with no attachments and a sample count Metal lacks still draws
GPU_TEST(framebuffer, no_attachments_with_three_samples_draws)
{
    static const char *VS =
        "#version 450 core\n"
        "void main() {\n"
        "    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0;\n"
        "    gl_Position = vec4(p, 0.0, 1.0);\n"
        "}\n";
    static const char *FS = "#version 450 core\nout vec4 o;\nvoid main() { o = vec4(1.0); }\n";
    char log[1024] = { 0 };
    GLuint prog = mgl_build_program(VS, FS, log, sizeof log), fbo, vao, q;
    GLuint passed = 0;
    GLint samples = 0;

    CHECK_MSG(prog != 0, "%s", log);
    if (!prog)
        return;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, 32);
    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_HEIGHT, 32);
    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_SAMPLES, 3);
    CHECK_EQ_UINT(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
    glGetIntegerv(GL_SAMPLES, &samples);
    CHECK(samples >= 3);

    glViewport(0, 0, 32, 32);
    glUseProgram(prog);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenQueries(1, &q);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, q);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEndQuery(GL_ANY_SAMPLES_PASSED);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &passed);
    CHECK_EQ_UINT(passed, 1);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glDeleteQueries(1, &q);
    glDeleteVertexArrays(1, &vao);
    glUseProgram(0);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
}

GPU_TEST(framebuffer, draws_into_an_rgb9_e5_renderbuffer)
{
    static const char *VS =
        "#version 450 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *FS = "#version 450 core\nout vec4 o;\nvoid main() { o = vec4(0.5, 0.25, 2.0, 1.0); }\n";
    char log[1024] = { 0 };
    GLuint prog = mgl_build_program(VS, FS, log, sizeof log), rbo, fbo, vao, vbo;
    GLfloat px[3] = { 0 };

    CHECK_MSG(prog != 0, "%s", log);
    if (!prog)
        return;

    glGenRenderbuffers(1, &rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, rbo);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGB9_E5, 8, 8);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
    {
        glViewport(0, 0, 8, 8);
        glUseProgram(prog);
        vao = mgl_fullscreen_quad(&vbo);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glReadPixels(4, 4, 1, 1, GL_RGB, GL_FLOAT, px);
        CHECK_MSG(px[0] == 0.5f && px[1] == 0.25f && px[2] == 2.0f, "read %f %f %f", px[0], px[1], px[2]);
        glDeleteVertexArrays(1, &vao);
        glDeleteBuffers(1, &vbo);
    }
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rbo);
}

// fill a renderbuffer, delete it and make another the same size, which Metal
// tends to give the same memory
static GLuint leftover_rbo(GLsizei samples, GLuint fbo)
{
    GLuint rb = 0;

    for (int pass = 0; pass < 2; pass++)
    {
        glGenRenderbuffers(1, &rb);
        glBindRenderbuffer(GL_RENDERBUFFER, rb);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, 256, 256);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
        if (pass == 1)
            break;
        glViewport(0, 0, 256, 256);
        glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glFinish();
        glDeleteRenderbuffers(1, &rb);
    }
    return rb;
}

static int nonzero_bytes(const unsigned char *px, int n)
{
    int count = 0;

    for (int i = 0; i < n; i++)
        count += px[i] != 0;
    return count;
}

// Mac drivers hand out new render targets zeroed, and games show whatever is
// left in one they never clear (Half-Life's menu showed magenta)
GPU_TEST(rbo, new_renderbuffer_reads_zero)
{
    static unsigned char px[256 * 256 * 4];
    GLuint fbo = 0;

    glGenFramebuffers(1, &fbo);
    GLuint rb = leftover_rbo(0, fbo);

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 256, 256, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(nonzero_bytes(px, sizeof px) == 0, "%d of %d bytes not zero",
              nonzero_bytes(px, sizeof px), (int)sizeof px);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
}

GPU_TEST(rbo, new_multisample_renderbuffer_resolves_to_zero)
{
    static unsigned char px[256 * 256 * 4];
    GLuint ms_fbo = 0, fbo = 0, rb = 0;

    glGenFramebuffers(1, &ms_fbo);
    GLuint ms = leftover_rbo(4, ms_fbo);

    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 256, 256);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, ms_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glBlitFramebuffer(0, 0, 256, 256, 0, 0, 256, 256, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, 256, 256, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    CHECK_MSG(nonzero_bytes(px, sizeof px) == 0, "%d of %d bytes not zero",
              nonzero_bytes(px, sizeof px), (int)sizeof px);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteFramebuffers(1, &ms_fbo);
    glDeleteRenderbuffers(1, &rb);
    glDeleteRenderbuffers(1, &ms);
}


GPU_TEST(framebuffer, blending_is_skipped_for_an_integer_target)
{
    // GL 4.6 17.3.6: an integer colour buffer is not blended, whatever
    // GL_BLEND says. Metal aborts on a pipeline that asks for it.
    static const char *vs =
        "#version 430 core\n"
        "layout(location = 0) in vec2 p;\n"
        "void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *fs =
        "#version 430 core\n"
        "out uint o;\n"
        "void main() { o = 7u; }\n";
    char log[1024] = "";
    GLuint prog = mgl_build_program(vs, fs, log, sizeof log);

    CHECK_MSG(prog != 0, "program did not build: %s", log);
    if (!prog)
        return;

    GLuint tex = 0, fbo = 0, vbo = 0, got = 0;
    GLuint vao = mgl_fullscreen_quad(&vbo);
    const GLuint zero[4] = { 0, 0, 0, 0 };

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R16UI, 8, 8);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glViewport(0, 0, 8, 8);
    glClearBufferuiv(GL_COLOR, 0, zero);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);

    glReadPixels(4, 4, 1, 1, GL_RED_INTEGER, GL_UNSIGNED_INT, &got);
    CHECK_EQ_UINT(got, 7);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

    glUseProgram(0);
    glDeleteProgram(prog);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
}
