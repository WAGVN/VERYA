#include <verya/assets/AssetMeta.h>
#include <verya/core/Log.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

AssetType AssetMeta::inferTypeFromExtension(const std::string &path)
{
	std::string ext = std::filesystem::path(path).extension().string();
	std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

	if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga")
		return AssetType::TEXTURE;
	if (ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac")
		return AssetType::AUDIO;
	if (ext == ".lua")
		return AssetType::SCRIPT;
	if (ext == ".vscene")
		return AssetType::SCENE;
	if (ext == ".vprefab")
		return AssetType::PREFAB;
	if (ext == ".tmx" || ext == ".tmj")
		return AssetType::TILEMAP;
	if (ext == ".ttf" || ext == ".ttc" || ext == ".otf" || ext == ".fnt")
		return AssetType::FONT;
	if (ext == ".atlas" || ext == ".json")
		return AssetType::ATLAS;
	if (ext == ".mp4" || ext == ".webm" || ext == ".mkv" || ext == ".avi" || ext == ".mov" || ext == ".ogv")
		return AssetType::VIDEO;
	return AssetType::UNKNOWN;
}

std::string AssetMeta::typeToString(AssetType type)
{
	switch (type)
	{
		case AssetType::TEXTURE: return "texture";
		case AssetType::AUDIO: return "audio";
		case AssetType::SCRIPT: return "script";
		case AssetType::SCENE: return "scene";
		case AssetType::PREFAB: return "prefab";
		case AssetType::TILEMAP: return "tilemap";
		case AssetType::FONT: return "font";
		case AssetType::ATLAS: return "atlas";
		case AssetType::VIDEO: return "video";
		case AssetType::UNKNOWN:
		default: return "unknown";
	}
}

AssetType AssetMeta::typeFromString(const std::string &str)
{
	if (str == "texture")
		return AssetType::TEXTURE;
	if (str == "audio")
		return AssetType::AUDIO;
	if (str == "script")
		return AssetType::SCRIPT;
	if (str == "scene")
		return AssetType::SCENE;
	if (str == "prefab")
		return AssetType::PREFAB;
	if (str == "tilemap")
		return AssetType::TILEMAP;
	if (str == "font")
		return AssetType::FONT;
	if (str == "atlas")
		return AssetType::ATLAS;
	if (str == "video")
		return AssetType::VIDEO;
	return AssetType::UNKNOWN;
}

std::string AssetMeta::toJsonString() const
{
	nlohmann::json j;
	j["formatVersion"] = META_FORMAT_VERSION;
	j["uuid"] = uuid.toString();
	j["type"] = typeToString(type);
	j["importSettings"] = importSettings;
	return j.dump(2) + "\n";
}

bool AssetMeta::fromJsonString(const std::string &jsonText)
{
	try
	{
		const nlohmann::json j = nlohmann::json::parse(jsonText);
		const uint32 ver = j.value("formatVersion", 0u);
		if (ver == 0 || ver > META_FORMAT_VERSION)
			return false;
		uuid = UUID::fromString(j.value("uuid", ""));
		if (!uuid.isValid())
			return false;
		type = typeFromString(j.value("type", "unknown"));
		if (j.contains("importSettings") && j["importSettings"].is_object())
			importSettings = j["importSettings"];
		return true;
	}
	catch (...)
	{
		return false;
	}
}

bool AssetMeta::loadForAsset(const std::string &assetFilePath, AssetMeta &outMeta)
{
	const std::string metaPath = assetFilePath + ".meta";
	std::ifstream in(metaPath, std::ios::in | std::ios::binary);
	if (!in.is_open())
		return false;
	std::ostringstream oss;
	oss << in.rdbuf();
	return outMeta.fromJsonString(oss.str());
}

bool AssetMeta::saveForAsset(const std::string &assetFilePath, const AssetMeta &meta)
{
	const std::string metaPath = assetFilePath + ".meta";
	std::ofstream out(metaPath, std::ios::out | std::ios::binary);
	if (!out.is_open())
		return false;
	const std::string txt = meta.toJsonString();
	out.write(txt.data(), static_cast<std::streamsize>(txt.size()));
	return out.good();
}

AssetMeta AssetMeta::ensureForAsset(const std::string &assetFilePath)
{
	AssetMeta meta;
	if (loadForAsset(assetFilePath, meta))
		return meta;

	meta.uuid = UUID::generate();
	meta.type = inferTypeFromExtension(assetFilePath);
	if (meta.type == AssetType::TEXTURE)
		meta.importSettings = {
			{ "filter", "nearest" },
			{ "srgb",   true      }
		};
	saveForAsset(assetFilePath, meta);
	return meta;
}

}
