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
- **Render targets**: `BindRenderTarget` selects a colour texture (created with
  `COLOR_ATTACHMENT` usage) optionally paired with a depth-only surface or a
  sampleable depth texture; render passes and framebuffers are cached by
  attachment view/format/extent, images are transitioned from tracked layouts
  (render-target colour/depth end in `SHADER_READ_ONLY_OPTIMAL`), and colour
  rebind detaches depth like GL/GLES. Incomplete or storage-less handles fail
  honestly (no draw/clear); lost handles restore the default target.
- **Depth of field**: `PostProcessDepthOfField` runs a GLSL 450 port of the GL
  pass (`backends/vk/shaders/dof.{vert,frag}`): linearised depth, circle of
  confusion and the 12-tap disc blur, sampling the scene colour and depth
  textures with cached descriptor sets and 28-byte push constants.
- **Swapchain and presentation**: the window layer creates the SDL Vulkan
  surface and hands it to the backend (`GetNativeInstance`/`AttachSurface`);
  the backend owns the swapchain (format fallback R8G8B8A8 -> B8G8R8A8 ->
  SRGB, FIFO, per-image views/framebuffers, acquire/present semaphores),
  presents in `Present()` and recreates the swapchain when the surface extent
  changes. `test_vulkan_present` covers hidden presentation, resize and the
  validation layer.
- **State**: one pipeline per (blend, depth, cull, topology, vertex layout);
  the fixed-function stage (texture stage 0 combine, alpha test, fog, lighting)
  is uniform-driven in the shader, so it does not multiply pipelines.
- **Uniforms**: a dynamic uniform buffer (one 1440-byte std140 block per draw):
  matrices, texture/alpha/fog state, the fixed-function lighting state (light
  flags, global ambient, material ambient/diffuse/emissive/specular/power, 8
  lights with eye-space position/direction, diffuse/ambient/specular,
  attenuation and spot cutoff/exponent/enabled) and the inverse-transpose
  normal matrix.
- **Vertex input**: the shader pair declares four inputs, always described in
  the pipeline: loc0 position (`vec3`), loc1 colour (`R8G8B8A8_UNORM`), loc2
  texcoord (`vec2`), loc3 normal (`vec3`). Attributes the FVF does not carry
  point at offset 0 and are ignored through the state flags. FVF PNT332
  (stride 32: position at 0, normal at 12, texcoord at 24) draws supply the
  loc3 normal.
- **Lighting**: GL fixed-function lighting runs in the shader pair: emissive
  plus material and global ambient terms, 8 directional/point/spot lights with
  attenuation, spot cutoff and exponent, and Blinn-Phong specular, mirroring
  the GL backend's `GL_LIGHT`/`glMaterial` state in eye space.
- **Indexed draws**: indices are uploaded into the vertex buffer allocation
  (created with `VERTEX_BUFFER | INDEX_BUFFER` usage) and bound with
  `vkCmdBindIndexBuffer` (UINT16 or UINT32; the seam carries both widths),
  then drawn with `vkCmdDrawIndexed`.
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

## Results (Mesa 26.3.3, 160x120, 25 scenes, 2026-12-26)

25 synthetic scenes: the original 12 plus `xyzrhw_quad`, `fog_exp`, `blend_add`,
`cull_ccw`, `depth_greater`, `texture_clamp`, `alpha_test_less`,
`texture_linear`, `texture_16bit`, `texture_dxt1`, `texture_mip`,
`incremental_state`, `incremental_overdraw`.

| Device | Scenes | Notes |
|---|---|---|
| lavapipe (software Vulkan) | 25/25, 100.00% | max_delta 0 on 23 scenes; 1 on `ortho_triangle` and `texture_dxt1` |
| RADV (Radeon 890M, hardware) | 18/25 | the 7 nearest-sampled textured scenes differ at texel boundaries |

The RADV failures (`checker_nearest`, `texture_modulate`, `texture_wrap`,
`alpha_test`, `alpha_test_less`, `texture_16bit`, `texture_dxt1`) are
radeonsi-vs-llvmpipe texel-boundary rounding, not a backend difference: the
first five produce the same raw hashes as the desktop GL and GLES backends on
the same driver.

### E06 client scenario suite (2026-12-27)

The 9-scenario E06 testroom suite (1024x768, client frames compared with the GL
goldens) passes 9/9: `model` (3748 distinct colours) and `animation` (10080
distinct colours) match at 100.00% similarity with 0 pixels over tolerance and
a 1-LSB residual (7539 px and 13872 px); the remaining residual is 1 LSB on
`text` and AA-edge pixels on `ui_2d`/`ui_3d`/`input`. 0 VUID lines under the
Khronos validation layer.

## Shared with the GLES backend

- The `RenderState` snapshot and the D3D9 façade above the seam.
- The fixed-function combine / alpha-test / fog / lighting logic (same
  functions in the GLSL ES 3.00 and GLSL 450 shaders; only the language version
  and uniform plumbing differ).
- The golden test harness: same scenes, same goldens, same pixel comparison.

## Not implemented yet (documented gaps)

- Texture stages 1-7, texgen, border colour, wireframe/point fill,
  two-sided stencil, separate alpha blend.
- Depth clears are D32 only (no stencil aspect); stencil clears are ignored.
