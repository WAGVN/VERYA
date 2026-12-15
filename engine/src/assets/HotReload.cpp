#include <verya/assets/HotReload.h>
#include <verya/core/Log.h>
#include <filesystem>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void HotReloadManager::initialize(const std::string &projectRootDir)
{
	projectRoot_ = projectRootDir;
	watcher_.setRootDir(projectRootDir);
	reloadCount_ = 0;
}

void HotReloadManager::poll(AssetDatabase &db, AssetRegistry *registry, const HotReloadCallback &onReload)
{
	const auto changes = watcher_.poll();
	if (changes.empty())
		return;

	bool rescanned = false;
	for (const FileChangeEvent &ev : changes)
	{
		if (ev.path.size() >= 5 && ev.path.compare(ev.path.size() - 5, 5, ".meta") == 0)
			continue;

		if (!rescanned && (ev.type == FileChangeType::CREATED || ev.type == FileChangeType::DELETED))
		{
			db.scanDirectory(projectRoot_);
			rescanned = true;
		}

		const std::string vpath = VFS::normalizePath(ev.path);
		if (registry)
			registry->invalidate(vpath);

		const AssetType type = AssetMeta::inferTypeFromExtension(vpath);
		if (ev.type != FileChangeType::DELETED)
		{
			++reloadCount_;
			VERYA_LOG_INFO("HotReload", "Reloaded asset: ", vpath);
			if (onReload)
				onReload(vpath, type);
		}
	}
}

}
