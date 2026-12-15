/*
 * test_gui_legacy.c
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
 * Old GLUT and GLU programs in a GLUT window: single and double buffering,
 * quadrics in a display list, lit quadrics, trimmed NURBS, tessellated
 * polygons with holes, picking with gluPickMatrix, and mipmaps from an image
 * whose sides are not powers of two.
 */

#define GL_SILENCE_DEPRECATION
#include <GL/freeglut.h>

#include <stdio.h>
#include <string.h>

static int fails, reshaped;
static GLint vp[4];

static void check(int ok, const char *what)
{
    printf("  [%s] %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
}

static int near(GLubyte a, int b, int tol) { return a + tol >= b && a <= b + tol; }

// at a point in normalized device coordinates
static int pixelIs(double x, double y, int r, int g, int b)
{
    GLubyte p[4];

    glReadPixels((GLint)((x + 1) / 2 * vp[2]), (GLint)((y + 1) / 2 * vp[3]), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    return near(p[0], r, 3) && near(p[1], g, 3) && near(p[2], b, 3);
}

static void clearRed(void)
{
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColor3f(0, 1, 0);
}

// green pixels in the square |x|, |y| < s, in device coordinates
static int greenIn(double s)
{
    static GLubyte px[512 * 512 * 4];
    int x0 = (int)((1 - s) / 2 * vp[2]) + 1, y0 = (int)((1 - s) / 2 * vp[3]) + 1;
    int w = vp[2] - 2 * x0, h = vp[3] - 2 * y0, n = 0;

    if (w > 512) w = 512;
    if (h > 512) h = 512;
    glReadPixels(x0, y0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    for (int i = 0; i < w * h; i++)
        n += px[i * 4] < 60 && px[i * 4 + 1] > 200;
    return n;
}

static void display(void) {}

static void reshape(int w, int h)
{
    reshaped = 1;
    glViewport(0, 0, w, h);
}

static int makeWindow(unsigned mode, const char *title)
{
    glutInitDisplayMode(mode);
    reshaped = 0;
    int win = glutCreateWindow(title);
    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    for (int i = 0; i < 200 && !reshaped; i++)
        glutMainLoopEvent();
    glGetIntegerv(GL_VIEWPORT, vp);
    return win;
}

// a single-buffered window draws straight to the front buffer
static void singleBuffered(void)
{
    GLboolean dbl = GL_TRUE;
    GLint draw = 0;
    GLubyte p[4] = { 0 };

    printf("GLUT_SINGLE\n");
    int win = makeWindow(GLUT_SINGLE | GLUT_RGB, "MooGL single-buffered");
    check(win > 0, "glutCreateWindow makes a single-buffered window");

    glGetBooleanv(GL_DOUBLEBUFFER, &dbl);
    glGetIntegerv(GL_DRAW_BUFFER, &draw);
    check(dbl == GL_FALSE && glutGet(GLUT_WINDOW_DOUBLEBUFFER) == 0, "GL_DOUBLEBUFFER and GLUT both say single");
    check(draw == GL_FRONT, "GL_DRAW_BUFFER starts at GL_FRONT");

    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColor3f(1, 1, 0);
    glRectf(-0.5f, -0.5f, 0.5f, 0.5f);
    glFlush();
    glReadBuffer(GL_FRONT);
    glReadPixels(vp[2] / 2, vp[3] / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    check(near(p[0], 255, 3) && near(p[1], 255, 3) && near(p[2], 0, 3) && glGetError() == GL_NO_ERROR,
          "after glFlush the drawing is in the front buffer");

    glutDestroyWindow(win);
    glutMainLoopEvent();
}

// the back buffer is not shown until glutSwapBuffers
static void doubleBuffered(void)
{
    GLubyte f[4] = { 0 }, b[4] = { 0 };

    printf("GLUT_DOUBLE\n");
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glutSwapBuffers();
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glFlush();

    glReadBuffer(GL_FRONT);
    glReadPixels(vp[2] / 2, vp[3] / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, f);
    glReadBuffer(GL_BACK);
    glReadPixels(vp[2] / 2, vp[3] / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, b);
    check(near(f[1], 255, 3) && near(f[2], 0, 3) && near(b[1], 0, 3) && near(b[2], 255, 3),
          "before the swap, the front holds the last frame and the back the new one");

    glutSwapBuffers();
    glReadBuffer(GL_FRONT);
    glReadPixels(vp[2] / 2, vp[3] / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, f);
    glReadBuffer(GL_BACK);
    check(near(f[1], 0, 3) && near(f[2], 255, 3) && glGetError() == GL_NO_ERROR,
          "after glutSwapBuffers the front holds the new frame");
}

static void quadrics(void)
{
    GLUquadric *q = gluNewQuadric();
    GLuint list = glGenLists(1);

    printf("quadrics\n");
    gluQuadricNormals(q, GLU_SMOOTH);
    glEnable(GL_CULL_FACE);

    // a cylinder on the left and a cone on the right, both standing up, in a display list
    clearRed();
    glNewList(list, GL_COMPILE);
    glPushMatrix();
    glTranslatef(-0.5f, -0.4f, 0);
    glRotatef(-90, 1, 0, 0);
    gluCylinder(q, 0.3, 0.3, 0.8, 32, 4);
    glPopMatrix();
    glPushMatrix();
    glTranslatef(0.5f, -0.4f, 0);
    glRotatef(-90, 1, 0, 0);
    gluCylinder(q, 0.4, 0.0, 0.8, 32, 4);
    glPopMatrix();
    glEndList();
    check(pixelIs(-0.5, 0, 255, 0, 0), "compiling the list draws nothing");

    glCallList(list);
    check(pixelIs(-0.5, 0, 0, 255, 0) && pixelIs(-0.35, 0.2, 0, 255, 0) && pixelIs(-0.5, 0.6, 255, 0, 0) &&
          pixelIs(-0.9, 0, 255, 0, 0), "gluCylinder in a list, back faces culled");
    // the cone is 0.3 wide at y = -0.2 and 0.1 wide at y = 0.2
    check(pixelIs(0.7, -0.2, 0, 255, 0) && pixelIs(0.7, 0.2, 255, 0, 0) && pixelIs(0.5, 0.2, 0, 255, 0),
          "a gluCylinder with a zero top radius is a cone");

    // a lit sphere, light from the viewer: brightness is N.L, the depth of the normal
    GLfloat dir[4] = { 0, 0, 1, 0 }, zero[4] = { 0, 0, 0, 1 }, white[4] = { 1, 1, 1, 1 };
    GLubyte p[4];

    clearRed();
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, zero);
    glLightfv(GL_LIGHT0, GL_POSITION, dir);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, white);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
    gluSphere(q, 0.5, 32, 16);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);

    glReadPixels(vp[2] / 2, vp[3] / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    int center = near(p[1], 255, 3) && p[0] < 4;
    // at x = 0.4 on a sphere of radius 0.5, N.z = sqrt(1 - 0.8^2) = 0.6
    glReadPixels((GLint)(0.7 * vp[2]), vp[3] / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    check(center && near(p[1], 153, 8) && p[0] < 4, "a lit gluSphere with smooth normals shades by N.L");
    glDisable(GL_CULL_FACE);

    // a disk's silhouette is its rim; GLU_LINE also draws the inside
    clearRed();
    gluQuadricDrawStyle(q, GLU_SILHOUETTE);
    gluDisk(q, 0, 0.5, 32, 4);
    int rim = greenIn(0.9), inside = greenIn(0.3);
    clearRed();
    gluQuadricDrawStyle(q, GLU_LINE);
    gluDisk(q, 0, 0.5, 32, 4);
    check(rim > 0 && inside == 0 && greenIn(0.3) > 0, "GLU_SILHOUETTE draws only the rim, GLU_LINE every edge");

    check(glGetError() == GL_NO_ERROR, "no GL errors");
    glDeleteLists(list, 1);
    gluDeleteQuadric(q);
}

static void trimmedNurbs(void)
{
    GLfloat knots[8] = { 0, 0, 0, 0, 1, 1, 1, 1 };
    GLfloat pts[4][4][3];
    // the whole domain counterclockwise, then a triangle clockwise
    GLfloat outside[5][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 }, { 0, 0 } };
    GLfloat inside[4][2] = { { 0.25f, 0.25f }, { 0.5f, 0.5f }, { 0.75f, 0.25f }, { 0.25f, 0.25f } };
    GLUnurbs *n = gluNewNurbsRenderer();

    printf("NURBS trimming\n");
    // flat over the whole viewport: x = 2u - 1, y = 2v - 1
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
        {
            pts[i][j][0] = -1 + 2 * i / 3.0f;
            pts[i][j][1] = -1 + 2 * j / 3.0f;
            pts[i][j][2] = 0;
        }

    clearRed();
    gluNurbsProperty(n, GLU_SAMPLING_TOLERANCE, 25);
    gluBeginSurface(n);
    gluNurbsSurface(n, 8, knots, 8, knots, 4 * 3, 3, &pts[0][0][0], 4, 4, GL_MAP2_VERTEX_3);
    gluBeginTrim(n);
    gluPwlCurve(n, 5, &outside[0][0], 2, GLU_MAP1_TRIM_2);
    gluEndTrim(n);
    gluBeginTrim(n);
    gluPwlCurve(n, 4, &inside[0][0], 2, GLU_MAP1_TRIM_2);
    gluEndTrim(n);
    gluEndSurface(n);

    // the hole is the triangle (-0.5,-0.5) (0,0) (0.5,-0.5)
    check(pixelIs(0, -0.3, 255, 0, 0) && pixelIs(0, 0.5, 0, 255, 0) && pixelIs(0, -0.75, 0, 255, 0) &&
          pixelIs(-0.75, -0.3, 0, 255, 0) && glGetError() == GL_NO_ERROR,
          "a clockwise gluPwlCurve trim cuts a hole");

    gluDeleteNurbsRenderer(n);
}

static int tessErrors, combines;
static GLdouble combined[16][3];

static void tessError(GLenum e)
{
    (void)e;
    tessErrors++;
}

static void tessCombine(GLdouble c[3], void *data[4], GLfloat w[4], void **out)
{
    (void)data;
    (void)w;
    if (combines < 16)
    {
        memcpy(combined[combines], c, sizeof combined[0]);
        *out = combined[combines];
    }
    combines++;
}

static void contour(GLUtesselator *t, GLdouble (*v)[3], int n)
{
    gluTessBeginContour(t);
    for (int i = 0; i < n; i++)
        gluTessVertex(t, v[i], v[i]);
    gluTessEndContour(t);
}

static void tessellator(void)
{
    GLdouble outer[4][3] = { { -0.8, -0.8, 0 }, { 0.8, -0.8, 0 }, { 0.8, 0.8, 0 }, { -0.8, 0.8, 0 } };
    GLdouble hole[4][3] = { { -0.3, -0.3, 0 }, { 0.3, -0.3, 0 }, { 0.3, 0.3, 0 }, { -0.3, 0.3, 0 } };
    GLdouble a[4][3] = { { -0.8, -0.8, 0 }, { 0.2, -0.8, 0 }, { 0.2, 0.2, 0 }, { -0.8, 0.2, 0 } };
    GLdouble b[4][3] = { { -0.2, -0.2, 0 }, { 0.8, -0.2, 0 }, { 0.8, 0.8, 0 }, { -0.2, 0.8, 0 } };
    GLUtesselator *t = gluNewTess();

    printf("tessellator\n");
    gluTessCallback(t, GLU_TESS_BEGIN, (GLvoid (*)())glBegin);
    gluTessCallback(t, GLU_TESS_VERTEX, (GLvoid (*)())glVertex3dv);
    gluTessCallback(t, GLU_TESS_END, (GLvoid (*)())glEnd);
    gluTessCallback(t, GLU_TESS_ERROR, (GLvoid (*)())tessError);
    gluTessCallback(t, GLU_TESS_COMBINE, (GLvoid (*)())tessCombine);
    gluTessProperty(t, GLU_TESS_WINDING_RULE, GLU_TESS_WINDING_ODD);

    clearRed();
    gluTessBeginPolygon(t, NULL);
    contour(t, outer, 4);
    contour(t, hole, 4);
    gluTessEndPolygon(t);
    check(pixelIs(0, 0, 255, 0, 0) && pixelIs(0.6, 0.6, 0, 255, 0) && pixelIs(-0.6, 0, 0, 255, 0) &&
          pixelIs(0.9, 0.9, 255, 0, 0), "GLU_TESS_WINDING_ODD leaves an inner contour as a hole");

    // two squares that cross: their overlap is inside both, so even
    clearRed();
    gluTessBeginPolygon(t, NULL);
    contour(t, a, 4);
    contour(t, b, 4);
    gluTessEndPolygon(t);
    check(pixelIs(-0.5, -0.5, 0, 255, 0) && pixelIs(0.5, 0.5, 0, 255, 0) && pixelIs(0, 0, 255, 0, 0) &&
          pixelIs(0.5, -0.5, 255, 0, 0) && combines >= 2,
          "crossing contours go through the combine callback and their overlap stays empty");
    check(tessErrors == 0 && glGetError() == GL_NO_ERROR, "no tessellator or GL errors");

    gluDeleteTess(t);
}

// the hits from a 2x2 pick box at window pixel (x, y)
static GLint pick(int x, int y, GLuint *buf, int size)
{
    glSelectBuffer(size, buf);
    glRenderMode(GL_SELECT);
    glInitNames();
    glPushName(0);

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    gluPickMatrix(x, y, 2, 2, vp);
    glOrtho(-1, 1, -1, 1, -1, 1);
    glMatrixMode(GL_MODELVIEW);

    glLoadName(1);
    glRectf(-0.9f, -0.5f, -0.1f, 0.5f);
    glLoadName(2);
    glRectf(0.1f, -0.5f, 0.9f, 0.5f);

    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    return glRenderMode(GL_RENDER);
}

static void selection(void)
{
    GLuint buf[64];

    printf("selection\n");
    // a hit record: name count, min z, max z, names
    GLint left = pick(vp[2] / 4, vp[3] / 2, buf, 64);
    GLuint leftName = buf[3], leftCount = buf[0];
    GLint right = pick(3 * vp[2] / 4, vp[3] / 2, buf, 64);
    GLuint rightName = buf[3];
    GLint gap = pick(vp[2] / 2, vp[3] / 2, buf, 64);

    check(left == 1 && leftCount == 1 && leftName == 1 && right == 1 && rightName == 2,
          "gluPickMatrix picks the object under the point");
    check(gap == 0 && glGetError() == GL_NO_ERROR, "and nothing between them");
}

static void npotMipmaps(void)
{
    GLubyte img[6 * 3 * 4];
    GLint w0 = 0, h0 = 0, w3 = 0, h3 = 0;
    GLuint tex;

    printf("mipmaps\n");
    for (int i = 0; i < 6 * 3; i++)
    {
        img[i * 4] = 40;
        img[i * 4 + 1] = 200;
        img[i * 4 + 2] = 120;
        img[i * 4 + 3] = 255;
    }

    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    check(gluBuild2DMipmaps(GL_TEXTURE_2D, GL_RGBA, 6, 3, GL_RGBA, GL_UNSIGNED_BYTE, img) == 0,
          "gluBuild2DMipmaps takes a 6x3 image");
    // libGLU's nearestPower() rounds 6 and 3 up: 8x4, 4x2, 2x1, 1x1
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w0);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h0);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 3, GL_TEXTURE_WIDTH, &w3);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 3, GL_TEXTURE_HEIGHT, &h3);
    check(w0 == 8 && h0 == 4 && w3 == 1 && h3 == 1, "as 8x4 down to 1x1");

    clearRed();
    glColor3f(1, 1, 1);
    glEnable(GL_TEXTURE_2D);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1, -1);
    glTexCoord2f(1, 0); glVertex2f(1, -1);
    glTexCoord2f(1, 1); glVertex2f(1, 1);
    glTexCoord2f(0, 1); glVertex2f(-1, 1);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    check(pixelIs(0, 0, 40, 200, 120) && glGetError() == GL_NO_ERROR, "and the texture samples the image's colour");

    glDeleteTextures(1, &tex);
}

int main(int argc, char **argv)
{
    glutInit(&argc, argv);
    glutInitWindowSize(128, 128);
    glutSetOption(GLUT_ACTION_ON_WINDOW_CLOSE, GLUT_ACTION_GLUTMAINLOOP_RETURNS);

    singleBuffered();

    int win = makeWindow(GLUT_RGBA | GLUT_DOUBLE, "MooGL GLU and GLUT");
    check(win > 0, "glutCreateWindow makes a double-buffered window");

    doubleBuffered();
    quadrics();
    trimmedNurbs();
    tessellator();
    selection();
    npotMipmaps();

    glutDestroyWindow(win);
    printf("%s\n", fails ? "FAILED" : "passed");
    return fails;
}
