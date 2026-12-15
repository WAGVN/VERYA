#ifndef CLASS_VERYA_RANDOM
#define CLASS_VERYA_RANDOM

#include <verya/core/Types.h>
#include <array>

namespace verya {

/// Deterministic Xoshiro128++ PRNG for reproducible particles and procedural generation
class Random
{
  public:
	explicit Random(uint64 seed = 0x123456789abcdef0ULL)
	{
		reseed(seed);
	}

	void reseed(uint64 seed)
	{
		uint64 z = seed + 0x9e3779b97f4a7c15ULL;
		for (int i = 0; i < 4; ++i)
		{
			z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
			z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
			z = z ^ (z >> 31);
			state_[i] = static_cast<uint32>(z & 0xFFFFFFFFU);
		}
		if ((state_[0] | state_[1] | state_[2] | state_[3]) == 0)
			state_[0] = 1;
	}

	uint32 nextU32()
	{
		const uint32 result = rotl(state_[0] + state_[3], 7) + state_[0];
		const uint32 t = state_[1] << 9;

		state_[2] ^= state_[0];
		state_[3] ^= state_[1];
		state_[1] ^= state_[2];
		state_[0] ^= state_[3];
		state_[2] ^= t;
		state_[3] = rotl(state_[3], 11);
		return result;
	}

	/// Returns uniform float in [0.0, 1.0)
	float nextFloat01()
	{
		return static_cast<float>(nextU32() >> 8) * (1.0f / 16777216.0f);
	}

	/// Returns uniform float in [minVal, maxVal]
	float range(float minVal, float maxVal)
	{
		return minVal + (maxVal - minVal) * nextFloat01();
	}

	/// Returns uniform integer in [minVal, maxVal] inclusive
	int32 rangeInt(int32 minVal, int32 maxVal)
	{
		if (minVal >= maxVal)
			return minVal;
		const uint32 span = static_cast<uint32>(maxVal - minVal + 1);
		return minVal + static_cast<int32>(nextU32() % span);
	}

  private:
	static constexpr uint32 rotl(uint32 x, int k)
	{
		return (x << k) | (x >> (32 - k));
	}

	std::array<uint32, 4> state_{};
};

}

#endif
