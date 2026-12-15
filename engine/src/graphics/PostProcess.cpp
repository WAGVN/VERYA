#include <verya/graphics/PostProcess.h>
#include <verya/rhi/ShaderCompiler.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unordered_map>

namespace verya {

namespace {

struct PostProcessUBOData
{
	Vec4 toneExposureContrastSat;
	Vec4 colorTintTemp;
	Vec4 vignette;
	Vec4 vignetteColorFilter;
	Vec4 filterParams;
};

}

struct PostProcessPass::Impl
{
	nvrhi::IDevice *device = nullptr;
	nvrhi::ShaderHandle vertShader;
	nvrhi::ShaderHandle fragShader;
	nvrhi::BindingLayoutHandle bindingLayout;
	nvrhi::BufferHandle ubo;
	nvrhi::SamplerHandle sampler;
	nvrhi::IFramebuffer *cachedFb = nullptr;
	nvrhi::GraphicsPipelineHandle pipeline;
	std::unordered_map<nvrhi::ITexture *, nvrhi::BindingSetHandle> bindingSets;
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

PostProcessPass::PostProcessPass()
    : impl_(std::make_unique<Impl>())
{
}

PostProcessPass::~PostProcessPass()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool PostProcessPass::initialize(nvrhi::IDevice *device, nvrhi::ICommandList * /*cmdList*/, const std::string &shaderDir)
{
	if (!device)
		return false;

	shutdown();
	impl_->device = device;

	std::string resolvedDir = shaderDir;
	if (resolvedDir.empty())
		resolvedDir = std::filesystem::exists("shaders/postprocess.frag") ? "shaders" : (std::string(VERYA_SOURCE_DIR) + "/shaders");

	const std::string cacheDir = resolvedDir + "/.cache";
	impl_->vertShader = ShaderCompiler::loadShaderFromFile(device, ShaderStage::VERTEX, resolvedDir + "/fullscreen.vert", cacheDir);
	impl_->fragShader = ShaderCompiler::loadShaderFromFile(device, ShaderStage::FRAGMENT, resolvedDir + "/postprocess.frag", cacheDir);
	if (!impl_->vertShader || !impl_->fragShader)
		return false;

	nvrhi::BindingLayoutDesc layoutDesc;
	layoutDesc.setVisibility(nvrhi::ShaderType::AllGraphics)
	    .setRegisterSpaceAndDescriptorSet(0)
	    .setBindingOffsets(nvrhi::VulkanBindingOffsets{ 0, 0, 0, 0 })
	    .addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0))
	    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(1))
	    .addItem(nvrhi::BindingLayoutItem::Sampler(2));
	impl_->bindingLayout = device->createBindingLayout(layoutDesc);

	impl_->ubo = device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(PostProcessUBOData), "PostProcess_UBO", 64));

	nvrhi::SamplerDesc sDesc;
	sDesc.setAllFilters(true);
	sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
	impl_->sampler = device->createSampler(sDesc);

	return impl_->bindingLayout != nullptr && impl_->ubo != nullptr && impl_->sampler != nullptr;
}

void PostProcessPass::shutdown()
{
	if (!impl_)
		return;
	impl_->bindingSets.clear();
	impl_->pipeline = nullptr;
	impl_->cachedFb = nullptr;
	impl_->sampler = nullptr;
	impl_->ubo = nullptr;
	impl_->bindingLayout = nullptr;
	impl_->vertShader = nullptr;
	impl_->fragShader = nullptr;
	impl_->device = nullptr;
}

void PostProcessPass::updateShake(PostProcessSettings &settings, float dt, float elapsedSec, Vec2 &outUvOffset, float &outAngleRad)
{
	const float trauma = std::clamp(settings.shakeTrauma, 0.0f, 1.0f);
	const float shake = trauma * trauma;
	outUvOffset = Vec2(
	    std::sin(elapsedSec * 57.3f) * (settings.shakeMaxOffset / 1280.0f) * shake,
	    std::cos(elapsedSec * 63.7f) * (settings.shakeMaxOffset / 720.0f) * shake);
	outAngleRad = std::sin(elapsedSec * 41.1f) * settings.shakeMaxAngleDeg * DEG_TO_RAD * shake;

	if (dt > 0.0f)
		settings.shakeTrauma = std::max(0.0f, trauma - dt * 1.4f);
}

