# Shader Variant Guide — Optional Feature Code

When adding a substantial code path for an optional feature (sky model, post-process effect, rendering mode, etc.), do **not** place `#define FEATURE_X` unconditionally at the top of every affected entry-point `.slang` file. That compiles the feature's code into every existing shader variant regardless of whether the feature is active, increasing instruction count, shader cache pressure, and compile time for all users of those shaders.

Instead, add `FEATURE_X` as a proper **variant axis** in the entry point's `//!variant` or `//!variant-matrix` block:

```slang
// Simple variant pair:
//!variant my_pass.comp
//!variant my_pass_feature.comp
//!>       FEATURE_X
//!end-variants

// Orthogonal axis in an existing matrix:
//!variant-matrix my_pass
//!> axis feature -
//!> axis feature feature FEATURE_X
//!> order ... feature
//!end-variants
```

The build system compiles separate SPIRV blobs for each variant. On the C++ side, include both generated headers and select the appropriate variant at dispatch time:

```cpp
#include <rtx_shaders/my_pass.h>
#include <rtx_shaders/my_pass_feature.h>

const bool useFeature = /* runtime check */;
return useFeature
    ? GET_SHADER_VARIANT(stage, ShaderClass, my_pass_feature)
    : GET_SHADER_VARIANT(stage, ShaderClass, my_pass);
```

If the entry point already has a complex variant matrix (many axes), adding one more doubles the compiled variant count. Prefer this cost over unconditional compilation: the shader cache takes the hit once at build time, whereas unconditional code runs in every dispatch even when the feature is disabled.

For the full variant system syntax and C++ integration pattern, see `src/dxvk/shaders/rtx/README.md`.

## Twins: one variant axis for a scene feature

A feature that only some scenes use can give the default kernels a **twin** instead of a new axis:

```slang
//!twin layers OPAQUE_MATERIAL_LAYERS=0 integrate_indirect_sharc_*
```

Each named variant (fnmatch patterns allowed; a name starting with `!` drops the variants it matches from those named before it, for kernels the define does not change) keeps its name and gets `OPAQUE_MATERIAL_LAYERS=0`, so it compiles the feature out; its twin `<name>_layers` keeps the original defines, with the feature in. The build lists every twin in `shader_twins.h` (`SHADER_TWIN(suffix, base, twin)`), and `ShaderManager::setTwinsEnabled(TwinKind::Layers, true)` makes every `getShaderVariant` for a base name return the twin. No call site changes, and kernels without a twin always carry the feature, so the rendering matches between the two. Use it when the feature's code is large and few scenes need it; a pass whose bindings differ with the feature needs two explicit variants and two shader classes instead (demodulate does this).

A twin is built like any other variant: it has its own `.spv`, its own symbol in `rtx_shaders_data.obj` and its own header, and its cache key is its own compile command, which lacks the define its base gets, so a twin and its base never share a cache entry.

A development build can leave the twins out: `meson -Dshader_twins=false` (refused with `release_build`) passes `-no-twins` to `compile_shaders.py`, which still gives each base its define, so the bases are the same as in a full build, but compiles no twin and writes an empty `shader_twins.h`. At run time `ShaderManager::hasTwins("layers")` is false, so `computeFrameFeatures` clears the `layers` bit (one error-level `[FrameFeatures]` log line): the frame runs as one without layered materials (bases, plain demodulate, no layer images, no split coat PSR) and layered materials render without their layers. Explicit variants such as `demodulate_layers` are still built. The other kinds of twins are left out there too, but their bases then keep the code, so no feature is missing.

A file can have several twin lines. They apply in order, so a later line also matches the twins of the earlier ones unless a `!` pattern leaves them out. A new kind of twin needs an entry in `ShaderManager::TwinKind`. The kinds are looked up in that order, each on the result of the ones before it. The twin lines have to use the same order. A twin of an earlier kind that the later line also names gets a twin of its own (`<name>_unordered_layers`). One that the later line leaves out has to carry the later kind's code (`<name>_relief` carries the layer code).

### The `relief` twins

`OPAQUE_MATERIAL_RELIEF_EXTRAS` (default 1, `shared_constants.h`) holds an optional part of SCCR displacement in the G-buffer: the shell march (`rtx.displacement.shell.enable`). It is off by default. `RtFrameFeatures::reliefExtras()` binds the twins on frames with SCCR displacement while it is on. The prewarm compiles them when the option is on at start-up or changes (`reliefExtrasConfigured`).

The SlimPom and LeanPom kernels of the default feature set (PSR prepare with stochastic alpha) have a `relief` twin: the primary pass, the compact PSR passes and the raster first hit. These twins carry the layer code too, because their twin line comes before the `layers` line. The other displaced kernels always carry the shell march.

### The `unordered` twins

`INDIRECT_UNORDERED_RESOLVE` (default 1, `shared_constants.h`) holds the particles, decals and other unordered surfaces along indirect rays. `rtx.enableUnorderedResolveInIndirectRays` is off at Medium and Low, and the kernels then never run this code. `RtFrameFeatures::indirectUnordered()` binds the twins while the option is on. It follows the options only, not the scene, so the kernels do not change from frame to frame, and the prewarm compiles the set the options need (`indirectUnorderedConfigured`).

The ray query SHaRC kernels of the default settings (the query and the update with the deferred flush, with and without displacement) have an `unordered` twin, and each of those has a `layers` twin of its own. The ray tracing pipeline's SHaRC kernels and the kernels without SHaRC always carry the code.

## Wave operations in ray query kernels

On AMD GPUs the driver chooses between waves of 32 and 64 threads for each compute shader. For a shader that traces rays, RADV and AMD's own compiler choose 32, which suits rays better because neighboring threads often need different work. A shader with any wave operation (`WaveActive*`, `WaveIsFirstLane`, `WaveGetLaneCount` and so on) gets 64, even when the operation is in a branch that never runs, such as a diagnostic counter behind a constant.

Do not add wave operations to code that ray query kernels share. Count with a plain `InterlockedAdd` instead, as `softOmmCountCandidate` does. Statistics that need whole waves belong in a variant of their own, as the wave counts of `[LightSamplingStats]` do (`FRAME_FEATURES_VALIDATE`).

## Slim variant tables

The RayQuery G-buffer picks a slim kernel per frame from the table in `src/dxvk/rtx_render/rtx_pathtracer_gbuffer_variants.h`. A feature that changes the G-buffer's feature set (the `gbuffer_rayquery` features axis) or its mode key must either add slim entries for the new combinations or add a case to `kGbufferExpectedFull` with a one-line reason. Otherwise frames with that feature run the Full kernels without saying so.

Two checks enforce this:
- a `static_assert` in `rtx_pathtracer_gbuffer.cpp` fails the build when a combination of the frame inputs (scene 0) has neither;
- the unit test `test_gbuffer_variant_coverage` walks every combination, including every scene bit the table can remove, and lists the gaps.

At runtime, a frame whose table entry is Full logs a one-time `[GBuffer] A frame fell back to the Full G-buffer kernels` warning with its feature variant, mode key and blocking entry, and the `[Perf]` summary shows each slim level's share of the frames.
