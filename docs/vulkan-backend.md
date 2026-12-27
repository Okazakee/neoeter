# Vulkan render backend (experimental)

Selected at configure time with `-DNEOETER_RENDERER=VK`. The desktop OpenGL
backend stays the default and the reference implementation.

## What it is

`src/platform/base/backends/vk/VulkanRenderBackend.cpp` implements the same
`IRenderBackend` seam the D3D9 compatibility façade already talks to. The façade
and everything above it are unchanged; the backend translates the `RenderState`
snapshot into Vulkan pipeline state and one GLSL 450 shader pair
(`backends/vk/shaders/fixed_function.{vert,frag}`) compiled to SPIR-V at build
time with `glslc` and embedded in the binary.

- **Offscreen target**: the default render target is a backend-owned colour
  image (R8G8B8A8_UNORM) + depth image (D32_SFLOAT); `Readback()` copies it to
  a staging buffer.
- **Swapchain and presentation**: the window layer creates the SDL Vulkan
  surface and hands it to the backend (`GetNativeInstance`/`AttachSurface`);
  the backend owns the swapchain (format fallback R8G8B8A8 -> B8G8R8A8 ->
  SRGB, FIFO, per-image views/framebuffers, acquire/present semaphores),
  presents in `Present()` and recreates the swapchain when the surface extent
  changes. `test_vulkan_present` covers hidden presentation, resize and the
  validation layer.
- **State**: one pipeline per (blend, depth, cull, topology, vertex layout);
  the fixed-function stage (texture stage 0 combine, alpha test, fog) is
  uniform-driven in the shader, so it does not multiply pipelines.
- **Uniforms**: a dynamic uniform buffer (one 384-byte std140 block per draw).
- **Textures**: VkImage + VkImageView + cached VkSampler; descriptor sets are
  cached per (slot, generation, sampler).
- **Lifetime**: resources released mid-frame are destroyed after the frame is
  submitted (the command buffer is recorded until `Readback()`).
- **Orientation**: the framebuffer is rendered bottom-up (GL window
  orientation) so the rasterizer's top-left fill rule matches the desktop GL
  golden; `Readback()` returns the raw bottom-up rows, the same contract as
  the GL (`glReadPixels`) and GLES backends. Callers flip rows when they need
  top-down images (`OffscreenVK::Capture` for the PNG writer, the client's
  `WriteFrameToFile`).

## Build and test

```bash
cmake -S . -B build-vk -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON -DNEOETER_RENDERER=VK
cmake --build build-vk --parallel
# software Vulkan (lavapipe, pinned golden environment)
VK_LOADER_DRIVERS_SELECT='lvp_icd*' build-vk/src/neoeter/render/tests/test_render_golden
# hardware Vulkan (RADV)
build-vk/src/neoeter/render/tests/test_render_golden
```

The headless golden test is unchanged: in a VK build `OffscreenVK` drives the
backend's offscreen target and `Readback()`, and the same scenes and pixel
comparison run against the same goldens. `ctest` pins lavapipe through
`VK_LOADER_DRIVERS_SELECT`.

## Results (Mesa 26.3.3, 160x120, 20 scenes, 2026-12-26)

| Device | Scenes | Notes |
|---|---|---|
| lavapipe (software Vulkan) | 20/20, 100.00% | raw hashes identical to the goldens |
| RADV (Radeon 890M, hardware) | 15/20 | the 5 nearest-sampled textured scenes differ at texel boundaries |

The RADV failures (`checker_nearest`, `texture_modulate`, `texture_wrap`,
`alpha_test`, `alpha_test_less`) produce the same raw hashes as the desktop GL
and GLES backends on the same driver: a radeonsi-vs-llvmpipe nearest-sampling
rounding difference, not a backend difference.

## Shared with the GLES backend

- The `RenderState` snapshot and the D3D9 façade above the seam.
- The fixed-function combine / alpha-test / fog logic (same functions in the
  GLSL ES 3.00 and GLSL 450 shaders; only the language version and uniform
  plumbing differ).
- The golden test harness: same scenes, same goldens, same pixel comparison.

## Not implemented yet (documented gaps)

- Fixed-function lighting, texture stages 1-7, texgen, border colour,
  wireframe/point fill, depth-of-field, two-sided stencil, separate alpha blend.
- Render-target switching (`BindRenderTarget`/`BindDepthStencil` are no-ops);
  depth textures are created but not sampled.
- Indexed draws upload indices into the vertex buffer tail and draw with
  32-bit indices (the seam carries both widths).
