#ifndef CLASS_VERYA_SORT_KEY
#define CLASS_VERYA_SORT_KEY

#include <verya/core/Types.h>
#include <cstring>

namespace verya {

/// 64-bit stable composite sort key: Layer (16b) -> Depth (16b) -> Y-Sort (32b)
/// Higher layer draws later; higher depth draws later; lower world Y draws later (in front for Y-up 2.5D).
struct SortKey
{
	uint64 value = 0;

	constexpr SortKey() = default;
	constexpr explicit SortKey(uint64 raw)
	    : value(raw)
	{
	}

	/// Encodes (layer, depth, worldY) into a monotonic uint64 key
	static SortKey make(int16 layer, int16 depth, float worldY)
	{
		// Bias signed 16-bit integers to unsigned [0, 65535]
		const uint64 uLayer = static_cast<uint16>(static_cast<int32>(layer) + 32768);
		const uint64 uDepth = static_cast<uint16>(static_cast<int32>(depth) + 32768);

		// Negate worldY so smaller Y (closer to camera bottom in Y-up) gets a larger sort key and draws later (on top)
		const float negY = -worldY;
		uint32 bits = 0;
		std::memcpy(&bits, &negY, sizeof(uint32));
		// Order-preserving float->uint32 transform (IEEE 754)
		const uint32 mask = -static_cast<int32>(bits >> 31) | 0x80000000U;
		const uint32 orderedY = bits ^ mask;

		return SortKey((uLayer << 48) | (uDepth << 32) | orderedY);
	}

	constexpr bool operator<(const SortKey &other) const { return value < other.value; }
	constexpr bool operator==(const SortKey &other) const { return value == other.value; }
};

}

#endif
