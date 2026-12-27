#pragma once

// OpenGL ES 3 backend.
//
// Implements the same IRenderBackend contract as the desktop GL backend, but
// with the shader-based pipeline GLES requires: no fixed-function stage, no
// client-side vertex arrays, no glAlphaFunc/glFog/glTexEnv. The D3D9
// compatibility façade above the seam is unchanged; the state snapshot is
// translated into a small GLSL ES 3.00 program plus fixed-function GLES state
// (blend, depth, cull, viewport, clear).
//
// Scope: the fixed-function subset the headless golden and E06 scenes
// exercise (vertex colour, fixed-function lighting from lights/material,
// texture stage 0 modulate/select, alpha test, linear fog, depth, cull,
// viewport, clear). Multi-stage combine, texgen and depth-of-field are not
// implemented yet; see docs/gles-backend.md in the fork for the gap list.

#include <Neoeter/Platform/RenderBackend.h>

#include <vector>

namespace eterbase
{
	namespace gles
	{

		class GLESRenderBackend final : public IRenderBackend
		{
			public:
				GLESRenderBackend() = default;
				~GLESRenderBackend() override;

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
				void EnsureCaps() const;
				bool EnsureProgram();
				void BindTextureStage(uint32_t stage, const RenderState& state);

				std::vector<ResourceSlot> m_resources;
				uint32_t m_framebuffer = 0;
				mutable bool m_capsLoaded = false;
				mutable RenderCaps m_caps{};

				uint32_t m_program = 0;
				bool m_programTried = false;
				uint32_t m_vao = 0;
				uint32_t m_vbo = 0;
				uint32_t m_ibo = 0;

				// Uniform locations, resolved once after the program links.
				int m_uProj = -1;
				int m_uView = -1;
				int m_uWorld = -1;
				int m_uTexMatrix = -1;
				int m_uPrimaryColor = -1;
				int m_uHasColor = -1;
				int m_uHasTexCoord = -1;
				int m_uFogEnable = -1;
				int m_uFogMode = -1;
				int m_uFogStart = -1;
				int m_uFogEnd = -1;
				int m_uFogDensity = -1;
				int m_uFogColor = -1;
				int m_uTexture = -1;
				int m_uUseTexture = -1;
				int m_uColorOp = -1;
				int m_uColorArg1 = -1;
				int m_uColorArg2 = -1;
				int m_uAlphaOp = -1;
				int m_uAlphaArg1 = -1;
				int m_uAlphaArg2 = -1;
				int m_uTexFactor = -1;
				int m_uAlphaTest = -1;
				int m_uAlphaFunc = -1;
				int m_uAlphaRef = -1;
				// Fixed-function lighting (mirrors the GL backend's GL_LIGHT/glMaterial state).
				int m_uLighting = -1;
				int m_uSpecularEnable = -1;
				int m_uGlobalAmbient = -1;
				int m_uMatAmbient = -1;
				int m_uMatDiffuse = -1;
				int m_uMatEmissive = -1;
				int m_uMatSpecular = -1;
				int m_uMatPower = -1;
				int m_uLightPos = -1;
				int m_uLightDir = -1;
				int m_uLightDiffuse = -1;
				int m_uLightAmbient = -1;
				int m_uLightSpecular = -1;
				int m_uLightAtten = -1;
				int m_uLightParam = -1;
				int m_uNormalMat0 = -1;
				int m_uNormalMat1 = -1;
				int m_uNormalMat2 = -1;
		};

	} // namespace gles
} // namespace eterbase
