#include <verya/graphics/TextRenderer.h>
#include <verya/core/Log.h>
#include <verya/rhi/ShaderCompiler.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <filesystem>
#include <unordered_map>

namespace verya {

namespace {

struct TextCameraUBO
{
	Mat4 viewProj;
};

struct CachedFontBindingSet
{
	nvrhi::ITexture *tex = nullptr;
	nvrhi::BindingSetHandle bs;
};

}

struct TextRenderer::Impl
{
	nvrhi::IDevice *device = nullptr;
	nvrhi::ShaderHandle vertShader;
	nvrhi::ShaderHandle fragShader;
	nvrhi::InputLayoutHandle inputLayout;
	nvrhi::BindingLayoutHandle bindingLayout;
	nvrhi::BufferHandle cameraCB;
	nvrhi::BufferHandle vertexBuffer;
	nvrhi::BufferHandle indexBuffer;
	uint32 vertCap = 0;
	uint32 idxCap = 0;
	nvrhi::IFramebuffer *cachedFb = nullptr;
	nvrhi::GraphicsPipelineHandle pipeline;
	std::unordered_map<const SDFFont *, CachedFontBindingSet> bindingSets;
	std::vector<SpriteVertex> batchVerts;
	std::vector<uint32> batchIndices;
	uint32 lastDrawCalls = 0;
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

TextRenderer::TextRenderer()
    : impl_(std::make_unique<Impl>())
{
}

TextRenderer::~TextRenderer()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool TextRenderer::initialize(nvrhi::IDevice *device, const std::string &shaderDir)
{
	if (!device)
		return false;

	shutdown();
	impl_->device = device;

	std::string resolvedDir = shaderDir;
	if (resolvedDir.empty())
		resolvedDir = std::filesystem::exists("shaders/text_sdf.frag") ? "shaders" : (std::string(VERYA_SOURCE_DIR) + "/shaders");

	const std::string cacheDir = resolvedDir + "/.cache";
	impl_->vertShader = ShaderCompiler::loadShaderFromFile(device, ShaderStage::VERTEX, resolvedDir + "/sprite_gbuffer.vert", cacheDir);
	impl_->fragShader = ShaderCompiler::loadShaderFromFile(device, ShaderStage::FRAGMENT, resolvedDir + "/text_sdf.frag", cacheDir);
	if (!impl_->vertShader || !impl_->fragShader)
		return false;

	nvrhi::VertexAttributeDesc attrs[] = {
		nvrhi::VertexAttributeDesc().setName("aPos").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(SpriteVertex, pos)).setElementStride(sizeof(SpriteVertex)),
		nvrhi::VertexAttributeDesc().setName("aUV").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(SpriteVertex, uv)).setElementStride(sizeof(SpriteVertex)),
		nvrhi::VertexAttributeDesc().setName("aColor").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(SpriteVertex, color)).setElementStride(sizeof(SpriteVertex))
	};
	impl_->inputLayout = device->createInputLayout(attrs, 3);

	nvrhi::BindingLayoutDesc layoutDesc;
	layoutDesc.setVisibility(nvrhi::ShaderType::AllGraphics)
	    .setRegisterSpaceAndDescriptorSet(0)
	    .setBindingOffsets(nvrhi::VulkanBindingOffsets{ 0, 0, 0, 0 })
	    .addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0))
	    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(1))
	    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(2))
	    .addItem(nvrhi::BindingLayoutItem::Sampler(3));
	impl_->bindingLayout = device->createBindingLayout(layoutDesc);

	impl_->cameraCB = device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(TextCameraUBO), "TextRenderer_CB", 256));
	return impl_->inputLayout != nullptr && impl_->bindingLayout != nullptr && impl_->cameraCB != nullptr;
}

