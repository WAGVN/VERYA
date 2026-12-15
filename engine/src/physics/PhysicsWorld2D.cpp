#include <verya/physics/PhysicsWorld2D.h>
#include <box2d/box2d.h>
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace verya {

namespace {

class VeryaContactListener final : public b2ContactListener
{
  public:
	static constexpr size_t MAX_QUEUED_EVENTS = 4096;
	PhysicsContactCallback callback;
	std::vector<PhysicsContactEvent> pendingEvents;

	void BeginContact(b2Contact *contact) override
	{
		emit(contact, true);
	}

	void EndContact(b2Contact *contact) override
	{
		emit(contact, false);
	}

  private:
	void emit(b2Contact *contact, bool began)
	{
		if (!callback || !contact || pendingEvents.size() >= MAX_QUEUED_EVENTS)
			return;
		b2Fixture *fA = contact->GetFixtureA();
		b2Fixture *fB = contact->GetFixtureB();
		if (!fA || !fB)
			return;

		const uint64 rawA = static_cast<uint64>(fA->GetBody()->GetUserData().pointer);
		const uint64 rawB = static_cast<uint64>(fB->GetBody()->GetUserData().pointer);
		const Entity entA(static_cast<uint32>(rawA & 0xFFFFFFFFU), static_cast<uint32>(rawA >> 32));
		const Entity entB(static_cast<uint32>(rawB & 0xFFFFFFFFU), static_cast<uint32>(rawB >> 32));

		PhysicsContactEvent ev;
		ev.entityA = entA;
		ev.entityB = entB;
		ev.isSensor = fA->IsSensor() || fB->IsSensor();
		ev.began = began;
		pendingEvents.push_back(ev);
	}
};

b2BodyType toBox2DBodyType(BodyType2D t)
{
	switch (t)
	{
		case BodyType2D::STATIC: return b2_staticBody;
		case BodyType2D::KINEMATIC: return b2_kinematicBody;
		case BodyType2D::DYNAMIC: return b2_dynamicBody;
	}
	return b2_dynamicBody;
}

}

struct PhysicsWorld2D::Impl
{
	b2World world{ b2Vec2(0.0f, 0.0f) };
	VeryaContactListener listener;
	std::unordered_map<uint64, b2Body *> bodies;
	std::vector<b2Body *> tilemapBodies;

	Impl()
	{
		world.SetContactListener(&listener);
	}
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

PhysicsWorld2D::PhysicsWorld2D(const Vec2 &gravity, float pixelsPerMeter)
    : impl_(std::make_unique<Impl>()), ppm_(std::max(1.0f, pixelsPerMeter))
{
	setGravity(gravity);
}

PhysicsWorld2D::~PhysicsWorld2D()
{
	clear();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void PhysicsWorld2D::setGravity(const Vec2 &gravity)
{
	impl_->world.SetGravity(b2Vec2(gravity.x / ppm_, gravity.y / ppm_));
}

Vec2 PhysicsWorld2D::gravity() const
{
	const b2Vec2 g = impl_->world.GetGravity();
	return Vec2(g.x * ppm_, g.y * ppm_);
}

void PhysicsWorld2D::step(Scene &scene, float fixedDt, int32 velocityIters, int32 positionIters)
{
	Registry &reg = scene.registry();

	// 1. Remove Box2D bodies for destroyed or component-stripped entities
	for (auto it = impl_->bodies.begin(); it != impl_->bodies.end();)
	{
		const uint64 raw = it->first;
		const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
		if (!reg.isAlive(e) || !reg.has<RigidBody2DComponent>(e))
		{
			impl_->world.DestroyBody(it->second);
			it = impl_->bodies.erase(it);
		}
		else
		{
			++it;
		}
	}

	// 2. Create Box2D bodies for new RigidBody2D entities (pure XY plane)
	reg.each<RigidBody2DComponent>([&](Entity entity, const RigidBody2DComponent &rb) {
		if (impl_->bodies.find(entity.raw()) != impl_->bodies.end())
			return;

		const auto *tr = reg.tryGet<Transform2DComponent>(entity);
		const Vec2 pos = tr ? tr->position : Vec2(0.0f);
		const float rotRad = tr ? (tr->rotationDeg * DEG_TO_RAD) : 0.0f;

		b2BodyDef bd;
		bd.type = toBox2DBodyType(rb.bodyType);
		bd.position.Set(pos.x / ppm_, pos.y / ppm_);
		bd.angle = rotRad;
		bd.fixedRotation = rb.fixedRotation;
		bd.linearDamping = rb.linearDamping;
		bd.angularDamping = rb.angularDamping;
		bd.gravityScale = rb.gravityScale;
		bd.bullet = rb.bullet;
		bd.userData.pointer = static_cast<uintptr_t>(entity.raw());

		b2Body *body = impl_->world.CreateBody(&bd);
		if (const auto *col = reg.tryGet<Collider2DComponent>(entity))
		{
			b2FixtureDef fd;
			fd.density = col->density;
			fd.friction = col->friction;
			fd.restitution = col->restitution;
			fd.isSensor = col->isSensor;
			fd.filter.categoryBits = col->categoryBits;
			fd.filter.maskBits = col->maskBits;

			if (col->shape == ColliderShape2D::CIRCLE)
			{
				b2CircleShape circle;
				circle.m_p.Set(col->offset.x / ppm_, col->offset.y / ppm_);
				circle.m_radius = std::max(0.05f, col->radius / ppm_);
				fd.shape = &circle;
				body->CreateFixture(&fd);
			}
			else if (col->shape == ColliderShape2D::POLYGON && col->vertices.size() >= 3 && col->vertices.size() <= b2_maxPolygonVertices)
			{
				std::vector<b2Vec2> pts;
				pts.reserve(col->vertices.size());
				for (const Vec2 &v : col->vertices)
					pts.emplace_back((v.x + col->offset.x) / ppm_, (v.y + col->offset.y) / ppm_);
				b2PolygonShape poly;
				poly.Set(pts.data(), static_cast<int32>(pts.size()));
				fd.shape = &poly;
				body->CreateFixture(&fd);
			}
			else
			{
				b2PolygonShape box;
				box.SetAsBox(
				    std::max(0.05f, col->halfExtents.x / ppm_),
				    std::max(0.05f, col->halfExtents.y / ppm_),
				    b2Vec2(col->offset.x / ppm_, col->offset.y / ppm_),
				    0.0f);
				fd.shape = &box;
				body->CreateFixture(&fd);
			}
		}

		impl_->bodies[entity.raw()] = body;
	});

	// 3. Step simulation
	if (fixedDt > 0.0f)
		impl_->world.Step(fixedDt, velocityIters, positionIters);

	// 4. Sync Box2D XY positions back to Transform2DComponent (PseudoHeight zOffset remains independent!)
	for (const auto &kv : impl_->bodies)
	{
		const uint64 raw = kv.first;
		const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
		if (auto *tr = reg.tryGet<Transform2DComponent>(e))
		{
			const b2Vec2 p = kv.second->GetPosition();
			tr->position = Vec2(p.x * ppm_, p.y * ppm_);
			tr->rotationDeg = kv.second->GetAngle() * RAD_TO_DEG;
		}
	}

	// 5. Flush queued contact events safely outside Box2D Step
	if (!impl_->listener.pendingEvents.empty())
	{
		std::vector<PhysicsContactEvent> dispatched;
		dispatched.swap(impl_->listener.pendingEvents);
		if (impl_->listener.callback)
		{
			for (const PhysicsContactEvent &ev : dispatched)
				impl_->listener.callback(ev);
		}
	}
}

void PhysicsWorld2D::buildTilemapColliders(const TilemapData &tilemap, const Vec2 &offset)
{
	clearTilemapColliders();
	for (const Rectf &r : tilemap.collisionRects)
	{
		if (r.w <= 0.0f || r.h <= 0.0f)
			continue;

		b2BodyDef bd;
		bd.type = b2_staticBody;
		bd.position.Set((r.x + r.w * 0.5f + offset.x) / ppm_, (r.y + r.h * 0.5f + offset.y) / ppm_);
		b2Body *body = impl_->world.CreateBody(&bd);

		b2PolygonShape box;
		box.SetAsBox(std::max(0.05f, (r.w * 0.5f) / ppm_), std::max(0.05f, (r.h * 0.5f) / ppm_));
		body->CreateFixture(&box, 0.0f);
		impl_->tilemapBodies.push_back(body);
	}
}

void PhysicsWorld2D::clearTilemapColliders()
{
	for (b2Body *b : impl_->tilemapBodies)
	{
		if (b)
			impl_->world.DestroyBody(b);
	}
	impl_->tilemapBodies.clear();
}

void PhysicsWorld2D::clear()
{
	impl_->listener.pendingEvents.clear();
	clearTilemapColliders();
	for (auto &kv : impl_->bodies)
	{
		if (kv.second)
			impl_->world.DestroyBody(kv.second);
	}
	impl_->bodies.clear();
}

void PhysicsWorld2D::setLinearVelocity(Entity entity, const Vec2 &vel)
{
	auto it = impl_->bodies.find(entity.raw());
	if (it != impl_->bodies.end())
	{
		it->second->SetAwake(true);
		it->second->SetLinearVelocity(b2Vec2(vel.x / ppm_, vel.y / ppm_));
	}
}

Vec2 PhysicsWorld2D::getLinearVelocity(Entity entity) const
{
	auto it = impl_->bodies.find(entity.raw());
	if (it == impl_->bodies.end())
		return Vec2(0.0f);
	const b2Vec2 v = it->second->GetLinearVelocity();
	return Vec2(v.x * ppm_, v.y * ppm_);
}

void PhysicsWorld2D::applyForce(Entity entity, const Vec2 &force)
{
	auto it = impl_->bodies.find(entity.raw());
	if (it != impl_->bodies.end())
	{
		it->second->SetAwake(true);
		it->second->ApplyForceToCenter(b2Vec2(force.x / ppm_, force.y / ppm_), true);
	}
}

void PhysicsWorld2D::applyImpulse(Entity entity, const Vec2 &impulse)
{
	auto it = impl_->bodies.find(entity.raw());
	if (it != impl_->bodies.end())
	{
		it->second->SetAwake(true);
		it->second->ApplyLinearImpulseToCenter(b2Vec2(impulse.x / ppm_, impulse.y / ppm_), true);
	}
}

void PhysicsWorld2D::setTransform(Entity entity, const Vec2 &worldPos, float rotationDeg)
{
	auto it = impl_->bodies.find(entity.raw());
	if (it != impl_->bodies.end())
	{
		it->second->SetTransform(b2Vec2(worldPos.x / ppm_, worldPos.y / ppm_), rotationDeg * DEG_TO_RAD);
		it->second->SetAwake(true);
	}
}

RaycastHit2D PhysicsWorld2D::raycast(const Vec2 &start, const Vec2 &end, uint16 maskBits) const
{
	struct RayCb final : public b2RayCastCallback
	{
		RaycastHit2D result;
		float ppm = 32.0f;
		uint16 mask = 0xFFFF;

		float ReportFixture(b2Fixture *fixture, const b2Vec2 &point, const b2Vec2 &normal, float fraction) override
		{
			if ((fixture->GetFilterData().categoryBits & mask) == 0)
				return -1.0f;
			result.hit = true;
			result.point = Vec2(point.x * ppm, point.y * ppm);
			result.normal = Vec2(normal.x, normal.y);
			result.fraction = fraction;
			const uint64 raw = static_cast<uint64>(fixture->GetBody()->GetUserData().pointer);
			result.entity = Entity(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
			return fraction;
		}
	};

	RayCb cb;
	cb.ppm = ppm_;
	cb.mask = maskBits;
	const b2Vec2 p1(start.x / ppm_, start.y / ppm_);
	const b2Vec2 p2(end.x / ppm_, end.y / ppm_);
	if ((p2 - p1).LengthSquared() > 1e-8f)
		impl_->world.RayCast(&cb, p1, p2);
	return cb.result;
}

std::vector<Entity> PhysicsWorld2D::overlapAABB(const Rectf &worldRect, uint16 maskBits) const
{
	struct QueryCb final : public b2QueryCallback
	{
		std::vector<Entity> entities;
		uint16 mask = 0xFFFF;

		bool ReportFixture(b2Fixture *fixture) override
		{
			if ((fixture->GetFilterData().categoryBits & mask) == 0)
				return true;
			const uint64 raw = static_cast<uint64>(fixture->GetBody()->GetUserData().pointer);
			const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
			if (e.isValid() && std::find(entities.begin(), entities.end(), e) == entities.end())
				entities.push_back(e);
			return true;
		}
	};

	QueryCb cb;
	cb.mask = maskBits;
	b2AABB aabb;
	aabb.lowerBound.Set(worldRect.x / ppm_, worldRect.y / ppm_);
	aabb.upperBound.Set((worldRect.x + worldRect.w) / ppm_, (worldRect.y + worldRect.h) / ppm_);
	impl_->world.QueryAABB(&cb, aabb);
	return cb.entities;
}

void PhysicsWorld2D::setContactCallback(PhysicsContactCallback cb)
{
	impl_->listener.callback = std::move(cb);
}

size_t PhysicsWorld2D::bodyCount() const
{
	return impl_->bodies.size() + impl_->tilemapBodies.size();
}

}
