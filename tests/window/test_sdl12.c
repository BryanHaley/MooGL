/*
 * Copyright (C) The MooGL Project
 *
 * test_sdl12.c
 * MGL
 *
 * SDL 1.2 (sdl12-compat) on MooGL's SDL2: an old-style OpenGL window, a change
 * of size, a scaled window, which draws through a framebuffer object, and the
 * plain 2D mode.
 */

#define GL_SILENCE_DEPRECATION
#include <SDL.h>
#include <SDL_opengl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;

static void check(int ok, const char *what)
{
    printf("  [%s] %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
}

static int pixelIs(int x, int y, int r, int g, int b)
{
    GLubyte p[4] = { 0 };

    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    return p[0] == r && p[1] == g && p[2] == b;
}

// red on the left half, blue on the right
static void draw(int w, int h)
{
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColor3f(1, 0, 0);
    glBegin(GL_QUADS);
    glVertex2f(-1, -1);
    glVertex2f(0, -1);
    glVertex2f(0, 1);
    glVertex2f(-1, 1);
    glEnd();
}

static void checkWindow(int w, int h, const char *what)
{
    SDL_Surface *screen = SDL_SetVideoMode(w, h, 32, SDL_OPENGL);

    if (screen)
        draw(w, h);
    check(screen && screen->w == w && screen->h == h && pixelIs(w / 4, h / 2, 255, 0, 0) &&
          pixelIs(w - 1, h - 1, 0, 0, 255), what);
    if (!screen)
        return;
    SDL_GL_SwapBuffers();
    check(glGetError() == GL_NO_ERROR, "no GL errors");
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    if (SDL_Init(SDL_INIT_VIDEO) != 0)
        return 77;

    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

    checkWindow(128, 64, "glBegin draws in an OpenGL window");
    if (fails)
    {
        printf("  %s\nFAILED\n", SDL_GetError());
        return 1;
    }

    int stencil = 0;
    check(strstr((const char *)glGetString(GL_VERSION), "MooGL") != NULL, "the context is MooGL's");
    check(SDL_GL_GetProcAddress("glClear") == (void *)glClear, "SDL_GL_GetProcAddress finds libmoogl's functions");
    check(SDL_GL_GetAttribute(SDL_GL_STENCIL_SIZE, &stencil) == 0 && stencil == 8, "it has the stencil bits asked for");

    checkWindow(200, 100, "it draws at a new size");

    // SDL reads this at each SDL_SetVideoMode
    setenv("SDL12COMPAT_WINDOW_SCALING", "2", 1);
    checkWindow(128, 64, "it draws in a window scaled up by two");
    GLint fbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING_EXT, &fbo);
    check(fbo != 0, "through SDL's framebuffer object");
    unsetenv("SDL12COMPAT_WINDOW_SCALING");

    SDL_Surface *screen = SDL_SetVideoMode(64, 64, 32, SDL_SWSURFACE);
    check(screen && SDL_FillRect(screen, NULL, SDL_MapRGB(screen->format, 0, 255, 0)) == 0 && SDL_Flip(screen) == 0,
          "the 2D mode works after OpenGL");

    SDL_Quit();

    printf("%s\n", fails ? "FAILED" : "passed");
    return fails ? 1 : 0;
}
