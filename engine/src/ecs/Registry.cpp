#include <verya/ecs/Registry.h>
#include <algorithm>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

Entity Registry::create()
{
	uint32 index = 0;
	if (!freeIndices_.empty())
	{
		index = freeIndices_.back();
		freeIndices_.pop_back();
		if (generations_[index] == 0)
			generations_[index] = 1;
	}
	else
	{
		index = static_cast<uint32>(generations_.size());
		generations_.push_back(1);
	}

	const Entity e(index, generations_[index]);
	aliveEntities_.push_back(e);
	return e;
}

void Registry::destroy(Entity entity)
{
	if (!isAlive(entity))
		return;

	for (auto &pool : pools_)
	{
		if (pool)
			pool->removeIfPresent(entity);
	}

	auto it = std::find(aliveEntities_.begin(), aliveEntities_.end(), entity);
	if (it != aliveEntities_.end())
	{
		*it = aliveEntities_.back();
		aliveEntities_.pop_back();
	}

	++generations_[entity.index];
	if (generations_[entity.index] == 0)
		generations_[entity.index] = 1;
	freeIndices_.push_back(entity.index);
}

void Registry::clear()
{
	for (auto &pool : pools_)
	{
		if (pool)
			pool->clear();
	}
	aliveEntities_.clear();
	generations_.clear();
	freeIndices_.clear();
}

bool Registry::isAlive(Entity entity) const
{
	return entity.isValid() &&
	    entity.index < generations_.size() &&
	    generations_[entity.index] == entity.generation;
}

}
