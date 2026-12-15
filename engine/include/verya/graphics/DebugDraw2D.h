#ifndef CLASS_VERYA_DEBUG_DRAW2D
#define CLASS_VERYA_DEBUG_DRAW2D

#include <verya/ecs/Scene.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Renderer2D.h>

namespace verya {

struct DebugDrawFlags
{
	bool colliders = true;
	bool lights = true;
	bool occluders = true;
	bool cameraBounds = true;
	bool tilemapChunks = false;
};

/// Pure-2D debug overlay drawer (colliders, light radii, occluders, chunk grids, camera bounds)
class DebugDraw2D
{
  public:
	static void drawLine(Renderer2D &renderer, const Vec2 &a, const Vec2 &b, const Color &color, float thickness = 2.0f, int16 layer = 200);
	static void drawRect(Renderer2D &renderer, const Rectf &rect, const Color &color, float thickness = 2.0f, int16 layer = 200);
	static void drawCircle(Renderer2D &renderer, const Vec2 &center, float radius, const Color &color, int32 segments = 24, float thickness = 2.0f, int16 layer = 200);
	static void drawPolygon(Renderer2D &renderer, const std::vector<Vec2> &pts, const Color &color, float thickness = 2.0f, int16 layer = 200);

	static void submitSceneDebug(const Scene &scene, const Camera2D &camera, const DebugDrawFlags &flags, Renderer2D &renderer);
};

}

#endif
