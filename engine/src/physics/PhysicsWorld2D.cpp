#include <verya/physics/PhysicsWorld2D.h>
#include <box2d/box2d.h>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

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

struct PhysicsBodyRecord
{
	b2Body *body = nullptr;
	BodyType2D bodyType = BodyType2D::DYNAMIC;
	bool fixedRotation = true;
	float linearDamping = 4.0f;
	float angularDamping = 0.5f;
	float gravityScale = 0.0f;
	bool bullet = false;
	bool hasCollider = false;
	ColliderShape2D shape = ColliderShape2D::BOX;
	Vec2 halfExtents{ 24.0f, 24.0f };
	float radius = 24.0f;
	Vec2 offset{ 0.0f, 0.0f };
	std::vector<Vec2> vertices;
	float density = 1.0f;
	float friction = 0.3f;
	float restitution = 0.0f;
	bool isSensor = false;
	uint16 categoryBits = 0x0001;
	uint16 maskBits = 0xFFFF;
};

}

struct PhysicsWorld2D::Impl
{
	using BodyRecord = PhysicsBodyRecord;
	b2World world{ b2Vec2(0.0f, 0.0f) };
	VeryaContactListener listener;
	std::unordered_map<uint64, BodyRecord> bodies;
	std::vector<b2Body *> tilemapBodies;

	Impl()
	{
		world.SetContactListener(&listener);
	}
};

