#ifndef CLASS_VERYA_TEXTURE_ATLAS
#define CLASS_VERYA_TEXTURE_ATLAS

#include <verya/core/Types.h>
#include <verya/math/Math2D.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

/// Named sub-rectangle inside a texture atlas
struct AtlasRegion
{
	std::string name;
	Rectf uvRect{ 0.0f, 0.0f, 1.0f, 1.0f };
	Vec2 pixelSize{ 0.0f, 0.0f };
	Vec2 pivot{ 0.5f, 0.5f };
};

/// Stores named UV regions for sprite sheets and UI atlases
class TextureAtlas
{
  public:
	TextureAtlas() = default;

	/// Populates regions from a uniform grid (row-major, named `<prefix>0`, `<prefix>1`, ...)
	void createFromGrid(uint32 textureWidth, uint32 textureHeight, uint32 cellWidth, uint32 cellHeight, const std::string &prefix = "frame_");

	/// Registers a single named region in pixel coordinates
	void addRegionPixels(const std::string &name, uint32 textureWidth, uint32 textureHeight, const Recti &pixelRect, const Vec2 &pivot = Vec2(0.5f, 0.5f));

	/// Loads atlas regions from JSON string
	bool loadFromJsonString(const std::string &jsonText);
	/// Loads atlas regions from JSON file on disk
	bool loadFromFile(const std::string &filePath);

	bool hasRegion(const std::string &name) const;
	const AtlasRegion *findRegion(const std::string &name) const;
	std::vector<std::string> regionNames() const;

	void setTexturePath(const std::string &path) { texturePath_ = path; }
	const std::string &texturePath() const { return texturePath_; }
	uint32 textureWidth() const { return texWidth_; }
	uint32 textureHeight() const { return texHeight_; }
	size_t regionCount() const { return regions_.size(); }

  private:
	std::string texturePath_;
	uint32 texWidth_ = 0;
	uint32 texHeight_ = 0;
	std::unordered_map<std::string, AtlasRegion> regions_;
};

}

#endif
