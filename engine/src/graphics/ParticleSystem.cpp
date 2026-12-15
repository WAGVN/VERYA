#include <verya/graphics/ParticleSystem.h>
#include <algorithm>
#include <cmath>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void ParticleSystem::clear()
{
	states_.clear();
}

void ParticleSystem::triggerBurst(const Scene &scene, Entity entity, uint32 count)
{
	const auto *em = scene.registry().tryGet<ParticleEmitterComponent>(entity);
	if (!em)
		return;
	const auto *wt = scene.registry().tryGet<WorldTransform2DComponent>(entity);
	if (wt && !wt->activeInHierarchy)
		return;
	const auto *tr = scene.registry().tryGet<Transform2DComponent>(entity);
	const Vec2 origin = wt ? wt->position : (scene.registry().has<HierarchyComponent>(entity) ? scene.computeWorldTransform(entity).position : (tr ? tr->position : Vec2(0.0f)));

	auto &st = states_[entity.raw()];
	if (!st.seeded)
	{
		st.rng.reseed(em->seed);
		st.seeded = true;
	}
	for (uint32 i = 0; i < count; ++i)
		spawnParticle(st, *em, origin);
}

void ParticleSystem::update(const Scene &scene, float dt)
{
	if (dt <= 0.0f)
		return;

	const Registry &reg = scene.registry();

	// Clean up dead entity emitters
	for (auto it = states_.begin(); it != states_.end();)
	{
		const uint64 raw = it->first;
		const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
		if (!reg.isAlive(e) || !reg.has<ParticleEmitterComponent>(e))
			it = states_.erase(it);
		else
			++it;
	}

	reg.each<ParticleEmitterComponent>([&](Entity entity, const ParticleEmitterComponent &em) {
		if (const auto *tag = reg.tryGet<TagComponent>(entity))
		{
			if (!tag->active)
				return;
		}
		const auto *wt = reg.tryGet<WorldTransform2DComponent>(entity);
		if (wt && !wt->activeInHierarchy)
			return;
		const auto *tr = reg.tryGet<Transform2DComponent>(entity);
		const Vec2 origin = wt ? wt->position : (reg.has<HierarchyComponent>(entity) ? scene.computeWorldTransform(entity).position : (tr ? tr->position : Vec2(0.0f)));

		auto &st = states_[entity.raw()];
		if (!st.seeded)
		{
			st.rng.reseed(em.seed);
			st.seeded = true;
			for (uint32 i = 0; i < em.burstCount; ++i)
				spawnParticle(st, em, origin);
		}

		if (em.playing && em.rate > 0.0f)
		{
			st.emitAccumulator += em.rate * dt;
			const float interval = 1.0f / em.rate;
			while (st.emitAccumulator >= interval)
			{
				st.emitAccumulator -= interval;
				spawnParticle(st, em, origin);
			}
		}

		for (size_t i = 0; i < st.particles.size();)
		{
			ParticleInstance &p = st.particles[i];
			p.age += dt;
			if (p.age >= p.lifetime)
			{
				p = st.particles.back();
				st.particles.pop_back();
				continue;
			}
			p.velocity += em.gravity * dt;
			const float damp = std::max(0.0f, 1.0f - em.drag * dt);
			p.velocity *= damp;
			p.position += p.velocity * dt;
			++i;
		}
	});
}

void ParticleSystem::submit(const Scene &scene, Renderer2D &renderer, const TextureResolverFn &resolver) const
{
	const Registry &reg = scene.registry();
	reg.each<ParticleEmitterComponent>([&](Entity entity, const ParticleEmitterComponent &em) {
		auto it = states_.find(entity.raw());
		if (it == states_.end() || it->second.particles.empty())
			return;

		ResolvedSpriteTextures tex;
		if (resolver && em.texture.isValid())
			tex = resolver(em.texture, AssetRef{});

		for (const ParticleInstance &p : it->second.particles)
		{
			const float t = std::clamp(p.age / std::max(0.0001f, p.lifetime), 0.0f, 1.0f);
			const float size = p.sizeStart + (p.sizeEnd - p.sizeStart) * t;
			const Color color = Color::lerp(p.colorStart, p.colorEnd, t);

			SpriteDrawItem item;
			item.position = p.position;
			item.size = Vec2(size, size);
			item.tint = color;
			item.albedoTexture = tex.albedo;
			item.normalTexture = tex.normal;
			item.sampler = tex.sampler;
			item.additive = em.lit;
			item.sortKey = SortKey::make(em.layer, em.depth, p.position.y);
			renderer.submitSprite(item);
		}
	});
}

const std::vector<ParticleInstance> *ParticleSystem::getParticles(Entity entity) const
{
	auto it = states_.find(entity.raw());
	return (it != states_.end()) ? &it->second.particles : nullptr;
}

size_t ParticleSystem::totalActiveParticles() const
{
	size_t total = 0;
	for (const auto &kv : states_)
		total += kv.second.particles.size();
	return total;
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

void ParticleSystem::spawnParticle(EmitterRuntimeState &state, const ParticleEmitterComponent &em, const Vec2 &origin)
{
	if (state.particles.size() >= em.maxParticles)
		return;

	const float angle = state.rng.range(em.angleMinDeg, em.angleMaxDeg) * DEG_TO_RAD;
	const float speed = state.rng.range(em.speedMin, em.speedMax);
	const float life = std::max(0.02f, state.rng.range(em.lifetimeMin, em.lifetimeMax));

	ParticleInstance p;
	p.position = origin;
	p.velocity = Vec2(std::cos(angle) * speed, std::sin(angle) * speed);
	p.age = 0.0f;
	p.lifetime = life;
	p.sizeStart = em.sizeStart;
	p.sizeEnd = em.sizeEnd;
	p.colorStart = em.colorStart;
	p.colorEnd = em.colorEnd;
	state.particles.push_back(p);
}

}
