#ifndef CLASS_VERYA_REGISTRY
#define CLASS_VERYA_REGISTRY

#include "ComponentPool.h"
#include "Entity.h"
#include <memory>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace verya {

/// Generational ECS registry managing entity lifecycles and component pools
class Registry
{
  public:
	Registry() = default;
	~Registry() = default;

	Registry(const Registry &) = delete;
	Registry &operator=(const Registry &) = delete;

	/// Creates a new alive entity
	Entity create();

	/// Destroys an entity and removes all of its components
	void destroy(Entity entity);

	/// Destroys all entities and clears every component pool
	void clear();

	/// Returns true if the entity handle is currently alive
	bool isAlive(Entity entity) const;

	/// Returns the number of alive entities
	size_t aliveCount() const { return aliveEntities_.size(); }

	/// Returns all currently alive entities
	const std::vector<Entity> &aliveEntities() const { return aliveEntities_; }

	template <typename T, typename... Args>
	T &emplace(Entity entity, Args &&...args)
	{
		return getOrCreatePool<T>()->emplace(entity, std::forward<Args>(args)...);
	}

	template <typename T>
	bool has(Entity entity) const
	{
		const auto *pool = findPool<T>();
		return pool ? pool->has(entity) : false;
	}

	template <typename T>
	T &get(Entity entity)
	{
		return getOrCreatePool<T>()->get(entity);
	}

	template <typename T>
	const T &get(Entity entity) const
	{
		const auto *pool = findPool<T>();
		return pool->get(entity);
	}

	template <typename T>
	T *tryGet(Entity entity)
	{
		auto *pool = findPool<T>();
		return pool ? pool->tryGet(entity) : nullptr;
	}

	template <typename T>
	const T *tryGet(Entity entity) const
	{
		const auto *pool = findPool<T>();
		return pool ? pool->tryGet(entity) : nullptr;
	}

	template <typename T>
	void remove(Entity entity)
	{
		if (auto *pool = findPool<T>())
			pool->removeIfPresent(entity);
	}

	template <typename T, typename Func>
	void each(Func &&fn)
	{
		auto *pool = findPool<T>();
		if (!pool)
			return;
		const auto &ents = pool->entities();
		auto &comps = pool->components();
		for (size_t i = 0; i < ents.size(); ++i)
			fn(ents[i], comps[i]);
	}

	template <typename T, typename Func>
	void each(Func &&fn) const
	{
		const auto *pool = findPool<T>();
		if (!pool)
			return;
		const auto &ents = pool->entities();
		const auto &comps = pool->components();
		for (size_t i = 0; i < ents.size(); ++i)
			fn(ents[i], comps[i]);
	}

  private:
	template <typename T>
	ComponentPool<T> *getOrCreatePool()
	{
		const std::type_index key(typeid(T));
		auto it = pools_.find(key);
		if (it != pools_.end())
			return static_cast<ComponentPool<T> *>(it->second.get());

		auto pool = std::make_unique<ComponentPool<T>>();
		auto *raw = pool.get();
		pools_.emplace(key, std::move(pool));
		return raw;
	}

	template <typename T>
	ComponentPool<T> *findPool()
	{
		auto it = pools_.find(std::type_index(typeid(T)));
		return (it != pools_.end()) ? static_cast<ComponentPool<T> *>(it->second.get()) : nullptr;
	}

	template <typename T>
	const ComponentPool<T> *findPool() const
	{
		auto it = pools_.find(std::type_index(typeid(T)));
		return (it != pools_.end()) ? static_cast<const ComponentPool<T> *>(it->second.get()) : nullptr;
	}

	std::vector<uint32> generations_;
	std::vector<uint32> freeIndices_;
	std::vector<Entity> aliveEntities_;
	std::unordered_map<std::type_index, std::unique_ptr<IComponentPool>> pools_;
};

}

#endif
