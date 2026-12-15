#version 450

layout(set = 0, binding = 0) uniform ShadowUBO
{
	mat4 uViewProj;
};

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor;

layout(location = 0) out vec4 vColor;

void main()
{
	vColor = aColor;
	gl_Position = uViewProj * vec4(aPos, 0.0, 1.0);
}
