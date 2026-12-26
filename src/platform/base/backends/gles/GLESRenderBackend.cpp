// OpenGL ES 3 backend.
//
// The D3D9 compatibility façade above the renderer seam is unchanged: this
// file translates the same RenderState snapshot into GLES 3 calls. GLES has no
// fixed-function pipeline, so the fixed-function stage is emulated with one
// GLSL ES 3.00 program (vertex colour, texture stage 0 combine, alpha test,
// fog) plus the fixed-function state GLES still has (blend, depth, cull,
// viewport, clear).
//
// The desktop GL backend in ../gl/ stays the reference implementation; this
// backend is selected at configure time with -DNEOETER_RENDERER=GLES.

#if defined(OPENMT2_RENDERER_GLES)

#include "GLESRenderBackend.h"

#include <Neoeter/Platform/DirectXMathCompat.h>

#include <GLES3/gl3.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL 0x813D
#endif

namespace eterbase
{
	namespace gles
	{
		namespace
		{

			constexpr uint32_t kAppliedStages = 1;

			inline GLenum ToGLBlend(DWORD d3dBlend)
			{
				switch (d3dBlend)
				{
					case D3DBLEND_ZERO:
						return GL_ZERO;
					case D3DBLEND_ONE:
						return GL_ONE;
					case D3DBLEND_SRCCOLOR:
						return GL_SRC_COLOR;
					case D3DBLEND_INVSRCCOLOR:
						return GL_ONE_MINUS_SRC_COLOR;
					case D3DBLEND_SRCALPHA:
						return GL_SRC_ALPHA;
					case D3DBLEND_INVSRCALPHA:
						return GL_ONE_MINUS_SRC_ALPHA;
					case D3DBLEND_DESTALPHA:
						return GL_DST_ALPHA;
					case D3DBLEND_INVDESTALPHA:
						return GL_ONE_MINUS_DST_ALPHA;
					case D3DBLEND_DESTCOLOR:
						return GL_DST_COLOR;
					case D3DBLEND_INVDESTCOLOR:
						return GL_ONE_MINUS_DST_COLOR;
					default:
						return GL_ONE;
				}
			}

			inline GLenum ToGLCmpFunc(DWORD d3dCmp)
			{
				switch (d3dCmp)
				{
					case D3DCMP_NEVER:
						return GL_NEVER;
					case D3DCMP_LESS:
						return GL_LESS;
					case D3DCMP_EQUAL:
						return GL_EQUAL;
					case D3DCMP_LESSEQUAL:
						return GL_LEQUAL;
					case D3DCMP_GREATER:
						return GL_GREATER;
					case D3DCMP_NOTEQUAL:
						return GL_NOTEQUAL;
					case D3DCMP_GREATEREQUAL:
						return GL_GEQUAL;
					case D3DCMP_ALWAYS:
						return GL_ALWAYS;
					default:
						return GL_LEQUAL;
				}
			}

			inline GLenum ToGLPrimitive(D3DPRIMITIVETYPE pt)
			{
				switch (pt)
				{
					case D3DPT_POINTLIST:
						return GL_POINTS;
					case D3DPT_LINELIST:
						return GL_LINES;
					case D3DPT_LINESTRIP:
						return GL_LINE_STRIP;
					case D3DPT_TRIANGLELIST:
						return GL_TRIANGLES;
					case D3DPT_TRIANGLESTRIP:
						return GL_TRIANGLE_STRIP;
					case D3DPT_TRIANGLEFAN:
						return GL_TRIANGLE_FAN;
					default:
						return GL_TRIANGLES;
				}
			}

			void IdentityMatrix(float (&m)[16])
			{
				std::memset(m, 0, sizeof(m));
				m[0] = m[5] = m[10] = m[15] = 1.0f;
			}

			// Same matrix glOrtho(l, r, b, t, n, f) builds, column-major.
			void OrthoMatrix(float (&m)[16], double left, double right, double bottom, double top,
							 double nearZ, double farZ)
			{
				std::memset(m, 0, sizeof(m));
				m[0] = static_cast<float>(2.0 / (right - left));
				m[5] = static_cast<float>(2.0 / (top - bottom));
				m[10] = static_cast<float>(-2.0 / (farZ - nearZ));
				m[12] = static_cast<float>(-(right + left) / (right - left));
				m[13] = static_cast<float>(-(top + bottom) / (top - bottom));
				m[14] = static_cast<float>(-(farZ + nearZ) / (farZ - nearZ));
				m[15] = 1.0f;
			}

