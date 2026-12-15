#ifndef CLASS_VERYA_ASSET_REGISTRY
#define CLASS_VERYA_ASSET_REGISTRY

#include <verya/assets/AssetDatabase.h>
#include <verya/assets/VFS.h>
#include <verya/core/Types.h>
#include <any>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace verya {

struct AssetLoadContext
{
	const VFS &vfs;
	const AssetDatabase &database;
	const std::string &virtualPath;
	const AssetMeta *meta = nullptr;
};

using AssetImporterFn = std::function<std::any(const std::vector<uint8> &bytes, const AssetLoadContext &ctx)>;

/// Extensible asset type/importer registry: register new importers without altering core loading logic
class AssetRegistry
{
  public:
	void registerImporter(const std::string &extension, AssetImporterFn importer);
	bool hasImporter(const std::string &extension) const;

	/// Loads (or returns cached) asset of type T via VFS + registered importer
	template <typename T>
	std::shared_ptr<T> load(const AssetRef &ref, const VFS &vfs, const AssetDatabase &db)
	{
		const std::string vpath = db.resolvePath(ref);
		if (vpath.empty())
			return nullptr;

		auto cacheIt = cache_.find(vpath);
		if (cacheIt != cache_.end())
		{
			if (auto *ptr = std::any_cast<std::shared_ptr<T>>(&cacheIt->second))
				return *ptr;
		}

		const std::string ext = extractExtension(vpath);
		auto impIt = importers_.find(ext);
		if (impIt == importers_.end())
			return nullptr;

		std::vector<uint8> bytes;
		if (!vfs.readBytes(vpath, bytes))
			return nullptr;

		AssetLoadContext ctx{ vfs, db, vpath, nullptr };
		std::any loaded = impIt->second(bytes, ctx);
		if (!loaded.has_value())
			return nullptr;

		cache_[vpath] = loaded;
		if (auto *ptr = std::any_cast<std::shared_ptr<T>>(&loaded))
			return *ptr;
		return nullptr;
	}

	void invalidate(const std::string &virtualPath);
	void clearCache();

  private:
	static std::string extractExtension(const std::string &path);

	std::unordered_map<std::string, AssetImporterFn> importers_;
	std::unordered_map<std::string, std::any> cache_;
};

}

#endif
