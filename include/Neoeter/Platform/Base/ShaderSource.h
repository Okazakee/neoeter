#pragma once

#include <string>

namespace Neoeter
{
	// Loads a shader source file by a path relative to the shader roots. The
	// process working directory is never searched. Resolution order:
	//   1. NEOETER_SHADER_DIR (environment override, authoritative when set)
	//   2. <directory of the running executable>/shaders
	//   3. NEOETER_SOURCE_SHADER_DIR (build-time source tree, dev builds); the
	//      source tree keeps shaders under <backend>/shaders/, so <backend>/<file>
	//      is also tried as <root>/<backend>/shaders/<file>
	// Returns true and stores the exact file bytes in *out on success. On
	// failure returns false, fills *error with the paths that were tried and
	// leaves *out empty (never a partial or silently empty source).
	bool LoadShaderSource(const char* relativePath, std::string* out, std::string* error);
}
