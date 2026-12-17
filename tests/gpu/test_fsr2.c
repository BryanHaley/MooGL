/*
 * test_fsr2.c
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
 * FSR 2's API on MetalFX (libffx_fsr2_api): AMD's helper values and
 * struct layout.
 */

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <wchar.h>
#include <stdlib.h>
#include <string.h>

#include "mgl_test.h"
#include "harness.h"

#include "ffx_fsr2.h"

// gl/ffx_fsr2_gl.h is C++ only
size_t ffxFsr2GetScratchMemorySizeGL(void);
FfxErrorCode ffxFsr2GetInterfaceGL(FfxFsr2Interface *outInterface, void *scratchBuffer,
                                   size_t scratchBufferSize, void *getProcAddress);
FfxResource ffxGetTextureResourceGL(GLuint textureGL, uint32_t width, uint32_t height,
                                    GLenum imgFormat, const wchar_t *name);

TEST(fsr2, helpers_and_layout_match_amd)
{
    uint32_t w = 0, h = 0;
    float x = 0, y = 0;

    CHECK(ffxFsr2GetUpscaleRatioFromQualityMode(FFX_FSR2_QUALITY_MODE_QUALITY) == 1.5f);
    CHECK(ffxFsr2GetUpscaleRatioFromQualityMode(FFX_FSR2_QUALITY_MODE_BALANCED) == 1.7f);
    CHECK(ffxFsr2GetUpscaleRatioFromQualityMode(FFX_FSR2_QUALITY_MODE_PERFORMANCE) == 2.0f);
    CHECK(ffxFsr2GetUpscaleRatioFromQualityMode(FFX_FSR2_QUALITY_MODE_ULTRA_PERFORMANCE) == 3.0f);

    CHECK_EQ_UINT(ffxFsr2GetRenderResolutionFromQualityMode(&w, &h, 1920, 1080, FFX_FSR2_QUALITY_MODE_QUALITY), FFX_OK);
    CHECK_EQ_UINT(w, 1280);
    CHECK_EQ_UINT(h, 720);
    CHECK_EQ_UINT(ffxFsr2GetRenderResolutionFromQualityMode(&w, &h, 1920, 1080, 0), FFX_ERROR_INVALID_ENUM);

    CHECK_EQ_INT(ffxFsr2GetJitterPhaseCount(1280, 1920), 18);

    // Halton 2,3 from index 1, centred
    CHECK_EQ_UINT(ffxFsr2GetJitterOffset(&x, &y, 0, 18), FFX_OK);
    CHECK(x == 0.0f && fabsf(y - (1.0f / 3.0f - 0.5f)) < 1e-6f);
    CHECK_EQ_UINT(ffxFsr2GetJitterOffset(&x, &y, 19, 18), FFX_OK);
    CHECK(x == -0.25f && fabsf(y - (2.0f / 3.0f - 0.5f)) < 1e-6f);
    CHECK_EQ_UINT(ffxFsr2GetJitterOffset(&x, &y, 0, 0), FFX_ERROR_INVALID_ARGUMENT);

    // macOS's own layout: wchar_t is 4 bytes here, 2 on Windows
    CHECK_EQ_INT(sizeof(FfxResource), 312);

    FfxResource r = ffxGetTextureResourceGL(7, 32, 16, GL_DEPTH_COMPONENT32F, NULL);
    CHECK(r.resource == (void *)7 && r.isDepth && r.description.width == 32);
    CHECK(!ffxFsr2ResourceIsNull(r));
}
