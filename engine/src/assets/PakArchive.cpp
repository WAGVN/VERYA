#include <verya/assets/PakArchive.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace verya {

namespace {

template <typename T>
void writePod(std::ofstream &out, const T &val)
{
	out.write(reinterpret_cast<const char *>(&val), sizeof(T));
}

template <typename T>
bool readPod(std::ifstream &in, T &val)
{
	return static_cast<bool>(in.read(reinterpret_cast<char *>(&val), sizeof(T)));
}

}

///////////////////////////////////////////////////////////
// PakArchive PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool PakArchive::writeArchive(const std::string &pakPath, const std::vector<PakBuildInput> &entries)
{
	std::error_code ec;
	const std::filesystem::path nativePak = Paths::fromUtf8(pakPath);
	const std::filesystem::path parent = nativePak.parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, ec);

	std::ofstream out(nativePak, std::ios::out | std::ios::binary);
	if (!out.is_open())
	{
		VERYA_LOG_ERROR("PakArchive", "Failed to create archive: ", pakPath);
		return false;
	}

	const uint32 version = PAK_FORMAT_VERSION;
	const uint32 count = static_cast<uint32>(entries.size());
	uint64 tocOffset = 0;
	const uint32 flags = 0;

	out.write(MAGIC, 4);
	writePod(out, version);
	writePod(out, count);
	const std::streampos tocOffsetPos = out.tellp();
	writePod(out, tocOffset);
	writePod(out, flags);

	std::vector<PakEntryInfo> toc;
	toc.reserve(entries.size());

	for (const PakBuildInput &inEntry : entries)
	{
		PakEntryInfo info;
		info.uuid = inEntry.uuid;
		info.virtualPath = VFS::normalizePath(inEntry.virtualPath);
		info.rawSize = inEntry.bytes.size();
		info.crc32 = static_cast<uint32>(mz_crc32(MZ_CRC32_INIT, inEntry.bytes.data(), inEntry.bytes.size()));
		info.dataOffset = static_cast<uint64>(out.tellp());

		bool wroteCompressed = false;
		if (inEntry.compress && !inEntry.bytes.empty())
		{
			mz_ulong compBound = mz_compressBound(static_cast<mz_ulong>(inEntry.bytes.size()));
			std::vector<uint8> comp(compBound);
			if (mz_compress2(comp.data(), &compBound, inEntry.bytes.data(), static_cast<mz_ulong>(inEntry.bytes.size()), MZ_DEFAULT_COMPRESSION) == MZ_OK &&
			    compBound < inEntry.bytes.size())
			{
				info.compressed = true;
				info.compressedSize = compBound;
				out.write(reinterpret_cast<const char *>(comp.data()), static_cast<std::streamsize>(compBound));
				wroteCompressed = true;
			}
		}

		if (!wroteCompressed)
		{
			info.compressed = false;
			info.compressedSize = inEntry.bytes.size();
			if (!inEntry.bytes.empty())
				out.write(reinterpret_cast<const char *>(inEntry.bytes.data()), static_cast<std::streamsize>(inEntry.bytes.size()));
		}

		toc.push_back(std::move(info));
	}

	tocOffset = static_cast<uint64>(out.tellp());
	for (const PakEntryInfo &e : toc)
	{
		out.write(reinterpret_cast<const char *>(e.uuid.bytes().data()), 16);
		const uint32 pathLen = static_cast<uint32>(e.virtualPath.size());
		writePod(out, pathLen);
		out.write(e.virtualPath.data(), pathLen);
		writePod(out, e.dataOffset);
		writePod(out, e.rawSize);
		writePod(out, e.compressedSize);
		writePod(out, e.crc32);
		const uint8 compFlag = e.compressed ? 1 : 0;
		writePod(out, compFlag);
	}

	out.seekp(tocOffsetPos);
	writePod(out, tocOffset);
	return out.good();
}

