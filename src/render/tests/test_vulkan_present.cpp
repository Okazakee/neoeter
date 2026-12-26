// ============================================================================
// test_vulkan_present.cpp - swapchain presentation smoke test (Vulkan backend)
// ============================================================================
// Creates a hidden SDL window, attaches a VkSurfaceKHR to the Vulkan backend,
// renders frames through the D3D9 facade into the swapchain and presents them.
// The second frame is read back from the swapchain image before presenting to
// verify the drawn geometry. Skips (exit 0) when no surface can be created.

#include <Neoeter/Render/StdAfx.h>
#include <Neoeter/Render/GrpDevice.h>
#include <Neoeter/Render/StateManager.h>
#include <Neoeter/Platform/RenderBackend.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <cstdio>
#include <vector>

namespace
{

	constexpr int kWidth = 160;
	constexpr int kHeight = 120;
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

	void ResetState(Renderer& renderer)
	{
		STATEMANAGER.SetDefaultState();
		STATEMANAGER.SetRenderState(D3DRS_ZENABLE, FALSE);
		STATEMANAGER.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
		STATEMANAGER.SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
		STATEMANAGER.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
		STATEMANAGER.SetRenderState(D3DRS_FOGENABLE, FALSE);
		STATEMANAGER.SetRenderState(D3DRS_LIGHTING, FALSE);
		STATEMANAGER.SetTexture(0, nullptr);
		D3DVIEWPORT9 viewport = {0, 0, kWidth, kHeight, 0.0f, 1.0f};
		renderer.Device()->SetViewport(&viewport);
		renderer.SetOrtho2D(static_cast<float>(kWidth), static_cast<float>(kHeight), 1.0f);
		D3DXMATRIX identity;
		D3DXMatrixIdentity(&identity);
		STATEMANAGER.SetTransform(D3DTS_WORLD, &identity);
		STATEMANAGER.SetTransform(D3DTS_VIEW, &identity);
	}

} // namespace

int main()
{
	if (SDL_Init(SDL_INIT_VIDEO) != 0)
	{
		std::printf("[SKIP] SDL_Init failed: %s\n", SDL_GetError());
		return 0;
	}
	SDL_Window* window = SDL_CreateWindow("vk-present-test", 0, 0, kWidth, kHeight,
										  SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN);
	if (!window)
	{
		std::printf("[SKIP] SDL_CreateWindow failed: %s\n", SDL_GetError());
		SDL_Quit();
		return 0;
	}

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
		return 0;
	}
	if (!backend.AttachSurface(reinterpret_cast<void*>(surface), kWidth, kHeight))
	{
		std::printf("[FAIL] AttachSurface failed\n");
		return 1;
	}

	CGraphicDevice device;
	device.InitBackBufferCount(1);
	if (device.Create(reinterpret_cast<PlatformWindow>(window), kWidth, kHeight, true, 32, 0) !=
		CGraphicDevice::CREATE_OK)
	{
		std::printf("[FAIL] CGraphicDevice::Create failed\n");
		return 1;
	}

	Renderer renderer;
	const uint32_t quadColor = D3DCOLOR_ARGB(255, 220, 60, 60);

	// Frame 1: render and present (no readback).
	ResetState(renderer);
	STATEMANAGER.BeginScene();
	renderer.Device()->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kBackground, 1.0f, 0);
	renderer.DrawQuad(40.0f, 30.0f, 120.0f, 90.0f, quadColor);
	STATEMANAGER.EndScene();
	backend.Present();

	// Frame 2: render, read the swapchain image back, then present.
	ResetState(renderer);
	STATEMANAGER.BeginScene();
	renderer.Device()->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kBackground, 1.0f, 0);
	renderer.DrawQuad(40.0f, 30.0f, 120.0f, 90.0f, quadColor);
	STATEMANAGER.EndScene();

	std::vector<uint32_t> pixels(static_cast<size_t>(kWidth) * kHeight);
	if (!backend.Readback(0, 0, kWidth, kHeight, pixels.data()))
	{
		std::printf("[FAIL] Readback from the swapchain image failed\n");
		return 1;
	}
	backend.Present();

	const uint32_t centre = pixels[static_cast<size_t>(kHeight / 2) * kWidth + kWidth / 2];
	const uint32_t corner = pixels[0];
	const uint32_t centreRed = (centre >> 16) & 0xFF;
	const uint32_t cornerRed = (corner >> 16) & 0xFF;
	if (centreRed != 220 || cornerRed != 0x10)
	{
		std::printf("[FAIL] unexpected pixels: centre=0x%08x corner=0x%08x\n", centre, corner);
		return 1;
	}

	// Frame 3: present again without readback (two presents in a row).
	ResetState(renderer);
	STATEMANAGER.BeginScene();
	renderer.Device()->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kBackground, 1.0f, 0);
	renderer.DrawQuad(60.0f, 40.0f, 100.0f, 80.0f, D3DCOLOR_ARGB(255, 60, 200, 90));
	STATEMANAGER.EndScene();
	backend.Present();

	std::printf("[PASS] presented 3 frames through the Vulkan swapchain (centre=0x%08x)\n", centre);
	device.Destroy();
	// SDL owns the surface: destroying the window releases it while the display
	// connection is still alive; the backend then releases device and instance.
	SDL_DestroyWindow(window);
	Platform_ResetRenderBackend();
	SDL_Quit();
	return 0;
}
