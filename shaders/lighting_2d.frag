#version 450

struct LightData2D
{
	vec4 posRadiusType;    // x, y, radius, type (0=Point, 1=Dir, 2=Spot)
	vec4 colorIntensity;   // r, g, b, intensity
	vec4 dirConeZ;         // dir.x, dir.y, innerCos, outerCos
	vec4 extra;            // lightZ, castShadows, 0, 0
};

layout(set = 0, binding = 0) uniform LightingUBO
{
	vec4 uAmbientColorIntensity; // rgb, intensity
	vec4 uCameraBounds;          // worldMinX, worldMinY, worldWidth, worldHeight
	vec4 uFlags;                 // lightCount, hasLightmap, caveMode, shadowStrength
	LightData2D uLights[32];
};

layout(set = 0, binding = 1) uniform texture2D uAlbedoTex;
layout(set = 0, binding = 2) uniform texture2D uNormalTex;
layout(set = 0, binding = 3) uniform texture2D uShadowMaskTex;
layout(set = 0, binding = 4) uniform texture2D uLightmapTex;
layout(set = 0, binding = 5) uniform sampler uSampler;

layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 oLitColor;

void main()
{
	vec4 albedo = texture(sampler2D(uAlbedoTex, uSampler), vUV);
	vec3 normalEncoded = texture(sampler2D(uNormalTex, uSampler), vUV).rgb;
	vec3 N = normalize(normalEncoded * 2.0 - 1.0);

	// Reconstruct 2D world position from screen UV (vUV.y=0 at top, worldMinY at bottom)
	vec2 worldPos = vec2(
		uCameraBounds.x + vUV.x * uCameraBounds.z,
		uCameraBounds.y + (1.0 - vUV.y) * uCameraBounds.w
	);

	float shadowMask = texture(sampler2D(uShadowMaskTex, uSampler), vUV).r;
	vec3 ambient = uAmbientColorIntensity.rgb * uAmbientColorIntensity.a;
	if (uFlags.z > 0.5)
		ambient *= 0.25; // Cave darkness multiplier

	if (uFlags.y > 0.5)
	{
		vec3 lm = texture(sampler2D(uLightmapTex, uSampler), vUV).rgb;
		ambient *= lm;
	}

	vec3 totalLight = ambient;
	int count = int(uFlags.x);

	for (int i = 0; i < count && i < 32; ++i)
	{
		vec4 prt = uLights[i].posRadiusType;
		vec4 ci = uLights[i].colorIntensity;
		vec4 dcz = uLights[i].dirConeZ;
		float lightZ = uLights[i].extra.x;
		float castShadow = uLights[i].extra.y;
		int ltype = int(prt.w + 0.5);

		float atten = 1.0;
		vec3 L = vec3(0.0, 0.0, 1.0);

		if (ltype == 1) // DIRECTIONAL
		{
			L = normalize(vec3(-dcz.xy, max(lightZ, 0.35)));
			atten = 1.0;
		}
		else // POINT (0) or SPOT (2)
		{
			vec2 toLight = prt.xy - worldPos;
			float dist = length(toLight);
			float radius = max(prt.z, 0.001);
			if (dist >= radius)
				continue;

			float normDist = dist / radius;
			atten = clamp(1.0 - normDist * normDist, 0.0, 1.0);
			atten *= atten;

			if (ltype == 2) // SPOT
			{
				vec2 dirToFrag = normalize(-toLight);
				float theta = dot(dirToFrag, normalize(dcz.xy));
				float eps = max(dcz.z - dcz.w, 0.0001);
				float spotFactor = clamp((theta - dcz.w) / eps, 0.0, 1.0);
				atten *= spotFactor;
			}

			L = normalize(vec3(toLight, lightZ));
		}

		float ndotl = max(dot(N, L), 0.0);
		float shadowFactor = (castShadow > 0.5) ? (1.0 - shadowMask * uFlags.w) : 1.0;
		totalLight += ci.rgb * ci.a * ndotl * atten * shadowFactor;
	}

	oLitColor = vec4(albedo.rgb * totalLight, albedo.a);
}
