#version 450

layout(set = 0, binding = 1) uniform texture2D uGlyphAtlas;
layout(set = 0, binding = 2) uniform texture2D uUnusedTex;
layout(set = 0, binding = 3) uniform sampler uSampler;

layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vColor;

layout(location = 0) out vec4 oColor;

void main()
{
	// Alpha channel stores SDF distance (0.5 = edge)
	float dist = texture(sampler2D(uGlyphAtlas, uSampler), vUV).r;
	float width = max(fwidth(dist), 0.04);
	float alpha = smoothstep(0.5 - width, 0.5 + width, dist);
	if (alpha <= 0.001)
		discard;
	oColor = vec4(vColor.rgb, vColor.a * alpha);
}
