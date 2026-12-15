#version 450

layout(set = 0, binding = 0) uniform PostProcessUBO
{
	vec4 uToneExposureContrastSat; // toneMapMode, exposure, contrast, saturation
	vec4 uColorTintTemp;           // tint.rgb, temperature
	vec4 uVignette;                // intensity, smoothness, shakeOffsetX, shakeOffsetY
	vec4 uVignetteColorFilter;     // vigColor.rgb, filterMode (0=None,1=Glitch,2=Underwater)
	vec4 uFilterParams;            // intensity, timeSec, shakeAngleRad, 0
};

layout(set = 0, binding = 1) uniform texture2D uSceneTex;
layout(set = 0, binding = 2) uniform sampler uSampler;

layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 oColor;

vec3 toneMapACES(vec3 x)
{
	const float a = 2.51;
	const float b = 0.03;
	const float c = 2.43;
	const float d = 0.59;
	const float e = 0.14;
	return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main()
{
	vec2 uv = vUV - vec2(0.5);
	float ang = uFilterParams.z;
	float ca = cos(ang);
	float sa = sin(ang);
	uv = vec2(uv.x * ca - uv.y * sa, uv.x * sa + uv.y * ca) + vec2(0.5) + uVignette.zw;

	int filterMode = int(uVignetteColorFilter.w + 0.5);
	float filterAmp = uFilterParams.x;
	float t = uFilterParams.y;

	vec3 col;
	if (filterMode == 1 && filterAmp > 0.001) // Glitch
	{
		float band = sin(uv.y * 90.0 + t * 24.0);
		float jitter = step(0.75, abs(band)) * band * 0.018 * filterAmp;
		vec2 uvR = clamp(vec2(uv.x + jitter, uv.y), 0.001, 0.999);
		vec2 uvG = clamp(uv, 0.001, 0.999);
		vec2 uvB = clamp(vec2(uv.x - jitter, uv.y), 0.001, 0.999);
		col.r = texture(sampler2D(uSceneTex, uSampler), uvR).r;
		col.g = texture(sampler2D(uSceneTex, uSampler), uvG).g;
		col.b = texture(sampler2D(uSceneTex, uSampler), uvB).b;
	}
	else if (filterMode == 2 && filterAmp > 0.001) // Underwater
	{
		vec2 wave = vec2(
			sin(uv.y * 28.0 + t * 4.0) * 0.008,
			cos(uv.x * 24.0 + t * 3.5) * 0.006
		) * filterAmp;
		vec2 uwUV = clamp(uv + wave, 0.001, 0.999);
		col = texture(sampler2D(uSceneTex, uSampler), uwUV).rgb;
		col *= mix(vec3(1.0), vec3(0.62, 0.88, 1.05), clamp(filterAmp, 0.0, 1.0));
	}
	else
	{
		col = texture(sampler2D(uSceneTex, uSampler), clamp(uv, 0.0, 1.0)).rgb;
	}

	// Exposure
	col *= uToneExposureContrastSat.y;

	// Tone mapping
	int tm = int(uToneExposureContrastSat.x + 0.5);
	if (tm == 1)
		col = col / (col + vec3(1.0));
	else if (tm == 2)
		col = toneMapACES(col);

	// Color grading: temperature, contrast, saturation, tint
	float temp = uColorTintTemp.w;
	col.r += temp * 0.08;
	col.b -= temp * 0.08;
	col = (col - 0.5) * uToneExposureContrastSat.z + 0.5;
	float luma = dot(col, vec3(0.2126, 0.7152, 0.0722));
	col = mix(vec3(luma), col, uToneExposureContrastSat.w);
	col *= uColorTintTemp.rgb;

	// Vignette
	float vigDist = distance(vUV, vec2(0.5)) * 1.41421356;
	float vig = smoothstep(1.0 - uVignette.y, 1.0, vigDist) * uVignette.x;
	col = mix(col, uVignetteColorFilter.rgb, clamp(vig, 0.0, 1.0));

	oColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
