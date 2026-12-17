#ifndef CLASS_VERYA_ASSET_META
#define CLASS_VERYA_ASSET_META

#include <verya/core/Types.h>
#include <verya/core/UUID.h>
#include <nlohmann/json.hpp>
#include <string>

namespace verya {

enum class AssetType : uint8
{
	UNKNOWN = 0,
	TEXTURE,
	AUDIO,
	SCRIPT,
	SCENE,
	PREFAB,
	TILEMAP,
	FONT,
	ATLAS,
	VIDEO
};

/// .meta JSON sidecar storing stable UUID, asset type, and import settings
struct AssetMeta
{
	UUID uuid;
	AssetType type = AssetType::UNKNOWN;
	nlohmann::json importSettings = nlohmann::json::object();

	static AssetType inferTypeFromExtension(const std::string &path);
	static std::string typeToString(AssetType type);
	static AssetType typeFromString(const std::string &str);

	std::string toJsonString() const;
	bool fromJsonString(const std::string &jsonText);

	static bool loadForAsset(const std::string &assetFilePath, AssetMeta &outMeta);
	static bool saveForAsset(const std::string &assetFilePath, const AssetMeta &meta);
	static AssetMeta ensureForAsset(const std::string &assetFilePath);
};

}

#endif
