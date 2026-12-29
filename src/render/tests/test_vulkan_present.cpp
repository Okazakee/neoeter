// ============================================================================
// test_vulkan_present.cpp - swapchain presentation test (Vulkan backend)
// ============================================================================
// Creates an SDL window, attaches a VkSurfaceKHR to the Vulkan backend,
// renders frames through the D3D9 facade into the swapchain and presents them.
// The readback frame is checked against the drawn geometry.
//
// Modes:
//   (default)      hidden 160x120 window: 3 frames + readback check (headless
//                  ctest runs use this).
//   --visible      visible 320x260 window: the same frames plus a hold so an
//                  external screenshot can capture the presented image.
//   --resize       resize the window mid-run and verify the swapchain is
//                  recreated at the new extent (readback at the new size).
//   --hold N       keep presenting N seconds after the checks (default 0).
//
// Skips (exit 77, ctest SKIP_RETURN_CODE) when no surface can be created.

#include <Neoeter/Render/StdAfx.h>
#include <Neoeter/Render/GrpDevice.h>
#include <Neoeter/Render/StateManager.h>
#include <Neoeter/Platform/RenderBackend.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

namespace
{

	struct Options
	{
			bool visible = false;
			bool resize = false;
			int holdSeconds = 0;
			bool skip = false;
	};

	constexpr uint32_t kBackground = 0xFF101820;

	struct Vertex
	{
			float x;
			float y;
			float z;
			uint32_t color;
			float u;
			float v;
	};

	constexpr uint32_t kFvf = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;

	struct Renderer : public CGraphicBase
	{
			LPDIRECT3DDEVICE9 Device() const { return ms_lpd3dDevice; }

			void DrawQuad(float left, float top, float right, float bottom, uint32_t color)
			{
				std::vector<Vertex> vertices = {
					{left, top, -0.5f, color, 0.0f, 0.0f},
					{right, top, -0.5f, color, 1.0f, 0.0f},
					{right, bottom, -0.5f, color, 1.0f, 1.0f},
					{left, top, -0.5f, color, 0.0f, 0.0f},
					{right, bottom, -0.5f, color, 1.0f, 1.0f},
					{left, bottom, -0.5f, color, 0.0f, 1.0f},
				};
				Device()->SetFVF(kFvf);
				STATEMANAGER.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, vertices.data(),
											 static_cast<uint32_t>(sizeof(Vertex)));
			}
	};

	void ResetState(Renderer& renderer, int width, int height)
	{
		STATEMANAGER.SetDefaultState();
		STATEMANAGER.SetRenderState(D3DRS_ZENABLE, FALSE);
		STATEMANAGER.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
		STATEMANAGER.SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
		STATEMANAGER.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
		STATEMANAGER.SetRenderState(D3DRS_FOGENABLE, FALSE);
		STATEMANAGER.SetRenderState(D3DRS_LIGHTING, FALSE);
		STATEMANAGER.SetTexture(0, nullptr);
		D3DVIEWPORT9 viewport = {0, 0, (DWORD)width, (DWORD)height, 0.0f, 1.0f};
		renderer.Device()->SetViewport(&viewport);
		renderer.SetOrtho2D(static_cast<float>(width), static_cast<float>(height), 1.0f);
		D3DXMATRIX identity;
		D3DXMatrixIdentity(&identity);
		STATEMANAGER.SetTransform(D3DTS_WORLD, &identity);
		STATEMANAGER.SetTransform(D3DTS_VIEW, &identity);
	}

	// A small multi-colour scene so the presented image is unmistakable.
	void DrawScene(Renderer& renderer, IRenderBackend& backend, int width, int height)
	{
		ResetState(renderer, width, height);
		STATEMANAGER.BeginScene();
		renderer.Device()->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kBackground, 1.0f, 0);
		const float w = static_cast<float>(width);
		const float h = static_cast<float>(height);
		renderer.DrawQuad(w * 0.10f, h * 0.10f, w * 0.45f, h * 0.45f, D3DCOLOR_ARGB(255, 220, 60, 60));
		renderer.DrawQuad(w * 0.55f, h * 0.10f, w * 0.90f, h * 0.45f, D3DCOLOR_ARGB(255, 60, 200, 90));
		renderer.DrawQuad(w * 0.10f, h * 0.55f, w * 0.90f, h * 0.90f, D3DCOLOR_ARGB(255, 60, 120, 220));
		STATEMANAGER.EndScene();
		(void)backend;
	}

	void Hold(IRenderBackend& backend, Renderer& renderer, int width, int height, int seconds)
	{
		if (seconds <= 0)
			return;
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
		while (std::chrono::steady_clock::now() < deadline)
		{
			DrawScene(renderer, backend, width, height);
			backend.Present();
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			SDL_PumpEvents();
		}
	}

} // namespace

