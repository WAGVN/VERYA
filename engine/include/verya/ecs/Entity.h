#ifndef CLASS_VERYA_ENTITY
#define CLASS_VERYA_ENTITY

#include <verya/core/Types.h>

namespace verya {

/// Generational 64-bit ECS entity identifier (32-bit index + 32-bit generation)
struct Entity
{
	uint32 index = 0;
	uint32 generation = 0;

	constexpr Entity() = default;
	constexpr Entity(uint32 idx, uint32 gen)
	    : index(idx), generation(gen)
	{
	}

	constexpr bool isValid() const { return generation != 0; }
	constexpr uint64 raw() const { return (static_cast<uint64>(generation) << 32) | index; }

	constexpr bool operator==(const Entity &other) const
	{
		return index == other.index && generation == other.generation;
	}

	constexpr bool operator!=(const Entity &other) const
	{
		return !(*this == other);
	}

	constexpr bool operator<(const Entity &other) const
	{
		return raw() < other.raw();
	}
};

inline constexpr Entity INVALID_ENTITY{};

}

namespace std {

template <>
struct hash<verya::Entity>
{
	size_t operator()(const verya::Entity &e) const noexcept
	{
		return static_cast<size_t>(e.raw());
	}
};

}

#endif
