#pragma once

// OpenGL backend.
//
// Everything in EterBase that touches an OpenGL symbol lives under
// src/backends/gl/. The class is a pass-through: it translates
// the D3D9 vocabulary of the snapshot into the fixed-function GL calls, in
// the same order.

#include <Neoeter/Platform/RenderBackend.h>

#include <vector>

namespace eterbase
{
	namespace gl
	{

		class GLRenderBackend final : public IRenderBackend
		{
			public:
				GLRenderBackend() = default;
				~GLRenderBackend() override;

				RenderCaps Caps() const override;

				RenderHandle CreateTexture() override;
				RenderHandle CreateDepthStencil(uint32_t width, uint32_t height) override;
				RenderHandle CreateDepthTexture(uint32_t width, uint32_t height) override;
				void Destroy(RenderHandle handle) override;

				void UploadTextureLevel(RenderHandle texture, uint32_t level, uint32_t format,
										uint32_t width, uint32_t height, const void* data,
										size_t size) override;
				void FinalizeTexture(RenderHandle texture, uint32_t maxLevel) override;
				uintptr_t GetNativeTexture(RenderHandle texture) override;

				void BindDefaultRenderTarget() override;
				void BindRenderTarget(RenderHandle colorTexture) override;
				void BindDepthStencil(RenderHandle depthStencil) override;
				void BindDepthTexture(RenderHandle depthTexture) override;
				bool PostProcessDepthOfField(RenderHandle colorTexture, RenderHandle depthTexture,
											 const DepthOfFieldParams& params,
											 uint32_t width, uint32_t height) override;
				void SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height) override;
				void Clear(uint32_t flags, uint32_t color, float z, uint32_t stencil) override;

				void BeginFrame() override;
				void Present() override;

				void BindStageTexture(uint32_t stage, RenderHandle texture) override;
				void ApplyState(const RenderState& state) override;
				void Draw(const DrawCall& call) override;

				bool Readback(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
							  uint32_t* outArgb) override;

			private:
				enum class ResourceKind : uint32_t
				{
					Texture = 1,
					DepthStencil = 2,
					DepthTexture = 3
				};

				struct ResourceSlot
				{
						uint32_t glName = 0;
						uint32_t generation = 0;
						ResourceKind kind = ResourceKind::Texture;
						bool used = false;
				};

				ResourceSlot* Lookup(RenderHandle handle, ResourceKind kind);
				void EnsureFramebuffer();
				void EnsureDefaultFramebuffer();
				void EnsureCaps() const;
				bool EnsureDepthOfFieldProgram();
				bool EnsureCombineProgram();
				void EnsureSamplerObjects();

				std::vector<ResourceSlot> m_resources;
				uint32_t m_framebuffer = 0;
				uint32_t m_defaultFramebuffer = 0;
				bool m_defaultCaptured = false;
				mutable bool m_capsLoaded = false;
				mutable RenderCaps m_caps{};
				bool m_samplerInit = false;
				bool m_samplerObjects = false;
				uint32_t m_sampler[2] = {0, 0};
				mutable bool m_mirrorClampSupported = false;
				uint32_t m_dofProgram = 0;
				bool m_dofProgramTried = false;
				int m_dofSceneTexture = -1;
				int m_dofDepthTexture = -1;
				int m_dofTexelSize = -1;
				int m_dofNearZ = -1;
				int m_dofFarZ = -1;
				int m_dofFocusDistance = -1;
				int m_dofFocusRange = -1;
				int m_dofBlurRadius = -1;

				// Fragment-shader combine path for D3DTOP operations GL_COMBINE
				// cannot express exactly (the D3D formula table in the shader).
				uint32_t m_combineProgram = 0;
				bool m_combineProgramTried = false;
				int m_cStage0C = -1;
				int m_cStage0A = -1;
				int m_cStage1C = -1;
				int m_cStage1A = -1;
				int m_cTexFactor = -1;
				int m_cTex0 = -1;
				int m_cTex1 = -1;
		};

	} // namespace gl
} // namespace eterbase
