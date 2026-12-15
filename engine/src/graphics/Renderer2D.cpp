#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <verya/graphics/Renderer2D.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#include <verya/rhi/ShaderCompiler.h>
#include <nvrhi/utils.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>

namespace verya {

namespace {

struct CameraUBO
{
	Mat4 viewProj;
};

struct BindingKey
{
	nvrhi::ITexture *albedo = nullptr;
	nvrhi::ITexture *normal = nullptr;
	nvrhi::ISampler *sampler = nullptr;

	bool operator==(const BindingKey &other) const
	{
		return albedo == other.albedo && normal == other.normal && sampler == other.sampler;
	}
};

struct BindingKeyHash
{
	size_t operator()(const BindingKey &k) const noexcept
	{
		const size_t h1 = std::hash<const void *>{}(k.albedo);
		const size_t h2 = std::hash<const void *>{}(k.normal);
		const size_t h3 = std::hash<const void *>{}(k.sampler);
		return h1 ^ (h2 * 0x9e3779b97f4a7c15ULL) ^ (h3 * 0xbf58476d1ce4e5b9ULL);
	}
};

}

struct Renderer2D::Impl
{
	nvrhi::IDevice *device = nullptr;

	nvrhi::ShaderHandle vertShader;
	nvrhi::ShaderHandle fragShader;
	nvrhi::ShaderHandle mrtFragShader;
	nvrhi::InputLayoutHandle inputLayout;
	nvrhi::BindingLayoutHandle bindingLayout;

	nvrhi::BufferHandle cameraCB;
	nvrhi::BufferHandle vertexBuffer;
	nvrhi::BufferHandle indexBuffer;
	uint32 vertexCapacity = 0;
	uint32 indexCapacity = 0;
	uint32 uploadedIndexCount = 0;

	struct PipelineKey
	{
		nvrhi::IFramebuffer *fb = nullptr;
		bool additive = false;
		bool mrt = false;

		bool operator==(const PipelineKey &o) const
		{
			return fb == o.fb && additive == o.additive && mrt == o.mrt;
		}
	};

	struct PipelineKeyHash
	{
		size_t operator()(const PipelineKey &k) const noexcept
		{
			return std::hash<const void *>{}(k.fb) ^ (static_cast<size_t>(k.additive) << 1) ^ (static_cast<size_t>(k.mrt) << 2);
		}
	};

	std::unordered_map<PipelineKey, nvrhi::GraphicsPipelineHandle, PipelineKeyHash> pipelines;
	std::unordered_map<BindingKey, nvrhi::BindingSetHandle, BindingKeyHash> bindingSets;

	bool ensureBuffers(nvrhi::ICommandList *cmd, uint32 neededVerts, uint32 neededIndices)
	{
		if (neededVerts > vertexCapacity)
		{
			vertexCapacity = std::max(neededVerts, 4096u);
			nvrhi::BufferDesc vbDesc;
			vbDesc.byteSize = static_cast<uint64>(vertexCapacity) * sizeof(SpriteVertex);
			vbDesc.isVertexBuffer = true;
			vbDesc.debugName = "Renderer2D_VB";
			vbDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
			vbDesc.keepInitialState = true;
			vertexBuffer = device->createBuffer(vbDesc);
		}

		if (neededIndices > indexCapacity)
		{
			indexCapacity = std::max(neededIndices, 6144u);
			nvrhi::BufferDesc ibDesc;
			ibDesc.byteSize = static_cast<uint64>(indexCapacity) * sizeof(uint32);
			ibDesc.isIndexBuffer = true;
			ibDesc.debugName = "Renderer2D_IB";
			ibDesc.initialState = nvrhi::ResourceStates::IndexBuffer;
			ibDesc.keepInitialState = true;
			indexBuffer = device->createBuffer(ibDesc);
			uploadedIndexCount = 0;
		}
		(void)cmd;
		return vertexBuffer != nullptr && indexBuffer != nullptr;
	}

