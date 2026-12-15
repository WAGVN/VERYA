#include <verya/assets/AssetRegistry.h>
#include <algorithm>
#include <cctype>
#include <filesystem>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void AssetRegistry::registerImporter(const std::string &extension, AssetImporterFn importer)
{
	std::string ext = extension;
	if (!ext.empty() && ext[0] != '.')
		ext.insert(ext.begin(), '.');
	std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	importers_[ext] = std::move(importer);
}

bool AssetRegistry::hasImporter(const std::string &extension) const
{
	std::string ext = extension;
	if (!ext.empty() && ext[0] != '.')
		ext.insert(ext.begin(), '.');
	std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return importers_.find(ext) != importers_.end();
}

void AssetRegistry::invalidate(const std::string &virtualPath)
{
	cache_.erase(VFS::normalizePath(virtualPath));
}

void AssetRegistry::clearCache()
{
	cache_.clear();
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

std::string AssetRegistry::extractExtension(const std::string &path)
{
	std::string ext = std::filesystem::path(path).extension().string();
	std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return ext;
}

}
