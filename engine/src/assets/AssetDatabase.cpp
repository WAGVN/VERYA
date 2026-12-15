#include <verya/assets/AssetDatabase.h>
#include <verya/core/Log.h>
#include <filesystem>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

size_t AssetDatabase::scanDirectory(const std::string &projectRootDir)
{
	clear();
	std::error_code ec;
	if (!std::filesystem::exists(projectRootDir, ec))
		return 0;

	const std::filesystem::path root(projectRootDir);
	for (const auto &entry : std::filesystem::recursive_directory_iterator(root, ec))
	{
		if (!entry.is_regular_file(ec))
			continue;
		const std::string fullPath = entry.path().string();
		if (entry.path().extension() == ".meta")
			continue;

		const std::string vpath = VFS::normalizePath(std::filesystem::relative(entry.path(), root, ec).generic_string());
		const AssetMeta meta = AssetMeta::ensureForAsset(fullPath);

		AssetRecord rec;
		rec.uuid = meta.uuid;
		rec.virtualPath = vpath;
		rec.type = meta.type;
		rec.importSettings = meta.importSettings;

		byUuid_[rec.uuid] = rec;
		pathToUuid_[rec.virtualPath] = rec.uuid;
	}
	return byUuid_.size();
}

size_t AssetDatabase::indexFromVFS(const VFS &vfs)
{
	clear();
	const std::vector<std::string> files = vfs.listFiles();
	for (const std::string &vpath : files)
	{
		if (vpath.size() >= 5 && vpath.compare(vpath.size() - 5, 5, ".meta") == 0)
			continue;

		AssetMeta meta;
		std::string metaJson;
		if (vfs.readString(vpath + ".meta", metaJson) && meta.fromJsonString(metaJson))
		{
		}
		else
		{
			meta.uuid = UUID::fromSeed(vpath);
			meta.type = AssetMeta::inferTypeFromExtension(vpath);
		}

		AssetRecord rec;
		rec.uuid = meta.uuid;
		rec.virtualPath = vpath;
		rec.type = meta.type;
		rec.importSettings = meta.importSettings;

		byUuid_[rec.uuid] = rec;
		pathToUuid_[rec.virtualPath] = rec.uuid;
	}
	return byUuid_.size();
}

std::string AssetDatabase::resolvePath(const AssetRef &ref) const
{
	if (ref.uuid.isValid())
	{
		auto it = byUuid_.find(ref.uuid);
		if (it != byUuid_.end())
			return it->second.virtualPath;
	}
	if (!ref.pathHint.empty())
	{
		const std::string norm = VFS::normalizePath(ref.pathHint);
		if (pathToUuid_.find(norm) != pathToUuid_.end())
			return norm;
		return norm;
	}
	return "";
}

UUID AssetDatabase::findUuidByPath(const std::string &virtualPath) const
{
	auto it = pathToUuid_.find(VFS::normalizePath(virtualPath));
	return (it != pathToUuid_.end()) ? it->second : UUID::null();
}

const AssetRecord *AssetDatabase::findByUuid(const UUID &uuid) const
{
	auto it = byUuid_.find(uuid);
	return (it != byUuid_.end()) ? &it->second : nullptr;
}

const AssetRecord *AssetDatabase::findByPath(const std::string &virtualPath) const
{
	auto it = pathToUuid_.find(VFS::normalizePath(virtualPath));
	if (it == pathToUuid_.end())
		return nullptr;
	return findByUuid(it->second);
}

std::vector<AssetRecord> AssetDatabase::allRecords() const
{
	std::vector<AssetRecord> list;
	list.reserve(byUuid_.size());
	for (const auto &kv : byUuid_)
		list.push_back(kv.second);
	return list;
}

void AssetDatabase::clear()
{
	byUuid_.clear();
	pathToUuid_.clear();
}

}
