#include <verya/graphics/Lighting2D.h>
#include <verya/core/Log.h>
#include <verya/rhi/ShaderCompiler.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unordered_map>

namespace verya {

namespace {

struct LightingBindingKey
{
	nvrhi::ITexture *albedo = nullptr;
	nvrhi::ITexture *normal = nullptr;
	nvrhi::ITexture *shadowMask = nullptr;
	nvrhi::ITexture *lightmap = nullptr;

	bool operator==(const LightingBindingKey &o) const
	{
		return albedo == o.albedo && normal == o.normal && shadowMask == o.shadowMask && lightmap == o.lightmap;
	}
};

struct LightingBindingKeyHash
{
	size_t operator()(const LightingBindingKey &k) const noexcept
	{
		size_t h = std::hash<const void *>{}(k.albedo);
		h ^= std::hash<const void *>{}(k.normal) * 0x9e3779b97f4a7c15ULL;
		h ^= std::hash<const void *>{}(k.shadowMask) * 0xbf58476d1ce4e5b9ULL;
		h ^= std::hash<const void *>{}(k.lightmap) * 0x94d049bb133111ebULL;
		return h;
	}
};

struct LightGpuEntry
{
	Vec4 posRadiusType;
	Vec4 colorIntensity;
	Vec4 dirConeZ;
	Vec4 extra;
};

struct LightingUBOData
{
	Vec4 ambientColorIntensity;
	Vec4 cameraBounds;
	Vec4 flags;
	LightGpuEntry lights[Lighting2DPass::MAX_LIGHTS];
};

}

struct Lighting2DPass::Impl
{
	nvrhi::IDevice *device = nullptr;
	nvrhi::ShaderHandle vertShader;
	nvrhi::ShaderHandle fragShader;
	nvrhi::BindingLayoutHandle bindingLayout;
	nvrhi::BufferHandle ubo;
	nvrhi::SamplerHandle sampler;
	nvrhi::IFramebuffer *cachedFb = nullptr;
	nvrhi::GraphicsPipelineHandle pipeline;
	std::unordered_map<LightingBindingKey, nvrhi::BindingSetHandle, LightingBindingKeyHash> bindingSets;
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Lighting2DPass::Lighting2DPass()
    : impl_(std::make_unique<Impl>())
{
}

Lighting2DPass::~Lighting2DPass()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool Lighting2DPass::initialize(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const std::string &shaderDir)
{
	if (!device || !cmdList)
		return false;

	shutdown();
	impl_->device = device;

	impl_->vertShader = ShaderCompiler::loadShader(device, ShaderStage::VERTEX, "fullscreen.vert", shaderDir);
	impl_->fragShader = ShaderCompiler::loadShader(device, ShaderStage::FRAGMENT, "lighting_2d.frag", shaderDir);
	if (!impl_->vertShader || !impl_->fragShader)
		return false;

	nvrhi::BindingLayoutDesc layoutDesc;
	layoutDesc.setVisibility(nvrhi::ShaderType::AllGraphics)
	    .setRegisterSpaceAndDescriptorSet(0)
	    .setBindingOffsets(nvrhi::VulkanBindingOffsets{ 0, 0, 0, 0 })
	    .addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0))
	    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(1))
	    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(2))
	    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(3))
	    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(4))
	    .addItem(nvrhi::BindingLayoutItem::Sampler(5));
	impl_->bindingLayout = device->createBindingLayout(layoutDesc);

	impl_->ubo = device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(LightingUBOData), "Lighting2D_UBO", 64));

	nvrhi::SamplerDesc sDesc;
	sDesc.setAllFilters(true);
	sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
	impl_->sampler = device->createSampler(sDesc);

	if (!defaultWhiteTex_.createSolidColor(device, cmdList, 255, 255, 255, 255, "LightingDefaultWhite"))
		return false;

	return impl_->bindingLayout != nullptr && impl_->ubo != nullptr && impl_->sampler != nullptr;
}

void Lighting2DPass::invalidateTargets()
{
	if (!impl_)
		return;
	impl_->bindingSets.clear();
	impl_->pipeline = nullptr;
	impl_->cachedFb = nullptr;
}

void Lighting2DPass::shutdown()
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
	defaultWhiteTex_ = Texture2D();
}

