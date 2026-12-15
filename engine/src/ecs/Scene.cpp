#include <verya/ecs/Scene.h>
#include <algorithm>

namespace verya {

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

void Scene::setParent(Entity child, Entity newParent)
{
	if (!registry_.isAlive(child) || child == newParent)
		return;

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
}

void Scene::clear()
{
	registry_.clear();
	lighting_ = LightingEnvironment{};
	postProcess_ = PostProcessSettings{};
}

}
