#include <verya/core/UUID.h>
#include <cstdio>
#include <random>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

UUID::UUID()
{
	bytes_.fill(0);
}

UUID::UUID(const std::array<uint8, 16> &bytes)
    : bytes_(bytes)
{
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

UUID UUID::generate()
{
	static thread_local std::random_device rd;
	static thread_local std::mt19937_64 rng((static_cast<uint64>(rd()) << 32) ^ rd());

	std::array<uint8, 16> b{};
	const uint64 hi = rng();
	const uint64 lo = rng();
	for (int i = 0; i < 8; ++i)
	{
		b[i] = static_cast<uint8>((hi >> (56 - i * 8)) & 0xFF);
		b[i + 8] = static_cast<uint8>((lo >> (56 - i * 8)) & 0xFF);
	}

	// RFC 4122 UUIDv4 version and variant bits
	b[6] = static_cast<uint8>((b[6] & 0x0F) | 0x40);
	b[8] = static_cast<uint8>((b[8] & 0x3F) | 0x80);
	return UUID(b);
}

UUID UUID::fromSeed(const std::string &seed)
{
	// FNV-1a 128-bit style dual 64-bit hash for deterministic UUIDs
	uint64 h1 = 14695981039346656037ULL;
	uint64 h2 = 1099511628211ULL ^ 0x9e3779b97f4a7c15ULL;
	for (unsigned char c : seed)
	{
		h1 ^= c;
		h1 *= 1099511628211ULL;
		h2 ^= static_cast<uint64>(c) + 0x517cc1b727220a95ULL;
		h2 *= 1099511628211ULL;
	}

	std::array<uint8, 16> b{};
	for (int i = 0; i < 8; ++i)
	{
		b[i] = static_cast<uint8>((h1 >> (56 - i * 8)) & 0xFF);
		b[i + 8] = static_cast<uint8>((h2 >> (56 - i * 8)) & 0xFF);
	}
	b[6] = static_cast<uint8>((b[6] & 0x0F) | 0x40);
	b[8] = static_cast<uint8>((b[8] & 0x3F) | 0x80);
	return UUID(b);
}

UUID UUID::fromString(const std::string &str)
{
	if (str.size() != 36)
		return null();

	if (str[8] != '-' || str[13] != '-' || str[18] != '-' || str[23] != '-')
		return null();

	auto hexVal = [](char c) -> int {
		if (c >= '0' && c <= '9')
			return c - '0';
		if (c >= 'a' && c <= 'f')
			return 10 + (c - 'a');
		if (c >= 'A' && c <= 'F')
			return 10 + (c - 'A');
		return -1;
	};

	std::array<uint8, 16> b{};
	size_t byteIdx = 0;
	for (size_t i = 0; i < str.size();)
	{
		if (str[i] == '-')
		{
			++i;
			continue;
		}
		if (i + 1 >= str.size() || byteIdx >= 16)
			return null();

		const int hi = hexVal(str[i]);
		const int lo = hexVal(str[i + 1]);
		if (hi < 0 || lo < 0)
			return null();

		b[byteIdx++] = static_cast<uint8>((hi << 4) | lo);
		i += 2;
	}
	return UUID(b);
}

UUID UUID::null()
{
	return UUID();
}

bool UUID::isValid() const
{
	for (uint8 byte : bytes_)
	{
		if (byte != 0)
			return true;
	}
	return false;
}

std::string UUID::toString() const
{
	char buf[37] = {};
	std::snprintf(buf, sizeof(buf),
	              "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
	              bytes_[0], bytes_[1], bytes_[2], bytes_[3],
	              bytes_[4], bytes_[5], bytes_[6], bytes_[7],
	              bytes_[8], bytes_[9], bytes_[10], bytes_[11],
	              bytes_[12], bytes_[13], bytes_[14], bytes_[15]);
	return std::string(buf);
}

}
