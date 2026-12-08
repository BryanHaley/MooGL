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
 * cl_interop.c
 * MGL
 *
 * For MooCL's GL sharing: the size and format of a GL buffer, texture or
 * renderbuffer, and copies of its contents, done with GL calls in a context
 * of the CGL share group. MooCL finds these with dlsym.
 */

#ifdef MGL_OPENCL

#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <stddef.h>

#include "glcorearb.h"

/* the caller's context when it is in the group, else the group's own */
typedef struct
{
    CGLContextObj ctx, was;
    int switched;
} scope_t;

static void enter(void *group, scope_t *s)
{
    s->was = CGLGetCurrentContext();
    s->switched = !s->was || CGLGetShareGroup(s->was) != group;
    // a share group is the context it started with
    s->ctx = s->switched ? (CGLContextObj)group : s->was;
    CGLLockContext(s->ctx);
    if (s->switched)
        CGLSetCurrentContext(s->ctx);
}

static void leave(scope_t *s)
{
    if (s->switched)
        CGLSetCurrentContext(s->was);
    CGLUnlockContext(s->ctx);
}

static int is_cube_face(GLenum target)
{
    return target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z;
}

/* size[] is width, height, depth or layers; a buffer has only a width, in bytes */
int MGLclObjectInfo(void *group, GLenum target, GLuint name, GLint level,
                    GLenum *internal_format, size_t size[3])
{
    scope_t s;
    int ok = 1;
    GLint w = 1, h = 1, d = 1, f = 0;

    if (!group)
        return -1;
    enter(group, &s);
    if (target == GL_ARRAY_BUFFER) {
        GLint64 bytes = 0;
        ok = glIsBuffer(name);
        if (ok)
            glGetNamedBufferParameteri64v(name, GL_BUFFER_SIZE, &bytes);
        w = (GLint)bytes;
    } else if (target == GL_RENDERBUFFER) {
        ok = glIsRenderbuffer(name);
        if (ok) {
            glGetNamedRenderbufferParameteriv(name, GL_RENDERBUFFER_WIDTH, &w);
            glGetNamedRenderbufferParameteriv(name, GL_RENDERBUFFER_HEIGHT, &h);
            glGetNamedRenderbufferParameteriv(name, GL_RENDERBUFFER_INTERNAL_FORMAT, &f);
        }
    } else {
        ok = glIsTexture(name);
        if (ok) {
            glGetTextureLevelParameteriv(name, level, GL_TEXTURE_WIDTH, &w);
            glGetTextureLevelParameteriv(name, level, GL_TEXTURE_HEIGHT, &h);
            glGetTextureLevelParameteriv(name, level, GL_TEXTURE_DEPTH, &d);
            glGetTextureLevelParameteriv(name, level, GL_TEXTURE_INTERNAL_FORMAT, &f);
            ok = w > 0;
        }
    }
    leave(&s);
    if (!ok)
        return -1;
    if (internal_format)
        *internal_format = (GLenum)f;
    size[0] = (size_t)w;
    size[1] = (size_t)h;
    size[2] = (size_t)(is_cube_face(target) ? 1 : d);
    return 0;
}

static void tight_packing(GLint saved[3], int pack)
{
    GLenum alignment = pack ? GL_PACK_ALIGNMENT : GL_UNPACK_ALIGNMENT;
    GLenum row = pack ? GL_PACK_ROW_LENGTH : GL_UNPACK_ROW_LENGTH;
    GLenum binding = pack ? GL_PIXEL_PACK_BUFFER_BINDING : GL_PIXEL_UNPACK_BUFFER_BINDING;

    glGetIntegerv(alignment, &saved[0]);
    glGetIntegerv(row, &saved[1]);
    glGetIntegerv(binding, &saved[2]);
    glPixelStorei(alignment, 1);
    glPixelStorei(row, 0);
    glBindBuffer(pack ? GL_PIXEL_PACK_BUFFER : GL_PIXEL_UNPACK_BUFFER, 0);
}