			const char* kVertexShader = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec4 aColor;
layout(location = 2) in vec2 aTexCoord;

uniform mat4 uProj;
uniform mat4 uView;
uniform mat4 uWorld;
uniform mat4 uTexMatrix;
uniform vec4 uPrimaryColor;
uniform bool uHasColor;
uniform bool uHasTexCoord;

out vec4 vColor;
out vec2 vTexCoord;
out float vFogCoord;

void main()
{
	vec4 viewPos = uView * (uWorld * vec4(aPosition, 1.0));
	gl_Position = uProj * viewPos;

	// D3DCOLOR is stored BGRA; the attribute arrives as (B, G, R, A).
	vColor = uHasColor ? vec4(aColor.b, aColor.g, aColor.r, aColor.a) : uPrimaryColor;
	vTexCoord = uHasTexCoord ? (uTexMatrix * vec4(aTexCoord, 0.0, 1.0)).xy : vec2(0.0);

	// GL fixed-function fog uses the eye-space depth as the fog coordinate.
	vFogCoord = -viewPos.z;
}
)GLSL";

			const char* kFragmentShader = R"GLSL(#version 300 es
precision highp float;

in vec4 vColor;
in vec2 vTexCoord;
in float vFogCoord;

uniform sampler2D uTexture;
uniform bool uUseTexture;
uniform int uColorOp;
uniform int uColorArg1;
uniform int uColorArg2;
uniform int uAlphaOp;
uniform int uAlphaArg1;
uniform int uAlphaArg2;
uniform vec4 uTexFactor;
uniform bool uAlphaTest;
uniform int uAlphaFunc;
uniform float uAlphaRef;
uniform bool uFogEnable;
uniform int uFogMode;
uniform float uFogStart;
uniform float uFogEnd;
uniform float uFogDensity;
uniform vec4 uFogColor;

out vec4 fragColor;

vec4 ArgValue(int arg, vec4 texel, vec4 current)
{
	int sel = arg & 0x0F;
	if (sel == 2) return texel;        // D3DTA_TEXTURE
	if (sel == 0) return vColor;       // D3DTA_DIFFUSE
	if (sel == 1) return current;      // D3DTA_CURRENT
	if (sel == 3) return uTexFactor;   // D3DTA_TFACTOR
	return texel;
}

vec4 Combine(int op, int arg1, int arg2, vec4 texel, vec4 current)
{
	vec4 s1 = ArgValue(arg1, texel, current);
	vec4 s2 = ArgValue(arg2, texel, current);
	if (op == 2) return s1;                              // SELECTARG1
	if (op == 3) return s2;                              // SELECTARG2
	if (op == 5) return clamp(s1 * s2 * 2.0, 0.0, 1.0);  // MODULATE2X
	if (op == 7) return clamp(s1 + s2, 0.0, 1.0);        // ADD
	if (op == 8) return clamp(s1 + s2 - 0.5, 0.0, 1.0);  // ADDSIGNED
	if (op == 10) return clamp(s1 - s2, 0.0, 1.0);       // SUBTRACT
	return clamp(s1 * s2, 0.0, 1.0);                     // MODULATE / default
}

bool AlphaPass(float a)
{
	if (uAlphaFunc == 1) return false;           // NEVER
	if (uAlphaFunc == 2) return a < uAlphaRef;   // LESS
	if (uAlphaFunc == 3) return a == uAlphaRef;  // EQUAL
	if (uAlphaFunc == 4) return a <= uAlphaRef;  // LESSEQUAL
	if (uAlphaFunc == 5) return a > uAlphaRef;   // GREATER
	if (uAlphaFunc == 6) return a != uAlphaRef;  // NOTEQUAL
	if (uAlphaFunc == 7) return a >= uAlphaRef;  // GREATEREQUAL
	return true;                                 // ALWAYS
}

void main()
{
	vec4 color;
	if (uUseTexture)
	{
		vec4 texel = texture(uTexture, vTexCoord);
		color.rgb = Combine(uColorOp, uColorArg1, uColorArg2, texel, vColor).rgb;
		color.a = Combine(uAlphaOp, uAlphaArg1, uAlphaArg2, texel, vColor).a;
	}
	else
	{
		color = vColor;
	}

	if (uAlphaTest && !AlphaPass(color.a))
		discard;

	if (uFogEnable)
	{
		float factor = 1.0;
		if (uFogMode == 0)
			factor = clamp((uFogEnd - vFogCoord) / max(uFogEnd - uFogStart, 1e-6), 0.0, 1.0);
		else if (uFogMode == 1)
			factor = clamp(exp(-uFogDensity * vFogCoord), 0.0, 1.0);
		else
			factor = clamp(exp(-(uFogDensity * vFogCoord) * (uFogDensity * vFogCoord)), 0.0, 1.0);
		color.rgb = mix(uFogColor.rgb, color.rgb, factor);
	}

	fragColor = color;
}
)GLSL";

