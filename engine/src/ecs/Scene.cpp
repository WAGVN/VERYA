#include <verya/ecs/Scene.h>
#include <verya/core/Log.h>
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace verya {

namespace {

WorldTransform2DComponent combineWorld(const WorldTransform2DComponent &parent, const Transform2DComponent &local, bool localActive)
{
	const float rad = parent.rotationDeg * DEG_TO_RAD;
	const float c = std::cos(rad);
	const float s = std::sin(rad);
	const Vec2 scaled(local.position.x * parent.scale.x, local.position.y * parent.scale.y);

	WorldTransform2DComponent out;
	out.position.x = parent.position.x + (scaled.x * c - scaled.y * s);
	out.position.y = parent.position.y + (scaled.x * s + scaled.y * c);
	out.rotationDeg = parent.rotationDeg + local.rotationDeg;
	out.scale = parent.scale * local.scale;
	out.activeInHierarchy = parent.activeInHierarchy && localActive;
	return out;
}

} // namespace

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Scene::Scene(const std::string &name)
    : name_(name)
{
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

Entity Scene::createEntity(const std::string &name, Entity parent)
{
	const Entity e = registry_.create();
	TagComponent &tag = registry_.emplace<TagComponent>(e);
	tag.name = name;
	tag.uuid = UUID::generate();
	registry_.emplace<Transform2DComponent>(e);
	uuidIndex_[tag.uuid] = e;

	if (parent.isValid() && registry_.isAlive(parent))
		setParent(e, parent);

	return e;
}

void Scene::destroyEntity(Entity entity)
{
	if (!registry_.isAlive(entity))
		return;

	if (auto *hier = registry_.tryGet<HierarchyComponent>(entity))
	{
		const std::vector<Entity> childrenCopy = hier->children;
		for (Entity child : childrenCopy)
			destroyEntity(child);

		if (hier->parent.isValid() && registry_.isAlive(hier->parent))
		{
			if (auto *parentHier = registry_.tryGet<HierarchyComponent>(hier->parent))
			{
				auto &vec = parentHier->children;
				vec.erase(std::remove(vec.begin(), vec.end(), entity), vec.end());
			}
		}
	}

	if (const auto *tag = registry_.tryGet<TagComponent>(entity))
	{
		if (tag->uuid.isValid())
			uuidIndex_.erase(tag->uuid);
	}

	registry_.destroy(entity);
}

Entity Scene::findByName(const std::string &name) const
{
	for (Entity e : registry_.aliveEntities())
	{
		if (const auto *tag = registry_.tryGet<TagComponent>(e))
		{
			if (tag->name == name)
				return e;
		}
	}
	return INVALID_ENTITY;
}

Entity Scene::findByUUID(const UUID &uuid) const
{
	if (!uuid.isValid())
		return INVALID_ENTITY;

	auto it = uuidIndex_.find(uuid);
	if (it != uuidIndex_.end() && registry_.isAlive(it->second))
	{
		const auto *tag = registry_.tryGet<TagComponent>(it->second);
		if (tag && tag->uuid == uuid)
			return it->second;
	}

	for (Entity e : registry_.aliveEntities())
	{
		if (const auto *tag = registry_.tryGet<TagComponent>(e))
		{
			if (tag->uuid == uuid)
				return e;
		}
	}
	return INVALID_ENTITY;
}

std::vector<Entity> Scene::findByTag(const std::string &tagName) const
{
	std::vector<Entity> result;
	for (Entity e : registry_.aliveEntities())
	{
		if (const auto *tag = registry_.tryGet<TagComponent>(e))
		{
			if (tag->tag == tagName)
				result.push_back(e);
		}
	}
	return result;
}

Entity Scene::findPrimaryCamera() const
{
	Entity fallback = INVALID_ENTITY;
	for (Entity e : registry_.aliveEntities())
	{
		if (const auto *cam = registry_.tryGet<Camera2DComponent>(e))
		{
			if (cam->primary)
				return e;
			if (!fallback.isValid())
				fallback = e;
		}
	}
	return fallback;
}

bool Scene::setParent(Entity child, Entity newParent)
{
	if (!registry_.isAlive(child) || child == newParent)
		return false;

	// Prevent cyclic parent-child hierarchy
	if (newParent.isValid() && registry_.isAlive(newParent))
	{
		Entity cursor = newParent;
		int guard = 0;
		while (cursor.isValid() && registry_.isAlive(cursor) && guard++ < 512)
		{
			if (cursor == child)
			{
				VERYA_LOG_WARN("Scene", "Rejected cyclic setParent assignment");
				return false;
			}
			const auto *ch = registry_.tryGet<HierarchyComponent>(cursor);
			cursor = ch ? ch->parent : INVALID_ENTITY;
		}
	}

	if (!registry_.has<HierarchyComponent>(child))
		registry_.emplace<HierarchyComponent>(child);

	const Entity oldParent = registry_.get<HierarchyComponent>(child).parent;
	if (oldParent.isValid() && registry_.isAlive(oldParent))
	{
		if (auto *oldParentHier = registry_.tryGet<HierarchyComponent>(oldParent))
		{
			auto &vec = oldParentHier->children;
			vec.erase(std::remove(vec.begin(), vec.end(), child), vec.end());
		}
	}

	UUID newParentUuid = UUID::null();
	if (newParent.isValid() && registry_.isAlive(newParent))
	{
		if (!registry_.has<HierarchyComponent>(newParent))
			registry_.emplace<HierarchyComponent>(newParent);
		registry_.get<HierarchyComponent>(newParent).children.push_back(child);
		if (const auto *pt = registry_.tryGet<TagComponent>(newParent))
			newParentUuid = pt->uuid;
	}

	auto &childHier = registry_.get<HierarchyComponent>(child);
	childHier.parent = (newParent.isValid() && registry_.isAlive(newParent)) ? newParent : INVALID_ENTITY;
	childHier.parentUuid = newParentUuid;
	return true;
}

void Scene::rebuildUuidIndex()
{
	uuidIndex_.clear();
	registry_.each<TagComponent>([&](Entity e, const TagComponent &tag) {
		if (tag.uuid.isValid())
			uuidIndex_[tag.uuid] = e;
	});
}

void Scene::indexEntityUuid(Entity entity, const UUID &uuid)
{
	if (registry_.isAlive(entity) && uuid.isValid())
		uuidIndex_[uuid] = entity;
}

WorldTransform2DComponent Scene::computeWorldTransform(Entity entity) const
{
	WorldTransform2DComponent identity;
	if (!registry_.isAlive(entity))
		return identity;

	Entity chain[128];
	int depth = 0;
	Entity cur = entity;
	while (cur.isValid() && registry_.isAlive(cur) && depth < 128)
	{
		chain[depth++] = cur;
		const auto *hier = registry_.tryGet<HierarchyComponent>(cur);
		cur = (hier && hier->parent.isValid() && hier->parent != cur) ? hier->parent : INVALID_ENTITY;
	}

	WorldTransform2DComponent accum;
	for (int i = depth - 1; i >= 0; --i)
	{
		const Entity node = chain[i];
		const auto *tr = registry_.tryGet<Transform2DComponent>(node);
		const auto *tag = registry_.tryGet<TagComponent>(node);
		const bool active = tag ? tag->active : true;
		if (tr)
			accum = combineWorld(accum, *tr, active);
		else
			accum.activeInHierarchy = accum.activeInHierarchy && active;
	}
	return accum;
}

void Scene::updateWorldTransforms()
{
	// Reusable flat scratch state table indexed by Entity::index() (zero per-frame hash allocations)
	const auto &alive = registry_.aliveEntities();
	if (alive.empty())
		return;

	uint32 maxIdx = 0;
	for (Entity e : alive)
	{
		if (e.index > maxIdx)
			maxIdx = e.index;
	}
	if (transformVisitState_.size() <= static_cast<size_t>(maxIdx))
		transformVisitState_.resize(static_cast<size_t>(maxIdx) + 1, 0);
	std::fill(transformVisitState_.begin(), transformVisitState_.begin() + static_cast<ptrdiff_t>(maxIdx) + 1, static_cast<uint8>(0));

	auto resolve = [&](auto &self, Entity e) -> WorldTransform2DComponent {
		if (!registry_.isAlive(e) || e.index > maxIdx)
			return WorldTransform2DComponent{};

		uint8 &st = transformVisitState_[e.index];
		if (st == 2)
		{
			if (const auto *wt = registry_.tryGet<WorldTransform2DComponent>(e))
				return *wt;
		}
		if (st == 1)
			return WorldTransform2DComponent{};

		st = 1;
		WorldTransform2DComponent parentWorld;
		if (const auto *hier = registry_.tryGet<HierarchyComponent>(e))
		{
			if (hier->parent.isValid() && hier->parent != e && registry_.isAlive(hier->parent))
				parentWorld = self(self, hier->parent);
		}

		const auto *tr = registry_.tryGet<Transform2DComponent>(e);
		const auto *tag = registry_.tryGet<TagComponent>(e);
		const bool active = tag ? tag->active : true;

		WorldTransform2DComponent computed = parentWorld;
		if (tr)
		{
			computed = combineWorld(parentWorld, *tr, active);
		}
		else
		{
			computed.activeInHierarchy = parentWorld.activeInHierarchy && active;
		}

		if (auto *existing = registry_.tryGet<WorldTransform2DComponent>(e))
			*existing = computed;
		else
			registry_.emplace<WorldTransform2DComponent>(e, computed);

		st = 2;
		return computed;
	};

	for (Entity e : alive)
		resolve(resolve, e);
}

void Scene::clear()
{
	registry_.clear();
	uuidIndex_.clear();
	lighting_ = LightingEnvironment{};
	postProcess_ = PostProcessSettings{};
}

}
