#ifndef CLASS_VERYA_COMPONENT_POOL
#define CLASS_VERYA_COMPONENT_POOL

#include "Entity.h"
#include <cassert>
#include <limits>
#include <vector>

namespace verya {

/// Type-erased base class for sparse-set component pools
class IComponentPool
{
  public:
	virtual ~IComponentPool() = default;
	virtual void removeIfPresent(Entity entity) = 0;
	virtual bool has(Entity entity) const = 0;
	virtual void clear() = 0;
};

/// Contiguous sparse-set storage for ECS components of type T
template <typename T>
class ComponentPool final : public IComponentPool
{
  public:
	static constexpr uint32 INVALID_SPARSE = (std::numeric_limits<uint32>::max)();

	template <typename... Args>
	T &emplace(Entity entity, Args &&...args)
	{
		if (has(entity))
		{
			T &existing = data_[sparse_[entity.index]];
			existing = T(std::forward<Args>(args)...);
			return existing;
		}

		ensureSparseSize(entity.index);
		const uint32 denseIdx = static_cast<uint32>(dense_.size());
		sparse_[entity.index] = denseIdx;
		dense_.push_back(entity);
		data_.emplace_back(std::forward<Args>(args)...);
		return data_.back();
	}

	bool has(Entity entity) const override
	{
		if (!entity.isValid() || entity.index >= sparse_.size())
			return false;
		const uint32 denseIdx = sparse_[entity.index];
		return denseIdx != INVALID_SPARSE && denseIdx < dense_.size() && dense_[denseIdx] == entity;
	}

	T &get(Entity entity)
	{
		assert(has(entity));
		return data_[sparse_[entity.index]];
	}

	const T &get(Entity entity) const
	{
		assert(has(entity));
		return data_[sparse_[entity.index]];
	}

	T *tryGet(Entity entity)
	{
		return has(entity) ? &data_[sparse_[entity.index]] : nullptr;
	}

	const T *tryGet(Entity entity) const
	{
		return has(entity) ? &data_[sparse_[entity.index]] : nullptr;
	}

	void removeIfPresent(Entity entity) override
	{
		if (!has(entity))
			return;

		const uint32 denseIdx = sparse_[entity.index];
		const uint32 lastIdx = static_cast<uint32>(dense_.size() - 1);

		if (denseIdx != lastIdx)
		{
			const Entity movedEntity = dense_[lastIdx];
			dense_[denseIdx] = movedEntity;
			data_[denseIdx] = std::move(data_[lastIdx]);
			sparse_[movedEntity.index] = denseIdx;
		}

		dense_.pop_back();
		data_.pop_back();
		sparse_[entity.index] = INVALID_SPARSE;
	}

	void clear() override
	{
		sparse_.clear();
		dense_.clear();
		data_.clear();
	}

	const std::vector<Entity> &entities() const { return dense_; }
	std::vector<T> &components() { return data_; }
	const std::vector<T> &components() const { return data_; }
	size_t size() const { return data_.size(); }

  private:
	void ensureSparseSize(uint32 index)
	{
		if (index >= sparse_.size())
			sparse_.resize(static_cast<size_t>(index) + 1, INVALID_SPARSE);
	}

	std::vector<uint32> sparse_;
	std::vector<Entity> dense_;
	std::vector<T> data_;
};

}

#endif