static void restore_packing(const GLint saved[3], int pack)
{
    glPixelStorei(pack ? GL_PACK_ALIGNMENT : GL_UNPACK_ALIGNMENT, saved[0]);
    glPixelStorei(pack ? GL_PACK_ROW_LENGTH : GL_UNPACK_ROW_LENGTH, saved[1]);
    glBindBuffer(pack ? GL_PIXEL_PACK_BUFFER : GL_PIXEL_UNPACK_BUFFER, (GLuint)saved[2]);
}

static void renderbuffer_copy(GLuint name, GLint w, GLint h, GLenum format, GLenum type,
                              void *data, int to_gl)
{
    GLuint fbo = 0, tex = 0, src = 0;
    GLint read_fbo = 0, internal = 0;
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);

    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferRenderbuffer(fbo, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, name);
    glNamedFramebufferReadBuffer(fbo, GL_COLOR_ATTACHMENT0);
    if (!to_gl) {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fbo);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, w, h, format, type, data);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read_fbo);
    } else {
        // a renderbuffer takes pixels only by a blit
        glGetNamedRenderbufferParameteriv(name, GL_RENDERBUFFER_INTERNAL_FORMAT, &internal);
        glCreateTextures(GL_TEXTURE_2D, 1, &tex);
        glTextureStorage2D(tex, 1, (GLenum)internal, w, h);
        glTextureSubImage2D(tex, 0, 0, 0, w, h, format, type, data);
        glCreateFramebuffers(1, &src);
        glNamedFramebufferTexture(src, GL_COLOR_ATTACHMENT0, tex, 0);
        glNamedFramebufferReadBuffer(src, GL_COLOR_ATTACHMENT0);
        glNamedFramebufferDrawBuffer(fbo, GL_COLOR_ATTACHMENT0);
        glDisable(GL_SCISSOR_TEST);
        glBlitNamedFramebuffer(src, fbo, 0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        if (scissor)
            glEnable(GL_SCISSOR_TEST);
        glDeleteFramebuffers(1, &src);
        glDeleteTextures(1, &tex);
    }
    glDeleteFramebuffers(1, &fbo);
}

/* copies the whole object, or one level or cube face of a texture, between GL
   and data, tightly packed in format and type */
int MGLclCopyObject(void *group, GLenum target, GLuint name, GLint level,
                    GLenum format, GLenum type, void *data, size_t size, int to_gl)
{
    scope_t s;
    GLint saved[3];
    size_t dims[3];

    if (MGLclObjectInfo(group, target, name, level, NULL, dims))
        return -1;
    enter(group, &s);
    if (target == GL_ARRAY_BUFFER) {
        if (to_gl)
            glNamedBufferSubData(name, 0, (GLsizeiptr)size, data);
        else
            glGetNamedBufferSubData(name, 0, (GLsizeiptr)size, data);
    } else {
        GLsizei w = (GLsizei)dims[0], h = (GLsizei)dims[1], d = (GLsizei)dims[2];
        GLint face = is_cube_face(target) ? (GLint)(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X) : 0;

        tight_packing(saved, !to_gl);
        if (target == GL_RENDERBUFFER)
            renderbuffer_copy(name, w, h, format, type, data, to_gl);
        else if (!to_gl)
            glGetTextureSubImage(name, level, 0, 0, face, w, h, d, format, type, (GLsizei)size, data);
        else if (target == GL_TEXTURE_1D)
            glTextureSubImage1D(name, level, 0, w, format, type, data);
        else if (target == GL_TEXTURE_2D || target == GL_TEXTURE_RECTANGLE
                 || target == GL_TEXTURE_1D_ARRAY)
            glTextureSubImage2D(name, level, 0, 0, w, h, format, type, data);
        else
            glTextureSubImage3D(name, level, 0, 0, face, w, h, d, format, type, data);
        restore_packing(saved, !to_gl);
    }
    // other contexts of the group see GL's copy of it
    if (to_gl)
        glFlush();
    leave(&s);
    return 0;
}

#endif /* MGL_OPENCL */
