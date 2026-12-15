#ifndef CLASS_VERYA_SHADOW2D
#define CLASS_VERYA_SHADOW2D

#include <verya/ecs/Scene.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/rhi/RenderTarget2D.h>
#include <memory>
#include <vector>

namespace verya {

/// Integrates 2.5D PseudoHeight (zOffset/zVelocity/gravityZ/bounce) while leaving XY physics untouched
class PseudoHeightSystem
{
  public:
	static void update(Scene &scene, float dt);
};

/// 2D ground projection shadows (ellipse/silhouette) and 2D light-occluder shadow mask generator
class Shadow2DSystem
{
  public:
	Shadow2DSystem();
	~Shadow2DSystem();

	Shadow2DSystem(const Shadow2DSystem &) = delete;
	Shadow2DSystem &operator=(const Shadow2DSystem &) = delete;

	bool initialize(nvrhi::IDevice *device, const std::string &shaderDir = "");
	void invalidateTargets();
	void shutdown();

	/// Submits ground shadows responding to dominant light direction and PseudoHeight zOffset
	static void submitGroundShadows(
	    const Scene &scene,
	    Renderer2D &renderer,
	    const Texture2D &ellipseShadowTex,
	    const TextureResolverFn &resolver = nullptr);

	/// Renders projected 2D occluder shadow volumes into targetShadowMask (single-channel color, NO depth buffer)
	void renderOccluderMask(
	    nvrhi::ICommandList *cmdList,
	    const Scene &scene,
	    const Camera2D &camera,
	    RenderTarget2D &targetShadowMask);

	/// Pure CPU helper computing projected shadow quad vertices from an occluder polygon and a 2D light position
	static void projectOccluderGeometry(
	    const std::vector<Vec2> &worldPolygon,
	    const Vec2 &lightPos,
	    float projectionLength,
	    std::vector<Vec2> &outTrianglePositions);

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}

#endif
