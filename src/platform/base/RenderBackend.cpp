// Backend selection.
//
// The backend is chosen at configure time: one binary per backend, no runtime
// #if maze. OPENMT2_RENDERER_GL selects the desktop OpenGL backend,
// OPENMT2_RENDERER_GLES the OpenGL ES 3 backend; the build defines exactly one.

#include <Neoeter/Platform/RenderBackend.h>

namespace
{
	int gs_lightingDisabledDepth = 0;
}

void Platform_PushLightingDisabled()
{
	++gs_lightingDisabledDepth;
}

void Platform_PopLightingDisabled()
{
	if (gs_lightingDisabledDepth > 0)
		--gs_lightingDisabledDepth;
}

bool Platform_IsLightingDisabled()
{
	return gs_lightingDisabledDepth > 0;
}

#if defined(OPENMT2_RENDERER_GL)

#include "backends/gl/GLRenderBackend.h"

IRenderBackend& Platform_GetRenderBackend()
{
	// GL state is process-wide, so the backend is too. Construction performs no
	// GL call, which keeps headless tests that never draw independent of a
	// context.
	static eterbase::gl::GLRenderBackend backend;
	return backend;
}

#elif defined(OPENMT2_RENDERER_GLES)

#include "backends/gles/GLESRenderBackend.h"

IRenderBackend& Platform_GetRenderBackend()
{
	static eterbase::gles::GLESRenderBackend backend;
	return backend;
}

#endif // OPENMT2_RENDERER_GL || OPENMT2_RENDERER_GLES
