# OpenGL ES 3 render backend

Experimental backend selected at configure time with `-DNEOETER_RENDERER=GLES`.
The desktop OpenGL backend (`src/platform/base/backends/gl/`) stays the default
and the reference implementation.

## What it is

`src/platform/base/backends/gles/GLESRenderBackend.cpp` implements the same
`IRenderBackend` seam the D3D9 compatibility façade already talks to. The façade
and everything above it are unchanged; the backend translates the `RenderState`
snapshot into GLSL ES 3.00 + fixed-function GLES state.

GLES has no fixed-function pipeline, so the fixed-function stage is emulated
with one shader program:

- vertex: `uProj * uView * uWorld * position`, D3DCOLOR BGRA swizzle, texture
  matrix, eye-space depth for fog, fixed-function lighting (global ambient,
  material, 8 lights: directional/point/spot with attenuation, cutoff and
  specular, via the inverse-transpose modelview normal matrix) mirroring the
  GL backend's `GL_LIGHT`/`glMaterial` state;
- fragment: texture stage 0 combine (`SELECTARG1`, `SELECTARG2`, `MODULATE`,
  `MODULATE2X`, `ADD`, `ADDSIGNED`, `SUBTRACT`), alpha test, linear/exp/exp2
  fog, `D3DTA_TEXTURE/DIFFUSE/CURRENT/TFACTOR` sources.

Fixed-function state GLES still has is applied directly: blend, depth test and
write, cull (D3D clockwise front face), viewport, clear, FBO render targets.

## Build and test

```bash
cmake -S . -B build-gles -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON -DNEOETER_RENDERER=GLES
cmake --build build-gles --parallel
# software (pinned golden environment)
LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe build-gles/src/neoeter/render/tests/test_render_golden
# hardware (Mesa radeonsi, EGL surfaceless)
build-gles/src/neoeter/render/tests/test_render_golden
```

The headless golden test (`src/render/tests/render_golden.cpp`) is unchanged: in
a GLES build `OffscreenGL` creates an EGL surfaceless ES 3 context and
`glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE)` via `GL_EXT_clip_control`, so the
same scenes and the same pixel comparison run against the same goldens.

## Results (Mesa 26.3.3, 160x120, 2026-12-26)

20 synthetic scenes: the original 12 plus `xyzrhw_quad`, `fog_exp`, `blend_add`,
`cull_ccw`, `depth_greater`, `texture_clamp`, `alpha_test_less`,
`texture_linear`.

| Driver | Scenes | Notes |
|---|---|---|
| llvmpipe (software, pinned golden env) | 20/20, 100.00%, max_delta 0 | raw hashes identical to the goldens |
| radeonsi (Radeon 890M, hardware) | 15/20 | the 5 nearest-sampled textured scenes differ at texel boundaries |

The hardware failures (`checker_nearest`, `texture_modulate`, `texture_wrap`,
`alpha_test`, `alpha_test_less`) are identical in the desktop GL backend on the
same driver (same raw hashes), so they are a radeonsi-vs-llvmpipe
nearest-sampling rounding difference at exact texel boundaries, not a backend
difference. The golden baseline is pinned to llvmpipe by design (see
`src/render/tests/golden/render/README.md`).

## Supported / not yet supported

Supported (exercised by the golden scenes):

- vertex colour, fixed-function lighting (`D3DRS_LIGHTING`, lights, material,
  normal attribute), texture stage 0 with the combine ops above;
- point/linear filtering, wrap/clamp, mip levels;
- alpha test, alpha blend, depth test/write, cull, viewport, clear;
- linear/exp/exp2 fog on perspective projections;
- A8R8G8B8 (BGRA swizzled on upload), A4R4G4B4, R5G6B5, A1R5G5B5, DXT1/3/5
  (when `GL_EXT_texture_compression_s3tc` is present);
- FBO render targets, depth renderbuffers and depth textures, readback.

Not implemented yet (documented gaps):

- texture stages 1-7 and the stage-1 specular-add path;
- texture coordinate generation (camera-space position/normal/reflection/sphere);
- `D3DTADDRESS_BORDER` border colour (falls back to `CLAMP_TO_EDGE`; ES 3.0 has
  no border colour);
- wireframe/point fill mode (ES has no `glPolygonMode`);
- depth-of-field post-process (`PostProcessDepthOfField` returns false);
- two-sided stencil and separate alpha blend (`Caps()` reports false).

## References

- `m2gles-port` (1500gb/m2gles-port): D3D9→GLES3 fixed-function facade in GLSL
  ES 3.00, used as a technical reference for the shader-based approach.
- Anubis2 APK analysis: native client port with a D3D9 compatibility layer on
  GLES 3 (arm64-v8a + x86_64), resources distributed separately.
