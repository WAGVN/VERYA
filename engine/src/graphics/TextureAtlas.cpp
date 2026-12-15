#include <verya/graphics/TextureAtlas.h>
#include <verya/core/Log.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void TextureAtlas::createFromGrid(uint32 textureWidth, uint32 textureHeight, uint32 cellWidth, uint32 cellHeight, const std::string &prefix)
{
	regions_.clear();
	texWidth_ = textureWidth;
	texHeight_ = textureHeight;
	if (textureWidth == 0 || textureHeight == 0 || cellWidth == 0 || cellHeight == 0)
		return;

	const uint32 cols = textureWidth / cellWidth;
	const uint32 rows = textureHeight / cellHeight;
	uint32 index = 0;
	for (uint32 r = 0; r < rows; ++r)
	{
		for (uint32 c = 0; c < cols; ++c)
		{
			const std::string name = prefix + std::to_string(index++);
			addRegionPixels(name, textureWidth, textureHeight,
			                Recti(static_cast<int32>(c * cellWidth), static_cast<int32>(r * cellHeight), static_cast<int32>(cellWidth), static_cast<int32>(cellHeight)));
		}
	}
}

void TextureAtlas::addRegionPixels(const std::string &name, uint32 textureWidth, uint32 textureHeight, const Recti &pixelRect, const Vec2 &pivot)
{
	texWidth_ = textureWidth;
	texHeight_ = textureHeight;
	if (textureWidth == 0 || textureHeight == 0)
		return;

	AtlasRegion reg;
	reg.name = name;
	reg.uvRect = Rectf(
	    static_cast<float>(pixelRect.x) / static_cast<float>(textureWidth),
	    static_cast<float>(pixelRect.y) / static_cast<float>(textureHeight),
	    static_cast<float>(pixelRect.w) / static_cast<float>(textureWidth),
	    static_cast<float>(pixelRect.h) / static_cast<float>(textureHeight));
	reg.pixelSize = Vec2(static_cast<float>(pixelRect.w), static_cast<float>(pixelRect.h));
	reg.pivot = pivot;
	regions_[name] = std::move(reg);
}

bool TextureAtlas::loadFromJsonString(const std::string &jsonText)
{
	try
	{
		const nlohmann::json doc = nlohmann::json::parse(jsonText);
		regions_.clear();
		texturePath_ = doc.value("texture", "");
		texWidth_ = doc.value("width", 0u);
		texHeight_ = doc.value("height", 0u);

		if (doc.contains("regions") && doc["regions"].is_object())
		{
			for (auto it = doc["regions"].begin(); it != doc["regions"].end(); ++it)
			{
				const auto &rj = it.value();
				const int32 x = rj.value("x", 0);
				const int32 y = rj.value("y", 0);
				const int32 w = rj.value("w", 0);
				const int32 h = rj.value("h", 0);
				Vec2 pivot(0.5f, 0.5f);
				if (rj.contains("pivot") && rj["pivot"].is_array() && rj["pivot"].size() >= 2)
					pivot = Vec2(rj["pivot"][0].get<float>(), rj["pivot"][1].get<float>());

				if (texWidth_ > 0 && texHeight_ > 0)
				{
					addRegionPixels(it.key(), texWidth_, texHeight_, Recti(x, y, w, h), pivot);
				}
				else if (rj.contains("uv") && rj["uv"].is_array() && rj["uv"].size() >= 4)
				{
					AtlasRegion reg;
					reg.name = it.key();
					reg.uvRect = Rectf(rj["uv"][0].get<float>(), rj["uv"][1].get<float>(), rj["uv"][2].get<float>(), rj["uv"][3].get<float>());
					reg.pixelSize = Vec2(static_cast<float>(w), static_cast<float>(h));
					reg.pivot = pivot;
					regions_[it.key()] = std::move(reg);
				}
			}
		}
		return true;
	}
	catch (const std::exception &e)
	{
		VERYA_LOG_ERROR("TextureAtlas", "Failed to parse atlas JSON: ", e.what());
		return false;
	}
}

bool TextureAtlas::loadFromFile(const std::string &filePath)
{
	std::ifstream in(filePath, std::ios::in | std::ios::binary);
	if (!in.is_open())
		return false;
	std::ostringstream oss;
	oss << in.rdbuf();
	return loadFromJsonString(oss.str());
}

bool TextureAtlas::hasRegion(const std::string &name) const
{
	return regions_.find(name) != regions_.end();
}

const AtlasRegion *TextureAtlas::findRegion(const std::string &name) const
{
	auto it = regions_.find(name);
	return (it != regions_.end()) ? &it->second : nullptr;
}

std::vector<std::string> TextureAtlas::regionNames() const
{
	std::vector<std::string> names;
	names.reserve(regions_.size());
	for (const auto &kv : regions_)
		names.push_back(kv.first);
	return names;
}

}
