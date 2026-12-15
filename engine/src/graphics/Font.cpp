#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#include <verya/graphics/Font.h>
#include <verya/core/Log.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace verya {

///////////////////////////////////////////////////////////
// BitmapFont PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool BitmapFont::loadFromFntString(const std::string &fntText)
{
	glyphs_.clear();
	std::istringstream stream(fntText);
	std::string line;

	auto parseIntField = [](const std::string &tok, const char *key, int32 &out) -> bool {
		const size_t keyLen = std::strlen(key);
		if (tok.size() > keyLen + 1 && tok.compare(0, keyLen, key) == 0 && tok[keyLen] == '=')
		{
			out = std::stoi(tok.substr(keyLen + 1));
			return true;
		}
		return false;
	};

	while (std::getline(stream, line))
	{
		std::istringstream ls(line);
		std::string tag;
		ls >> tag;

		if (tag == "common")
		{
			std::string tok;
			while (ls >> tok)
			{
				int32 val = 0;
				if (parseIntField(tok, "lineHeight", val))
					lineHeight_ = static_cast<float>(val);
				else if (parseIntField(tok, "scaleW", val))
					scaleW_ = static_cast<float>(std::max(1, val));
				else if (parseIntField(tok, "scaleH", val))
					scaleH_ = static_cast<float>(std::max(1, val));
			}
		}
		else if (tag == "page")
		{
			std::string tok;
			while (ls >> tok)
			{
				if (tok.rfind("file=", 0) == 0)
				{
					std::string val = tok.substr(5);
					if (val.size() >= 2 && val.front() == '"' && val.back() == '"')
						val = val.substr(1, val.size() - 2);
					pageImage_ = val;
				}
			}
		}
		else if (tag == "char")
		{
			int32 id = -1, x = 0, y = 0, w = 0, h = 0, xoff = 0, yoff = 0, xadv = 0;
			std::string tok;
			while (ls >> tok)
			{
				parseIntField(tok, "id", id);
				parseIntField(tok, "x", x);
				parseIntField(tok, "y", y);
				parseIntField(tok, "width", w);
				parseIntField(tok, "height", h);
				parseIntField(tok, "xoffset", xoff);
				parseIntField(tok, "yoffset", yoff);
				parseIntField(tok, "xadvance", xadv);
			}
			if (id >= 0)
			{
				GlyphMetrics m;
				m.codepoint = static_cast<uint32>(id);
				m.uvRect = Rectf(x / scaleW_, y / scaleH_, w / scaleW_, h / scaleH_);
				m.size = Vec2(static_cast<float>(w), static_cast<float>(h));
				m.bearing = Vec2(static_cast<float>(xoff), static_cast<float>(yoff));
				m.advanceX = static_cast<float>(xadv);
				glyphs_[m.codepoint] = m;
			}
		}
	}

	return !glyphs_.empty();
}

bool BitmapFont::loadFromFile(const std::string &fntPath)
{
	std::ifstream in(fntPath, std::ios::in | std::ios::binary);
	if (!in.is_open())
		return false;
	std::ostringstream oss;
	oss << in.rdbuf();
	return loadFromFntString(oss.str());
}

const GlyphMetrics *BitmapFont::findGlyph(uint32 codepoint) const
{
	auto it = glyphs_.find(codepoint);
	return (it != glyphs_.end()) ? &it->second : nullptr;
}

///////////////////////////////////////////////////////////
// SDFFont Implementation
///////////////////////////////////////////////////////////

struct SDFFont::Impl
{
	std::vector<uint8> fontData;
	stbtt_fontinfo fontInfo{};
	bool loaded = false;
	float scale = 1.0f;
	float pixelHeight = 32.0f;
	int32 padding = 4;
	uint8 onEdgeValue = 128;
	float pixelDistScale = 32.0f;
	uint32 cursorX = 2;
	uint32 cursorY = 2;
	uint32 rowHeight = 0;
	std::unordered_map<uint32, GlyphMetrics> glyphs;
	nvrhi::CommandListHandle uploadCmd;
	std::vector<uint8> rgbaScratch;
};

SDFFont::SDFFont()
    : impl_(std::make_unique<Impl>())
{
}

SDFFont::~SDFFont() = default;

