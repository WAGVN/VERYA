#ifndef CLASS_VERYA_PARTICLE_SYSTEM
#define CLASS_VERYA_PARTICLE_SYSTEM

#include <verya/core/Types.h>
#include <verya/ecs/Scene.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/math/Random.h>
#include <unordered_map>
#include <vector>

namespace verya {

struct ParticleInstance
{
	Vec2 position{ 0.0f, 0.0f };
	Vec2 velocity{ 0.0f, 0.0f };
	float age = 0.0f;
	float lifetime = 1.0f;
	float sizeStart = 8.0f;
	float sizeEnd = 2.0f;
	Color colorStart = Color::white();
	Color colorEnd = Color::transparent();
};

struct EmitterRuntimeState
{
	Random rng;
	bool seeded = false;
	float emitAccumulator = 0.0f;
	std::vector<ParticleInstance> particles;
};

/// Deterministic CPU 2D particle system with seeded PRNG and Renderer2D sorting/lighting integration
class ParticleSystem
{
  public:
	void clear();

	/// Triggers an immediate burst on an entity's ParticleEmitterComponent
	void triggerBurst(const Scene &scene, Entity entity, uint32 count);

	/// Advances all active ParticleEmitterComponent entities deterministically by dt seconds
	void update(const Scene &scene, float dt);

	/// Submits live particles into Renderer2D (using same SortKey & lighting pipeline as sprites)
	void submit(const Scene &scene, Renderer2D &renderer, const TextureResolverFn &resolver = nullptr) const;

	const std::vector<ParticleInstance> *getParticles(Entity entity) const;
	size_t totalActiveParticles() const;

  private:
	void spawnParticle(EmitterRuntimeState &state, const ParticleEmitterComponent &em, const Vec2 &origin);

	std::unordered_map<uint64, EmitterRuntimeState> states_;
};

}

#endif
