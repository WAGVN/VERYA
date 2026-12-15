#ifndef CLASS_VERYA_TYPES
#define CLASS_VERYA_TYPES

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace verya {

using uint8 = std::uint8_t;
using uint16 = std::uint16_t;
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;

using int8 = std::int8_t;
using int16 = std::int16_t;
using int32 = std::int32_t;
using int64 = std::int64_t;

/// Engine format versions for deterministic text serialization
inline constexpr uint32 SCENE_FORMAT_VERSION = 1;
inline constexpr uint32 PREFAB_FORMAT_VERSION = 1;
inline constexpr uint32 PROJECT_FORMAT_VERSION = 1;
inline constexpr uint32 META_FORMAT_VERSION = 1;
inline constexpr uint32 PAK_FORMAT_VERSION = 1;

}

#endif