			GLuint CompileShader(GLenum type, const char* source, const char* label)
			{
				GLuint shader = glCreateShader(type);
				glShaderSource(shader, 1, &source, nullptr);
				glCompileShader(shader);
				GLint compiled = 0;
				glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
				if (!compiled)
				{
					char log[1024] = {};
					glGetShaderInfoLog(shader, (GLsizei)sizeof(log), nullptr, log);
					std::fprintf(stderr, "[GLES] %s shader: %s\n", label, log);
					glDeleteShader(shader);
					return 0;
				}
				return shader;
			}

		} // namespace

		GLESRenderBackend::~GLESRenderBackend()
		{
			for (auto& slot : m_resources)
			{
				if (!slot.used || !slot.glName) continue;
				if (slot.kind == ResourceKind::Texture || slot.kind == ResourceKind::DepthTexture)
				{
					GLuint name = slot.glName;
					glDeleteTextures(1, &name);
				}
				else
				{
					GLuint name = slot.glName;
					glDeleteRenderbuffers(1, &name);
				}
			}
			if (m_program)
			{
				glDeleteProgram(m_program);
				m_program = 0;
			}
			if (m_vao)
			{
				glDeleteVertexArrays(1, &m_vao);
				m_vao = 0;
			}
			if (m_vbo)
			{
				glDeleteBuffers(1, &m_vbo);
				m_vbo = 0;
			}
			if (m_ibo)
			{
				glDeleteBuffers(1, &m_ibo);
				m_ibo = 0;
			}
			if (m_framebuffer)
			{
				GLuint fbo = m_framebuffer;
				glDeleteFramebuffers(1, &fbo);
				m_framebuffer = 0;
			}
		}

		RenderCaps GLESRenderBackend::Caps() const
		{
			EnsureCaps();
			return m_caps;
		}

		void GLESRenderBackend::EnsureCaps() const
		{
			if (m_capsLoaded) return;
			m_capsLoaded = true;

			GLint maxTexture = 0;
			glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
			if (maxTexture < 0) maxTexture = 0;

			bool s3tc = false;
			GLint numExtensions = 0;
			glGetIntegerv(GL_NUM_EXTENSIONS, &numExtensions);
			for (GLint i = 0; i < numExtensions; ++i)
			{
				const char* name = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, (GLuint)i));
				if (name && std::strstr(name, "GL_EXT_texture_compression_s3tc"))
				{
					s3tc = true;
					break;
				}
			}

			m_caps.maxTextureSize = static_cast<uint32_t>(maxTexture);
			m_caps.dxt1 = s3tc;
			m_caps.dxt5 = s3tc;
			m_caps.twoSidedStencil = false;
			m_caps.separateAlphaBlend = false;
			// Shader-based emulation: the fixed-function stage is not the driver's.
			m_caps.fixedFunction = false;
		}

		bool GLESRenderBackend::EnsureProgram()
		{
			if (m_program) return true;
			if (m_programTried) return false;
			m_programTried = true;

			GLuint vertexShader = CompileShader(GL_VERTEX_SHADER, kVertexShader, "vertex");
			if (!vertexShader) return false;
			GLuint fragmentShader = CompileShader(GL_FRAGMENT_SHADER, kFragmentShader, "fragment");
			if (!fragmentShader)
			{
				glDeleteShader(vertexShader);
				return false;
			}

			GLuint program = glCreateProgram();
			glAttachShader(program, vertexShader);
			glAttachShader(program, fragmentShader);
			glLinkProgram(program);
			glDeleteShader(vertexShader);
			glDeleteShader(fragmentShader);

			GLint linked = 0;
			glGetProgramiv(program, GL_LINK_STATUS, &linked);
			if (!linked)
			{
				char log[1024] = {};
				glGetProgramInfoLog(program, (GLsizei)sizeof(log), nullptr, log);
				std::fprintf(stderr, "[GLES] program: %s\n", log);
				glDeleteProgram(program);
				return false;
			}

			m_program = program;
			m_uProj = glGetUniformLocation(program, "uProj");
			m_uView = glGetUniformLocation(program, "uView");
			m_uWorld = glGetUniformLocation(program, "uWorld");
			m_uTexMatrix = glGetUniformLocation(program, "uTexMatrix");
			m_uPrimaryColor = glGetUniformLocation(program, "uPrimaryColor");
			m_uHasColor = glGetUniformLocation(program, "uHasColor");
			m_uHasTexCoord = glGetUniformLocation(program, "uHasTexCoord");
			m_uFogEnable = glGetUniformLocation(program, "uFogEnable");
			m_uFogMode = glGetUniformLocation(program, "uFogMode");
			m_uFogStart = glGetUniformLocation(program, "uFogStart");
			m_uFogEnd = glGetUniformLocation(program, "uFogEnd");
			m_uFogDensity = glGetUniformLocation(program, "uFogDensity");
			m_uFogColor = glGetUniformLocation(program, "uFogColor");
			m_uTexture = glGetUniformLocation(program, "uTexture");
			m_uUseTexture = glGetUniformLocation(program, "uUseTexture");
			m_uColorOp = glGetUniformLocation(program, "uColorOp");
			m_uColorArg1 = glGetUniformLocation(program, "uColorArg1");
			m_uColorArg2 = glGetUniformLocation(program, "uColorArg2");
			m_uAlphaOp = glGetUniformLocation(program, "uAlphaOp");
			m_uAlphaArg1 = glGetUniformLocation(program, "uAlphaArg1");
			m_uAlphaArg2 = glGetUniformLocation(program, "uAlphaArg2");
			m_uTexFactor = glGetUniformLocation(program, "uTexFactor");
			m_uAlphaTest = glGetUniformLocation(program, "uAlphaTest");
			m_uAlphaFunc = glGetUniformLocation(program, "uAlphaFunc");
			m_uAlphaRef = glGetUniformLocation(program, "uAlphaRef");

			glGenVertexArrays(1, &m_vao);
			glGenBuffers(1, &m_vbo);
			glGenBuffers(1, &m_ibo);
			return true;
		}

		GLESRenderBackend::ResourceSlot* GLESRenderBackend::Lookup(RenderHandle handle, ResourceKind kind)
		{
			if (!handle.IsValid() || handle.id > m_resources.size()) return nullptr;
			ResourceSlot& slot = m_resources[handle.id - 1];
			if (!slot.used || slot.kind != kind || slot.generation != handle.generation) return nullptr;
			return &slot;
		}

		RenderHandle GLESRenderBackend::CreateTexture()
		{
			uint32_t index = 0;
			while (index < m_resources.size() && m_resources[index].used) ++index;
			if (index == m_resources.size()) m_resources.emplace_back();
			ResourceSlot& slot = m_resources[index];
			slot.used = true;
			slot.kind = ResourceKind::Texture;
			slot.glName = 0;
			++slot.generation;
			return RenderHandle{index + 1, slot.generation};
		}

		RenderHandle GLESRenderBackend::CreateDepthStencil(uint32_t width, uint32_t height)
		{
			uint32_t index = 0;
			while (index < m_resources.size() && m_resources[index].used) ++index;
			if (index == m_resources.size()) m_resources.emplace_back();
			ResourceSlot& slot = m_resources[index];
			slot.used = true;
			slot.kind = ResourceKind::DepthStencil;
			slot.glName = 0;
			++slot.generation;

			GLuint name = 0;
			glGenRenderbuffers(1, &name);
			glBindRenderbuffer(GL_RENDERBUFFER, name);
			glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, (GLsizei)width, (GLsizei)height);
			glBindRenderbuffer(GL_RENDERBUFFER, 0);
			slot.glName = name;

			return RenderHandle{index + 1, slot.generation};
		}

		RenderHandle GLESRenderBackend::CreateDepthTexture(uint32_t width, uint32_t height)
		{
			uint32_t index = 0;
			while (index < m_resources.size() && m_resources[index].used) ++index;
			if (index == m_resources.size()) m_resources.emplace_back();
			ResourceSlot& slot = m_resources[index];
			slot.used = true;
			slot.kind = ResourceKind::DepthTexture;
			slot.glName = 0;
			++slot.generation;

			GLuint name = 0;
			glGenTextures(1, &name);
			if (!name) return RenderHandle{0, 0};
			glBindTexture(GL_TEXTURE_2D, name);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, (GLsizei)width, (GLsizei)height, 0,
						 GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
			glBindTexture(GL_TEXTURE_2D, 0);
			slot.glName = name;

			return RenderHandle{index + 1, slot.generation};
		}

		void GLESRenderBackend::Destroy(RenderHandle handle)
		{
			if (!handle.IsValid() || handle.id > m_resources.size()) return;
			ResourceSlot& slot = m_resources[handle.id - 1];
			if (!slot.used || slot.generation != handle.generation) return;

			if (slot.glName)
			{
				if (slot.kind == ResourceKind::Texture || slot.kind == ResourceKind::DepthTexture)
				{
					GLuint name = slot.glName;
					glDeleteTextures(1, &name);
				}
				else
				{
					GLuint name = slot.glName;
					glDeleteRenderbuffers(1, &name);
				}
			}
			slot.used = false;
			slot.glName = 0;
			++slot.generation;
		}

		void GLESRenderBackend::UploadTextureLevel(RenderHandle texture, uint32_t level, uint32_t format,
												   uint32_t width, uint32_t height, const void* data,
												   size_t dataSize)
		{
			ResourceSlot* slot = Lookup(texture, ResourceKind::Texture);
			if (!slot || !data || dataSize == 0) return;

			if (!slot->glName)
			{
				GLuint name = 0;
				glGenTextures(1, &name);
				if (!name) return;
				slot->glName = name;
			}
			glBindTexture(GL_TEXTURE_2D, slot->glName);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

			const GLsizei mipW = static_cast<GLsizei>(std::max(1u, width));
			const GLsizei mipH = static_cast<GLsizei>(std::max(1u, height));
			const D3DFORMAT fmt = static_cast<D3DFORMAT>(format);

			if (fmt == D3DFMT_DXT1 || fmt == D3DFMT_DXT3 || fmt == D3DFMT_DXT5)
			{
				// GLES has no S3TC in core; the extension is reported by Caps().
				const GLenum internal = (fmt == D3DFMT_DXT1) ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
										: (fmt == D3DFMT_DXT3) ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
															   : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
				const int blockBytes = (fmt == D3DFMT_DXT1) ? 8 : 16;
				GLsizei size = (GLsizei)(std::max(1, (mipW + 3) / 4) * std::max(1, (mipH + 3) / 4) * blockBytes);
				if ((size_t)size > dataSize) size = (GLsizei)dataSize;
				glCompressedTexImage2D(GL_TEXTURE_2D, (GLint)level, internal, mipW, mipH, 0, size, data);
			}
			else if (fmt == D3DFMT_A4R4G4B4)
			{
				std::vector<uint32_t> rgba((size_t)mipW * mipH);
				const uint16_t* src = (const uint16_t*)data;
				for (size_t i = 0; i < rgba.size(); ++i)
				{
					uint16_t val = src[i];
					uint8_t a = (val >> 12) & 0xF;
					a = (a << 4) | a;
					uint8_t r = (val >> 8) & 0xF;
					r = (r << 4) | r;
					uint8_t g = (val >> 4) & 0xF;
					g = (g << 4) | g;
					uint8_t b = val & 0xF;
					b = (b << 4) | b;
					rgba[i] = (a << 24) | (b << 16) | (g << 8) | r;
				}
				glTexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA, mipW, mipH, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
			}
			else if (fmt == D3DFMT_R5G6B5)
			{
				std::vector<uint32_t> rgba((size_t)mipW * mipH);
				const uint16_t* src = (const uint16_t*)data;
				for (size_t i = 0; i < rgba.size(); ++i)
				{
					uint16_t val = src[i];
					uint8_t r = (val >> 11) & 0x1F;
					r = (r << 3) | (r >> 2);
					uint8_t g = (val >> 5) & 0x3F;
					g = (g << 2) | (g >> 4);
					uint8_t b = val & 0x1F;
					b = (b << 3) | (b >> 2);
					rgba[i] = (0xFFu << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | r;
				}
				glTexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA, mipW, mipH, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
			}
			else if (fmt == D3DFMT_A1R5G5B5)
			{
				std::vector<uint32_t> rgba((size_t)mipW * mipH);
				const uint16_t* src = (const uint16_t*)data;
				for (size_t i = 0; i < rgba.size(); ++i)
				{
					uint16_t val = src[i];
					uint8_t a = (val & 0x8000) ? 0xFF : 0x00;
					uint8_t r = (val >> 10) & 0x1F;
					r = (r << 3) | (r >> 2);
					uint8_t g = (val >> 5) & 0x1F;
					g = (g << 3) | (g >> 2);
					uint8_t b = val & 0x1F;
					b = (b << 3) | (b >> 2);
					rgba[i] = ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | r;
				}
				glTexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA, mipW, mipH, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
			}
			else
			{
				// D3DFMT_A8R8G8B8: D3DCOLOR is BGRA in memory. GLES has no
				// GL_BGRA upload format in core, so swizzle to RGBA on the CPU.
				const size_t pixels = std::min((size_t)mipW * mipH, dataSize / 4);
				std::vector<uint8_t> rgba(pixels * 4);
				const uint8_t* src = static_cast<const uint8_t*>(data);
				for (size_t i = 0; i < pixels; ++i)
				{
					rgba[i * 4 + 0] = src[i * 4 + 2];
					rgba[i * 4 + 1] = src[i * 4 + 1];
					rgba[i * 4 + 2] = src[i * 4 + 0];
					rgba[i * 4 + 3] = src[i * 4 + 3];
				}
				glTexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA, mipW, mipH, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
			}
		}

		void GLESRenderBackend::FinalizeTexture(RenderHandle texture, uint32_t maxLevel)
		{
			ResourceSlot* slot = Lookup(texture, ResourceKind::Texture);
			if (!slot || !slot->glName) return;

			glBindTexture(GL_TEXTURE_2D, slot->glName);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)maxLevel);
			if (maxLevel > 0)
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			else
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		}

		void GLESRenderBackend::EnsureFramebuffer()
		{
			if (!m_framebuffer)
				glGenFramebuffers(1, &m_framebuffer);
		}

		uintptr_t GLESRenderBackend::GetNativeTexture(RenderHandle texture)
		{
			ResourceSlot* slot = Lookup(texture, ResourceKind::Texture);
			return slot ? static_cast<uintptr_t>(slot->glName) : 0;
		}

		void GLESRenderBackend::BindDefaultRenderTarget()
		{
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
		}

		void GLESRenderBackend::BindRenderTarget(RenderHandle colorTexture)
		{
			ResourceSlot* slot = Lookup(colorTexture, ResourceKind::Texture);
			if (!slot)
			{
				BindDefaultRenderTarget();
				return;
			}

			EnsureFramebuffer();
			glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, slot->glName, 0);
		}

		void GLESRenderBackend::BindDepthStencil(RenderHandle depthStencil)
		{
			ResourceSlot* slot = Lookup(depthStencil, ResourceKind::DepthStencil);
			if (!slot) return;

			EnsureFramebuffer();
			glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, slot->glName);
		}

		void GLESRenderBackend::BindDepthTexture(RenderHandle depthTexture)
		{
			ResourceSlot* slot = Lookup(depthTexture, ResourceKind::DepthTexture);
			if (!slot) return;

			EnsureFramebuffer();
			glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, slot->glName, 0);
		}

		bool GLESRenderBackend::PostProcessDepthOfField(RenderHandle, RenderHandle,
														const DepthOfFieldParams&, uint32_t, uint32_t)
		{
			// Not ported yet: the GL backend's DOF pass is a desktop GLSL 1.20
			// shader with fixed-function draw calls. Documented gap.
			return false;
		}

		void GLESRenderBackend::SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height)
		{
			glViewport(x, y, (GLsizei)width, (GLsizei)height);
		}

		void GLESRenderBackend::Clear(uint32_t flags, uint32_t color, float z, uint32_t stencil)
		{
			GLbitfield mask = 0;
			if (flags & D3DCLEAR_TARGET)
			{
				float a = ((color >> 24) & 0xFF) / 255.0f;
				float r = ((color >> 16) & 0xFF) / 255.0f;
				float g = ((color >> 8) & 0xFF) / 255.0f;
				float b = (color & 0xFF) / 255.0f;
				glClearColor(r, g, b, a);
				mask |= GL_COLOR_BUFFER_BIT;
			}
			if (flags & D3DCLEAR_ZBUFFER)
			{
				glDepthMask(GL_TRUE);
				glClearDepthf(z);
				mask |= GL_DEPTH_BUFFER_BIT;
			}
			if (flags & D3DCLEAR_STENCIL)
			{
				glClearStencil((GLint)stencil);
				mask |= GL_STENCIL_BUFFER_BIT;
			}
			if (mask)
				glClear(mask);
		}

		void GLESRenderBackend::BeginFrame()
		{
		}

		void GLESRenderBackend::Present()
		{
		}

		void GLESRenderBackend::BindStageTexture(uint32_t stage, RenderHandle texture)
		{
			if (stage >= kRenderMaxTextureStages) return;
			ResourceSlot* slot = Lookup(texture, ResourceKind::Texture);
			glActiveTexture(GL_TEXTURE0 + stage);
			if (slot && slot->glName)
				glBindTexture(GL_TEXTURE_2D, slot->glName);
			else
				glBindTexture(GL_TEXTURE_2D, 0);
			glActiveTexture(GL_TEXTURE0);
		}

		void GLESRenderBackend::ApplyState(const RenderState& state)
		{
			if (!EnsureProgram()) return;
			glUseProgram(m_program);

			const bool flipY = state.inRenderTarget;
			const DWORD posType = state.fvf & D3DFVF_POSITION_MASK;

			float proj[16];
			float view[16];
			float world[16];
			bool isPerspective = false;

			if (posType == D3DFVF_XYZRHW)
			{
				OrthoMatrix(proj, 0.0, (double)state.viewportWidth, (double)state.viewportHeight, 0.0,
							-1000.0, 1000.0);
				IdentityMatrix(view);
				IdentityMatrix(world);
			}
			else
			{
				std::memcpy(proj, state.projection, sizeof(proj));
				isPerspective = (proj[15] == 0.0f);
				const bool isScreenOrtho = !isPerspective && (proj[12] != 0.0f || proj[13] != 0.0f);
				if (!isPerspective && isScreenOrtho)
				{
					// 2D orthographic pipeline (UI with half-pixel texel offset),
					// matching the desktop GL backend.
					OrthoMatrix(proj, -0.5, (double)state.viewportWidth - 0.5,
								(double)state.viewportHeight - 0.5, -0.5, -1000.0, 1000.0);
				}
				std::memcpy(view, state.view, sizeof(view));
				std::memcpy(world, state.world, sizeof(world));
			}

			if (flipY)
			{
				// D3D render targets store row 0 at the top; flip clip-space Y.
				proj[1] = -proj[1];
				proj[5] = -proj[5];
				proj[9] = -proj[9];
				proj[13] = -proj[13];
			}

			glUniformMatrix4fv(m_uProj, 1, GL_FALSE, proj);
			glUniformMatrix4fv(m_uView, 1, GL_FALSE, view);
			glUniformMatrix4fv(m_uWorld, 1, GL_FALSE, world);

			// Depth test & write.
			if (state.zEnable)
			{
				glEnable(GL_DEPTH_TEST);
				glDepthFunc(ToGLCmpFunc(state.zFunc));
			}
			else
			{
				glDisable(GL_DEPTH_TEST);
			}
			glDepthMask(state.zWriteEnable ? GL_TRUE : GL_FALSE);

			// Alpha blending.
			if (state.alphaBlendEnable)
			{
				glEnable(GL_BLEND);
				glBlendFunc(ToGLBlend(state.srcBlend), ToGLBlend(state.destBlend));
			}
			else
			{
				glDisable(GL_BLEND);
			}

			// Culling. D3D's front face is clockwise in screen space.
			if (state.cullMode == D3DCULL_NONE)
			{
				glDisable(GL_CULL_FACE);
			}
			else
			{
				glEnable(GL_CULL_FACE);
				glFrontFace(flipY ? GL_CCW : GL_CW);
				glCullFace((state.cullMode == D3DCULL_CW) ? GL_FRONT : GL_BACK);
			}

			// Alpha test.
			glUniform1i(m_uAlphaTest, state.alphaTestEnable ? 1 : 0);
			glUniform1i(m_uAlphaFunc, (GLint)state.alphaFunc);
			glUniform1f(m_uAlphaRef, (GLfloat)(state.alphaRef / 255.0f));

			// Fog: same enable condition as the desktop GL backend.
			const DWORD fogMode = (state.fogTableMode != D3DFOG_NONE) ? state.fogTableMode : state.fogVertexMode;
			const bool fogEnable = state.fogEnable && isPerspective && fogMode != D3DFOG_NONE &&
								   (fogMode != D3DFOG_LINEAR || state.fogEnd > state.fogStart);
			glUniform1i(m_uFogEnable, fogEnable ? 1 : 0);
			if (fogEnable)
			{
				const int mode = (fogMode == D3DFOG_LINEAR) ? 0 : (fogMode == D3DFOG_EXP) ? 1 : 2;
				glUniform1i(m_uFogMode, mode);
				glUniform1f(m_uFogStart, state.fogStart);
				glUniform1f(m_uFogEnd, state.fogEnd);
				glUniform1f(m_uFogDensity, state.fogDensity);
				const float fogColor[4] = {
					((state.fogColor >> 16) & 0xFF) / 255.0f,
					((state.fogColor >> 8) & 0xFF) / 255.0f,
					(state.fogColor & 0xFF) / 255.0f,
					((state.fogColor >> 24) & 0xFF) / 255.0f};
				glUniform4fv(m_uFogColor, 1, fogColor);
			}

			// Texture factor.
			const float texFactor[4] = {
				((state.textureFactor >> 16) & 0xFF) / 255.0f,
				((state.textureFactor >> 8) & 0xFF) / 255.0f,
				(state.textureFactor & 0xFF) / 255.0f,
				((state.textureFactor >> 24) & 0xFF) / 255.0f};
			glUniform4fv(m_uTexFactor, 1, texFactor);

			// Texture stage 0.
			const RenderState::TextureStage& ss = state.stages[0];
			const RenderState::SamplerStage& sampler = state.samplers[0];
			const ResourceSlot* texture = Lookup(state.textures[0], ResourceKind::Texture);
			const bool stageDisabled = (ss.colorOp == D3DTOP_DISABLE && ss.alphaOp == D3DTOP_DISABLE);
			const bool useTexture = texture && texture->glName && !stageDisabled;

			glUniform1i(m_uUseTexture, useTexture ? 1 : 0);
			if (useTexture)
			{
				glActiveTexture(GL_TEXTURE0);
				glBindTexture(GL_TEXTURE_2D, texture->glName);
				glUniform1i(m_uTexture, 0);

				// Sampler state. GLES 3.0 has no border colour: D3DTADDRESS_BORDER
				// falls back to CLAMP_TO_EDGE (documented gap).
				const GLint wrapS = (sampler.addressU == D3DTADDRESS_CLAMP || sampler.addressU == D3DTADDRESS_BORDER)
										? GL_CLAMP_TO_EDGE : GL_REPEAT;
				const GLint wrapT = (sampler.addressV == D3DTADDRESS_CLAMP || sampler.addressV == D3DTADDRESS_BORDER)
										? GL_CLAMP_TO_EDGE : GL_REPEAT;
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapS);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapT);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
								(sampler.magFilter == D3DTEXF_POINT) ? GL_NEAREST : GL_LINEAR);
				if (state.textureHasMips[0])
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
									(sampler.minFilter == D3DTEXF_POINT) ? GL_NEAREST_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR);
				else
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
									(sampler.minFilter == D3DTEXF_POINT) ? GL_NEAREST : GL_LINEAR);

				glUniform1i(m_uColorOp, (GLint)ss.colorOp);
				glUniform1i(m_uColorArg1, (GLint)ss.colorArg1);
				glUniform1i(m_uColorArg2, (GLint)ss.colorArg2);
				glUniform1i(m_uAlphaOp, (GLint)ss.alphaOp);
				glUniform1i(m_uAlphaArg1, (GLint)ss.alphaArg1);
				glUniform1i(m_uAlphaArg2, (GLint)ss.alphaArg2);
			}

			// Texture matrix for stage 0 (identity unless the stage transforms).
			float texMatrix[16];
			const bool hasTransform = (ss.texTransformFlags & ~D3DTTFF_PROJECTED) != D3DTTFF_DISABLE;
			if (hasTransform)
				std::memcpy(texMatrix, state.textureMatrices[0], sizeof(texMatrix));
			else
				IdentityMatrix(texMatrix);
			glUniformMatrix4fv(m_uTexMatrix, 1, GL_FALSE, texMatrix);

			(void)kAppliedStages;
		}

		void GLESRenderBackend::Draw(const DrawCall& call)
		{
			if (!EnsureProgram()) return;
			ApplyState(call.state);

			const DWORD fvf = call.fvf;
			const uint32_t stride = call.stride;
			const uint8_t* vb = static_cast<const uint8_t*>(call.vertexData);
			if (!vb || !stride) return;

			const uint8_t* uploadPtr = vb;
			size_t vertexCount = 0;
			if (call.indexData)
			{
				uint32_t maxIndex = 0;
				if (call.index32)
				{
					const uint32_t* indices = static_cast<const uint32_t*>(call.indexData);
					for (uint32_t i = 0; i < call.indexCount; ++i)
						maxIndex = std::max(maxIndex, indices[i]);
				}
				else
				{
					const uint16_t* indices = static_cast<const uint16_t*>(call.indexData);
					for (uint32_t i = 0; i < call.indexCount; ++i)
						maxIndex = std::max(maxIndex, (uint32_t)indices[i]);
				}
				vertexCount = (size_t)maxIndex + 1;
			}
			else
			{
				uploadPtr = vb + (size_t)call.startVertex * stride;
				vertexCount = call.vertexCount;
			}
			if (vertexCount == 0) return;

			glBindVertexArray(m_vao);
			glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
			glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vertexCount * stride), uploadPtr, GL_STREAM_DRAW);

			const DWORD posType = fvf & D3DFVF_POSITION_MASK;
			size_t offset = 0;

			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, (GLsizei)stride, (const void*)offset);
			offset += (posType == D3DFVF_XYZRHW) ? 16 : 12;

			if (fvf & D3DFVF_NORMAL) offset += 12;
			if (fvf & D3DFVF_PSIZE) offset += 4;

			const bool hasColor = (fvf & D3DFVF_DIFFUSE) != 0;
			if (hasColor)
			{
				glEnableVertexAttribArray(1);
				glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, (GLsizei)stride, (const void*)offset);
				offset += 4;
			}
			else
			{
				glDisableVertexAttribArray(1);
				glVertexAttrib4f(1, 1.0f, 1.0f, 1.0f, 1.0f);
			}

			if (fvf & D3DFVF_SPECULAR) offset += 4;

			const uint32_t numTex = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
			const bool hasTexCoord = numTex >= 1;
			if (hasTexCoord)
			{
				glEnableVertexAttribArray(2);
				glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, (GLsizei)stride, (const void*)offset);
			}
			else
			{
				glDisableVertexAttribArray(2);
				glVertexAttrib2f(2, 0.0f, 0.0f);
			}

			glUniform1i(m_uHasColor, hasColor ? 1 : 0);
			glUniform4fv(m_uPrimaryColor, 1, call.primaryColor);
			glUniform1i(m_uHasTexCoord, hasTexCoord ? 1 : 0);

			const GLenum mode = ToGLPrimitive((D3DPRIMITIVETYPE)call.primitiveType);
			if (call.indexData)
			{
				glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_ibo);
				glBufferData(GL_ELEMENT_ARRAY_BUFFER,
							 (GLsizeiptr)(call.indexCount * (call.index32 ? 4 : 2)), call.indexData,
							 GL_STREAM_DRAW);
				glDrawElements(mode, (GLsizei)call.indexCount,
							   call.index32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, nullptr);
				glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
			}
			else
			{
				glDrawArrays(mode, 0, (GLsizei)call.vertexCount);
			}

			glBindVertexArray(0);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
		}

		bool GLESRenderBackend::Readback(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
										 uint32_t* outArgb)
		{
			if (!outArgb || !width || !height) return false;
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			std::vector<uint8_t> rgba((size_t)width * height * 4);
			glReadPixels((GLint)x, (GLint)y, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE,
						 rgba.data());
			if (glGetError() != GL_NO_ERROR) return false;
			for (size_t i = 0; i < (size_t)width * height; ++i)
			{
				outArgb[i] = ((uint32_t)rgba[i * 4 + 3] << 24) | ((uint32_t)rgba[i * 4 + 0] << 16) |
							 ((uint32_t)rgba[i * 4 + 1] << 8) | (uint32_t)rgba[i * 4 + 2];
			}
			return true;
		}

	} // namespace gles
} // namespace eterbase

#endif // OPENMT2_RENDERER_GLES
