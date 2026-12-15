#include <verya/rhi/RenderTarget2D.h>
#include <cstring>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool RenderTarget2D::create(
    nvrhi::IDevice *device,
    uint32 width,
    uint32 height,
    nvrhi::Format colorFormat,
    const std::string &debugName)
{
	if (!device || width == 0 || height == 0)
		return false;

	nvrhi::TextureDesc desc;
	desc.width = width;
	desc.height = height;
	desc.format = colorFormat;
	desc.isRenderTarget = true;
	desc.isShaderResource = true;
	desc.initialState = nvrhi::ResourceStates::RenderTarget;
	desc.keepInitialState = true;
	desc.debugName = debugName;

	nvrhi::TextureHandle tex = device->createTexture(desc);
	if (!tex)
		return false;

	// Pure 2D: no depth attachment
	nvrhi::FramebufferDesc fbDesc;
	fbDesc.addColorAttachment(tex);
	nvrhi::FramebufferHandle fb = device->createFramebuffer(fbDesc);
	if (!fb)
		return false;

	colorTexture_ = tex;
	secondaryTexture_ = nullptr;
	framebuffer_ = fb;
	colorFormat_ = colorFormat;
	width_ = width;
	height_ = height;
	return true;
}

bool RenderTarget2D::createMRT(
    nvrhi::IDevice *device,
    uint32 width,
    uint32 height,
    nvrhi::Format primaryFormat,
    nvrhi::Format secondaryFormat,
    const std::string &debugName)
{
	if (!device || width == 0 || height == 0)
		return false;

	nvrhi::TextureDesc d0;
	d0.width = width;
	d0.height = height;
	d0.format = primaryFormat;
	d0.isRenderTarget = true;
	d0.isShaderResource = true;
	d0.initialState = nvrhi::ResourceStates::RenderTarget;
	d0.keepInitialState = true;
	d0.debugName = debugName + "_Primary";

	nvrhi::TextureDesc d1 = d0;
	d1.format = secondaryFormat;
	d1.debugName = debugName + "_Secondary";

	nvrhi::TextureHandle t0 = device->createTexture(d0);
	nvrhi::TextureHandle t1 = device->createTexture(d1);
	if (!t0 || !t1)
		return false;

	nvrhi::FramebufferDesc fbDesc;
	fbDesc.addColorAttachment(t0);
	fbDesc.addColorAttachment(t1);
	nvrhi::FramebufferHandle fb = device->createFramebuffer(fbDesc);
	if (!fb)
		return false;

	colorTexture_ = t0;
	secondaryTexture_ = t1;
	framebuffer_ = fb;
	colorFormat_ = primaryFormat;
	width_ = width;
	height_ = height;
	return true;
}

bool RenderTarget2D::readbackRGBA8(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, std::vector<uint8> &outPixels) const
{
	if (!device || !cmdList || !colorTexture_ || width_ == 0 || height_ == 0)
		return false;

	nvrhi::TextureDesc stDesc;
	stDesc.width = width_;
	stDesc.height = height_;
	stDesc.format = colorFormat_;
	stDesc.debugName = "ReadbackStaging";
	nvrhi::StagingTextureHandle staging = device->createStagingTexture(stDesc, nvrhi::CpuAccessMode::Read);
	if (!staging)
		return false;

	cmdList->open();
	cmdList->copyTexture(staging, nvrhi::TextureSlice(), colorTexture_, nvrhi::TextureSlice());
	cmdList->close();
	device->executeCommandList(cmdList);
	device->waitForIdle();

	size_t rowPitch = 0;
	const void *mapped = device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch);
	if (!mapped)
		return false;

	outPixels.resize(static_cast<size_t>(width_) * height_ * 4);
	const uint8 *src = static_cast<const uint8 *>(mapped);
	const size_t dstRowBytes = static_cast<size_t>(width_) * 4;

	for (uint32 y = 0; y < height_; ++y)
	{
		const uint8 *rowPtr = src + static_cast<size_t>(y) * rowPitch;
		uint8 *dstPtr = outPixels.data() + static_cast<size_t>(y) * dstRowBytes;
		if (colorFormat_ == nvrhi::Format::BGRA8_UNORM)
		{
			for (uint32 x = 0; x < width_; ++x)
			{
				dstPtr[x * 4 + 0] = rowPtr[x * 4 + 2];
				dstPtr[x * 4 + 1] = rowPtr[x * 4 + 1];
				dstPtr[x * 4 + 2] = rowPtr[x * 4 + 0];
				dstPtr[x * 4 + 3] = rowPtr[x * 4 + 3];
			}
		}
		else
		{
			std::memcpy(dstPtr, rowPtr, dstRowBytes);
		}
	}

	device->unmapStagingTexture(staging);
	return true;
}

}
