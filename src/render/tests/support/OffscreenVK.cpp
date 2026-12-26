#include "support/OffscreenVK.h"

#include <Neoeter/Platform/RenderBackend.h>

#include <cstdint>
#include <vector>

namespace render
{

	OffscreenVK::OffscreenVK() = default;

	OffscreenVK::~OffscreenVK()
	{
		Destroy();
	}

	bool OffscreenVK::Create(int width, int height, std::string* error)
	{
		if (width <= 0 || height <= 0)
		{
			if (error)
				*error = "invalid offscreen target size";
			return false;
		}

		// Caps() forces the backend to create its Vulkan device.
		const RenderCaps caps = Platform_GetRenderBackend().Caps();
		if (caps.maxTextureSize == 0)
		{
			if (error)
				*error = "Vulkan backend failed to initialize";
			return false;
		}

		m_width = width;
		m_height = height;
		m_renderer = "Vulkan (offscreen)";
		return true;
	}

	void OffscreenVK::Destroy()
	{
		m_width = 0;
		m_height = 0;
		m_renderer.clear();
	}

	bool OffscreenVK::Capture(Image* image, std::string* error)
	{
		if (!image || m_width <= 0 || m_height <= 0)
		{
			if (error)
				*error = "offscreen target is not initialized";
			return false;
		}

		std::vector<uint32_t> argb(static_cast<std::size_t>(m_width) * m_height);
		if (!Platform_GetRenderBackend().Readback(0, 0, static_cast<uint32_t>(m_width),
												  static_cast<uint32_t>(m_height), argb.data()))
		{
			if (error)
				*error = "Vulkan readback failed";
			return false;
		}

		// Readback returns rows top-down (Vulkan framebuffer order), which is
		// what the PNG writer expects.
		image->width = m_width;
		image->height = m_height;
		image->rgba.resize(argb.size() * 4);
		for (std::size_t i = 0; i < argb.size(); ++i)
		{
			const uint32_t pixel = argb[i];
			image->rgba[i * 4 + 0] = static_cast<uint8_t>((pixel >> 16) & 0xFF);
			image->rgba[i * 4 + 1] = static_cast<uint8_t>((pixel >> 8) & 0xFF);
			image->rgba[i * 4 + 2] = static_cast<uint8_t>(pixel & 0xFF);
			image->rgba[i * 4 + 3] = static_cast<uint8_t>((pixel >> 24) & 0xFF);
		}
		return image->Valid();
	}

} // namespace render