bool SDFFont::loadFromFile(const std::string &fontPath, float pixelHeight, uint32 atlasSize)
{
	const std::string resolved = fontPath.empty() ? findSystemCJKFontPath() : fontPath;
	if (resolved.empty())
	{
		VERYA_LOG_WARN("Font", "No font path provided and no system CJK font found");
		return false;
	}

	std::ifstream in(resolved, std::ios::in | std::ios::binary | std::ios::ate);
	if (!in.is_open())
	{
		VERYA_LOG_WARN("Font", "Failed to open font file: ", resolved);
		return false;
	}
	const std::streamsize size = in.tellg();
	in.seekg(0, std::ios::beg);
	if (size <= 0)
		return false;

	std::vector<uint8> bytes(static_cast<size_t>(size));
	in.read(reinterpret_cast<char *>(bytes.data()), size);
	return loadFromMemory(bytes, pixelHeight, atlasSize);
}

bool SDFFont::loadFromMemory(const std::vector<uint8> &fontBytes, float pixelHeight, uint32 atlasSize)
{
	if (fontBytes.empty())
		return false;

	impl_->fontData = fontBytes;
	const int offset = stbtt_GetFontOffsetForIndex(impl_->fontData.data(), 0);
	if (offset < 0 || !stbtt_InitFont(&impl_->fontInfo, impl_->fontData.data(), offset))
	{
		VERYA_LOG_ERROR("Font", "stbtt_InitFont failed");
		return false;
	}

	atlasSize_ = std::max(128u, atlasSize);
	atlasPixels_.assign(static_cast<size_t>(atlasSize_) * atlasSize_, 0);
	impl_->pixelHeight = std::max(8.0f, pixelHeight);
	impl_->scale = stbtt_ScaleForPixelHeight(&impl_->fontInfo, impl_->pixelHeight);
	impl_->pixelDistScale = static_cast<float>(impl_->onEdgeValue) / static_cast<float>(impl_->padding);
	impl_->cursorX = 2;
	impl_->cursorY = 2;
	impl_->rowHeight = 0;
	impl_->glyphs.clear();
	impl_->loaded = true;

	int ascent = 0, descent = 0, lineGap = 0;
	stbtt_GetFontVMetrics(&impl_->fontInfo, &ascent, &descent, &lineGap);
	lineHeight_ = static_cast<float>(ascent - descent + lineGap) * impl_->scale;
	ascent_ = static_cast<float>(ascent) * impl_->scale;
	descent_ = static_cast<float>(descent) * impl_->scale;
	dirty_ = true;

	// Pre-populate ASCII printable range
	std::string ascii;
	for (char c = 32; c <= 126; ++c)
		ascii.push_back(c);
	ensureGlyphsForText(ascii);
	return true;
}

bool SDFFont::ensureGlyphsForText(const std::string &utf8Text)
{
	if (!impl_->loaded)
		return false;
	size_t i = 0;
	const size_t len = utf8Text.size();
	while (i < len)
	{
		const uint32 cp = nextCodepoint(utf8Text, i);
		getGlyph(cp);
	}
	return true;
}

const GlyphMetrics *SDFFont::getGlyph(uint32 codepoint)
{
	if (!impl_->loaded)
		return nullptr;

	auto it = impl_->glyphs.find(codepoint);
	if (it != impl_->glyphs.end())
		return &it->second;

	int advWidth = 0, lsb = 0;
	stbtt_GetCodepointHMetrics(&impl_->fontInfo, static_cast<int>(codepoint), &advWidth, &lsb);

	int w = 0, h = 0, xoff = 0, yoff = 0;
	unsigned char *sdf = stbtt_GetCodepointSDF(
	    &impl_->fontInfo,
	    impl_->scale,
	    static_cast<int>(codepoint),
	    impl_->padding,
	    impl_->onEdgeValue,
	    impl_->pixelDistScale,
	    &w,
	    &h,
	    &xoff,
	    &yoff);

	GlyphMetrics gm;
	gm.codepoint = codepoint;
	gm.advanceX = static_cast<float>(advWidth) * impl_->scale;

	if (sdf && w > 0 && h > 0)
	{
		const uint32 uw = static_cast<uint32>(w);
		const uint32 uh = static_cast<uint32>(h);

		if (impl_->cursorX + uw + 2 >= atlasSize_)
		{
			impl_->cursorX = 2;
			impl_->cursorY += impl_->rowHeight + 2;
			impl_->rowHeight = 0;
		}

		if (impl_->cursorY + uh + 2 < atlasSize_)
		{
			for (uint32 row = 0; row < uh; ++row)
			{
				const size_t dstOff = static_cast<size_t>(impl_->cursorY + row) * atlasSize_ + impl_->cursorX;
				std::memcpy(atlasPixels_.data() + dstOff, sdf + static_cast<size_t>(row) * uw, uw);
			}

			const float inv = 1.0f / static_cast<float>(atlasSize_);
			gm.uvRect = Rectf(impl_->cursorX * inv, impl_->cursorY * inv, uw * inv, uh * inv);
			gm.size = Vec2(static_cast<float>(uw), static_cast<float>(uh));
			gm.bearing = Vec2(static_cast<float>(xoff), static_cast<float>(yoff));

			impl_->cursorX += uw + 2;
			impl_->rowHeight = std::max(impl_->rowHeight, uh);
			dirty_ = true;
		}

		stbtt_FreeSDF(sdf, nullptr);
	}

	auto [insertedIt, ok] = impl_->glyphs.emplace(codepoint, gm);
	return &insertedIt->second;
}

