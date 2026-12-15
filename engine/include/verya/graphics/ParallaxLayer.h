#ifndef CLASS_VERYA_PARALLAX_LAYER
#define CLASS_VERYA_PARALLAX_LAYER

#include <verya/ecs/Scene.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Renderer2D.h>

namespace verya {

/// Evaluates ParallaxComponent entities against the active Camera2D, supporting independent X/Y scroll factors and infinite tiling
class ParallaxSystem
{
  public:
	/// Advances auto-scrolling parallax offsets by dt seconds
	static void update(Scene &scene, float dt);

	/// Submits visible parallax quads covering the camera's world viewport into Renderer2D
	static void submit(const Scene &scene, const Camera2D &camera, Renderer2D &renderer, const TextureResolverFn &resolver = nullptr);
};

}

#endif
