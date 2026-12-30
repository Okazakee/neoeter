#include <Neoeter/Platform/Base/ShaderSource.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <limits.h>
#include <unistd.h>
#endif

namespace Neoeter
{
	namespace
	{
		std::string ExecutableDirectory()
		{
#if defined(_WIN32)
			char path[MAX_PATH] = {};
			DWORD length = GetModuleFileNameA(nullptr, path, MAX_PATH);
			if (length == 0 || length >= MAX_PATH)
				return std::string();
			std::string full(path, (std::size_t)length);
			std::size_t slash = full.find_last_of("\\/");
			return slash == std::string::npos ? std::string() : full.substr(0, slash);
#else
			char path[PATH_MAX] = {};
			ssize_t length = ::readlink("/proc/self/exe", path, sizeof(path) - 1);
			if (length <= 0)
				return std::string();
			std::string full(path, (std::size_t)length);
			std::size_t slash = full.find_last_of('/');
			return slash == std::string::npos ? std::string() : full.substr(0, slash);
#endif
		}

		bool ReadWholeFile(const std::string& path, std::string* out, std::string* error)
		{
			errno = 0;
			std::FILE* file = std::fopen(path.c_str(), "rb");
			if (!file)
			{
				if (error)
					*error = std::string("open failed: ") + std::strerror(errno);
				return false;
			}

			std::string data;
			char buffer[4096];
			std::size_t count = 0;
			while ((count = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
				data.append(buffer, count);

			bool readOk = std::ferror(file) == 0;
			int readErrno = errno;
			std::fclose(file);
			if (!readOk)
			{
				if (error)
					*error = std::string("read failed: ") + std::strerror(readErrno);
				return false;
			}
			if (data.empty())
			{
				if (error)
					*error = "file is empty";
				return false;
			}
			*out = data;
			return true;
		}

		bool IsAbsolutePath(const char* path)
		{
#if defined(_WIN32)
			if (path[0] == '\\' || path[0] == '/')
				return true;
			return path[0] != '\0' && path[1] == ':';
#else
			return path[0] == '/';
#endif
		}
	}

	bool LoadShaderSource(const char* relativePath, std::string* out, std::string* error)
	{
		if (out)
			out->clear();
		if (error)
			error->clear();

		if (!out)
		{
			if (error)
				*error = "shader output buffer is null";
			return false;
		}
		if (!relativePath || relativePath[0] == '\0')
		{
			if (error)
				*error = "shader path is empty";
			return false;
		}
		if (IsAbsolutePath(relativePath))
		{
			if (error)
				*error = std::string("shader path must be relative: ") + relativePath;
			return false;
		}

		std::vector<std::string> roots;
		std::string relative(relativePath);
		const char* envDir = std::getenv("NEOETER_SHADER_DIR");
		if (envDir && envDir[0] != '\0')
		{
			// Explicit override: authoritative, no fallback to the other roots.
			roots.push_back(envDir);
		}
		else
		{
			std::string exeDir = ExecutableDirectory();
			if (!exeDir.empty())
				roots.push_back(exeDir + "/shaders");
#ifdef NEOETER_SOURCE_SHADER_DIR
			roots.push_back(NEOETER_SOURCE_SHADER_DIR);
#endif
		}

		if (roots.empty())
		{
			if (error)
				*error = std::string("no shader directory available (executable path unknown, "
					"NEOETER_SOURCE_SHADER_DIR not defined) for ") + relativePath;
			return false;
		}

		std::string tried;
		for (const std::string& root : roots)
		{
			std::string rootPath = root;
			if (!rootPath.empty() && rootPath.back() != '/' && rootPath.back() != '\\')
				rootPath += '/';

			std::vector<std::string> candidates;
			candidates.push_back(rootPath + relative);
#ifdef NEOETER_SOURCE_SHADER_DIR
			// The source tree keeps each backend's shaders in a "shaders"
			// subdirectory (backends/<backend>/shaders/<file>) while the
			// installed tree namespaces by backend (shaders/<backend>/<file>).
			if (root == NEOETER_SOURCE_SHADER_DIR)
			{
				std::size_t slash = relative.find('/');
				if (slash != std::string::npos)
					candidates.push_back(rootPath + relative.substr(0, slash) + "/shaders/" +
						relative.substr(slash + 1));
			}
#endif

			for (const std::string& path : candidates)
			{
				std::string text;
				std::string readError;
				if (ReadWholeFile(path, &text, &readError))
				{
					*out = text;
					return true;
				}
				if (!tried.empty())
					tried += " | ";
				tried += path + " (" + readError + ")";
			}
		}

		if (error)
			*error = std::string("shader source not found: ") + relativePath + "; tried: " + tried;
		return false;
	}
}
