#include <verya/graphics/Shadow2D.h>
#include <verya/core/Log.h>
#include <verya/rhi/ShaderCompiler.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <cmath>
#include <filesystem>

namespace verya {

namespace {

struct ShadowVertex
{
	Vec2 pos;
	Color color;
};

struct ShadowCameraUBO
{
	Mat4 viewProj;
};

}

struct Shadow2DSystem::Impl
{
	nvrhi::IDevice *device = nullptr;
	nvrhi::ShaderHandle vertShader;
	nvrhi::ShaderHandle fragShader;
	nvrhi::InputLayoutHandle inputLayout;
	nvrhi::BindingLayoutHandle bindingLayout;
	nvrhi::BindingSetHandle bindingSet;
	nvrhi::BufferHandle cameraCB;
	nvrhi::BufferHandle vertexBuffer;
	uint32 vertexCapacity = 0;
	nvrhi::IFramebuffer *cachedFb = nullptr;
	nvrhi::GraphicsPipelineHandle pipeline;
	std::vector<Vec2> scratchTriPositions;
	std::vector<Vec2> scratchWorldPoly;
	std::vector<ShadowVertex> scratchVerts;
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Shadow2DSystem::Shadow2DSystem()
    : impl_(std::make_unique<Impl>())
{
}

Shadow2DSystem::~Shadow2DSystem()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void PseudoHeightSystem::update(Scene &scene, float dt)
{
	if (dt <= 0.0f)
		return;

	scene.registry().each<PseudoHeightComponent>([dt](Entity, PseudoHeightComponent &ph) {
		if (ph.grounded && std::abs(ph.zVelocity) < 0.001f && ph.zOffset <= 0.0f)
			return;

		ph.zVelocity += ph.gravityZ * dt;
		ph.zOffset += ph.zVelocity * dt;
		if (ph.zOffset <= 0.0f)
		{
			ph.zOffset = 0.0f;
			if (ph.zVelocity < -40.0f && ph.bounceRestitution > 0.0f)
			{
				ph.zVelocity = -ph.zVelocity * ph.bounceRestitution;
				ph.grounded = false;
			}
			else
			{
				ph.zVelocity = 0.0f;
				ph.grounded = true;
			}
		}
		else
		{
			ph.grounded = false;
		}
	});
}

bool Shadow2DSystem::initialize(nvrhi::IDevice *device, const std::string &shaderDir)
{
	if (!device)
		return false;

	shutdown();
	impl_->device = device;

	impl_->vertShader = ShaderCompiler::loadShader(device, ShaderStage::VERTEX, "shadow_occluder.vert", shaderDir);
	impl_->fragShader = ShaderCompiler::loadShader(device, ShaderStage::FRAGMENT, "shadow_occluder.frag", shaderDir);
	if (!impl_->vertShader || !impl_->fragShader)
		return false;

	nvrhi::VertexAttributeDesc attrs[] = {
		nvrhi::VertexAttributeDesc().setName("aPos").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(ShadowVertex, pos)).setElementStride(sizeof(ShadowVertex)),
		nvrhi::VertexAttributeDesc().setName("aColor").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(ShadowVertex, color)).setElementStride(sizeof(ShadowVertex))
	};
	impl_->inputLayout = device->createInputLayout(attrs, 2);

	nvrhi::BindingLayoutDesc layoutDesc;
	layoutDesc.setVisibility(nvrhi::ShaderType::AllGraphics)
	    .setRegisterSpaceAndDescriptorSet(0)
	    .setBindingOffsets(nvrhi::VulkanBindingOffsets{ 0, 0, 0, 0 })
	    .addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
	impl_->bindingLayout = device->createBindingLayout(layoutDesc);

	impl_->cameraCB = device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(ShadowCameraUBO), "Shadow2D_CB", 16));

	nvrhi::BindingSetDesc bsDesc;
	bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, impl_->cameraCB));
	impl_->bindingSet = device->createBindingSet(bsDesc, impl_->bindingLayout);

	return impl_->inputLayout != nullptr && impl_->bindingSet != nullptr;
}

void Shadow2DSystem::invalidateTargets()
{
	if (!impl_)
		return;
	impl_->pipeline = nullptr;
	impl_->cachedFb = nullptr;
}

void Shadow2DSystem::shutdown()
{
	if (!impl_)
		return;
	impl_->pipeline = nullptr;
	impl_->cachedFb = nullptr;
	impl_->bindingSet = nullptr;
	impl_->bindingLayout = nullptr;
	impl_->cameraCB = nullptr;
	impl_->vertexBuffer = nullptr;
	impl_->vertexCapacity = 0;
	impl_->inputLayout = nullptr;
	impl_->vertShader = nullptr;
	impl_->fragShader = nullptr;
	impl_->device = nullptr;
}