void PostProcessPass::render(
    nvrhi::ICommandList *cmdList,
    const PostProcessSettings &settings,
    nvrhi::ITexture *sourceTex,
    nvrhi::IFramebuffer *targetFramebuffer,
    float elapsedTimeSec,
    const Vec2 &shakeUvOffset,
    float shakeAngleRad)
{
	if (!impl_->device || !cmdList || !sourceTex || !targetFramebuffer)
		return;

	PostProcessUBOData ubo{};
	ubo.toneExposureContrastSat = Vec4(static_cast<float>(settings.toneMap), settings.exposure, settings.contrast, settings.saturation);
	ubo.colorTintTemp = Vec4(settings.colorTint.r, settings.colorTint.g, settings.colorTint.b, settings.temperature);
	ubo.vignette = Vec4(settings.vignetteIntensity, settings.vignetteSmoothness, shakeUvOffset.x, shakeUvOffset.y);
	ubo.vignetteColorFilter = Vec4(settings.vignetteColor.r, settings.vignetteColor.g, settings.vignetteColor.b, static_cast<float>(settings.filter));
	ubo.filterParams = Vec4(settings.filterIntensity, elapsedTimeSec, shakeAngleRad, 0.0f);

	cmdList->writeBuffer(impl_->ubo, &ubo, sizeof(ubo));

	if (!impl_->pipeline || impl_->cachedFb != targetFramebuffer)
	{
		nvrhi::GraphicsPipelineDesc psoDesc;
		psoDesc.primType = nvrhi::PrimitiveType::TriangleList;
		psoDesc.VS = impl_->vertShader;
		psoDesc.PS = impl_->fragShader;
		psoDesc.bindingLayouts = { impl_->bindingLayout };
		psoDesc.renderState.depthStencilState.depthTestEnable = false;
		psoDesc.renderState.depthStencilState.depthWriteEnable = false;
		psoDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
		psoDesc.renderState.blendState.targets[0].blendEnable = false;
		impl_->pipeline = impl_->device->createGraphicsPipeline(psoDesc, targetFramebuffer->getFramebufferInfo());
		impl_->cachedFb = targetFramebuffer;
	}

	auto bsIt = impl_->bindingSets.find(sourceTex);
	nvrhi::IBindingSet *bs = nullptr;
	if (bsIt != impl_->bindingSets.end())
	{
		bs = bsIt->second.Get();
	}
	else
	{
		nvrhi::BindingSetDesc bsDesc;
		bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, impl_->ubo));
		bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, sourceTex));
		bsDesc.addItem(nvrhi::BindingSetItem::Sampler(2, impl_->sampler));
		nvrhi::BindingSetHandle created = impl_->device->createBindingSet(bsDesc, impl_->bindingLayout);
		impl_->bindingSets[sourceTex] = created;
		bs = created.Get();
	}

	const auto &fbInfo = targetFramebuffer->getFramebufferInfo();
	nvrhi::GraphicsState state;
	state.pipeline = impl_->pipeline;
	state.framebuffer = targetFramebuffer;
	state.viewport.addViewport(nvrhi::Viewport(static_cast<float>(fbInfo.width), static_cast<float>(fbInfo.height)));
	state.viewport.addScissorRect(nvrhi::Rect(0, static_cast<int>(fbInfo.width), 0, static_cast<int>(fbInfo.height)));
	state.bindings = { bs };
	cmdList->setGraphicsState(state);

	nvrhi::DrawArguments args;
	args.vertexCount = 3;
	cmdList->draw(args);
}

}
