#include <verya/graphics/DebugDraw2D.h>
#include <cmath>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void DebugDraw2D::drawLine(Renderer2D &renderer, const Vec2 &a, const Vec2 &b, const Color &color, float thickness, int16 layer)
{
	const Vec2 diff = b - a;
	const float len = glm::length(diff);
	if (len < 0.001f)
		return;

	SpriteDrawItem item;
	item.position = (a + b) * 0.5f;
	item.size = Vec2(len, thickness);
	item.rotationDeg = std::atan2(diff.y, diff.x) * RAD_TO_DEG;
	item.tint = color;
	item.sortKey = SortKey::make(layer, 0, item.position.y);
	renderer.submitSprite(item);
}

void DebugDraw2D::drawRect(Renderer2D &renderer, const Rectf &rect, const Color &color, float thickness, int16 layer)
{
	const Vec2 p0(rect.x, rect.y);
	const Vec2 p1(rect.x + rect.w, rect.y);
	const Vec2 p2(rect.x + rect.w, rect.y + rect.h);
	const Vec2 p3(rect.x, rect.y + rect.h);
	drawLine(renderer, p0, p1, color, thickness, layer);
	drawLine(renderer, p1, p2, color, thickness, layer);
	drawLine(renderer, p2, p3, color, thickness, layer);
	drawLine(renderer, p3, p0, color, thickness, layer);
}

void DebugDraw2D::drawCircle(Renderer2D &renderer, const Vec2 &center, float radius, const Color &color, int32 segments, float thickness, int16 layer)
{
	if (radius <= 0.0f || segments < 4)
		return;
	const float step = TWO_PI / static_cast<float>(segments);
	for (int32 i = 0; i < segments; ++i)
	{
		const float a0 = static_cast<float>(i) * step;
		const float a1 = static_cast<float>(i + 1) * step;
		drawLine(
		    renderer,
		    center + Vec2(std::cos(a0), std::sin(a0)) * radius,
		    center + Vec2(std::cos(a1), std::sin(a1)) * radius,
		    color,
		    thickness,
		    layer);
	}
}

void DebugDraw2D::drawPolygon(Renderer2D &renderer, const std::vector<Vec2> &pts, const Color &color, float thickness, int16 layer)
{
	if (pts.size() < 2)
		return;
	for (size_t i = 0; i < pts.size(); ++i)
		drawLine(renderer, pts[i], pts[(i + 1) % pts.size()], color, thickness, layer);
}

void DebugDraw2D::submitSceneDebug(const Scene &scene, const Camera2D &camera, const DebugDrawFlags &flags, Renderer2D &renderer)
{
	const Registry &reg = scene.registry();

	auto resolvePos = [&](Entity e) -> Vec2 {
		if (const auto *wt = reg.tryGet<WorldTransform2DComponent>(e))
			return wt->position;
		if (reg.has<HierarchyComponent>(e))
			return scene.computeWorldTransform(e).position;
		const auto *tr = reg.tryGet<Transform2DComponent>(e);
		return tr ? tr->position : Vec2(0.0f);
	};

	if (flags.colliders)
	{
		reg.each<Collider2DComponent>([&](Entity entity, const Collider2DComponent &col) {
			const Vec2 pos = resolvePos(entity) + col.offset;
			const Color c = col.isSensor ? Color(0.2f, 0.9f, 1.0f, 0.85f) : Color(0.2f, 1.0f, 0.35f, 0.85f);
			if (col.shape == ColliderShape2D::CIRCLE)
			{
				drawCircle(renderer, pos, col.radius, c);
			}
			else if (col.shape == ColliderShape2D::POLYGON && col.vertices.size() >= 3)
			{
				std::vector<Vec2> worldPts;
				worldPts.reserve(col.vertices.size());
				for (const Vec2 &v : col.vertices)
					worldPts.push_back(v + pos);
				drawPolygon(renderer, worldPts, c);
			}
			else
			{
				drawRect(renderer, Rectf(pos.x - col.halfExtents.x, pos.y - col.halfExtents.y, col.halfExtents.x * 2.0f, col.halfExtents.y * 2.0f), c);
			}
		});
	}

	if (flags.lights)
	{
		reg.each<Light2DComponent>([&](Entity entity, const Light2DComponent &l) {
			if (!l.enabled || l.type == Light2DType::DIRECTIONAL)
				return;
			drawCircle(renderer, resolvePos(entity), l.radius, Color(1.0f, 0.85f, 0.25f, 0.7f), 28, 1.5f);
		});
	}

	if (flags.occluders)
	{
		reg.each<ShadowOccluder2DComponent>([&](Entity entity, const ShadowOccluder2DComponent &occ) {
			if (!occ.enabled || occ.vertices.size() < 2)
				return;
			const Vec2 offset = resolvePos(entity);
			std::vector<Vec2> worldPts;
			worldPts.reserve(occ.vertices.size());
			for (const Vec2 &v : occ.vertices)
				worldPts.push_back(v + offset);
			drawPolygon(renderer, worldPts, Color(1.0f, 0.3f, 0.7f, 0.9f), 2.0f);
		});
	}

	if (flags.cameraBounds)
	{
		drawRect(renderer, camera.worldBounds(), Color(1.0f, 1.0f, 1.0f, 0.35f), 1.5f);
	}
}

}