	nvrhi::IGraphicsPipeline *getOrCreatePipeline(nvrhi::IFramebuffer *fb, bool additive, bool mrt)
	{
		const PipelineKey key{ fb, additive, mrt };
		auto it = pipelines.find(key);
		if (it != pipelines.end())
			return it->second.Get();

		nvrhi::GraphicsPipelineDesc psoDesc;
		psoDesc.primType = nvrhi::PrimitiveType::TriangleList;
		psoDesc.inputLayout = inputLayout;
		psoDesc.VS = vertShader;
		psoDesc.PS = mrt ? mrtFragShader : fragShader;
		psoDesc.bindingLayouts = { bindingLayout };

		// Pure 2D hard boundary: NEVER enable depth testing or depth writing
		psoDesc.renderState.depthStencilState.depthTestEnable = false;
		psoDesc.renderState.depthStencilState.depthWriteEnable = false;
		psoDesc.renderState.depthStencilState.stencilEnable = false;
		psoDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;

		auto &rt0 = psoDesc.renderState.blendState.targets[0];
		rt0.blendEnable = true;
		rt0.srcBlend = nvrhi::BlendFactor::SrcAlpha;
		rt0.destBlend = additive ? nvrhi::BlendFactor::One : nvrhi::BlendFactor::InvSrcAlpha;
		rt0.blendOp = nvrhi::BlendOp::Add;
		rt0.srcBlendAlpha = nvrhi::BlendFactor::One;
		rt0.destBlendAlpha = nvrhi::BlendFactor::InvSrcAlpha;
		rt0.blendOpAlpha = nvrhi::BlendOp::Add;

		if (mrt)
		{
			auto &rt1 = psoDesc.renderState.blendState.targets[1];
			rt1.blendEnable = false;
		}

		nvrhi::GraphicsPipelineHandle pso = device->createGraphicsPipeline(psoDesc, fb->getFramebufferInfo());
		pipelines[key] = pso;
		return pso.Get();
	}

	nvrhi::IBindingSet *getOrCreateBindingSet(nvrhi::ITexture *albedo, nvrhi::ITexture *normal, nvrhi::ISampler *sampler)
	{
		const BindingKey key{ albedo, normal, sampler };
		auto it = bindingSets.find(key);
		if (it != bindingSets.end())
			return it->second.Get();

		nvrhi::BindingSetDesc bsDesc;
		bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, cameraCB));
		bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, albedo));
		bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normal));
		bsDesc.addItem(nvrhi::BindingSetItem::Sampler(3, sampler));

		nvrhi::BindingSetHandle bs = device->createBindingSet(bsDesc, bindingLayout);
		bindingSets[key] = bs;
		return bs.Get();
	}
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Renderer2D::Renderer2D()
    : impl_(std::make_unique<Impl>())
{
}

Renderer2D::~Renderer2D()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool Renderer2D::initialize(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const std::string &shaderDir)
{
	if (!device || !cmdList)
		return false;

	shutdown();
	impl_->device = device;

	impl_->vertShader = ShaderCompiler::loadShader(device, ShaderStage::VERTEX, "sprite_gbuffer.vert", shaderDir);
	impl_->fragShader = ShaderCompiler::loadShader(device, ShaderStage::FRAGMENT, "sprite_gbuffer.frag", shaderDir);
	impl_->mrtFragShader = ShaderCompiler::loadShader(device, ShaderStage::FRAGMENT, "sprite_mrt.frag", shaderDir);

	if (!impl_->vertShader || !impl_->fragShader || !impl_->mrtFragShader)
	{
		VERYA_LOG_ERROR("Renderer2D", "Failed to load sprite shaders");
		shutdown();
		return false;
	}

	nvrhi::VertexAttributeDesc attrs[] = {
		nvrhi::VertexAttributeDesc()
		    .setName("aPos")
		    .setFormat(nvrhi::Format::RG32_FLOAT)
		    .setOffset(offsetof(SpriteVertex, pos))
		    .setElementStride(sizeof(SpriteVertex)),
		nvrhi::VertexAttributeDesc()
		    .setName("aUV")
		    .setFormat(nvrhi::Format::RG32_FLOAT)
		    .setOffset(offsetof(SpriteVertex, uv))
		    .setElementStride(sizeof(SpriteVertex)),
		nvrhi::VertexAttributeDesc()
		    .setName("aColor")
		    .setFormat(nvrhi::Format::RGBA32_FLOAT)
		    .setOffset(offsetof(SpriteVertex, color))
		    .setElementStride(sizeof(SpriteVertex))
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

	nvrhi::BufferDesc cbDesc = nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(CameraUBO), "Renderer2D_CameraCB", 128);
	impl_->cameraCB = device->createBuffer(cbDesc);

	if (!whiteTex_.createSolidColor(device, cmdList, 255, 255, 255, 255, "DefaultWhite"))
		return false;
	if (!flatNormalTex_.createSolidColor(device, cmdList, 128, 128, 255, 255, "DefaultFlatNormal"))
		return false;

	return impl_->inputLayout != nullptr && impl_->bindingLayout != nullptr && impl_->cameraCB != nullptr;
}

void Renderer2D::invalidateTargets()
{
	if (!impl_)
		return;
	impl_->pipelines.clear();
	impl_->bindingSets.clear();
}

