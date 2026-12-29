# Renderer tests (GL / GLES / VK)

The renderer test suite is the same source for all three backends: configure the
build with `-DNEOETER_RENDERER=GL` (default, reference), `GLES` or `VK`, and run
`ctest`. `render_golden` renders 60 synthetic scenes into a 160x120 target and
compares them against `golden/render/*.png`; the other tests cover the seam,
capability honesty, per-frame capacity and (VK only) swapchain presentation.

Software drivers only: GL/GLES are pinned to Mesa 22.3.6 llvmpipe
(`LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe`, EGL surfaceless), VK to
lavapipe (`VK_LOADER_DRIVERS_SELECT=lvp_icd*`). See `golden/render/README.md`
for the pinned environment and the golden update log.

## Images

| Image | Used for | Contents |
|---|---|---|
| `ghcr.io/open-mt2/devkit:latest` | GL and GLES configure, build, ctest | Debian bookworm, Mesa 22.3.6 llvmpipe (GL 4.5 compat + GLES 3.0), no Vulkan headers |
| `openmt2-devkit-w5:local` | VK configure and build | devkit + Vulkan headers, lavapipe ICD (`mesa-vulkan-drivers`), no validation layer, no Xvfb |
| `openmt2-devkit-headless:local` | VK ctest, validation, presentation | devkit + Vulkan headers + `VK_LAYER_KHRONOS_validation` + Xvfb + the E07 recipe-key label |

`openmt2-devkit-headless:local` is the only image that can run the VK validation
and presentation tests. Without the Khronos validation layer,
`run_validation.sh` prints `SKIP: VK_LAYER_KHRONOS_validation is not installed`
and exits 77; CTest reports the test as **Skipped** (not Failed) because the
`render_golden_validation` and `vulkan_present_validation` tests set
`SKIP_RETURN_CODE 77`. A skipped validation test is not evidence of a clean
validation run: run it in the headless image.

## GL and GLES

```bash
# configure + build (swap in -DNEOETER_RENDERER=GLES for the ES build)
docker run --entrypoint /bin/bash --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/neoeter":/src:ro -v "$PWD/build-gl":/build \
  ghcr.io/open-mt2/devkit:latest -lc \
  'cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON \
     -DNEOETER_BUILD_TESTS=ON -DNEOETER_RENDERER=GL && cmake --build /build -j4'

# ctest (the source mount supplies the compile-time golden path)
docker run --entrypoint /bin/bash --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/neoeter":/src:ro -v "$PWD/build-gl":/build -w /build \
  ghcr.io/open-mt2/devkit:latest -lc \
  'LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe ctest --output-on-failure -j2'
```

## VK

Configure and build in the W5 image (the devkit image has no Vulkan headers:
`Could NOT find Vulkan`):

```bash
docker run --entrypoint /bin/bash --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/neoeter":/src:ro -v "$PWD/build-vk":/build \
  openmt2-devkit-w5:local -lc \
  'cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON \
     -DNEOETER_BUILD_TESTS=ON -DNEOETER_RENDERER=VK && cmake --build /build -j4'
```

Run the suite in the headless image (validation layer + Xvfb for the
presentation tests; `vulkan_present*` skip without a display):

```bash
docker run --entrypoint /bin/bash --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/neoeter":/src:ro -v "$PWD/build-vk":/build -w /build \
  openmt2-devkit-headless:local -lc \
  'Xvfb :99 -screen 0 1024x768x24 -nolisten tcp -ac >/tmp/xvfb.log 2>&1 & sleep 1;
   DISPLAY=:99 VK_LOADER_DRIVERS_SELECT="lvp_icd*" LIBGL_ALWAYS_SOFTWARE=1 \
   GALLIUM_DRIVER=llvmpipe ctest --output-on-failure -j2'
```

Validation and presentation only (what CI checks on VK):

```bash
docker run --entrypoint /bin/bash --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD/neoeter":/src:ro -v "$PWD/build-vk":/build -w /build \
  openmt2-devkit-headless:local -lc \
  'Xvfb :99 -screen 0 1024x768x24 -nolisten tcp -ac >/tmp/xvfb.log 2>&1 & sleep 1;
   DISPLAY=:99 VK_LOADER_DRIVERS_SELECT="lvp_icd*" LIBGL_ALWAYS_SOFTWARE=1 \
   GALLIUM_DRIVER=llvmpipe \
   ctest -R "render_golden_validation|vulkan_present" --output-on-failure'
```

`render_golden_validation` runs the complete `render_golden` binary under
`VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` through `run_validation.sh`,
which fails on any `VUID-`, `Validation Error` or `Validation Warning` line and
passes only when the log is clean.

## Known driver limits in this harness

- lavapipe (software Vulkan) hangs inside `vkQueueWaitIdle` above roughly 126
  draws in one command buffer (measured 125 OK / 127 hang, also before P1-4).
  The golden scene `many_draws` therefore draws 100 quads; a 10,000-draw frame
  is covered record-only by `render_capacity` (no submit, no readback).
- The golden baseline is the Mesa 22.3.6 llvmpipe frame. Hardware drivers
  (radeonsi, RADV) differ at exact texel boundaries on the nearest-sampled
  scenes; see `docs/gles-backend.md` and `docs/vulkan-backend.md`.
