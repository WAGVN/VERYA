#ifndef CLASS_VERYA_PAK_ARCHIVE
#define CLASS_VERYA_PAK_ARCHIVE

#include <verya/assets/VFS.h>
#include <verya/core/UUID.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

struct PakEntryInfo
{
	UUID uuid;
	std::string virtualPath;
	uint64 dataOffset = 0;
	uint64 rawSize = 0;
	uint64 compressedSize = 0;
	uint32 crc32 = 0;
	bool compressed = false;
};

struct PakBuildInput
{
	UUID uuid;
	std::string virtualPath;
	std::vector<uint8> bytes;
	bool compress = true;
};

/// Binary .vpak archive reader/writer with miniz compression and CRC32 integrity verification
class PakArchive
{
  public:
	static constexpr char MAGIC[4] = { 'V', 'P', 'A', 'K' };

	/// Builds a .vpak archive file from a list of asset entries
	static bool writeArchive(const std::string &pakPath, const std::vector<PakBuildInput> &entries);

	/// Opens an existing .vpak archive and loads its Table of Contents
	bool open(const std::string &pakPath);
	void close();

	bool isOpen() const { return !pakPath_.empty(); }
	bool contains(const std::string &virtualPath) const;
	bool readEntry(const std::string &virtualPath, std::vector<uint8> &outBytes) const;
	std::vector<std::string> listPaths(const std::string &prefix = "") const;
	const std::unordered_map<std::string, PakEntryInfo> &entries() const { return entries_; }

  private:
	std::string pakPath_;
	std::unordered_map<std::string, PakEntryInfo> entries_;
};

/// VFS mount backed by an opened PakArchive (.vpak)
class ArchiveMount final : public IVfsMount
{
  public:
	bool open(const std::string &pakPath);
	bool exists(const std::string &virtualPath) const override;
	bool readBytes(const std::string &virtualPath, std::vector<uint8> &outBytes) const override;
	std::vector<std::string> listFiles(const std::string &prefix = "") const override;
	std::vector<VfsDirEntry> listDirectory(const std::string &dirVirtualPath = "", bool includeMeta = false) const override;

  private:
	PakArchive archive_;
};

}

#endif