void Shadow2DSystem::submitGroundShadows(
    const Scene &scene,
    Renderer2D &renderer,
    const Texture2D &ellipseShadowTex,
    const TextureResolverFn &resolver)
{
	const Registry &reg = scene.registry();
	const Vec2 lightDir = scene.lighting().dominantLightDirection;
	const float len = glm::length(lightDir);
	const Vec2 shadowDir = (len > 0.001f) ? (-lightDir / len) : Vec2(-0.4f, -0.6f);

	reg.each<ShadowCaster2DComponent>([&](Entity entity, const ShadowCaster2DComponent &caster) {
		if (!caster.enabled)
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
		if (!wt && !tr)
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

		float zOffset = 0.0f;
		if (const auto *ph = reg.tryGet<PseudoHeightComponent>(entity))
			zOffset = std::max(0.0f, ph->zOffset);

		// Ground shadow shrinks and fades gently as pseudo-height zOffset increases, shifting along shadowDir
		const float heightShrink = std::max(0.35f, 1.0f / (1.0f + zOffset * 0.008f));
		const float alphaFade = std::max(0.2f, 1.0f / (1.0f + zOffset * 0.006f));

		SpriteDrawItem item;
		item.position = worldPos + caster.offset + shadowDir * (zOffset * 0.35f);
		item.tint = Color(caster.color.r, caster.color.g, caster.color.b, caster.color.a * alphaFade);
		item.scale = worldScale;

		int16 sortLayer = 0;
		int16 sortDepth = -1;
		float yOffset = 0.0f;

		if (caster.type == ShadowCaster2DType::SPRITE_SILHOUETTE)
		{
			if (const auto *spr = reg.tryGet<SpriteComponent>(entity))
			{
				item.size = Vec2(spr->size.x * heightShrink, spr->size.y * 0.45f * heightShrink);
				item.uvRect = spr->uvRect;
				item.flipX = spr->flipX;
				item.flipY = !spr->flipY;
				item.rotationDeg = worldRot + shadowDir.x * 20.0f;
				sortLayer = spr->layer;
				yOffset = spr->ySortOffset + 1.0f;
				if (resolver)
				{
					const auto tex = resolver(spr->texture, AssetRef{});
					item.albedoTexture = tex.albedo;
					item.sampler = tex.sampler;
				}
			}
			else
			{
				item.size = caster.baseSize * heightShrink;
				item.albedoTexture = ellipseShadowTex.handle();
				item.sampler = ellipseShadowTex.sampler();
			}
		}
		else
		{
			item.size = caster.baseSize * heightShrink;
			item.albedoTexture = ellipseShadowTex.handle();
			item.sampler = ellipseShadowTex.sampler();
		}

		item.sortKey = SortKey::make(sortLayer, sortDepth, worldPos.y + yOffset);
		renderer.submitSprite(item);
	});
}

void Shadow2DSystem::projectOccluderGeometry(
    const std::vector<Vec2> &worldPolygon,
    const Vec2 &lightPos,
    float projectionLength,
    std::vector<Vec2> &outTrianglePositions)
{
	if (worldPolygon.size() < 2)
		return;

	const size_t n = worldPolygon.size();
	for (size_t i = 0; i < n; ++i)
	{
		const Vec2 a = worldPolygon[i];
		const Vec2 b = worldPolygon[(i + 1) % n];

		const Vec2 edge = b - a;
		// Outward-facing normal for CCW polygon
		const Vec2 normal(edge.y, -edge.x);
		const Vec2 toEdge = ((a + b) * 0.5f) - lightPos;
		if (glm::dot(normal, toEdge) <= 0.0f)
			continue;

		Vec2 dirA = a - lightPos;
		Vec2 dirB = b - lightPos;
		const float lenA = glm::length(dirA);
		const float lenB = glm::length(dirB);
		if (lenA < 0.001f || lenB < 0.001f)
			continue;

		dirA /= lenA;
		dirB /= lenB;

		const Vec2 aFar = a + dirA * projectionLength;
		const Vec2 bFar = b + dirB * projectionLength;

		outTrianglePositions.push_back(a);
		outTrianglePositions.push_back(b);
		outTrianglePositions.push_back(bFar);

		outTrianglePositions.push_back(bFar);
		outTrianglePositions.push_back(aFar);
		outTrianglePositions.push_back(a);
	}
}

