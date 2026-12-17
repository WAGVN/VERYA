#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <verya/rhi/Texture2D.h>
#include <verya/core/Log.h>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool Texture2D::createFromRGBA8(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    uint32 width,
    uint32 height,
    const uint8 *pixels,
    TextureFilter filter,
    const std::string &debugName)
{
	if (!device || !cmdList || width == 0 || height == 0 || !pixels)
		return false;

	nvrhi::TextureDesc desc;
	desc.width = width;
	desc.height = height;
	desc.format = nvrhi::Format::RGBA8_UNORM;
	desc.debugName = debugName;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;

	nvrhi::TextureHandle tex = device->createTexture(desc);
	if (!tex)
		return false;

	nvrhi::SamplerDesc sampDesc;
	sampDesc.setAllFilters(filter == TextureFilter::LINEAR);
	sampDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
	nvrhi::SamplerHandle samp = device->createSampler(sampDesc);
	if (!samp)
		return false;

	cmdList->open();
	cmdList->beginTrackingTextureState(tex, nvrhi::AllSubresources, nvrhi::ResourceStates::Common);
	cmdList->writeTexture(tex, 0, 0, pixels, static_cast<size_t>(width) * 4);
	cmdList->setPermanentTextureState(tex, nvrhi::ResourceStates::ShaderResource);
	cmdList->commitBarriers();
	cmdList->close();
	device->executeCommandList(cmdList);

	texture_ = tex;
	sampler_ = samp;
	width_ = width;
	height_ = height;
	return true;
}

bool Texture2D::createFromR8(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    uint32 width,
    uint32 height,
    const uint8 *pixels,
    TextureFilter filter,
    const std::string &debugName)
{
	if (!device || !cmdList || width == 0 || height == 0 || !pixels)
		return false;

	nvrhi::TextureDesc desc;
	desc.width = width;
	desc.height = height;
	desc.format = nvrhi::Format::R8_UNORM;
	desc.debugName = debugName;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;

	nvrhi::TextureHandle tex = device->createTexture(desc);
	if (!tex)
		return false;

	nvrhi::SamplerDesc sampDesc;
	sampDesc.setAllFilters(filter == TextureFilter::LINEAR);
	sampDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
	nvrhi::SamplerHandle samp = device->createSampler(sampDesc);
	if (!samp)
		return false;

	cmdList->open();
	cmdList->writeTexture(tex, 0, 0, pixels, static_cast<size_t>(width));
	cmdList->close();
	device->executeCommandList(cmdList);

	texture_ = tex;
	sampler_ = samp;
	width_ = width;
	height_ = height;
	return true;
}

bool Texture2D::updateRGBA8(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    const uint8 *pixels)
{
	if (!device || !cmdList || !texture_ || !pixels || width_ == 0 || height_ == 0)
		return false;

	cmdList->open();
	cmdList->writeTexture(texture_, 0, 0, pixels, static_cast<size_t>(width_) * 4);
	cmdList->close();
	device->executeCommandList(cmdList);
	return true;
}

bool Texture2D::updateR8(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    const uint8 *pixels)
{
	if (!device || !cmdList || !texture_ || !pixels || width_ == 0 || height_ == 0)
		return false;

	cmdList->open();
	cmdList->writeTexture(texture_, 0, 0, pixels, static_cast<size_t>(width_));
	cmdList->close();
	device->executeCommandList(cmdList);
	return true;
}

bool Texture2D::loadFromFile(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    const std::string &filePath,
    TextureFilter filter)
{
	int w = 0;
	int h = 0;
	int comp = 0;
	stbi_uc *pixels = stbi_load(filePath.c_str(), &w, &h, &comp, 4);
	if (!pixels)
	{
		VERYA_LOG_WARN("Texture2D", "Failed to load image file: ", filePath);
		return false;
	}

	const bool ok = createFromRGBA8(device, cmdList, static_cast<uint32>(w), static_cast<uint32>(h), pixels, filter, filePath);
	stbi_image_free(pixels);
	return ok;
}

bool Texture2D::loadFromMemory(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    const uint8 *encodedData,
    size_t encodedSize,
    TextureFilter filter,
    const std::string &debugName)
{
	if (!encodedData || encodedSize == 0)
		return false;

	int w = 0;
	int h = 0;
	int comp = 0;
	stbi_uc *pixels = stbi_load_from_memory(encodedData, static_cast<int>(encodedSize), &w, &h, &comp, 4);
	if (!pixels)
	{
		VERYA_LOG_WARN("Texture2D", "Failed to decode image from memory: ", debugName);
		return false;
	}

	const bool ok = createFromRGBA8(device, cmdList, static_cast<uint32>(w), static_cast<uint32>(h), pixels, filter, debugName);
	stbi_image_free(pixels);
	return ok;
}

bool Texture2D::createSolidColor(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, uint8 r, uint8 g, uint8 b, uint8 a, const std::string &debugName)
{
	const uint8 px[4] = { r, g, b, a };
	return createFromRGBA8(device, cmdList, 1, 1, px, TextureFilter::NEAREST, debugName);
}

}