namespace {

void destroyAllFixtures(b2Body *body)
{
	while (b2Fixture *f = body->GetFixtureList())
		body->DestroyFixture(f);
}

void attachColliderFixture(b2Body *body, const Collider2DComponent &col, float ppm)
{
	b2FixtureDef fd;
	fd.density = col.density;
	fd.friction = col.friction;
	fd.restitution = col.restitution;
	fd.isSensor = col.isSensor;
	fd.filter.categoryBits = col.categoryBits;
	fd.filter.maskBits = col.maskBits;

	if (col.shape == ColliderShape2D::CIRCLE)
	{
		b2CircleShape circle;
		circle.m_p.Set(col.offset.x / ppm, col.offset.y / ppm);
		circle.m_radius = std::max(0.05f, col.radius / ppm);
		fd.shape = &circle;
		body->CreateFixture(&fd);
	}
	else if (col.shape == ColliderShape2D::POLYGON && col.vertices.size() >= 3 && col.vertices.size() <= b2_maxPolygonVertices)
	{
		std::vector<b2Vec2> pts;
		pts.reserve(col.vertices.size());
		for (const Vec2 &v : col.vertices)
			pts.emplace_back((v.x + col.offset.x) / ppm, (v.y + col.offset.y) / ppm);
		b2PolygonShape poly;
		poly.Set(pts.data(), static_cast<int32>(pts.size()));
		fd.shape = &poly;
		body->CreateFixture(&fd);
	}
	else
	{
		b2PolygonShape box;
		box.SetAsBox(
		    std::max(0.05f, col.halfExtents.x / ppm),
		    std::max(0.05f, col.halfExtents.y / ppm),
		    b2Vec2(col.offset.x / ppm, col.offset.y / ppm),
		    0.0f);
		fd.shape = &box;
		body->CreateFixture(&fd);
	}
}

void recordColliderState(PhysicsBodyRecord &rec, const Collider2DComponent *col)
{
	if (!col)
	{
		rec.hasCollider = false;
		rec.vertices.clear();
		return;
	}
	rec.hasCollider = true;
	rec.shape = col->shape;
	rec.halfExtents = col->halfExtents;
	rec.radius = col->radius;
	rec.offset = col->offset;
	rec.vertices = col->vertices;
	rec.density = col->density;
	rec.friction = col->friction;
	rec.restitution = col->restitution;
	rec.isSensor = col->isSensor;
	rec.categoryBits = col->categoryBits;
	rec.maskBits = col->maskBits;
}

bool verticesEqual(const std::vector<Vec2> &a, const std::vector<Vec2> &b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
	{
		if (std::abs(a[i].x - b[i].x) > 1e-4f || std::abs(a[i].y - b[i].y) > 1e-4f)
			return false;
	}
	return true;
}

bool colliderChanged(const PhysicsBodyRecord &rec, const Collider2DComponent *col)
{
	if (rec.hasCollider != (col != nullptr))
		return true;
	if (!col)
		return false;
	return rec.shape != col->shape || rec.halfExtents != col->halfExtents || std::abs(rec.radius - col->radius) > 1e-4f || rec.offset != col->offset || !verticesEqual(rec.vertices, col->vertices) || std::abs(rec.density - col->density) > 1e-4f || std::abs(rec.friction - col->friction) > 1e-4f || std::abs(rec.restitution - col->restitution) > 1e-4f || rec.isSensor != col->isSensor || rec.categoryBits != col->categoryBits || rec.maskBits != col->maskBits;
}

void syncBodyProperties(PhysicsBodyRecord &rec, const RigidBody2DComponent &rb)
{
	if (rec.bodyType != rb.bodyType)
	{
		rec.body->SetType(toBox2DBodyType(rb.bodyType));
		rec.bodyType = rb.bodyType;
	}
	if (rec.fixedRotation != rb.fixedRotation)
	{
		rec.body->SetFixedRotation(rb.fixedRotation);
		rec.fixedRotation = rb.fixedRotation;
	}
	if (std::abs(rec.linearDamping - rb.linearDamping) > 1e-4f)
	{
		rec.body->SetLinearDamping(rb.linearDamping);
		rec.linearDamping = rb.linearDamping;
	}
	if (std::abs(rec.angularDamping - rb.angularDamping) > 1e-4f)
	{
		rec.body->SetAngularDamping(rb.angularDamping);
		rec.angularDamping = rb.angularDamping;
	}
	if (std::abs(rec.gravityScale - rb.gravityScale) > 1e-4f)
	{
		rec.body->SetGravityScale(rb.gravityScale);
		rec.gravityScale = rb.gravityScale;
	}
	if (rec.bullet != rb.bullet)
	{
		rec.body->SetBullet(rb.bullet);
		rec.bullet = rb.bullet;
	}
}

void resolveEntityWorldPose(const Scene &scene, Entity entity, Vec2 &outPos, float &outRotDeg)
{
	const Registry &reg = scene.registry();
	if (const auto *wt = reg.tryGet<WorldTransform2DComponent>(entity))
	{
		outPos = wt->position;
		outRotDeg = wt->rotationDeg;
		return;
	}
	if (reg.has<HierarchyComponent>(entity))
	{
		const WorldTransform2DComponent comp = scene.computeWorldTransform(entity);
		outPos = comp.position;
		outRotDeg = comp.rotationDeg;
		return;
	}
	if (const auto *tr = reg.tryGet<Transform2DComponent>(entity))
	{
		outPos = tr->position;
		outRotDeg = tr->rotationDeg;
		return;
	}
	outPos = Vec2(0.0f);
	outRotDeg = 0.0f;
}

}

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
			impl_->world.DestroyBody(it->second.body);
			it = impl_->bodies.erase(it);
		}
		else
		{
			++it;
		}
	}

	// 2. Create or update Box2D bodies/fixtures & sync Static/Kinematic world transforms (pure XY plane)
	reg.each<RigidBody2DComponent>([&](Entity entity, const RigidBody2DComponent &rb) {
		Vec2 pos(0.0f);
		float rotDeg = 0.0f;
		resolveEntityWorldPose(scene, entity, pos, rotDeg);
		const float rotRad = rotDeg * DEG_TO_RAD;
		const auto *col = reg.tryGet<Collider2DComponent>(entity);

		auto found = impl_->bodies.find(entity.raw());
		if (found != impl_->bodies.end())
		{
			Impl::BodyRecord &rec = found->second;
			syncBodyProperties(rec, rb);
			if (rec.bodyType != BodyType2D::DYNAMIC)
			{
				const b2Vec2 curPos = rec.body->GetPosition();
				const float curAng = rec.body->GetAngle();
				const b2Vec2 targetPos(pos.x / ppm_, pos.y / ppm_);
				if (std::abs(curPos.x - targetPos.x) > 1e-4f || std::abs(curPos.y - targetPos.y) > 1e-4f || std::abs(curAng - rotRad) > 1e-4f)
					rec.body->SetTransform(targetPos, rotRad);
			}
			if (colliderChanged(rec, col))
			{
				destroyAllFixtures(rec.body);
				if (col)
					attachColliderFixture(rec.body, *col, ppm_);
				recordColliderState(rec, col);
			}
			return;
		}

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
		if (col)
			attachColliderFixture(body, *col, ppm_);

		Impl::BodyRecord rec;
		rec.body = body;
		rec.bodyType = rb.bodyType;
		rec.fixedRotation = rb.fixedRotation;
		rec.linearDamping = rb.linearDamping;
		rec.angularDamping = rb.angularDamping;
		rec.gravityScale = rb.gravityScale;
		rec.bullet = rb.bullet;
		recordColliderState(rec, col);
		impl_->bodies[entity.raw()] = std::move(rec);
	});

	// 3. Step simulation
	if (fixedDt > 0.0f)
		impl_->world.Step(fixedDt, velocityIters, positionIters);

	// 4. Sync DYNAMIC Box2D XY positions back to Transform2DComponent (convert from world back to parent-local if parented)
	for (const auto &kv : impl_->bodies)
	{
		if (kv.second.bodyType != BodyType2D::DYNAMIC)
			continue;
		const uint64 raw = kv.first;
		const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
		if (auto *tr = reg.tryGet<Transform2DComponent>(e))
		{
			const b2Vec2 p = kv.second.body->GetPosition();
			const Vec2 worldPos(p.x * ppm_, p.y * ppm_);
			const float worldRot = kv.second.body->GetAngle() * RAD_TO_DEG;

			const auto *hier = reg.tryGet<HierarchyComponent>(e);
			if (hier && hier->parent.isValid() && reg.isAlive(hier->parent))
			{
				const WorldTransform2DComponent parentWt = reg.has<WorldTransform2DComponent>(hier->parent)
				    ? reg.get<WorldTransform2DComponent>(hier->parent)
				    : scene.computeWorldTransform(hier->parent);
				const Vec2 delta = worldPos - parentWt.position;
				const float rad = -parentWt.rotationDeg * DEG_TO_RAD;
				const float c = std::cos(rad);
				const float s = std::sin(rad);
				const float rx = delta.x * c - delta.y * s;
				const float ry = delta.x * s + delta.y * c;
				const float invSx = (std::abs(parentWt.scale.x) > 1e-5f) ? (1.0f / parentWt.scale.x) : 1.0f;
				const float invSy = (std::abs(parentWt.scale.y) > 1e-5f) ? (1.0f / parentWt.scale.y) : 1.0f;
				tr->position = Vec2(rx * invSx, ry * invSy);
				tr->rotationDeg = worldRot - parentWt.rotationDeg;
			}
			else
			{
				tr->position = worldPos;
				tr->rotationDeg = worldRot;
			}

			if (auto *wt = reg.tryGet<WorldTransform2DComponent>(e))
			{
				wt->position = worldPos;
				wt->rotationDeg = worldRot;
			}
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
		if (kv.second.body)
			impl_->world.DestroyBody(kv.second.body);
	}
	impl_->bodies.clear();
}

