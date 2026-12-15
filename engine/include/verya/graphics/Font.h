#ifndef CLASS_VERYA_FONT
#define CLASS_VERYA_FONT

#include <verya/core/Types.h>
#include <verya/math/Math2D.h>
#include <verya/rhi/Texture2D.h>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

/// Glyph metric entry shared by BMFont bitmap fonts and SDF TrueType fonts
struct GlyphMetrics
{
	uint32 codepoint = 0;
	Rectf uvRect{ 0.0f, 0.0f, 0.0f, 0.0f };
	Vec2 size{ 0.0f, 0.0f };
	Vec2 bearing{ 0.0f, 0.0f };
	float advanceX = 0.0f;
};

/// BMFont (.fnt) bitmap font loader
class BitmapFont
{
  public:
	bool loadFromFntString(const std::string &fntText);
	bool loadFromFile(const std::string &fntPath);

	const GlyphMetrics *findGlyph(uint32 codepoint) const;
	float lineHeight() const { return lineHeight_; }
	const std::string &pageImagePath() const { return pageImage_; }
	size_t glyphCount() const { return glyphs_.size(); }

	void setTexture(const Texture2D *tex) { texture_ = tex; }
	const Texture2D *texture() const { return texture_; }

  private:
	float lineHeight_ = 32.0f;
	float scaleW_ = 256.0f;
	float scaleH_ = 256.0f;
	std::string pageImage_;
	std::unordered_map<uint32, GlyphMetrics> glyphs_;
	const Texture2D *texture_ = nullptr;
};

/// Dynamic SDF TrueType/TTC font atlas supporting full UTF-8 and CJK/Chinese characters via stb_truetype
class SDFFont
{
  public:
	SDFFont();
	~SDFFont();

	SDFFont(const SDFFont &) = delete;
	SDFFont &operator=(const SDFFont &) = delete;

	/// Loads a .ttf or .ttc font file from disk (falls back to Windows system CJK font if empty)
	bool loadFromFile(const std::string &fontPath, float pixelHeight = 32.0f, uint32 atlasSize = 1024);
	/// Loads from raw TTF/TTC bytes in memory
	bool loadFromMemory(const std::vector<uint8> &fontBytes, float pixelHeight = 32.0f, uint32 atlasSize = 1024);

	/// Ensures all codepoints in a UTF-8 string are rasterized into the CPU SDF atlas
	bool ensureGlyphsForText(const std::string &utf8Text);

	/// Uploads dirty SDF atlas pixels to GPU NVRHI texture
	bool syncGpuTexture(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList);

	const GlyphMetrics *getGlyph(uint32 codepoint);
	float lineHeight() const { return lineHeight_; }
	float ascent() const { return ascent_; }
	float descent() const { return descent_; }
	uint32 atlasSize() const { return atlasSize_; }
	const std::vector<uint8> &atlasPixels() const { return atlasPixels_; }
	const Texture2D &gpuTexture() const { return gpuTexture_; }
	bool isLoaded() const;

	/// Reads the next UTF-8 codepoint starting at `index` and advances `index`
	static uint32 nextCodepoint(const std::string &utf8Text, size_t &index);

	/// Decodes a UTF-8 string into Unicode codepoints
	static std::vector<uint32> decodeUTF8(const std::string &utf8Text);

	/// Locates a default Windows CJK system font (msyh.ttc / simhei.ttf / simsun.ttc)
	static std::string findSystemCJKFontPath();

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
	std::vector<uint8> atlasPixels_;
	uint32 atlasSize_ = 1024;
	float lineHeight_ = 32.0f;
	float ascent_ = 26.0f;
	float descent_ = -6.0f;
	bool dirty_ = false;
	Texture2D gpuTexture_;
};

}

#endif
