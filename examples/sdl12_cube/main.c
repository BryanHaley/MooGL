/*
 * Copyright (C) The MooGL Project
 *
 * A spinning cube with SDL 1.2 and glBegin, the way games of its time were
 * written, drawing through MooGL.
 */

#define GL_SILENCE_DEPRECATION
#include <SDL.h>
#include <SDL_opengl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int resize(int w, int h)
{
    if (!SDL_SetVideoMode(w, h, 0, SDL_OPENGL | SDL_RESIZABLE))
        return 0;

    // on a Mac, SDL 1.2 makes a new context here, so the state is set again
    glViewport(0, 0, w, h);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.1f, 0.1f, 0.15f, 1.0f);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-0.5 * w / h, 0.5 * w / h, -0.5, 0.5, 1.0, 10.0);
    glMatrixMode(GL_MODELVIEW);
    return 1;
}

static void cube(void)
{
    static const int faces[6][4] = {
        { 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 5, 7, 3 },
    };

    glBegin(GL_QUADS);
    for (int f = 0; f < 6; f++)
        for (int c = 0; c < 4; c++)
        {
            int v = faces[f][c];
            glColor3f(v & 1, (v >> 1) & 1, (v >> 2) & 1);
            glVertex3f(v & 1 ? 1 : -1, v & 2 ? 1 : -1, v & 4 ? 1 : -1);
        }
    glEnd();
}

int main(int argc, char **argv)
{
    int frames = 0, max_frames = 0, running = 1;

    // --frames N quits after N frames, for a quick check
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--frames"))
            max_frames = atoi(argv[i + 1]);

    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    atexit(SDL_Quit);

    SDL_WM_SetCaption("SDL 1.2 cube on MooGL", NULL);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_SWAP_CONTROL, 1);

    if (!resize(640, 480))
    {
        fprintf(stderr, "SDL_SetVideoMode: %s\n", SDL_GetError());
        return 1;
    }
    printf("%s, %s\n", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));

    while (running)
    {
        SDL_Event e;

        while (SDL_PollEvent(&e))
        {
            if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE))
                running = 0;
            else if (e.type == SDL_VIDEORESIZE)
                running = resize(e.resize.w, e.resize.h);
        }
        if (!running)
            break;

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glLoadIdentity();
        glTranslatef(0.0f, 0.0f, -5.0f);
        glRotatef(SDL_GetTicks() * 0.05f, 0.5f, 1.0f, 0.25f);
        cube();
        SDL_GL_SwapBuffers();

        if (max_frames && ++frames >= max_frames)
            running = 0;
    }
    return 0;
}