void Shadow2DSystem::renderOccluderMask(
    nvrhi::ICommandList *cmdList,
    const Scene &scene,
    const Camera2D &camera,
    RenderTarget2D &targetShadowMask)
{
	if (!impl_->device || !cmdList || !targetShadowMask.isValid())
		return;

	nvrhi::IFramebuffer *fb = targetShadowMask.framebuffer();
	nvrhi::utils::ClearColorAttachment(cmdList, fb, 0, nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));

	const Registry &reg = scene.registry();
	impl_->scratchTriPositions.clear();
	const Rectf viewBounds = camera.worldBounds();

	reg.each<Light2DComponent>([&](Entity lightEnt, const Light2DComponent &light) {
		if (!light.enabled || !light.castShadows || light.type == Light2DType::DIRECTIONAL)
			return;
		const WorldTransform2DComponent *lightWt = reg.tryGet<WorldTransform2DComponent>(lightEnt);
		if (lightWt && !lightWt->activeInHierarchy)
			return;
		const auto *lightTr = reg.tryGet<Transform2DComponent>(lightEnt);
		if (!lightWt && !lightTr)
			return;
		const Vec2 lightPos = lightWt ? lightWt->position : (reg.has<HierarchyComponent>(lightEnt) ? scene.computeWorldTransform(lightEnt).position : lightTr->position);
		const float lr = std::max(0.0f, light.radius);
		if ((lightPos.x + lr) < viewBounds.x || (lightPos.x - lr) > (viewBounds.x + viewBounds.w) ||
		    (lightPos.y + lr) < viewBounds.y || (lightPos.y - lr) > (viewBounds.y + viewBounds.h))
			return;

		reg.each<ShadowOccluder2DComponent>([&](Entity occEnt, const ShadowOccluder2DComponent &occ) {
			if (!occ.enabled || occ.vertices.size() < 2)
				return;
			const WorldTransform2DComponent *occWt = reg.tryGet<WorldTransform2DComponent>(occEnt);
			if (occWt && !occWt->activeInHierarchy)
				return;
			const auto *occTr = reg.tryGet<Transform2DComponent>(occEnt);
			Vec2 offset(0.0f);
			float rotDeg = 0.0f;
			Vec2 scl(1.0f, 1.0f);
			if (occWt)
			{
				offset = occWt->position;
				rotDeg = occWt->rotationDeg;
				scl = occWt->scale;
			}
			else if (reg.has<HierarchyComponent>(occEnt))
			{
				const WorldTransform2DComponent comp = scene.computeWorldTransform(occEnt);
				if (!comp.activeInHierarchy)
					return;
				offset = comp.position;
				rotDeg = comp.rotationDeg;
				scl = comp.scale;
			}
			else if (occTr)
			{
				offset = occTr->position;
				rotDeg = occTr->rotationDeg;
				scl = occTr->scale;
			}

			const float rad = rotDeg * DEG_TO_RAD;
			const float cs = std::cos(rad);
			const float sn = std::sin(rad);

			impl_->scratchWorldPoly.clear();
			impl_->scratchWorldPoly.reserve(occ.vertices.size());
			for (const Vec2 &v : occ.vertices)
			{
				const Vec2 sv(v.x * scl.x, v.y * scl.y);
				impl_->scratchWorldPoly.push_back(offset + Vec2(sv.x * cs - sv.y * sn, sv.x * sn + sv.y * cs));
			}

			projectOccluderGeometry(impl_->scratchWorldPoly, lightPos, light.radius * 1.5f, impl_->scratchTriPositions);
		});
	});

	if (impl_->scratchTriPositions.empty())
		return;

	impl_->scratchVerts.clear();
	impl_->scratchVerts.reserve(impl_->scratchTriPositions.size());
	for (const Vec2 &p : impl_->scratchTriPositions)
		impl_->scratchVerts.push_back({ p, Color(1.0f, 1.0f, 1.0f, 1.0f) });

	const uint32 needed = static_cast<uint32>(impl_->scratchVerts.size());
	if (needed > impl_->vertexCapacity)
	{
		impl_->vertexCapacity = std::max(needed, 1024u);
		nvrhi::BufferDesc vbDesc;
		vbDesc.byteSize = static_cast<uint64>(impl_->vertexCapacity) * sizeof(ShadowVertex);
		vbDesc.isVertexBuffer = true;
		vbDesc.debugName = "Shadow2D_VB";
		vbDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
		vbDesc.keepInitialState = true;
		impl_->vertexBuffer = impl_->device->createBuffer(vbDesc);
	}

	if (!impl_->pipeline || impl_->cachedFb != fb)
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
		psoDesc.renderState.blendState.targets[0].blendEnable = false;
		impl_->pipeline = impl_->device->createGraphicsPipeline(psoDesc, fb->getFramebufferInfo());
		impl_->cachedFb = fb;
	}

	cmdList->writeBuffer(impl_->vertexBuffer, impl_->scratchVerts.data(), impl_->scratchVerts.size() * sizeof(ShadowVertex));
	ShadowCameraUBO ubo{ camera.viewProjectionMatrix() };
	cmdList->writeBuffer(impl_->cameraCB, &ubo, sizeof(ubo));

	const auto &fbInfo = fb->getFramebufferInfo();
	nvrhi::GraphicsState state;
	state.pipeline = impl_->pipeline;
	state.framebuffer = fb;
	state.viewport.addViewport(nvrhi::Viewport(static_cast<float>(fbInfo.width), static_cast<float>(fbInfo.height)));
	state.viewport.addScissorRect(nvrhi::Rect(0, static_cast<int>(fbInfo.width), 0, static_cast<int>(fbInfo.height)));
	state.bindings = { impl_->bindingSet };
	state.vertexBuffers = {
		{ impl_->vertexBuffer, 0, 0 }
	};
	cmdList->setGraphicsState(state);

	nvrhi::DrawArguments args;
	args.vertexCount = needed;
	cmdList->draw(args);
}

}