bool SDFFont::syncGpuTexture(nvrhi::IDevice *device, nvrhi::ICommandList * /*cmdList*/)
{
	if (!impl_->loaded || !device)
		return false;
	if (!dirty_ && gpuTexture_.isValid())
		return true;

	impl_->rgbaScratch.resize(atlasPixels_.size() * 4);
	for (size_t i = 0; i < atlasPixels_.size(); ++i)
	{
		const uint8 v = atlasPixels_[i];
		impl_->rgbaScratch[i * 4 + 0] = v;
		impl_->rgbaScratch[i * 4 + 1] = v;
		impl_->rgbaScratch[i * 4 + 2] = v;
		impl_->rgbaScratch[i * 4 + 3] = v;
	}

	if (!impl_->uploadCmd)
		impl_->uploadCmd = device->createCommandList();
	if (!impl_->uploadCmd)
		return false;

	if (!gpuTexture_.createFromRGBA8(device, impl_->uploadCmd, atlasSize_, atlasSize_, impl_->rgbaScratch.data(), TextureFilter::LINEAR, "SDFFontAtlas"))
		return false;

	dirty_ = false;
	return true;
}

bool SDFFont::isLoaded() const
{
	return impl_->loaded;
}

uint32 SDFFont::nextCodepoint(const std::string &utf8Text, size_t &i)
{
	const size_t len = utf8Text.size();
	if (i >= len)
		return 0;

	const uint8 c = static_cast<uint8>(utf8Text[i]);
	uint32 cp = 0;
	if ((c & 0x80) == 0)
	{
		cp = c;
		i += 1;
	}
	else if ((c & 0xE0) == 0xC0 && i + 1 < len)
	{
		cp = ((c & 0x1F) << 6) | (static_cast<uint8>(utf8Text[i + 1]) & 0x3F);
		i += 2;
	}
	else if ((c & 0xF0) == 0xE0 && i + 2 < len)
	{
		cp = ((c & 0x0F) << 12) | ((static_cast<uint8>(utf8Text[i + 1]) & 0x3F) << 6) | (static_cast<uint8>(utf8Text[i + 2]) & 0x3F);
		i += 3;
	}
	else if ((c & 0xF8) == 0xF0 && i + 3 < len)
	{
		cp = ((c & 0x07) << 18) | ((static_cast<uint8>(utf8Text[i + 1]) & 0x3F) << 12) |
		    ((static_cast<uint8>(utf8Text[i + 2]) & 0x3F) << 6) | (static_cast<uint8>(utf8Text[i + 3]) & 0x3F);
		i += 4;
	}
	else
	{
		cp = '?';
		++i;
	}
	return cp;
}

std::vector<uint32> SDFFont::decodeUTF8(const std::string &utf8Text)
{
	std::vector<uint32> cps;
	cps.reserve(utf8Text.size());
	size_t i = 0;
	const size_t len = utf8Text.size();
	while (i < len)
		cps.push_back(nextCodepoint(utf8Text, i));
	return cps;
}

std::string SDFFont::findSystemCJKFontPath()
{
	static const char *CANDIDATES[] = {
		"C:/Windows/Fonts/msyh.ttc",
		"C:/Windows/Fonts/msyhbd.ttc",
		"C:/Windows/Fonts/simhei.ttf",
		"C:/Windows/Fonts/simsun.ttc",
		"C:/Windows/Fonts/arial.ttf"
	};
	for (const char *path : CANDIDATES)
	{
		if (std::filesystem::exists(path))
			return path;
	}
	return "";
}

}