int main(int argc, char** argv)
{
	Options options;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--visible") == 0)
			options.visible = true;
		else if (std::strcmp(argv[i], "--resize") == 0)
			options.resize = true;
		else if (std::strcmp(argv[i], "--hold") == 0 && i + 1 < argc)
			options.holdSeconds = std::atoi(argv[++i]);
	}

	if (SDL_Init(SDL_INIT_VIDEO) != 0)
	{
		std::printf("[SKIP] SDL_Init failed: %s\n", SDL_GetError());
		return 77;
	}

	int width = options.visible || options.resize ? 320 : 160;
	int height = options.visible || options.resize ? 260 : 120;

	SDL_Window* window = SDL_CreateWindow("Oter - Vulkan swapchain test", SDL_WINDOWPOS_CENTERED,
										  SDL_WINDOWPOS_CENTERED, width, height,
										  SDL_WINDOW_VULKAN | (options.visible || options.resize ? SDL_WINDOW_SHOWN : SDL_WINDOW_HIDDEN));
	if (!window)
	{
		std::printf("[SKIP] SDL_CreateWindow failed: %s\n", SDL_GetError());
		SDL_Quit();
		return 77;
	}
	if (options.resize)
		SDL_SetWindowResizable(window, SDL_TRUE);
	SDL_RaiseWindow(window);

	IRenderBackend& backend = Platform_GetRenderBackend();
	unsigned int extensionCount = 0;
	SDL_Vulkan_GetInstanceExtensions(window, &extensionCount, nullptr);
	std::vector<const char*> extensions(extensionCount);
	SDL_Vulkan_GetInstanceExtensions(window, &extensionCount, extensions.data());
	VkInstance instance = reinterpret_cast<VkInstance>(
		backend.GetNativeInstance(extensions.data(), extensionCount));
	if (!instance)
	{
		std::printf("[FAIL] backend returned no VkInstance\n");
		return 1;
	}
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	if (SDL_Vulkan_CreateSurface(window, instance, &surface) != SDL_TRUE)
	{
		std::printf("[SKIP] SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError());
		return 77;
	}
	if (!backend.AttachSurface(reinterpret_cast<void*>(surface), width, height))
	{
		std::printf("[FAIL] AttachSurface failed\n");
		return 1;
	}

	CGraphicDevice device;
	device.InitBackBufferCount(1);
	if (device.Create(reinterpret_cast<PlatformWindow>(window), width, height, true, 32, 0) !=
		CGraphicDevice::CREATE_OK)
	{
		std::printf("[FAIL] CGraphicDevice::Create failed\n");
		return 1;
	}

	Renderer renderer;
	const uint32_t quadColor = D3DCOLOR_ARGB(255, 220, 60, 60);

	// Frame 1: render and present (no readback).
	ResetState(renderer, width, height);
	STATEMANAGER.BeginScene();
	renderer.Device()->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kBackground, 1.0f, 0);
	renderer.DrawQuad(width * 0.10f, height * 0.10f, width * 0.45f, height * 0.45f, quadColor);
	STATEMANAGER.EndScene();
	backend.Present();

	if (options.resize)
	{
		// Resize mid-run: the swapchain must be recreated at the new extent and
		// rendering must continue into the new images.
		const int newWidth = 240;
		const int newHeight = 180;
		SDL_SetWindowSize(window, newWidth, newHeight);
		bool resized = false;
		for (int i = 0; i < 200 && !resized; ++i)
		{
			SDL_Event event;
			while (SDL_PollEvent(&event))
			{
				if (event.type == SDL_WINDOWEVENT &&
					(event.window.event == SDL_WINDOWEVENT_RESIZED || event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED))
					resized = true;
			}
			if (!resized)
				SDL_Delay(10);
		}
		int actualWidth = 0;
		int actualHeight = 0;
		SDL_GetWindowSize(window, &actualWidth, &actualHeight);
		std::printf("[info] resize requested %dx%d, window reports %dx%d (event %s)\n", newWidth, newHeight,
					actualWidth, actualHeight, resized ? "seen" : "timeout");
		width = actualWidth > 0 ? actualWidth : newWidth;
		height = actualHeight > 0 ? actualHeight : newHeight;

		DrawScene(renderer, backend, width, height);
		std::vector<uint32_t> pixels(static_cast<size_t>(width) * height);
		if (!backend.Readback(0, 0, static_cast<uint32_t>(width), static_cast<uint32_t>(height),
							  pixels.data()))
		{
			std::printf("[FAIL] Readback after resize failed\n");
			return 1;
		}
		backend.Present();
		const uint32_t corner = pixels[0];
		// Sample inside the blue band of DrawScene (the bottom third, screen
		// y=72%). Readback rows are bottom-up, so that is buffer row 28%.
		const uint32_t sample = pixels[static_cast<size_t>(height * 28 / 100) * width + width / 2];
		if (((corner >> 16) & 0xFF) != 0x10 || ((sample >> 16) & 0xFF) != 60)
		{
			std::printf("[FAIL] resize pixels: sample=0x%08x corner=0x%08x\n", sample, corner);
			return 1;
		}
		std::printf("[PASS] swapchain recreated at %dx%d, frame rendered and presented\n", width, height);
	}
	else
	{
		// Frame 2: render, read the swapchain image back, then present.
		// The quad is relative to the window so the check holds at any size.
		const float qw = static_cast<float>(width);
		const float qh = static_cast<float>(height);
		ResetState(renderer, width, height);
		STATEMANAGER.BeginScene();
		renderer.Device()->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kBackground, 1.0f, 0);
		renderer.DrawQuad(qw * 0.10f, qh * 0.10f, qw * 0.45f, qh * 0.45f, quadColor);
		STATEMANAGER.EndScene();

		std::vector<uint32_t> pixels(static_cast<size_t>(width) * height);
		if (!backend.Readback(0, 0, static_cast<uint32_t>(width), static_cast<uint32_t>(height),
							  pixels.data()))
		{
			std::printf("[FAIL] Readback from the swapchain image failed\n");
			return 1;
		}
		backend.Present();

		// Readback rows are bottom-up: screen (27%, 27%) is buffer row 73%.
		const uint32_t centre = pixels[static_cast<size_t>(height * 73 / 100) * width + width * 27 / 100];
		const uint32_t corner = pixels[0];
		const uint32_t centreRed = (centre >> 16) & 0xFF;
		const uint32_t cornerRed = (corner >> 16) & 0xFF;
		if (centreRed != 220 || cornerRed != 0x10)
		{
			std::printf("[FAIL] unexpected pixels: centre=0x%08x corner=0x%08x\n", centre, corner);
			return 1;
		}

		// Frame 3: present again without readback (two presents in a row).
		ResetState(renderer, width, height);
		STATEMANAGER.BeginScene();
		renderer.Device()->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kBackground, 1.0f, 0);
		renderer.DrawQuad(60.0f, 40.0f, 100.0f, 80.0f, D3DCOLOR_ARGB(255, 60, 200, 90));
		STATEMANAGER.EndScene();
		backend.Present();

		// Frame 4 (P1-4 G4.3): asymmetric offset viewport on the presented
		// target. The viewport rect is bottom-referenced like GL, so
		// D3DVIEWPORT9 y=10 height=40 fills buffer rows 10..49 in the bottom-up
		// readback, the same contract as the headless offscreen target.
		ResetState(renderer, width, height);
		STATEMANAGER.BeginScene();
		renderer.Device()->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kBackground, 1.0f, 0);
		D3DVIEWPORT9 offsetViewport = {0, 10, (DWORD)width, 40, 0.0f, 1.0f};
		renderer.Device()->SetViewport(&offsetViewport);
		renderer.DrawQuad(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
						  D3DCOLOR_ARGB(255, 210, 90, 150));
		STATEMANAGER.EndScene();
		std::vector<uint32_t> vpPixels(static_cast<size_t>(width) * height);
		if (!backend.Readback(0, 0, static_cast<uint32_t>(width), static_cast<uint32_t>(height),
							  vpPixels.data()))
		{
			std::printf("[FAIL] Readback for the offset viewport failed\n");
			return 1;
		}
		backend.Present();
		const uint32_t inside = vpPixels[static_cast<size_t>(height > 30 ? 30 : height / 2) * width + width / 2];
		const uint32_t below = vpPixels[static_cast<size_t>(height > 5 ? 5 : 0) * width + width / 2];
		const uint32_t above = vpPixels[static_cast<size_t>(height > 60 ? 60 : height - 1) * width + width / 2];
		if (((inside >> 16) & 0xFF) != 210 || ((below >> 16) & 0xFF) != 0x10 ||
			((above >> 16) & 0xFF) != 0x10)
		{
			std::printf("[FAIL] offset viewport pixels: inside=0x%08x below=0x%08x above=0x%08x\n",
						inside, below, above);
			return 1;
		}
		renderer.Device()->SetViewport(nullptr);

		std::printf("[PASS] presented 4 frames through the Vulkan swapchain (centre=0x%08x)\n", centre);
	}

	if (options.holdSeconds > 0 || options.visible)
	{
		const int hold = options.holdSeconds > 0 ? options.holdSeconds : 3;
		DrawScene(renderer, backend, width, height);
		backend.Present();
		std::printf("[info] holding the visible window for %d s\n", hold);
		Hold(backend, renderer, width, height, hold);
	}

	device.Destroy();
	SDL_DestroyWindow(window);
	Platform_ResetRenderBackend();
	SDL_Quit();
	return 0;
}
