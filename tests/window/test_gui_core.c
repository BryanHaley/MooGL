/*
 * test_gui_core.c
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
 * Window requests a GLFW application framework makes, through MooGL's GLFW:
 * a forward-compatible 4.5 core context, a stereo framebuffer, a debug
 * context and a multisampled window.
 */

#include <GL/glcorearb.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <stdio.h>
#include <string.h>

static int fails;

static void check(int ok, const char *what)
{
    printf("  [%s] %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
}

static int near(GLubyte a, int b) { return a + 3 >= b && a <= b + 3; }

static GLFWwindow *coreWindow(int stereo, int debug, int samples)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_STEREO, stereo);
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, debug);
    glfwWindowHint(GLFW_SAMPLES, samples);

    GLFWwindow *win = glfwCreateWindow(64, 64, "MooGL core window", NULL, NULL);

    if (win)
        glfwMakeContextCurrent(win);
    return win;
}

static void frameworkWindow(void)
{
    GLint major = 0, minor = 0, mask = 0, flags = 0, w = 0, h = 0;
    const GLfloat green[4] = { 0, 1, 0, 1 }, half = 0.5f;
    GLubyte p[4] = { 0 };
    GLfloat d = 0;

    printf("4.5 core window\n");
    GLFWwindow *win = coreWindow(GLFW_FALSE, GLFW_FALSE, 0);
    check(win != NULL, "a forward-compatible 4.5 core request makes a window");
    if (!win)
        return;

    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &mask);
    glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
    check(major * 10 + minor >= 45 && mask == GL_CONTEXT_CORE_PROFILE_BIT, "it is 4.5 or later, core");
    check(flags & GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT, "GL_CONTEXT_FLAGS has the forward-compatible bit");

    glfwGetFramebufferSize(win, &w, &h);
    glClearBufferfv(GL_COLOR, 0, green);
    glClearBufferfv(GL_DEPTH, 0, &half);
    glReadPixels(w / 2, h / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    glReadPixels(w / 2, h / 2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
    check(near(p[0], 0) && near(p[1], 255) && d > 0.49f && d < 0.51f && glGetError() == GL_NO_ERROR,
          "glClearBufferfv clears the window's colour and depth");
    glfwSwapBuffers(win);

    glfwDestroyWindow(win);
}

// a stereo request either fails or gets left and right back buffers
static void stereo(void)
{
    GLboolean st = GL_FALSE;

    printf("stereo\n");
    GLFWwindow *win = coreWindow(GLFW_TRUE, GLFW_FALSE, 0);
    printf("  GLFW_STEREO window %s\n", win ? "made" : "refused");
    if (win)
    {
        glGetBooleanv(GL_STEREO, &st);
        glDrawBuffer(GL_BACK_RIGHT);
        check(st == GL_TRUE && glGetError() == GL_NO_ERROR, "a stereo window has GL_STEREO and GL_BACK_RIGHT");
        glfwDestroyWindow(win);
    }

    win = coreWindow(GLFW_FALSE, GLFW_FALSE, 0);
    check(win != NULL, "a window without stereo");
    if (!win)
        return;
    glGetBooleanv(GL_STEREO, &st);
    glDrawBuffer(GL_BACK_LEFT);
    GLenum left = glGetError();
    glDrawBuffer(GL_BACK_RIGHT);
    GLenum right = glGetError();
    glDrawBuffer(GL_BACK);
    check(st == GL_FALSE && left == GL_NO_ERROR && right == GL_INVALID_OPERATION,
          "has GL_BACK_LEFT but no GL_BACK_RIGHT");
    glfwDestroyWindow(win);
}

static int messages;
static GLenum lastType;

static void GLAPIENTRY onMessage(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length,
                                 const GLchar *message, const void *user)
{
    (void)source; (void)id; (void)severity; (void)length; (void)message; (void)user;
    messages++;
    lastType = type;
}

static void debugContext(void)
{
    GLint flags = 0;

    printf("debug context\n");
    GLFWwindow *win = coreWindow(GLFW_FALSE, GLFW_TRUE, 0);
    check(win != NULL, "a GLFW_OPENGL_DEBUG_CONTEXT window");
    if (!win)
        return;

    glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
    check((flags & GL_CONTEXT_FLAG_DEBUG_BIT) && glIsEnabled(GL_DEBUG_OUTPUT) &&
          glfwGetWindowAttrib(win, GLFW_OPENGL_DEBUG_CONTEXT),
          "has GL_CONTEXT_FLAG_DEBUG_BIT and starts with GL_DEBUG_OUTPUT on");
    check(flags & GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT, "and keeps the forward-compatible bit");

    messages = 0;
    glDebugMessageCallback(onMessage, NULL);
    glEnable(0xFFFF);
    glGetError();
    check(messages > 0 && lastType == GL_DEBUG_TYPE_ERROR, "an error reaches the callback");
    glDebugMessageCallback(NULL, NULL);
    glfwDestroyWindow(win);

    win = coreWindow(GLFW_FALSE, GLFW_FALSE, 0);
    if (!win)
        return;
    glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
    check(!(flags & GL_CONTEXT_FLAG_DEBUG_BIT) && !glIsEnabled(GL_DEBUG_OUTPUT),
          "a plain window has neither");
    glfwDestroyWindow(win);
}

static const char *vs =
    "#version 450 core\n"
    "const vec2 p[3] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1));\n"
    "void main() { gl_Position = vec4(p[gl_VertexID], 0, 1); }\n";

static const char *fs =
    "#version 450 core\n"
    "out vec4 color;\n"
    "void main() { color = vec4(0, 1, 0, 1); }\n";

static GLuint program(void)
{
    GLuint p = glCreateProgram();
    const char *src[2] = { vs, fs };
    GLenum stage[2] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER };

    for (int i = 0; i < 2; i++)
    {
        GLuint s = glCreateShader(stage[i]);
        glShaderSource(s, 1, &src[i], NULL);
        glCompileShader(s);
        glAttachShader(p, s);
        glDeleteShader(s);
    }
    glLinkProgram(p);
    return p;
}

