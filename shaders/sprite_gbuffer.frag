#version 450

layout(set = 0, binding = 1) uniform texture2D uAlbedoTex;
layout(set = 0, binding = 2) uniform texture2D uNormalTex;
layout(set = 0, binding = 3) uniform sampler uSampler;

layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vColor;

layout(location = 0) out vec4 oColor;

void main()
{
	vec4 texel = texture(sampler2D(uAlbedoTex, uSampler), vUV);
	oColor = texel * vColor;
	if (oColor.a <= 0.001)
		discard;
}