void Renderer2D::shutdown()
{
	if (!impl_)
		return;
	impl_->pipelines.clear();
	impl_->bindingSets.clear();
	impl_->cameraCB = nullptr;
	impl_->vertexBuffer = nullptr;
	impl_->indexBuffer = nullptr;
	impl_->vertexCapacity = 0;
	impl_->indexCapacity = 0;
	impl_->uploadedIndexCount = 0;
	impl_->bindingLayout = nullptr;
	impl_->inputLayout = nullptr;
	impl_->vertShader = nullptr;
	impl_->fragShader = nullptr;
	impl_->mrtFragShader = nullptr;
	impl_->device = nullptr;
	whiteTex_ = Texture2D();
	flatNormalTex_ = Texture2D();
}

bool Renderer2D::isInitialized() const
{
	return impl_ && impl_->device != nullptr && impl_->bindingLayout != nullptr;
}

void Renderer2D::beginScene(const Camera2D &camera)
{
	activeCamera_ = camera;
	batch_.clear();
}

void Renderer2D::submitSprite(const SpriteDrawItem &item)
{
	SpriteDrawItem resolved = item;
	if (!resolved.albedoTexture)
		resolved.albedoTexture = whiteTex_.handle();
	if (!resolved.normalTexture)
		resolved.normalTexture = flatNormalTex_.handle();
	if (!resolved.sampler)
		resolved.sampler = whiteTex_.sampler();
	batch_.submit(resolved);
}

void Renderer2D::submitScene(const Scene &scene, const TextureResolverFn &resolver)
{
	const Registry &reg = scene.registry();
	const Rectf bounds = activeCamera_.worldBounds();
	// Pad bounds slightly to handle rotated camera/sprite envelopes safely
	const float rotPad = (std::abs(activeCamera_.rotationDeg()) > 0.01f) ? (std::max(bounds.w, bounds.h) * 0.35f) : 0.0f;
	const float minViewX = bounds.x - rotPad;
	const float minViewY = bounds.y - rotPad;
	const float maxViewX = bounds.x + bounds.w + rotPad;
	const float maxViewY = bounds.y + bounds.h + rotPad;
	uint32 culled = 0;

	reg.each<SpriteComponent>([&](Entity entity, const SpriteComponent &spr) {
		if (!spr.visible)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(entity))
		{
			if (!tag->active)
				return;
		}
		const WorldTransform2DComponent *wt = reg.tryGet<WorldTransform2DComponent>(entity);
		const Transform2DComponent *tr = reg.tryGet<Transform2DComponent>(entity);
		if (!wt && !tr)
			return;
		if (wt && !wt->activeInHierarchy)
			return;

		WorldTransform2DComponent computedWt;
		if (!wt && reg.has<HierarchyComponent>(entity))
		{
			computedWt = scene.computeWorldTransform(entity);
			wt = &computedWt;
			if (!wt->activeInHierarchy)
				return;
		}

		const Vec2 worldPos = wt ? wt->position : tr->position;
		const float worldRot = wt ? wt->rotationDeg : tr->rotationDeg;
		const Vec2 worldScale = wt ? wt->scale : tr->scale;

		const auto *ph = reg.tryGet<PseudoHeightComponent>(entity);
		const float zOffset = ph ? ph->zOffset : 0.0f;

		if (frustumCullEnabled_)
		{
			const float hScale = ph ? (1.0f + std::max(0.0f, zOffset) * ph->heightScaleFactor) : 1.0f;
			const float maxExtent = 0.85f * std::max(std::abs(spr.size.x * worldScale.x), std::abs(spr.size.y * worldScale.y)) * hScale;
			const float cx = worldPos.x;
			const float cy = worldPos.y + zOffset;
			if ((cx + maxExtent) < minViewX || (cx - maxExtent) > maxViewX ||
			    (cy + maxExtent) < minViewY || (cy - maxExtent) > maxViewY)
			{
				++culled;
				return;
			}
		}

		SpriteDrawItem item;
		item.position = worldPos;
		item.rotationDeg = worldRot;
		item.scale = worldScale;
		item.size = spr.size;
		item.pivot = spr.pivot;
		item.tint = spr.tint;
		item.uvRect = spr.uvRect;
		item.flipX = spr.flipX;
		item.flipY = spr.flipY;
		item.additive = spr.additive;
		item.useNineSlice = spr.useNineSlice;
		item.nineSlice = spr.nineSlice;

		if (ph)
		{
			item.zOffset = ph->zOffset;
			item.heightScaleFactor = ph->heightScaleFactor;
		}

		if (resolver)
		{
			const ResolvedSpriteTextures tex = resolver(spr.texture, spr.normalMap);
			item.albedoTexture = tex.albedo;
			item.normalTexture = tex.normal;
			item.sampler = tex.sampler;
			item.texturePixelSize = tex.pixelSize;
		}

		item.sortKey = SortKey::make(spr.layer, spr.depth, worldPos.y + spr.ySortOffset);
		submitSprite(item);
	});
	batch_.setCulledCount(culled);
}

