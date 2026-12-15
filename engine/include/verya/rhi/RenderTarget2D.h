#ifndef CLASS_VERYA_RENDER_TARGET2D
#define CLASS_VERYA_RENDER_TARGET2D

#include <verya/core/Types.h>
#include <nvrhi/nvrhi.h>
#include <string>
#include <vector>

namespace verya {

/// Pure 2D offscreen color render target (supports 1 or 2 color MRT attachments, ZERO depth buffer)
class RenderTarget2D
{
  public:
	RenderTarget2D() = default;
	~RenderTarget2D() = default;

	/// Creates a single-color render target with no depth attachment
	bool create(
	    nvrhi::IDevice *device,
	    uint32 width,
	    uint32 height,
	    nvrhi::Format colorFormat = nvrhi::Format::RGBA8_UNORM,
	    const std::string &debugName = "RenderTarget2D");

	/// Creates an MRT 2D render target (e.g., Albedo + Normal) with no depth attachment
	bool createMRT(
	    nvrhi::IDevice *device,
	    uint32 width,
	    uint32 height,
	    nvrhi::Format primaryFormat,
	    nvrhi::Format secondaryFormat,
	    const std::string &debugName = "RenderTarget2D_MRT");

	/// Reads back the primary color attachment into RGBA8 CPU memory (width * height * 4 bytes)
	bool readbackRGBA8(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, std::vector<uint8> &outPixels) const;

	bool isValid() const { return colorTexture_ != nullptr && framebuffer_ != nullptr; }
	uint32 width() const { return width_; }
	uint32 height() const { return height_; }
	nvrhi::ITexture *colorTexture() const { return colorTexture_.Get(); }
	nvrhi::ITexture *secondaryTexture() const { return secondaryTexture_.Get(); }
	nvrhi::IFramebuffer *framebuffer() const { return framebuffer_.Get(); }
	nvrhi::Format colorFormat() const { return colorFormat_; }

  private:
	nvrhi::TextureHandle colorTexture_;
	nvrhi::TextureHandle secondaryTexture_;
	nvrhi::FramebufferHandle framebuffer_;
	nvrhi::Format colorFormat_ = nvrhi::Format::RGBA8_UNORM;
	uint32 width_ = 0;
	uint32 height_ = 0;
};

}

#endif
