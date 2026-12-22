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
 * test_dropin.m
 *
 * Built against Apple's OpenGL.framework, then given MooGL.framework by
 * tools/moogl-dropin. An NSOpenGLView, a plain view given a context with
 * setView:, and a dlopen of Apple's libGL the way SDL does it must all end
 * up in MooGL, and show what they draw. The screen itself is only checked
 * when there is a desktop to capture.
 */

#define GL_SILENCE_DEPRECATION
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

#import <AppKit/AppKit.h>
#import <OpenGL/gl.h>
#include <dlfcn.h>

static int failures;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; fprintf(stderr, "FAIL: " __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

@interface RedView : NSOpenGLView
@end

@implementation RedView
- (void)drawRect:(NSRect)rect
{
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    [[self openGLContext] flushBuffer];
}
@end

static NSOpenGLPixelFormat *pixelFormat(NSOpenGLPixelFormatAttribute profile)
{
    NSOpenGLPixelFormatAttribute a[] = { NSOpenGLPFADoubleBuffer, NSOpenGLPFAOpenGLProfile, profile, 0 };
    return [[NSOpenGLPixelFormat alloc] initWithAttributes: a];
}

static NSOpenGLPixelFormat *singleBuffered(void)
{
    NSOpenGLPixelFormatAttribute a[] = { NSOpenGLPFAOpenGLProfile, NSOpenGLProfileVersionLegacy, 0 };
    return [[NSOpenGLPixelFormat alloc] initWithAttributes: a];
}

static NSWindow *window(NSRect frame)
{
    NSWindow *w = [[NSWindow alloc] initWithContentRect: frame styleMask: NSWindowStyleMaskTitled
                                                backing: NSBackingStoreBuffered defer: NO];
    [w setReleasedWhenClosed: NO];
    return w;
}

static int captureFailed = 0;

// A pixel of the frame a context last showed, as RGB
static uint32_t frontPixel(NSOpenGLContext *ctx)
{
    GLubyte c[4] = { 0 };

    [ctx makeCurrentContext];
    glReadBuffer(GL_FRONT);
    glReadPixels(10, 10, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c);
    return (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
}

// The middle pixel of a window as it is on screen, BGRA. A program may capture
// its own windows without Screen Recording permission. Looked up at run time
// because the SDK no longer declares it.
static uint32_t centrePixel(NSWindow *w)
{
    typedef CGImageRef (*CreateImage)(CGRect, CGWindowListOption, CGWindowID, CGWindowImageOption);
    CreateImage create = (CreateImage)dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
    CGImageRef img = create ? create(CGRectNull, kCGWindowListOptionIncludingWindow,
                                     (CGWindowID)[w windowNumber], kCGWindowImageBoundsIgnoreFraming) : NULL;
    uint32_t pixel = 0;

    if (!img)
    {
        captureFailed = 1;
        return 0;
    }

    size_t width = CGImageGetWidth(img), height = CGImageGetHeight(img);
    CGContextRef cg = CGBitmapContextCreate(&pixel, 1, 1, 8, 4, CGImageGetColorSpace(img),
                                            kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGContextDrawImage(cg, CGRectMake(-(CGFloat)(width / 2), -(CGFloat)(height / 2), width, height), img);
    CGContextRelease(cg);
    CGImageRelease(img);
    return pixel;
}

// the layer MooGL shows a view's frames with: CGL puts it over the view's own
static CALayer *mooglLayer(NSView *view)
{
    Class metal = NSClassFromString(@"CAMetalLayer");

    if ([view.layer isKindOfClass: metal])
        return view.layer;
    for (CALayer *l in view.layer.sublayers)
        if ([l isKindOfClass: metal])
            return l;
    return nil;
}

static void check(NSArray<NSWindow *> *windows, NSArray<NSOpenGLContext *> *contexts)
{
    const char *names[] = { "NSOpenGLView", "setView: view", "single buffered view" };
    const uint32_t colours[] = { 0xff0000, 0x00ff00, 0x0000ff };
    uint32_t screen[3];

    for (int i = 0; i < 3; i++)
    {
        uint32_t front = frontPixel(contexts[i]);

        CHECK(front == colours[i], "%s's front buffer is %06x, not %06x", names[i], front, colours[i]);
        screen[i] = centrePixel(windows[i]) & 0xffffff;
    }

    if (captureFailed)
        printf("no desktop to capture, so the screen was not checked\n");
    for (int i = 0; i < 3 && !captureFailed; i++)
        CHECK(screen[i] == colours[i], "%s shows %06x, not %06x", names[i], screen[i], colours[i]);

    // SDL finds GL this way; it must get MooGL's functions
    void *gl = dlopen("/System/Library/Frameworks/OpenGL.framework/Libraries/libGL.dylib", RTLD_LAZY);
    CHECK(gl && dlsym(gl, "glGetString") == (void *)glGetString, "dlopen of libGL found Apple's");

    printf(failures ? "failed\n" : "passed\n");
    fflush(stdout);
    _exit(failures ? 1 : 0);
}

int main(void)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy: NSApplicationActivationPolicyRegular];

        // an NSOpenGLView, legacy profile as most old apps ask for
        NSWindow *w1 = window(NSMakeRect(100, 100, 200, 160));
        RedView *red = [[RedView alloc] initWithFrame: NSMakeRect(0, 0, 200, 160)
                                          pixelFormat: pixelFormat(NSOpenGLProfileVersionLegacy)];
        [w1 setContentView: red];
        [w1 makeKeyAndOrderFront: nil];

        // a plain view given a core context with setView:
        NSWindow *w2 = window(NSMakeRect(340, 100, 200, 160));
        NSView *plain = [[NSView alloc] initWithFrame: NSMakeRect(0, 0, 200, 160)];
        NSOpenGLContext *ctx = [[NSOpenGLContext alloc] initWithFormat: pixelFormat(NSOpenGLProfileVersion4_1Core)
                                                          shareContext: nil];
        [w2 setContentView: plain];
        [w2 makeKeyAndOrderFront: nil];

        // single buffered, as Mini vMac is: glFlush is what shows the frame
        NSWindow *w3 = window(NSMakeRect(580, 100, 200, 160));
        NSView *single = [[NSView alloc] initWithFrame: NSMakeRect(0, 0, 200, 160)];
        NSOpenGLContext *ctx3 = [[NSOpenGLContext alloc] initWithFormat: singleBuffered() shareContext: nil];
        [w3 setContentView: single];
        [w3 makeKeyAndOrderFront: nil];

        [NSTimer scheduledTimerWithTimeInterval: 0.3 repeats: NO block: ^(NSTimer *t) {
            [ctx setView: plain];
            [ctx makeCurrentContext];
            const char *renderer = (const char *)glGetString(GL_RENDERER);
            CHECK(renderer && strstr(renderer, "MGL"), "renderer is %s, not MooGL's", renderer ? renderer : "none");
            glClearColor(0, 1, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            [ctx flushBuffer];

            // a GL surface is opaque unless the application says otherwise
            // (kCGLCPSurfaceOpacity, NSOpenGLContextParameterSurfaceOpacity)
            CALayer *layer = mooglLayer(plain);
            GLint opacity = 0;
            CHECK(layer && layer.opaque, "the setView: view's layer is %s", layer ? "not opaque" : "missing");
            [ctx setValues: &opacity forParameter: NSOpenGLContextParameterSurfaceOpacity];
            CHECK(layer && !layer.opaque, "surface opacity 0 left the layer opaque");
            opacity = 1;
            [ctx setValues: &opacity forParameter: NSOpenGLContextParameterSurfaceOpacity];
            CHECK(layer && layer.opaque, "surface opacity 1 left the layer not opaque");

            [ctx3 setView: single];
            [ctx3 makeCurrentContext];
            glClearColor(0, 0, 1, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            // a pass that writes no colour leaves the one buffer the one shown
            glDrawBuffer(GL_NONE);
            glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            glDrawBuffer(GL_FRONT);
            glFlush();

            // a first run may spend seconds building shaders, so this counts from the last frame
            [NSTimer scheduledTimerWithTimeInterval: 1.0 repeats: NO block: ^(NSTimer *t) {
                check(@[ w1, w2, w3 ], @[ red.openGLContext, ctx, ctx3 ]);
            }];
        }];

        [NSApp run];
    }
    return 1;
}