void Renderer2D::flush(
    nvrhi::ICommandList *cmdList,
    nvrhi::IFramebuffer *targetFramebuffer,
    bool clearTarget,
    const Color &clearColor,
    bool mrtMode)
{
	if (!isInitialized() || !cmdList || !targetFramebuffer)
		return;

	batch_.buildBatches();

	if (clearTarget)
	{
		nvrhi::utils::ClearColorAttachment(cmdList, targetFramebuffer, 0, nvrhi::Color(clearColor.r, clearColor.g, clearColor.b, clearColor.a));
		if (mrtMode)
			nvrhi::utils::ClearColorAttachment(cmdList, targetFramebuffer, 1, nvrhi::Color(0.5f, 0.5f, 1.0f, 1.0f));
	}

	const auto &verts = batch_.vertices();
	const auto &idxs = batch_.indices();
	const auto &batches = batch_.batches();
	if (verts.empty() || idxs.empty() || batches.empty())
		return;

	if (!impl_->ensureBuffers(cmdList, static_cast<uint32>(verts.size()), static_cast<uint32>(idxs.size())))
		return;

	cmdList->writeBuffer(impl_->vertexBuffer, verts.data(), verts.size() * sizeof(SpriteVertex));
	const uint32 neededIdxCount = static_cast<uint32>(idxs.size());
	if (neededIdxCount > impl_->uploadedIndexCount)
	{
		cmdList->writeBuffer(impl_->indexBuffer, idxs.data(), static_cast<size_t>(neededIdxCount) * sizeof(uint32));
		impl_->uploadedIndexCount = neededIdxCount;
	}

	CameraUBO ubo;
	ubo.viewProj = activeCamera_.viewProjectionMatrix();
	cmdList->writeBuffer(impl_->cameraCB, &ubo, sizeof(ubo));

	const auto &fbInfo = targetFramebuffer->getFramebufferInfo();
	const nvrhi::Viewport vp(static_cast<float>(fbInfo.width), static_cast<float>(fbInfo.height));
	const nvrhi::Rect scissor(0, static_cast<int>(fbInfo.width), 0, static_cast<int>(fbInfo.height));

	for (const SpriteDrawBatch &b : batches)
	{
		nvrhi::IGraphicsPipeline *pso = impl_->getOrCreatePipeline(targetFramebuffer, b.additive, mrtMode);
		nvrhi::IBindingSet *bs = impl_->getOrCreateBindingSet(b.albedoTexture, b.normalTexture, b.sampler);

		nvrhi::GraphicsState state;
		state.pipeline = pso;
		state.framebuffer = targetFramebuffer;
		state.viewport.addViewport(vp);
		state.viewport.addScissorRect(scissor);
		state.bindings = { bs };
		state.vertexBuffers = {
			{ impl_->vertexBuffer, 0, 0 }
		};
		state.indexBuffer = { impl_->indexBuffer, nvrhi::Format::R32_UINT, 0 };

		cmdList->setGraphicsState(state);

		nvrhi::DrawArguments args;
		args.vertexCount = b.indexCount;
		args.startIndexLocation = b.indexOffset;
		cmdList->drawIndexed(args);
	}
}

bool Renderer2D::saveRenderTargetPNG(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const RenderTarget2D &rt, const std::string &pngPath)
{
	std::vector<uint8> pixels;
	if (!rt.readbackRGBA8(device, cmdList, pixels))
		return false;

	std::error_code ec;
	const std::filesystem::path nativePath = Paths::fromUtf8(pngPath);
	const std::filesystem::path parent = nativePath.parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, ec);

	int len = 0;
	unsigned char *pngBytes = stbi_write_png_to_mem(pixels.data(), static_cast<int>(rt.width() * 4), static_cast<int>(rt.width()), static_cast<int>(rt.height()), 4, &len);
	if (!pngBytes || len <= 0)
		return false;

	std::ofstream out(nativePath, std::ios::out | std::ios::binary);
	if (out.is_open())
		out.write(reinterpret_cast<const char *>(pngBytes), len);
	STBIW_FREE(pngBytes);
	return out.good();
}

}
