/*
 * test_polygon_smooth.c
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
 * GL 4.6 14.6.3 and 17.1: polygon antialiasing.
 */

#include "mgl_test.h"
#include "harness.h"

#include <stdbool.h>

static const char *kVs =
    "#version 460 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";

static const char *kFs =
    "#version 460 core\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = vec4(1.0); }\n";

// a white triangle over black, blended by its alpha, in a 32x32 target; its
// right edge runs down x = 20.3 and its left edge is a diagonal
static void drawTriangle(MGLTestTarget *t, GLuint p, bool smooth, GLubyte *px)
{
    // pixels to NDC
    static const GLfloat pos[6] = { 4 / 16.0f - 1, 4 / 16.0f - 1, 20.3f / 16 - 1, 4 / 16.0f - 1,
                                    20.3f / 16 - 1, 28 / 16.0f - 1 };
    GLuint vao, vbo;

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof pos, pos, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    glEnableVertexAttribArray(0);

    mgl_target_bind(t);
    glViewport(0, 0, 32, 32);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(p);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    (smooth ? glEnable : glDisable)(GL_POLYGON_SMOOTH);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_POLYGON_SMOOTH);
    glDisable(GL_BLEND);
    glReadPixels(0, 0, 32, 32, GL_RGBA, GL_UNSIGNED_BYTE, px);

    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);
}

GPU_TEST(polygon_smooth, edges_take_the_covered_part_of_each_pixel)
{
    GLubyte px[32 * 32 * 4];
    MGLTestTarget t;
    char log[1024];
    GLuint p = mgl_build_program(kVs, kFs, log, sizeof log);
    int partial = 0;

    CHECK_MSG(p, "%s", log);
    if (!p || !mgl_target_create(&t, 32, 32, GL_RGBA8, 0))
        return;

    drawTriangle(&t, p, true, px);
    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);

#define RED(x, y) px[((y) * 32 + (x)) * 4]
    CHECK_MSG(RED(19, 20) >= 250, "inside: %d", RED(19, 20));
    // a pixel whose centre is outside, three tenths covered, still gets a fragment
    CHECK_MSG(RED(20, 20) >= 40 && RED(20, 20) <= 115, "x 20 to 20.3 covered: %d", RED(20, 20));
    CHECK_MSG(RED(21, 20) == 0, "past the edge: %d", RED(21, 20));
    CHECK_MSG(RED(4, 20) == 0, "left of the diagonal: %d", RED(4, 20));
    // the bottom edge lies on a pixel boundary
    CHECK_MSG(RED(18, 4) >= 250 && RED(18, 3) == 0, "bottom rows %d %d", RED(18, 4), RED(18, 3));
    for (int x = 8; x < 20; x++)
        if (RED(x, 20) > 10 && RED(x, 20) < 245)
            partial++;
    CHECK_MSG(partial >= 1, "no partly covered pixel along the diagonal in row 20");

    // without smoothing a pixel is in or out by its centre
    drawTriangle(&t, p, false, px);
    CHECK_MSG(RED(20, 20) == 0 && RED(19, 20) == 255, "aliased edge %d %d", RED(20, 20), RED(19, 20));
    for (int x = 0; x < 32; x++)
        CHECK_MSG(RED(x, 20) == 0 || RED(x, 20) == 255, "aliased pixel %d is %d", x, RED(x, 20));
#undef RED

    CHECK_EQ_UINT(mgl_drain_errors(), GL_NO_ERROR);
    glDeleteProgram(p);
    mgl_target_destroy(&t);
}
