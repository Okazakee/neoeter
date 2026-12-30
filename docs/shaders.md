# Shader sources

Backend shader sources live as files under
`src/platform/base/backends/<backend>/shaders/`. The Vulkan backend compiles
its GLSL to SPIR-V at build time and embeds the result; the GL and GLES
backends load GLSL source text at runtime through `Neoeter::LoadShaderSource`.

## Loader API

`include/Neoeter/Platform/Base/ShaderSource.h`:

```cpp
bool Neoeter::LoadShaderSource(const char* relativePath, std::string* out, std::string* error);
```

- `relativePath` is relative to a shader root, e.g. `gl/dof.vert`. Absolute
  paths are rejected.
- The process working directory is never searched.
- Resolution order:
  1. `NEOETER_SHADER_DIR` environment variable (absolute directory): tests and
     overrides. When set it is authoritative: a missing file fails instead of
     falling through to the other roots.
  2. `<directory of the running executable>/shaders` (`/proc/self/exe` on
     Linux): the installed runtime layout (`share/neoeter/shaders/...` copied
     next to the binary).
  3. `NEOETER_SOURCE_SHADER_DIR` compile-time definition:
     `${CMAKE_CURRENT_SOURCE_DIR}/backends` of the `platform/base` package
     (`src/platform/base/backends` in this repository) for dev builds. The
     source tree keeps each backend's shaders in a `shaders` subdirectory, so
     `<backend>/<file>` is also tried as `<root>/<backend>/shaders/<file>`
     (e.g. `gl/dof.vert` -> `backends/gl/shaders/dof.vert`).
- On success `*out` holds the exact file bytes. On failure the function
  returns `false`, `*error` names the relative path and every path tried with
  its failure reason, and `*out` is left empty. An empty file is an error, never
  a silently empty source.

Consumers treat a `false` return as an honest failure of the shader program
(diagnostic on stderr, program creation fails) - they never compile a fallback.

## Install rule

`cmake/NeoeterInstall.cmake` installs the GL and GLES shader files:

```
install(DIRECTORY .../src/platform/base/backends/gl/shaders/
    DESTINATION share/neoeter/shaders/gl
    FILES_MATCHING PATTERN "*.vert" PATTERN "*.frag")
install(DIRECTORY .../src/platform/base/backends/gles/shaders/
    DESTINATION share/neoeter/shaders/gles
    FILES_MATCHING PATTERN "*.vert" PATTERN "*.frag")
```

so an installed tree places `dof.vert`/`dof.frag` under
`<prefix>/share/neoeter/shaders/gl/` and the GLES shader files under
`<prefix>/share/neoeter/shaders/gles/`, matching the executable-relative
lookup when the executable lives in `<prefix>/bin` with a sibling `shaders`
directory (or when `NEOETER_SHADER_DIR` points at
`<prefix>/share/neoeter/shaders`).

## Migrated shaders

| Backend | File | Symbol before |
|---|---|---|
| GL | `gl/shaders/dof.vert` | `s_vertexSource` in `backends/gl/GLRenderBackend.cpp` |
| GL | `gl/shaders/dof.frag` | `s_fragmentSource` in `backends/gl/GLRenderBackend.cpp` |
| GL | `gl/shaders/combine.frag` | `kCombineFragmentShader` in `backends/gl/GLRenderBackend.cpp` |
| GLES | `gles/shaders/fixed_function.vert` | `kVertexShader` in `backends/gles/GLESRenderBackend.cpp` |
| GLES | `gles/shaders/fixed_function.frag` | `kFragmentShader` in `backends/gles/GLESRenderBackend.cpp` |
| GLES | `gles/shaders/dof.vert` | `s_vertexSource` in `backends/gles/GLESRenderBackend.cpp` |
| GLES | `gles/shaders/dof.frag` | `s_fragmentSource` in `backends/gles/GLESRenderBackend.cpp` |

The files hold the exact GLSL bytes of the former raw string literals (sha256
verified against the removed literals). No inline GLSL source remains in the
GL or GLES backend C++; the Vulkan backend stays on build-time SPIR-V files.

## Tests

`src/platform/base/tests/test_shader_source.cpp` (CTest `test_shader_source`)
covers cwd independence, the env override, the authoritative override, missing
files with tried paths, empty files and invalid paths.
