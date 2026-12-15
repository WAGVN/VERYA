#include <verya/assets/AssetManager.h>
#include <verya/core/Log.h>
#include <algorithm>
#include <cctype>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

AssetManager::~AssetManager()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool AssetManager::initialize(nvrhi::IDevice *device, VFS *vfs, AssetDatabase *assetDb)
{
	shutdown();
	device_ = device;
	vfs_ = vfs;
	assetDb_ = assetDb;
	if (!device_)
		return false;
	uploadCmd_ = device_->createCommandList();
	return uploadCmd_ != nullptr;
}

void AssetManager::shutdown()
{
	clear();
	uploadCmd_ = nullptr;
	device_ = nullptr;
	vfs_ = nullptr;
	assetDb_ = nullptr;
}

Texture2D *AssetManager::getTextureByPath(const std::string &virtualPath)
{
	if (virtualPath.empty() || !device_ || !vfs_)
		return nullptr;
	if (!uploadCmd_)
		uploadCmd_ = device_->createCommandList();
	if (!uploadCmd_)
		return nullptr;

	const std::string norm = VFS::normalizePath(virtualPath);
	auto it = textureCache_.find(norm);
	if (it != textureCache_.end())
		return it->second.get();

	std::vector<uint8> bytes;
	if (!vfs_->readBytes(norm, bytes))
	{
		textureCache_[norm] = nullptr;
		return nullptr;
	}

	TextureFilter filter = TextureFilter::NEAREST;
	if (assetDb_)
	{
		if (const AssetRecord *rec = assetDb_->findByPath(norm))
		{
			std::string fstr = rec->importSettings.value("filter", "nearest");
			std::transform(fstr.begin(), fstr.end(), fstr.begin(), [](unsigned char c) {
				return static_cast<char>(std::tolower(c));
			});
			if (fstr == "linear")
				filter = TextureFilter::LINEAR;
		}
	}

	auto tex = std::make_unique<Texture2D>();
	if (!tex->loadFromMemory(device_, uploadCmd_.Get(), bytes.data(), bytes.size(), filter, norm))
	{
		VERYA_LOG_WARN("AssetManager", "Failed to decode texture: ", norm);
		textureCache_[norm] = nullptr;
		return nullptr;
	}

	auto *raw = tex.get();
	textureCache_[norm] = std::move(tex);
	return raw;
}

Texture2D *AssetManager::getTexture(const AssetRef &ref)
{
	if (!assetDb_)
	{
		if (!ref.pathHint.empty())
			return getTextureByPath(ref.pathHint);
		return nullptr;
	}

	if (ref.uuid.isValid())
	{
		auto uit = uuidTexCache_.find(ref.uuid);
		if (uit != uuidTexCache_.end())
			return uit->second;
		const std::string resolved = assetDb_->resolvePath(ref);
		Texture2D *tex = getTextureByPath(resolved);
		uuidTexCache_[ref.uuid] = tex;
		return tex;
	}

	if (!ref.pathHint.empty())
	{
		auto hit = hintTexCache_.find(ref.pathHint);
		if (hit != hintTexCache_.end())
			return hit->second;
		const std::string resolved = assetDb_->resolvePath(ref);
		Texture2D *tex = getTextureByPath(resolved);
		hintTexCache_[ref.pathHint] = tex;
		return tex;
	}

	return nullptr;
}

ResolvedSpriteTextures AssetManager::resolveSpriteTextures(const AssetRef &albedoRef, const AssetRef &normalRef)
{
	ResolvedSpriteTextures out;
	if (Texture2D *a = getTexture(albedoRef))
	{
		out.albedo = a->handle();
		out.sampler = a->sampler();
		out.pixelSize = Vec2(static_cast<float>(a->width()), static_cast<float>(a->height()));
	}
	if (Texture2D *n = getTexture(normalRef))
		out.normal = n->handle();
	return out;
}

void AssetManager::invalidateTexture(const std::string &virtualPath)
{
	const std::string norm = VFS::normalizePath(virtualPath);
	textureCache_.erase(norm);
	hintTexCache_.erase(virtualPath);
	hintTexCache_.erase(norm);
	if (assetDb_)
	{
		const UUID u = assetDb_->findUuidByPath(norm);
		if (u.isValid())
			uuidTexCache_.erase(u);
	}
}

void AssetManager::clear()
{
	uuidTexCache_.clear();
	hintTexCache_.clear();
	textureCache_.clear();
}

}
