#ifndef CLASS_VERYA_PHYSICS_WORLD2D
#define CLASS_VERYA_PHYSICS_WORLD2D

#include <verya/core/Types.h>
#include <verya/ecs/Scene.h>
#include <verya/graphics/Tilemap.h>
#include <verya/math/Math2D.h>
#include <functional>
#include <memory>
#include <vector>

namespace verya {

struct PhysicsContactEvent
{
	Entity entityA = INVALID_ENTITY;
	Entity entityB = INVALID_ENTITY;
	bool isSensor = false;
	bool began = true;
};

struct RaycastHit2D
{
	bool hit = false;
	Entity entity = INVALID_ENTITY;
	Vec2 point{ 0.0f, 0.0f };
	Vec2 normal{ 0.0f, 0.0f };
	float fraction = 1.0f;
};

using PhysicsContactCallback = std::function<void(const PhysicsContactEvent &)>;

/// Box2D 2D physics world wrapper syncing purely in the XY plane (never modified by PseudoHeight zOffset)
class PhysicsWorld2D
{
  public:
	explicit PhysicsWorld2D(const Vec2 &gravity = Vec2(0.0f, 0.0f), float pixelsPerMeter = 32.0f);
	~PhysicsWorld2D();

	PhysicsWorld2D(const PhysicsWorld2D &) = delete;
	PhysicsWorld2D &operator=(const PhysicsWorld2D &) = delete;

	void setGravity(const Vec2 &gravity);
	Vec2 gravity() const;
	float pixelsPerMeter() const { return ppm_; }

	/// Synchronizes ECS RigidBody2D/Collider2D entities with Box2D bodies, steps physics, and writes transforms back
	void step(Scene &scene, float fixedDt, int32 velocityIters = 8, int32 positionIters = 3);

	/// Builds static Box2D bodies for all collision rectangles in a loaded TilemapData
	void buildTilemapColliders(const TilemapData &tilemap, const Vec2 &offset = Vec2(0.0f));
	void clearTilemapColliders();

	/// Destroys all Box2D bodies and resets contact state
	void clear();

	/// Force/Velocity manipulation for scripting and gameplay
	void setLinearVelocity(Entity entity, const Vec2 &vel);
	Vec2 getLinearVelocity(Entity entity) const;
	void applyForce(Entity entity, const Vec2 &force);
	void applyImpulse(Entity entity, const Vec2 &impulse);
	void setTransform(Entity entity, const Vec2 &worldPos, float rotationDeg);

	/// Spatial queries in world coordinates (pixels)
	RaycastHit2D raycast(const Vec2 &start, const Vec2 &end, uint16 maskBits = 0xFFFF) const;
	std::vector<Entity> overlapAABB(const Rectf &worldRect, uint16 maskBits = 0xFFFF) const;

	void setContactCallback(PhysicsContactCallback cb);
	size_t bodyCount() const;

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
	float ppm_ = 32.0f;
};

}

#endif
