#ifndef CLASS_VERYA_TEXTURE2D
#define CLASS_VERYA_TEXTURE2D

#include <verya/core/Types.h>
#include <nvrhi/nvrhi.h>
#include <string>
#include <vector>

namespace verya {

/// Filter mode for 2D textures (pixel-art nearest or smooth linear)
enum class TextureFilter : uint8
{
	LINEAR = 0,
	NEAREST
};

/// Pure 2D RGBA texture resource backed by NVRHI
class Texture2D
{
  public:
	Texture2D() = default;
	~Texture2D() = default;

	/// Creates a 2D texture from raw RGBA8 pixel memory (width * height * 4 bytes)
	bool createFromRGBA8(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    uint32 width,
	    uint32 height,
	    const uint8 *pixels,
	    TextureFilter filter = TextureFilter::LINEAR,
	    const std::string &debugName = "Texture2D");

	/// Creates a writable single-channel R8_UNORM texture (ideal for dynamic glyph/mask atlases)
	bool createFromR8(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    uint32 width,
	    uint32 height,
	    const uint8 *pixels,
	    TextureFilter filter = TextureFilter::LINEAR,
	    const std::string &debugName = "Texture2D_R8");

	/// Updates an existing RGBA8_UNORM texture in-place without recreating GPU handle
	bool updateRGBA8(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    const uint8 *pixels);

	/// Updates an existing R8_UNORM texture in-place without recreating GPU handle
	bool updateR8(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    const uint8 *pixels);

	/// Loads an image file (PNG/JPG/BMP/TGA) from disk via stb_image and uploads to GPU
	bool loadFromFile(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    const std::string &filePath,
	    TextureFilter filter = TextureFilter::LINEAR);

	/// Loads an image from encoded memory bytes (PNG/JPG/BMP/TGA) via stb_image
	bool loadFromMemory(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    const uint8 *encodedData,
	    size_t encodedSize,
	    TextureFilter filter = TextureFilter::LINEAR,
	    const std::string &debugName = "MemoryTexture2D");

	/// Creates a 1x1 solid RGBA8 fallback texture
	bool createSolidColor(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, uint8 r, uint8 g, uint8 b, uint8 a, const std::string &debugName = "SolidTexture");

	bool isValid() const { return texture_ != nullptr; }
	uint32 width() const { return width_; }
	uint32 height() const { return height_; }
	nvrhi::ITexture *handle() const { return texture_.Get(); }
	nvrhi::ISampler *sampler() const { return sampler_.Get(); }

  private:
	nvrhi::TextureHandle texture_;
	nvrhi::SamplerHandle sampler_;
	uint32 width_ = 0;
	uint32 height_ = 0;
};

}

#endif