void TextRenderer::shutdown()
{
	if (!impl_)
		return;
	impl_->bindingSets.clear();
	impl_->batchVerts.clear();
	impl_->batchIndices.clear();
	impl_->pipeline = nullptr;
	impl_->cachedFb = nullptr;
	impl_->vertexBuffer = nullptr;
	impl_->indexBuffer = nullptr;
	impl_->vertCap = 0;
	impl_->idxCap = 0;
	impl_->cameraCB = nullptr;
	impl_->bindingLayout = nullptr;
	impl_->inputLayout = nullptr;
	impl_->vertShader = nullptr;
	impl_->fragShader = nullptr;
	impl_->device = nullptr;
}

void TextRenderer::submitBitmapText(
    Renderer2D &renderer,
    const BitmapFont &font,
    const std::string &utf8Text,
    const Vec2 &position,
    float fontSize,
    const Color &color,
    int16 layer,
    int16 depth,
    float maxWidth)
{
	if (!font.texture() || !font.texture()->isValid())
		return;

	const float scale = (font.lineHeight() > 0.0f) ? (fontSize / font.lineHeight()) : 1.0f;
	float cursorX = position.x;
	float cursorY = position.y;
	size_t idx = 0;
	const size_t len = utf8Text.size();

	while (idx < len)
	{
		const uint32 cp = SDFFont::nextCodepoint(utf8Text, idx);
		if (cp == '\n')
		{
			cursorX = position.x;
			cursorY -= font.lineHeight() * scale;
			continue;
		}
		const GlyphMetrics *gm = font.findGlyph(cp);
		if (!gm)
			continue;
		if (maxWidth > 0.0f && (cursorX - position.x + gm->advanceX * scale) > maxWidth)
		{
			cursorX = position.x;
			cursorY -= font.lineHeight() * scale;
		}
		if (gm->size.x > 0.0f && gm->size.y > 0.0f)
		{
			SpriteDrawItem item;
			item.size = gm->size * scale;
			item.pivot = Vec2(0.0f, 1.0f);
			item.position = Vec2(cursorX + gm->bearing.x * scale, cursorY - gm->bearing.y * scale);
			item.uvRect = gm->uvRect;
			item.tint = color;
			item.albedoTexture = font.texture()->handle();
			item.sampler = font.texture()->sampler();
			item.sortKey = SortKey::make(layer, depth, cursorY);
			renderer.submitSprite(item);
		}
		cursorX += gm->advanceX * scale;
	}
}

Vec2 TextRenderer::measureText(SDFFont &font, const std::string &utf8Text, float fontSize)
{
	if (!font.isLoaded())
		return Vec2(0.0f);

	const float baseH = std::max(1.0f, font.lineHeight());
	const float scale = fontSize / baseH;
	float curX = 0.0f;
	float maxX = 0.0f;
	float totalH = fontSize;

	size_t idx = 0;
	const size_t len = utf8Text.size();
	while (idx < len)
	{
		const uint32 cp = SDFFont::nextCodepoint(utf8Text, idx);
		if (cp == '\n')
		{
			maxX = std::max(maxX, curX);
			curX = 0.0f;
			totalH += fontSize;
			continue;
		}
		if (const GlyphMetrics *gm = font.getGlyph(cp))
			curX += gm->advanceX * scale;
	}
	maxX = std::max(maxX, curX);
	return Vec2(maxX, totalH);
}

void TextRenderer::beginSDFBatch()
{
	if (!impl_)
		return;
	impl_->batchVerts.clear();
	impl_->batchIndices.clear();
	impl_->lastDrawCalls = 0;
}

