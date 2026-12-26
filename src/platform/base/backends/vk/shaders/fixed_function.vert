#version 450
// Fixed-function emulation vertex shader (Vulkan backend).
// Same logic as the GLES backend's vertex shader; the state arrives in a
// std140 uniform block instead of individual uniforms.

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec4 aColor;
layout(location = 2) in vec2 aTexCoord;

layout(set = 0, binding = 0, std140) uniform Frame
{
	mat4 uProj;
	mat4 uView;
	mat4 uWorld;
	mat4 uTexMatrix;
	vec4 uPrimaryColor;
	vec4 uTexFactor;
	vec4 uFogColor;
	vec4 uFogParams; // x start, y end, z density, w mode (0 off, 1 linear, 2 exp, 3 exp2)
	vec4 uFlags;     // x hasColor, y hasTexCoord, z useTexture, w alphaTest
	vec4 uAlpha;     // x alphaFunc, y alphaRef
	vec4 uColorOp;   // x colorOp, y colorArg1, z colorArg2, w alphaOp
	vec4 uAlphaOp;   // x alphaArg1, y alphaArg2
} frame;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vTexCoord;
layout(location = 2) out float vFogCoord;

void main()
{
	vec4 viewPos = frame.uView * (frame.uWorld * vec4(aPosition, 1.0));
	gl_Position = frame.uProj * viewPos;

	// D3DCOLOR is stored BGRA; the attribute arrives as (B, G, R, A).
	vColor = frame.uFlags.x > 0.5 ? vec4(aColor.b, aColor.g, aColor.r, aColor.a) : frame.uPrimaryColor;
	vTexCoord = frame.uFlags.y > 0.5 ? (frame.uTexMatrix * vec4(aTexCoord, 0.0, 1.0)).xy : vec2(0.0);

	// GL fixed-function fog uses the eye-space depth as the fog coordinate.
	vFogCoord = -viewPos.z;
}