void Lighting2DPass::render(
    nvrhi::ICommandList *cmdList,
    const Scene &scene,
    const Camera2D &camera,
    nvrhi::ITexture *albedoTex,
    nvrhi::ITexture *normalTex,
    nvrhi::ITexture *shadowMaskTex,
    nvrhi::IFramebuffer *targetFramebuffer,
    nvrhi::ITexture *optionalLightmap,
    float shadowStrength)
{
	if (!impl_->device || !cmdList || !albedoTex || !normalTex || !targetFramebuffer)
		return;

	LightingUBOData ubo{};
	const LightingEnvironment &env = scene.lighting();
	ubo.ambientColorIntensity = Vec4(env.ambientColor.r, env.ambientColor.g, env.ambientColor.b, env.ambientIntensity);

	const Rectf bounds = camera.worldBounds();
	ubo.cameraBounds = Vec4(bounds.x, bounds.y, bounds.w, bounds.h);

	uint32 lightCount = 0;
	const Registry &reg = scene.registry();
	reg.each<Light2DComponent>([&](Entity entity, const Light2DComponent &light) {
		if (!light.enabled || lightCount >= MAX_LIGHTS)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(entity))
		{
			if (!tag->active)
				return;
		}
		const WorldTransform2DComponent *wt = reg.tryGet<WorldTransform2DComponent>(entity);
		if (wt && !wt->activeInHierarchy)
			return;
		const auto *tr = reg.tryGet<Transform2DComponent>(entity);
		Vec2 pos(0.0f);
		float rotDeg = 0.0f;
		if (wt)
		{
			pos = wt->position;
			rotDeg = wt->rotationDeg;
		}
		else if (reg.has<HierarchyComponent>(entity))
		{
			const WorldTransform2DComponent comp = scene.computeWorldTransform(entity);
			if (!comp.activeInHierarchy)
				return;
			pos = comp.position;
			rotDeg = comp.rotationDeg;
		}
		else if (tr)
		{
			pos = tr->position;
			rotDeg = tr->rotationDeg;
		}

		// D3 Light frustum culling for point/spot lights
		if (light.type != Light2DType::DIRECTIONAL)
		{
			const float r = std::max(0.0f, light.radius);
			if ((pos.x + r) < bounds.x || (pos.x - r) > (bounds.x + bounds.w) ||
			    (pos.y + r) < bounds.y || (pos.y - r) > (bounds.y + bounds.h))
				return;
		}

		const float dirLen = glm::length(light.direction);
		Vec2 normDir = (dirLen > 0.0001f) ? (light.direction / dirLen) : Vec2(0.0f, -1.0f);
		if (std::abs(rotDeg) > 0.001f)
		{
			const float rad = rotDeg * DEG_TO_RAD;
			const float cs = std::cos(rad);
			const float sn = std::sin(rad);
			normDir = Vec2(normDir.x * cs - normDir.y * sn, normDir.x * sn + normDir.y * cs);
		}

		LightGpuEntry &entry = ubo.lights[lightCount++];
		entry.posRadiusType = Vec4(pos.x, pos.y, light.radius, static_cast<float>(light.type));
		entry.colorIntensity = Vec4(light.color.r, light.color.g, light.color.b, light.intensity);
		entry.dirConeZ = Vec4(
		    normDir.x,
		    normDir.y,
		    std::cos(light.innerConeDeg * DEG_TO_RAD),
		    std::cos(light.outerConeDeg * DEG_TO_RAD));
		entry.extra = Vec4(light.lightZ, light.castShadows ? 1.0f : 0.0f, 0.0f, 0.0f);
	});

	ubo.flags = Vec4(
	    static_cast<float>(lightCount),
	    optionalLightmap ? 1.0f : 0.0f,
	    env.caveMode ? 1.0f : 0.0f,
	    shadowStrength);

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

	nvrhi::ITexture *resolvedShadow = shadowMaskTex ? shadowMaskTex : defaultWhiteTex_.handle();
	nvrhi::ITexture *resolvedLightmap = optionalLightmap ? optionalLightmap : defaultWhiteTex_.handle();
	const LightingBindingKey bsKey{ albedoTex, normalTex, resolvedShadow, resolvedLightmap };
	auto bsIt = impl_->bindingSets.find(bsKey);
	nvrhi::IBindingSet *bs = nullptr;
	if (bsIt != impl_->bindingSets.end())
	{
		bs = bsIt->second.Get();
	}
	else
	{
		nvrhi::BindingSetDesc bsDesc;
		bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, impl_->ubo));
		bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, albedoTex));
		bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
		bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, resolvedShadow));
		bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, resolvedLightmap));
		bsDesc.addItem(nvrhi::BindingSetItem::Sampler(5, impl_->sampler));
		nvrhi::BindingSetHandle created = impl_->device->createBindingSet(bsDesc, impl_->bindingLayout);
		impl_->bindingSets[bsKey] = created;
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

Vec3 Lighting2DPass::evaluateLightAtPoint(
    const Light2DComponent &light,
    const Vec2 &lightPos,
    const Vec2 &surfacePos,
    const Vec3 &surfaceNormal)
{
	if (!light.enabled)
		return Vec3(0.0f);

	const Vec3 N = glm::normalize(surfaceNormal);
	float atten = 1.0f;
	Vec3 L(0.0f, 0.0f, 1.0f);

	if (light.type == Light2DType::DIRECTIONAL)
	{
		const float dl = glm::length(light.direction);
		const Vec2 nd = (dl > 0.0001f) ? (light.direction / dl) : Vec2(0.0f, -1.0f);
		L = glm::normalize(Vec3(-nd.x, -nd.y, std::max(light.lightZ, 0.35f)));
	}
	else
	{
		const Vec2 toLight = lightPos - surfacePos;
		const float dist = glm::length(toLight);
		const float radius = std::max(light.radius, 0.001f);
		if (dist >= radius)
			return Vec3(0.0f);

		const float normDist = dist / radius;
		atten = std::clamp(1.0f - normDist * normDist, 0.0f, 1.0f);
		atten *= atten;

		if (light.type == Light2DType::SPOT && dist > 0.0001f)
		{
			const Vec2 dirToFrag = glm::normalize(-toLight);
			const Vec2 spotDir = glm::normalize(light.direction);
			const float theta = glm::dot(dirToFrag, spotDir);
			const float innerCos = std::cos(light.innerConeDeg * DEG_TO_RAD);
			const float outerCos = std::cos(light.outerConeDeg * DEG_TO_RAD);
			const float eps = std::max(innerCos - outerCos, 0.0001f);
			atten *= std::clamp((theta - outerCos) / eps, 0.0f, 1.0f);
		}

		L = glm::normalize(Vec3(toLight.x, toLight.y, light.lightZ));
	}

	const float ndotl = std::max(glm::dot(N, L), 0.0f);
	return Vec3(light.color.r, light.color.g, light.color.b) * light.intensity * ndotl * atten;
}

}