bool PakArchive::open(const std::string &pakPath)
{
	close();
	std::ifstream in(Paths::fromUtf8(pakPath), std::ios::in | std::ios::binary | std::ios::ate);
	if (!in.is_open())
		return false;

	const std::streamoff endOff = in.tellg();
	if (endOff < 24)
	{
		VERYA_LOG_ERROR("PakArchive", "Corrupt or truncated VPAK header: ", pakPath);
		return false;
	}
	const uint64 fileSize = static_cast<uint64>(endOff);
	in.seekg(0, std::ios::beg);

	char magic[4] = {};
	if (!in.read(magic, 4) || std::memcmp(magic, MAGIC, 4) != 0)
	{
		VERYA_LOG_ERROR("PakArchive", "Invalid VPAK magic header: ", pakPath);
		return false;
	}

	uint32 version = 0, count = 0, flags = 0;
	uint64 tocOffset = 0;
	if (!readPod(in, version) || !readPod(in, count) || !readPod(in, tocOffset) || !readPod(in, flags))
		return false;

	if (version == 0 || version > PAK_FORMAT_VERSION)
		return false;

	constexpr uint32 MAX_ARCHIVE_ENTRIES = 1000000U;
	constexpr uint32 MAX_PATH_BYTES = 4096U;
	constexpr uint64 MAX_ENTRY_RAW_BYTES = 512ULL * 1024ULL * 1024ULL;
	if (count > MAX_ARCHIVE_ENTRIES || tocOffset < 24 || tocOffset > fileSize)
	{
		VERYA_LOG_ERROR("PakArchive", "Corrupt VPAK TOC header bounds: ", pakPath);
		return false;
	}
	// Minimum serialized TOC entry size is 16 (UUID) + 4 (pathLen) + 29 (offsets/crc/flag) = 49 bytes
	if (static_cast<uint64>(count) * 49ULL > (fileSize - tocOffset))
	{
		VERYA_LOG_ERROR("PakArchive", "Truncated VPAK TOC table: ", pakPath);
		return false;
	}

	in.seekg(static_cast<std::streamoff>(tocOffset), std::ios::beg);
	if (!in.good())
		return false;

	for (uint32 i = 0; i < count; ++i)
	{
		std::array<uint8, 16> uuidBytes{};
		if (!in.read(reinterpret_cast<char *>(uuidBytes.data()), 16))
			return false;

		uint32 pathLen = 0;
		if (!readPod(in, pathLen) || pathLen == 0 || pathLen > MAX_PATH_BYTES)
		{
			close();
			return false;
		}

		std::string vpath(pathLen, '\0');
		if (!in.read(vpath.data(), pathLen))
		{
			close();
			return false;
		}
		if (vpath.find('\0') != std::string::npos || vpath.find(':') != std::string::npos)
		{
			close();
			return false;
		}

		PakEntryInfo info;
		info.uuid = UUID(uuidBytes);
		info.virtualPath = VFS::normalizePath(vpath);
		if (info.virtualPath.empty() || info.virtualPath == ".." || info.virtualPath.rfind("../", 0) == 0 || info.virtualPath.find("/../") != std::string::npos || info.virtualPath.ends_with("/.."))
		{
			close();
			return false;
		}
		uint8 compFlag = 0;
		if (!readPod(in, info.dataOffset) || !readPod(in, info.rawSize) || !readPod(in, info.compressedSize) ||
		    !readPod(in, info.crc32) || !readPod(in, compFlag))
		{
			close();
			return false;
		}
		if (info.dataOffset > fileSize || info.compressedSize > fileSize - info.dataOffset || info.rawSize > MAX_ENTRY_RAW_BYTES)
		{
			VERYA_LOG_ERROR("PakArchive", "Corrupt VPAK entry bounds for: ", info.virtualPath);
			close();
			return false;
		}
		info.compressed = (compFlag != 0);
		entries_[info.virtualPath] = std::move(info);
	}

	pakPath_ = pakPath;
	return true;
}

void PakArchive::close()
{
	pakPath_.clear();
	entries_.clear();
}

bool PakArchive::contains(const std::string &virtualPath) const
{
	return entries_.find(VFS::normalizePath(virtualPath)) != entries_.end();
}

