#include <verya/graphics/ParallaxLayer.h>
#include <cmath>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void ParallaxSystem::update(Scene &scene, float dt)
{
	if (dt <= 0.0f)
		return;
	scene.registry().each<ParallaxComponent>([dt](Entity, ParallaxComponent &p) {
		p.offset += p.autoVelocity * dt;
	});
}

void ParallaxSystem::submit(const Scene &scene, const Camera2D &camera, Renderer2D &renderer, const TextureResolverFn &resolver)
{
	const Rectf bounds = camera.worldBounds();
	const Vec2 camPos = camera.position();

	const Registry &reg = scene.registry();
	reg.each<ParallaxComponent>([&](Entity entity, const ParallaxComponent &p) {
		if (!p.visible || p.size.x <= 0.0f || p.size.y <= 0.0f)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(entity))
		{
			if (!tag->active)
				return;
		}
		const auto *wt = reg.tryGet<WorldTransform2DComponent>(entity);
		if (wt && !wt->activeInHierarchy)
			return;

		Vec2 entityOffset(0.0f, 0.0f);
		if (wt)
			entityOffset = wt->position;
		else if (reg.has<HierarchyComponent>(entity))
			entityOffset = scene.computeWorldTransform(entity).position;
		else if (const auto *tr = reg.tryGet<Transform2DComponent>(entity))
			entityOffset = tr->position;

		ResolvedSpriteTextures tex;
		if (resolver)
			tex = resolver(p.texture, AssetRef{});

		// Layer anchor tracks camera scaled by (1 - scrollFactor)
		const Vec2 layerOrigin(
		    camPos.x * (1.0f - p.scrollFactor.x) + p.offset.x + entityOffset.x,
		    camPos.y * (1.0f - p.scrollFactor.y) + p.offset.y + entityOffset.y);

		int32 minTileX = 0;
		int32 maxTileX = 0;
		int32 minTileY = 0;
		int32 maxTileY = 0;

		if (p.repeatX)
		{
			minTileX = static_cast<int32>(std::floor((bounds.x - layerOrigin.x) / p.size.x)) - 1;
			maxTileX = static_cast<int32>(std::ceil((bounds.x + bounds.w - layerOrigin.x) / p.size.x)) + 1;
		}
		if (p.repeatY)
		{
			minTileY = static_cast<int32>(std::floor((bounds.y - layerOrigin.y) / p.size.y)) - 1;
			maxTileY = static_cast<int32>(std::ceil((bounds.y + bounds.h - layerOrigin.y) / p.size.y)) + 1;
		}

		for (int32 ty = minTileY; ty <= maxTileY; ++ty)
		{
			for (int32 tx = minTileX; tx <= maxTileX; ++tx)
			{
				SpriteDrawItem item;
				item.position = Vec2(
				    layerOrigin.x + (static_cast<float>(tx) + 0.5f) * p.size.x,
				    layerOrigin.y + (static_cast<float>(ty) + 0.5f) * p.size.y);
				item.size = p.size;
				item.tint = p.tint;
				item.albedoTexture = tex.albedo;
				item.normalTexture = tex.normal;
				item.sampler = tex.sampler;
				item.sortKey = SortKey::make(p.layer, p.depth, item.position.y);
				renderer.submitSprite(item);
			}
		}
	});
}

}
