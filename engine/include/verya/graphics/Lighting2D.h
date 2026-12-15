#ifndef CLASS_VERYA_LIGHTING2D
#define CLASS_VERYA_LIGHTING2D

#include <verya/ecs/Scene.h>
#include <verya/graphics/Camera2D.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/Texture2D.h>
#include <nvrhi/nvrhi.h>
#include <memory>
#include <string>

namespace verya {

/// Per-pixel 2D lighting composite pass (Normal Map + Point/Directional/Spot + Ambient + Lightmap + 2D Shadow Mask)
class Lighting2DPass
{
  public:
	static constexpr uint32 MAX_LIGHTS = 32;

	Lighting2DPass();
	~Lighting2DPass();

	Lighting2DPass(const Lighting2DPass &) = delete;
	Lighting2DPass &operator=(const Lighting2DPass &) = delete;

	bool initialize(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const std::string &shaderDir = "");
	void invalidateTargets();
	void shutdown();

	/// Evaluates 2D per-pixel lighting from Albedo + Normal MRT and ShadowMask onto targetLitRT (zero depth buffer)
	void render(
	    nvrhi::ICommandList *cmdList,
	    const Scene &scene,
	    const Camera2D &camera,
	    nvrhi::ITexture *albedoTex,
	    nvrhi::ITexture *normalTex,
	    nvrhi::ITexture *shadowMaskTex,
	    nvrhi::IFramebuffer *targetFramebuffer,
	    nvrhi::ITexture *optionalLightmap = nullptr,
	    float shadowStrength = 0.75f);

	/// Pure CPU reference evaluation of a single 2D light at a surface point (for deterministic unit tests)
	static Vec3 evaluateLightAtPoint(
	    const Light2DComponent &light,
	    const Vec2 &lightPos,
	    const Vec2 &surfacePos,
	    const Vec3 &surfaceNormal);

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
	Texture2D defaultWhiteTex_;
};

}

#endif