void PhysicsWorld2D::setLinearVelocity(Entity entity, const Vec2 &vel)
{
	auto it = impl_->bodies.find(entity.raw());
	if (it != impl_->bodies.end() && it->second.body)
	{
		it->second.body->SetAwake(true);
		it->second.body->SetLinearVelocity(b2Vec2(vel.x / ppm_, vel.y / ppm_));
	}
}

Vec2 PhysicsWorld2D::getLinearVelocity(Entity entity) const
{
	auto it = impl_->bodies.find(entity.raw());
	if (it == impl_->bodies.end() || !it->second.body)
		return Vec2(0.0f);
	const b2Vec2 v = it->second.body->GetLinearVelocity();
	return Vec2(v.x * ppm_, v.y * ppm_);
}

void PhysicsWorld2D::applyForce(Entity entity, const Vec2 &force)
{
	auto it = impl_->bodies.find(entity.raw());
	if (it != impl_->bodies.end() && it->second.body)
	{
		it->second.body->SetAwake(true);
		it->second.body->ApplyForceToCenter(b2Vec2(force.x / ppm_, force.y / ppm_), true);
	}
}

void PhysicsWorld2D::applyImpulse(Entity entity, const Vec2 &impulse)
{
	auto it = impl_->bodies.find(entity.raw());
	if (it != impl_->bodies.end() && it->second.body)
	{
		it->second.body->SetAwake(true);
		it->second.body->ApplyLinearImpulseToCenter(b2Vec2(impulse.x / ppm_, impulse.y / ppm_), true);
	}
}

void PhysicsWorld2D::setTransform(Entity entity, const Vec2 &worldPos, float rotationDeg)
{
	auto it = impl_->bodies.find(entity.raw());
	if (it != impl_->bodies.end() && it->second.body)
	{
		it->second.body->SetTransform(b2Vec2(worldPos.x / ppm_, worldPos.y / ppm_), rotationDeg * DEG_TO_RAD);
		it->second.body->SetAwake(true);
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
		std::unordered_set<uint64> seen;
		uint16 mask = 0xFFFF;

		bool ReportFixture(b2Fixture *fixture) override
		{
			if ((fixture->GetFilterData().categoryBits & mask) == 0)
				return true;
			const uint64 raw = static_cast<uint64>(fixture->GetBody()->GetUserData().pointer);
			const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
			if (e.isValid() && seen.insert(raw).second)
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