void TextRenderer::submitSDFText(
    SDFFont &font,
    const std::string &utf8Text,
    const Vec2 &position,
    float fontSize,
    const Color &color,
    float maxWidth)
{
	if (!impl_ || !font.isLoaded() || utf8Text.empty())
		return;

	const float baseH = std::max(1.0f, font.lineHeight());
	const float scale = fontSize / baseH;

	float cursorX = position.x;
	float cursorY = position.y;
	size_t idx = 0;
	const size_t len = utf8Text.size();

	while (idx < len)
	{
		const uint32 cp = SDFFont::nextCodepoint(utf8Text, idx);
		if (cp == '\n')
		{
			cursorX = position.x;
			cursorY -= fontSize;
			continue;
		}
		const GlyphMetrics *gm = font.getGlyph(cp);
		if (!gm)
			continue;

		if (maxWidth > 0.0f && (cursorX - position.x + gm->advanceX * scale) > maxWidth)
		{
			cursorX = position.x;
			cursorY -= fontSize;
		}

		if (gm->size.x > 0.0f && gm->size.y > 0.0f)
		{
			const float gx = cursorX + gm->bearing.x * scale;
			const float gyTop = cursorY - gm->bearing.y * scale;
			const float gyBot = gyTop - gm->size.y * scale;
			const float gxRight = gx + gm->size.x * scale;

			const float u0 = gm->uvRect.x;
			const float u1 = gm->uvRect.x + gm->uvRect.w;
			const float vTop = gm->uvRect.y;
			const float vBot = gm->uvRect.y + gm->uvRect.h;

			const uint32 baseV = static_cast<uint32>(impl_->batchVerts.size());
			impl_->batchVerts.push_back({ Vec2(gx, gyBot), Vec2(u0, vBot), color });
			impl_->batchVerts.push_back({ Vec2(gxRight, gyBot), Vec2(u1, vBot), color });
			impl_->batchVerts.push_back({ Vec2(gxRight, gyTop), Vec2(u1, vTop), color });
			impl_->batchVerts.push_back({ Vec2(gx, gyTop), Vec2(u0, vTop), color });

			impl_->batchIndices.push_back(baseV + 0);
			impl_->batchIndices.push_back(baseV + 1);
			impl_->batchIndices.push_back(baseV + 2);
			impl_->batchIndices.push_back(baseV + 2);
			impl_->batchIndices.push_back(baseV + 3);
			impl_->batchIndices.push_back(baseV + 0);
		}
		cursorX += gm->advanceX * scale;
	}
}

