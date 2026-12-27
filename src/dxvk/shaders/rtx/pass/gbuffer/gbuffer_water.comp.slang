/*
* Copyright (c) 2026, NVIDIA CORPORATION. All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

/* rtx.waterSim: the primary G-buffer kernels that read the water simulation (WATER_SIM_SAMPLE). They are bound only while
   the simulation runs (DxvkPathtracerGbuffer), so the other kernels carry none of its code. The PSR pass keeps its normal
   kernels, and gbuffer_psr_prepare_water.comp.slang is the PSR Prepare pass that goes with these.
   There are two of them to keep the number of pipelines small:
   - Stochastic alpha blend is always compiled in. Its code runs only with rtx.enableStochasticAlphaBlend.
   - The slimpom level (gbuffer_rayquery_slim.comp.slang) serves every slim level, and the other kernel serves frames with
     thin film or portals.
   - Neither has twins, so both carry the relief, layer and paint code always. */

//!variant gbuffer_water_slimpom.comp
//!>       RAY_TRACING_PRIMARY_RAY ATMOSPHERE_AVAILABLE
//!>       GBUFFER_FEATURE_DLSSRR=1 GBUFFER_FEATURE_OBJECT_PICKING=0 GBUFFER_FEATURE_RAYTRACED_RENDER_TARGET=0 GBUFFER_FEATURE_STOCHASTIC_ALPHA=1
//!>       GBUFFER_FEATURE_PSR_REPLACEMENT=1 GBUFFER_FEATURE_INLINE_PSR_SAMPLING=0
//!>       UNORDERED_RESOLVE_WBOIT WATER_SIM_SAMPLE
//!>       GBUFFER_SLIM_NO_THIN_FILM GBUFFER_SLIM_NO_PORTALS

//!variant gbuffer_water.comp
//!>       RAY_TRACING_PRIMARY_RAY ATMOSPHERE_AVAILABLE
//!>       GBUFFER_FEATURE_DLSSRR=1 GBUFFER_FEATURE_OBJECT_PICKING=0 GBUFFER_FEATURE_RAYTRACED_RENDER_TARGET=0 GBUFFER_FEATURE_STOCHASTIC_ALPHA=1
//!>       GBUFFER_FEATURE_PSR_REPLACEMENT=1 GBUFFER_FEATURE_INLINE_PSR_SAMPLING=0
//!>       UNORDERED_RESOLVE_WBOIT WATER_SIM_SAMPLE
//!end-variants

#include "rtx/pass/gbuffer/gbuffer_rayquery.comp.slang"