// 8 samples asked for: the edge of a triangle blends with the background
static void multisampled(void)
{
    static GLubyte px[512 * 4];
    GLint samples = 0, buffers = 0, w = 0, h = 0;
    GLuint vao, prog;
    int blended = 0;

    printf("multisampling\n");
    GLFWwindow *win = coreWindow(GLFW_FALSE, GLFW_FALSE, 8);
    check(win != NULL, "a GLFW_SAMPLES 8 window");
    if (!win)
        return;

    glGetIntegerv(GL_SAMPLES, &samples);
    glGetIntegerv(GL_SAMPLE_BUFFERS, &buffers);
    printf("  GL_SAMPLES %d\n", samples);
    check(samples > 1 && buffers == 1, "is multisampled");

    glfwGetFramebufferSize(win, &w, &h);
    if (w > 512)
        w = 512;
    prog = program();
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(prog);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // the edge y = x crosses this row at x = h / 2
    glReadPixels(0, h / 2, w, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    for (int x = 0; x < w; x++)
        blended += px[x * 4 + 1] > 20 && px[x * 4 + 1] < 235;
    check(blended > 0 && px[(w - 2) * 4 + 1] > 250 && px[4 + 1] < 5 && glGetError() == GL_NO_ERROR,
          "a triangle's edge is blended");

    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);
    glfwDestroyWindow(win);
}

int main(void)
{
    if (!glfwInit())
    {
        printf("no GLFW\nFAILED\n");
        return 1;
    }

    frameworkWindow();
    stereo();
    debugContext();
    multisampled();

    glfwTerminate();
    printf("%s\n", fails ? "FAILED" : "passed");
    return fails;
}
