#ifndef CLASS_VERYA_REGISTRY
#define CLASS_VERYA_REGISTRY

#include "ComponentPool.h"
#include "Entity.h"
#include <atomic>
#include <memory>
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

	template <typename A, typename B, typename Func>
	void each(Func &&fn)
	{
		auto *poolA = findPool<A>();
		auto *poolB = findPool<B>();
		if (!poolA || !poolB)
			return;
		if (poolA->size() <= poolB->size())
		{
			const auto &ents = poolA->entities();
			auto &compsA = poolA->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (B *compB = poolB->tryGet(ents[i]))
					fn(ents[i], compsA[i], *compB);
			}
		}
		else
		{
			const auto &ents = poolB->entities();
			auto &compsB = poolB->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (A *compA = poolA->tryGet(ents[i]))
					fn(ents[i], *compA, compsB[i]);
			}
		}
	}

	template <typename A, typename B, typename Func>
	void each(Func &&fn) const
	{
		const auto *poolA = findPool<A>();
		const auto *poolB = findPool<B>();
		if (!poolA || !poolB)
			return;
		if (poolA->size() <= poolB->size())
		{
			const auto &ents = poolA->entities();
			const auto &compsA = poolA->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (const B *compB = poolB->tryGet(ents[i]))
					fn(ents[i], compsA[i], *compB);
			}
		}
		else
		{
			const auto &ents = poolB->entities();
			const auto &compsB = poolB->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (const A *compA = poolA->tryGet(ents[i]))
					fn(ents[i], *compA, compsB[i]);
			}
		}
	}

	template <typename A, typename B, typename C, typename Func>
	void each(Func &&fn)
	{
		auto *poolA = findPool<A>();
		auto *poolB = findPool<B>();
		auto *poolC = findPool<C>();
		if (!poolA || !poolB || !poolC)
			return;
		const size_t sA = poolA->size();
		const size_t sB = poolB->size();
		const size_t sC = poolC->size();
		if (sA <= sB && sA <= sC)
		{
			const auto &ents = poolA->entities();
			auto &compsA = poolA->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (B *compB = poolB->tryGet(ents[i]))
				{
					if (C *compC = poolC->tryGet(ents[i]))
						fn(ents[i], compsA[i], *compB, *compC);
				}
			}
		}
		else if (sB <= sA && sB <= sC)
		{
			const auto &ents = poolB->entities();
			auto &compsB = poolB->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (A *compA = poolA->tryGet(ents[i]))
				{
					if (C *compC = poolC->tryGet(ents[i]))
						fn(ents[i], *compA, compsB[i], *compC);
				}
			}
		}
		else
		{
			const auto &ents = poolC->entities();
			auto &compsC = poolC->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (A *compA = poolA->tryGet(ents[i]))
				{
					if (B *compB = poolB->tryGet(ents[i]))
						fn(ents[i], *compA, *compB, compsC[i]);
				}
			}
		}
	}

	template <typename A, typename B, typename C, typename Func>
	void each(Func &&fn) const
	{
		const auto *poolA = findPool<A>();
		const auto *poolB = findPool<B>();
		const auto *poolC = findPool<C>();
		if (!poolA || !poolB || !poolC)
			return;
		const size_t sA = poolA->size();
		const size_t sB = poolB->size();
		const size_t sC = poolC->size();
		if (sA <= sB && sA <= sC)
		{
			const auto &ents = poolA->entities();
			const auto &compsA = poolA->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (const B *compB = poolB->tryGet(ents[i]))
				{
					if (const C *compC = poolC->tryGet(ents[i]))
						fn(ents[i], compsA[i], *compB, *compC);
				}
			}
		}
		else if (sB <= sA && sB <= sC)
		{
			const auto &ents = poolB->entities();
			const auto &compsB = poolB->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (const A *compA = poolA->tryGet(ents[i]))
				{
					if (const C *compC = poolC->tryGet(ents[i]))
						fn(ents[i], *compA, compsB[i], *compC);
				}
			}
		}
		else
		{
			const auto &ents = poolC->entities();
			const auto &compsC = poolC->components();
			for (size_t i = 0; i < ents.size(); ++i)
			{
				if (const A *compA = poolA->tryGet(ents[i]))
				{
					if (const B *compB = poolB->tryGet(ents[i]))
						fn(ents[i], *compA, *compB, compsC[i]);
				}
			}
		}
	}

  private:
	static uint32 nextComponentTypeId()
	{
		static std::atomic<uint32> counter{ 0 };
		return counter.fetch_add(1, std::memory_order_relaxed);
	}

	template <typename T>
	static uint32 componentTypeId()
	{
		static const uint32 id = nextComponentTypeId();
		return id;
	}

	template <typename T>
	ComponentPool<T> *getOrCreatePool()
	{
		const uint32 id = componentTypeId<T>();
		if (id >= pools_.size())
			pools_.resize(static_cast<size_t>(id) + 1);
		if (!pools_[id])
			pools_[id] = std::make_unique<ComponentPool<T>>();
		return static_cast<ComponentPool<T> *>(pools_[id].get());
	}

	template <typename T>
	ComponentPool<T> *findPool()
	{
		const uint32 id = componentTypeId<T>();
		return (id < pools_.size() && pools_[id]) ? static_cast<ComponentPool<T> *>(pools_[id].get()) : nullptr;
	}

	template <typename T>
	const ComponentPool<T> *findPool() const
	{
		const uint32 id = componentTypeId<T>();
		return (id < pools_.size() && pools_[id]) ? static_cast<const ComponentPool<T> *>(pools_[id].get()) : nullptr;
	}

	std::vector<uint32> generations_;
	std::vector<uint32> freeIndices_;
	std::vector<Entity> aliveEntities_;
	std::vector<std::unique_ptr<IComponentPool>> pools_;
};

}

#endif