bool PakArchive::readEntry(const std::string &virtualPath, std::vector<uint8> &outBytes) const
{
	auto it = entries_.find(VFS::normalizePath(virtualPath));
	if (it == entries_.end() || pakPath_.empty())
		return false;

	const PakEntryInfo &info = it->second;
	std::ifstream in(Paths::fromUtf8(pakPath_), std::ios::in | std::ios::binary);
	if (!in.is_open())
		return false;

	in.seekg(static_cast<std::streamoff>(info.dataOffset));
	std::vector<uint8> payload(static_cast<size_t>(info.compressedSize));
	if (info.compressedSize > 0 && !in.read(reinterpret_cast<char *>(payload.data()), static_cast<std::streamsize>(info.compressedSize)))
		return false;

	if (info.compressed)
	{
		outBytes.resize(static_cast<size_t>(info.rawSize));
		mz_ulong dstLen = static_cast<mz_ulong>(info.rawSize);
		if (mz_uncompress(outBytes.data(), &dstLen, payload.data(), static_cast<mz_ulong>(payload.size())) != MZ_OK)
			return false;
		outBytes.resize(dstLen);
	}
	else
	{
		outBytes = std::move(payload);
	}

	const uint32 actualCrc = static_cast<uint32>(mz_crc32(MZ_CRC32_INIT, outBytes.data(), outBytes.size()));
	if (actualCrc != info.crc32)
	{
		VERYA_LOG_ERROR("PakArchive", "CRC mismatch reading entry: ", virtualPath);
		return false;
	}
	return true;
}

std::vector<std::string> PakArchive::listPaths(const std::string &prefix) const
{
	std::vector<std::string> out;
	const std::string norm = VFS::normalizePath(prefix);
	for (const auto &kv : entries_)
	{
		if (norm.empty() || kv.first.rfind(norm, 0) == 0)
			out.push_back(kv.first);
	}
	std::sort(out.begin(), out.end());
	return out;
}

///////////////////////////////////////////////////////////
// ArchiveMount PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool ArchiveMount::open(const std::string &pakPath)
{
	return archive_.open(pakPath);
}

bool ArchiveMount::exists(const std::string &virtualPath) const
{
	return archive_.contains(virtualPath);
}

bool ArchiveMount::readBytes(const std::string &virtualPath, std::vector<uint8> &outBytes) const
{
	return archive_.readEntry(virtualPath, outBytes);
}

std::vector<std::string> ArchiveMount::listFiles(const std::string &prefix) const
{
	return archive_.listPaths(prefix);
}

std::vector<VfsDirEntry> ArchiveMount::listDirectory(const std::string &dirVirtualPath, bool includeMeta) const
{
	std::vector<VfsDirEntry> result;
	const std::string normDir = VFS::normalizePath(dirVirtualPath);
	if (!VFS::isSafeRelativePath(normDir, true))
		return result;

	const std::string prefix = normDir.empty() ? std::string() : (normDir + "/");
	std::unordered_map<std::string, VfsDirEntry> byName;

	for (const auto &kv : archive_.entries())
	{
		const std::string &vpath = kv.first;
		if (!prefix.empty() && vpath.rfind(prefix, 0) != 0)
			continue;

		const std::string rem = prefix.empty() ? vpath : vpath.substr(prefix.size());
		if (rem.empty())
			continue;

		const size_t slash = rem.find('/');
		if (slash == std::string::npos)
		{
			if (!includeMeta && rem.size() > 5 && rem.compare(rem.size() - 5, 5, ".meta") == 0)
				continue;
			VfsDirEntry entry;
			entry.name = rem;
			entry.virtualPath = vpath;
			entry.isDirectory = false;
			entry.fileSize = kv.second.rawSize;
			byName[entry.name] = std::move(entry);
		}
		else
		{
			const std::string dirName = rem.substr(0, slash);
			if (byName.find(dirName) == byName.end())
			{
				VfsDirEntry entry;
				entry.name = dirName;
				entry.virtualPath = prefix.empty() ? dirName : (prefix + dirName);
				entry.isDirectory = true;
				entry.fileSize = 0;
				byName[dirName] = std::move(entry);
			}
		}
	}

	result.reserve(byName.size());
	for (auto &kv : byName)
		result.push_back(std::move(kv.second));

	std::sort(result.begin(), result.end(), [](const VfsDirEntry &a, const VfsDirEntry &b) {
		if (a.isDirectory != b.isDirectory)
			return a.isDirectory > b.isDirectory;
		return a.name < b.name;
	});
	return result;
}

}
