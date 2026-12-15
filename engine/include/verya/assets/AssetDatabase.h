#ifndef CLASS_VERYA_ASSET_DATABASE
#define CLASS_VERYA_ASSET_DATABASE

#include <verya/assets/AssetMeta.h>
#include <verya/assets/VFS.h>
#include <verya/core/UUID.h>
#include <verya/ecs/Components.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

struct AssetRecord
{
	UUID uuid;
	std::string virtualPath;
	AssetType type = AssetType::UNKNOWN;
	nlohmann::json importSettings = nlohmann::json::object();
};

/// Maintains UUID <-> virtualPath mappings across directories or .vpak manifests so renaming/moving never breaks references
class AssetDatabase
{
  public:
	/// Scans a project directory on disk, creating missing .meta sidecars and indexing all assets
	size_t scanDirectory(const std::string &projectRootDir);

	/// Indexes all assets and .meta sidecars from an active VFS (supports both DirectoryMount and ArchiveMount)
	size_t indexFromVFS(const VFS &vfs);

	/// Resolves an AssetRef (UUID first, then pathHint fallback) to a virtualPath
	std::string resolvePath(const AssetRef &ref) const;
	UUID findUuidByPath(const std::string &virtualPath) const;
	const AssetRecord *findByUuid(const UUID &uuid) const;
	const AssetRecord *findByPath(const std::string &virtualPath) const;

	std::vector<AssetRecord> allRecords() const;
	size_t count() const { return byUuid_.size(); }
	void clear();

  private:
	std::unordered_map<UUID, AssetRecord> byUuid_;
	std::unordered_map<std::string, UUID> pathToUuid_;
};

}

#endif
