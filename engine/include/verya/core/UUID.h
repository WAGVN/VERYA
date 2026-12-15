#ifndef CLASS_VERYA_UUID
#define CLASS_VERYA_UUID

#include "Types.h"
#include <array>
#include <string>

namespace verya {

/// 128-bit Universally Unique Identifier with canonical 8-4-4-4-12 hex representation
class UUID
{
  public:
	UUID();
	explicit UUID(const std::array<uint8, 16> &bytes);

	/// Generates a random UUIDv4
	static UUID generate();
	/// Deterministically derives a UUID from an arbitrary string seed
	static UUID fromSeed(const std::string &seed);
	/// Parses a canonical UUID string; returns invalid zero UUID on failure
	static UUID fromString(const std::string &str);
	/// Returns the zero (null) UUID
	static UUID null();

	bool isValid() const;
	std::string toString() const;
	const std::array<uint8, 16> &bytes() const { return bytes_; }

	bool operator==(const UUID &other) const { return bytes_ == other.bytes_; }
	bool operator!=(const UUID &other) const { return bytes_ != other.bytes_; }
	bool operator<(const UUID &other) const { return bytes_ < other.bytes_; }

  private:
	std::array<uint8, 16> bytes_;
};

}

namespace std {

template <>
struct hash<verya::UUID>
{
	size_t operator()(const verya::UUID &uuid) const noexcept
	{
		const auto &b = uuid.bytes();
		verya::uint64 h1 = 0;
		verya::uint64 h2 = 0;
		for (size_t i = 0; i < 8; ++i)
		{
			h1 = (h1 << 8) | b[i];
			h2 = (h2 << 8) | b[i + 8];
		}
		return static_cast<size_t>(h1 ^ (h2 * 0x9e3779b97f4a7c15ULL));
	}
};

}

#endif
