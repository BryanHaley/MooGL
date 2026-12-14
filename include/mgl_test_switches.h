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
 * mgl_test_switches.h
 * MGL
 *
 * Switches for MooGL's own tests, set with MGLset. Not part of the SDK.
 */

#ifndef mgl_test_switches_h
#define mgl_test_switches_h

// A fixed base, clear of the MGL_STAT_* counters and the context options.
// New switches go at the end.
enum {
    MGL_TEST_POISON_TEX_PARAMS = 0x1000, // nonzero: the texture parameters a stage is sent are followed by 0xFF bytes
    MGL_TEST_SHOWN_TEXTURE,         // a GL texture name, or 0: each frame the window shows is also drawn into it, as into the drawable
    MGL_TEST_UPSCALER_FAILS,        // 1: MGL_RENDER_SCALE finds MetalFX missing; 2: making its scaler fails; 0: neither
    MGL_TEST_FAIL_COMPLETIONS,      // n: the next n command buffers committed complete with an error, as after a GPU hang
    MGL_TEST_FAIL_COMPLETION_CODE,  // the MTLCommandBufferError those report: 0 or 2 a hang; 4 ignored, which also drops their event signals and waits
    MGL_TEST_PAGE_CHECKS_OFF,       // 1: every stage takes its function without the sparse-page checks, even where an image unit needs them
    MGL_TEST_FAIL_FN_VARIANTS,      // 1: every function variant compile fails with a compiler error; 2: with an internal error (retried)
    MGL_TEST_TEX_WRAP_OFF,          // 1: every stage takes its function without the texture-parameter wrapper, even where a texture needs it
    MGL_TEST_COMPLETION_DELAY_MS,   // n: each completion handler waits n ms before it notes its context's idle epoch
    MGL_TEST_HOLD_QUEUE,            // 1: the current command queue stops at a wait only 0 releases
    MGL_TEST_RESET_METAL,           // any: runs the recovery reset that follows a Metal error
};

#endif /* mgl_test_switches_h */
