#ifndef CLASS_VERYA_HOT_RELOAD
#define CLASS_VERYA_HOT_RELOAD

#include <verya/assets/AssetDatabase.h>
#include <verya/assets/AssetRegistry.h>
#include <verya/platform/FileWatcher.h>
#include <functional>
#include <string>

namespace verya {

using HotReloadCallback = std::function<void(const std::string &virtualPath, AssetType type)>;

/// Coordinates FileWatcher events with AssetDatabase, AssetRegistry, Lua scripts, textures, and scenes for live reload
class HotReloadManager
{
  public:
	void initialize(const std::string &projectRootDir);
	void poll(AssetDatabase &db, AssetRegistry *registry = nullptr, const HotReloadCallback &onReload = nullptr);
	uint64 reloadCount() const { return reloadCount_; }

  private:
	FileWatcher watcher_;
	std::string projectRoot_;
	uint64 reloadCount_ = 0;
};

}

#endif
