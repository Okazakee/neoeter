#version 450
// Fixed-function emulation fragment shader (Vulkan backend).
// Same combine/alpha-test/fog logic as the GLES backend's fragment shader.

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vTexCoord;
layout(location = 2) in float vFogCoord;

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
	vec4 uLightFlags;    // x lighting enabled, y specular enabled
	vec4 uGlobalAmbient; // rgb
	vec4 uMatAmbient;    // rgb
	vec4 uMatDiffuse;    // rgb, a
	vec4 uMatEmissive;   // rgb
	vec4 uMatSpecular;   // rgb
	vec4 uMatPower;      // x shininess
	vec4 uLightPos[8];   // xyz eye-space (w 1 positional, 0 directional); directional xyz normalized
	vec4 uLightDir[8];   // xyz eye-space spot direction, w 1 spot
	vec4 uLightDiffuse[8];
	vec4 uLightAmbient[8];
	vec4 uLightSpecular[8];
	vec4 uLightAtten[8]; // x constant, y linear, z quadratic
	vec4 uLightParam[8]; // x spot cutoff cosine, y spot exponent, z enabled
	vec4 uNormalMat0;    // inverse-transpose modelview, columns
	vec4 uNormalMat1;
	vec4 uNormalMat2;
} frame;

layout(set = 0, binding = 1) uniform sampler2D uTexture;

layout(location = 0) out vec4 fragColor;

vec4 ArgValue(int arg, vec4 texel, vec4 current)
{
	int sel = arg & 0x0F;
	if (sel == 2) return texel;        // D3DTA_TEXTURE
	if (sel == 0) return vColor;       // D3DTA_DIFFUSE
	if (sel == 1) return current;      // D3DTA_CURRENT
	if (sel == 3) return frame.uTexFactor; // D3DTA_TFACTOR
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

bool AlphaPass(float a, int func, float ref)
{
	if (func == 1) return false;           // NEVER
	if (func == 2) return a < ref;         // LESS
	if (func == 3) return a == ref;        // EQUAL
	if (func == 4) return a <= ref;        // LESSEQUAL
	if (func == 5) return a > ref;         // GREATER
	if (func == 6) return a != ref;        // NOTEQUAL
	if (func == 7) return a >= ref;        // GREATEREQUAL
	return true;                           // ALWAYS
}

void main()
{
	vec4 color;
	if (frame.uFlags.z > 0.5)
	{
		vec4 texel = texture(uTexture, vTexCoord);
		color.rgb = Combine(int(frame.uColorOp.x), int(frame.uColorOp.y), int(frame.uColorOp.z), texel, vColor).rgb;
		color.a = Combine(int(frame.uColorOp.w), int(frame.uAlphaOp.x), int(frame.uAlphaOp.y), texel, vColor).a;
	}
	else
	{
		color = vColor;
	}

	if (frame.uFlags.w > 0.5 && !AlphaPass(color.a, int(frame.uAlpha.x), frame.uAlpha.y))
		discard;

	float fogMode = frame.uFogParams.w;
	if (fogMode > 0.5)
	{
		float factor = 1.0;
		if (fogMode < 1.5)
			factor = clamp((frame.uFogParams.y - vFogCoord) / max(frame.uFogParams.y - frame.uFogParams.x, 1e-6), 0.0, 1.0);
		else if (fogMode < 2.5)
			factor = clamp(exp(-frame.uFogParams.z * vFogCoord), 0.0, 1.0);
		else
			factor = clamp(exp(-(frame.uFogParams.z * vFogCoord) * (frame.uFogParams.z * vFogCoord)), 0.0, 1.0);
		color.rgb = mix(frame.uFogColor.rgb, color.rgb, factor);
	}

	fragColor = color;
}