void TextRenderer::flushSDFBatch(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    nvrhi::IFramebuffer *targetFramebuffer,
    const Camera2D &camera,
    SDFFont &font)
{
	if (!impl_ || !impl_->device || !cmdList || !targetFramebuffer || !font.isLoaded())
		return;
	if (impl_->batchVerts.empty() || impl_->batchIndices.empty())
		return;
	if (!font.syncGpuTexture(device, cmdList))
		return;

	const uint32 neededV = static_cast<uint32>(impl_->batchVerts.size());
	const uint32 neededI = static_cast<uint32>(impl_->batchIndices.size());
	if (neededV > impl_->vertCap)
	{
		impl_->vertCap = std::max(neededV, 2048u);
		nvrhi::BufferDesc d;
		d.byteSize = static_cast<uint64>(impl_->vertCap) * sizeof(SpriteVertex);
		d.isVertexBuffer = true;
		d.debugName = "TextRenderer_VB";
		d.initialState = nvrhi::ResourceStates::VertexBuffer;
		d.keepInitialState = true;
		impl_->vertexBuffer = impl_->device->createBuffer(d);
	}
	if (neededI > impl_->idxCap)
	{
		impl_->idxCap = std::max(neededI, 4096u);
		nvrhi::BufferDesc d;
		d.byteSize = static_cast<uint64>(impl_->idxCap) * sizeof(uint32);
		d.isIndexBuffer = true;
		d.debugName = "TextRenderer_IB";
		d.initialState = nvrhi::ResourceStates::IndexBuffer;
		d.keepInitialState = true;
		impl_->indexBuffer = impl_->device->createBuffer(d);
	}

	if (!impl_->pipeline || impl_->cachedFb != targetFramebuffer)
	{
		nvrhi::GraphicsPipelineDesc psoDesc;
		psoDesc.primType = nvrhi::PrimitiveType::TriangleList;
		psoDesc.inputLayout = impl_->inputLayout;
		psoDesc.VS = impl_->vertShader;
		psoDesc.PS = impl_->fragShader;
		psoDesc.bindingLayouts = { impl_->bindingLayout };
		psoDesc.renderState.depthStencilState.depthTestEnable = false;
		psoDesc.renderState.depthStencilState.depthWriteEnable = false;
		psoDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;

		auto &rt0 = psoDesc.renderState.blendState.targets[0];
		rt0.blendEnable = true;
		rt0.srcBlend = nvrhi::BlendFactor::SrcAlpha;
		rt0.destBlend = nvrhi::BlendFactor::InvSrcAlpha;
		rt0.blendOp = nvrhi::BlendOp::Add;
		rt0.srcBlendAlpha = nvrhi::BlendFactor::One;
		rt0.destBlendAlpha = nvrhi::BlendFactor::InvSrcAlpha;
		rt0.blendOpAlpha = nvrhi::BlendOp::Add;

		impl_->pipeline = impl_->device->createGraphicsPipeline(psoDesc, targetFramebuffer->getFramebufferInfo());
		impl_->cachedFb = targetFramebuffer;
	}

	cmdList->writeBuffer(impl_->vertexBuffer, impl_->batchVerts.data(), impl_->batchVerts.size() * sizeof(SpriteVertex));
	cmdList->writeBuffer(impl_->indexBuffer, impl_->batchIndices.data(), impl_->batchIndices.size() * sizeof(uint32));
	TextCameraUBO ubo{ camera.viewProjectionMatrix() };
	cmdList->writeBuffer(impl_->cameraCB, &ubo, sizeof(ubo));

	nvrhi::ITexture *fontTex = font.gpuTexture().handle();
	CachedFontBindingSet &cached = impl_->bindingSets[&font];
	if (!cached.bs || cached.tex != fontTex)
	{
		nvrhi::BindingSetDesc bsDesc;
		bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, impl_->cameraCB));
		bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, fontTex));
		bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, fontTex));
		bsDesc.addItem(nvrhi::BindingSetItem::Sampler(3, font.gpuTexture().sampler()));
		cached.tex = fontTex;
		cached.bs = impl_->device->createBindingSet(bsDesc, impl_->bindingLayout);
	}

	const auto &fbInfo = targetFramebuffer->getFramebufferInfo();
	nvrhi::GraphicsState state;
	state.pipeline = impl_->pipeline;
	state.framebuffer = targetFramebuffer;
	state.viewport.addViewport(nvrhi::Viewport(static_cast<float>(fbInfo.width), static_cast<float>(fbInfo.height)));
	state.viewport.addScissorRect(nvrhi::Rect(0, static_cast<int>(fbInfo.width), 0, static_cast<int>(fbInfo.height)));
	state.bindings = { cached.bs.Get() };
	state.vertexBuffers = {
		{ impl_->vertexBuffer, 0, 0 }
	};
	state.indexBuffer = { impl_->indexBuffer, nvrhi::Format::R32_UINT, 0 };
	cmdList->setGraphicsState(state);

	nvrhi::DrawArguments args;
	args.vertexCount = neededI;
	cmdList->drawIndexed(args);
	impl_->lastDrawCalls = 1;
}

void TextRenderer::drawSDFText(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    nvrhi::IFramebuffer *targetFramebuffer,
    const Camera2D &camera,
    SDFFont &font,
    const std::string &utf8Text,
    const Vec2 &position,
    float fontSize,
    const Color &color,
    float maxWidth)
{
	beginSDFBatch();
	submitSDFText(font, utf8Text, position, fontSize, color, maxWidth);
	flushSDFBatch(device, cmdList, targetFramebuffer, camera, font);
}

uint32 TextRenderer::lastDrawCalls() const
{
	return impl_ ? impl_->lastDrawCalls : 0;
}

}
