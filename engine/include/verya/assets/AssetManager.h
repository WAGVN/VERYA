#ifndef CLASS_VERYA_ASSET_MANAGER
#define CLASS_VERYA_ASSET_MANAGER

#include <verya/assets/AssetDatabase.h>
#include <verya/assets/VFS.h>
#include <verya/core/Types.h>
#include <verya/core/UUID.h>
#include <verya/ecs/Components.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/rhi/Texture2D.h>
#include <nvrhi/nvrhi.h>
#include <memory>
#include <string>
#include <unordered_map>

namespace verya {

/// Centralized asset cache and resolver shared by Runtime and Editor (honors .meta importSettings)
class AssetManager
{
  public:
	AssetManager() = default;
	~AssetManager();

	AssetManager(const AssetManager &) = delete;
	AssetManager &operator=(const AssetManager &) = delete;

	bool initialize(nvrhi::IDevice *device, VFS *vfs, AssetDatabase *assetDb);
	void shutdown();

	Texture2D *getTextureByPath(const std::string &virtualPath);
	Texture2D *getTexture(const AssetRef &ref);
	ResolvedSpriteTextures resolveSpriteTextures(const AssetRef &albedoRef, const AssetRef &normalRef);

	void invalidateTexture(const std::string &virtualPath);
	void clear();

	size_t cachedTextureCount() const { return textureCache_.size(); }

  private:
	nvrhi::IDevice *device_ = nullptr;
	VFS *vfs_ = nullptr;
	AssetDatabase *assetDb_ = nullptr;
	nvrhi::CommandListHandle uploadCmd_;

	std::unordered_map<std::string, std::unique_ptr<Texture2D>> textureCache_;
	std::unordered_map<UUID, Texture2D *> uuidTexCache_;
	std::unordered_map<std::string, Texture2D *> hintTexCache_;
};

}

#endif
