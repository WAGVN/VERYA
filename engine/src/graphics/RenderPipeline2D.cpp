#include <verya/graphics/RenderPipeline2D.h>
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/graphics/ParallaxLayer.h>
#include <verya/graphics/SortKey.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

RenderPipeline2D::~RenderPipeline2D()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool RenderPipeline2D::initialize(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const std::string &shaderDir)
{
	if (!device || !cmdList)
		return false;

	shutdown();
	device_ = device;

	if (!renderer_.initialize(device, cmdList, shaderDir) ||
	    !shadowSys_.initialize(device, shaderDir) ||
	    !lightingPass_.initialize(device, cmdList, shaderDir) ||
	    !postProcessPass_.initialize(device, cmdList, shaderDir) ||
	    !textRenderer_.initialize(device, shaderDir))
	{
		VERYA_LOG_ERROR("RenderPipeline2D", "Failed to initialize one or more 2D rendering passes");
		shutdown();
		return false;
	}

	// Build soft radial ellipse shadow texture
	{
		const int S = 32;
		std::vector<uint8> px(S * S * 4, 255);
		for (int y = 0; y < S; ++y)
		{
			for (int x = 0; x < S; ++x)
			{
				const float dx = (x + 0.5f - S * 0.5f) / (S * 0.5f);
				const float dy = (y + 0.5f - S * 0.5f) / (S * 0.5f);
				const float d = std::sqrt(dx * dx + dy * dy);
				const float a = std::clamp(1.0f - d * d, 0.0f, 1.0f);
				px[(y * S + x) * 4 + 3] = static_cast<uint8>(a * 255.0f);
			}
		}

		nvrhi::CommandListHandle uploadCmd = device->createCommandList();
		if (!uploadCmd ||
		    !ellipseShadowTex_.createFromRGBA8(device, uploadCmd.Get(), S, S, px.data(), TextureFilter::LINEAR, "PipelineEllipseShadow"))
		{
			shutdown();
			return false;
		}
	}

	initialized_ = true;
	return true;
}

void RenderPipeline2D::invalidateTargets()
{
	renderer_.invalidateTargets();
	shadowSys_.invalidateTargets();
	lightingPass_.invalidateTargets();
	postProcessPass_.invalidateTargets();
	textRenderer_.invalidateTargets();
}

bool RenderPipeline2D::ensureSize(uint32 width, uint32 height, nvrhi::Format finalFormat)
{
	if (!initialized_ || !device_ || width == 0 || height == 0)
		return false;

	if (finalRT_.isValid() && finalRT_.width() == width && finalRT_.height() == height && finalFormat_ == finalFormat)
		return true;

	finalFormat_ = finalFormat;
	invalidateTargets();

	const bool ok =
	    gbufferRT_.createMRT(device_, width, height, nvrhi::Format::RGBA16_FLOAT, nvrhi::Format::RGBA8_UNORM, "Pipeline_GBuffer") &&
	    shadowMaskRT_.create(device_, width, height, nvrhi::Format::R8_UNORM, "Pipeline_ShadowMask") &&
	    litRT_.create(device_, width, height, nvrhi::Format::RGBA16_FLOAT, "Pipeline_Lit") &&
	    finalRT_.create(device_, width, height, finalFormat, "Pipeline_Final");
	return ok;
}

void RenderPipeline2D::renderFrame(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    Scene &scene,
    const Camera2D &camera,
    float dt,
    float elapsedTimeSec,
    const RenderFrameCallbacks &callbacks)
{
	if (!initialized_ || !device || !cmdList || !finalRT_.isValid())
		return;

	// Pass 1: Pure-2D MRT G-Buffer (Albedo + Normal)
	renderer_.beginScene(camera);
	ParallaxSystem::submit(scene, camera, renderer_, callbacks.resolveTexture);
	Shadow2DSystem::submitGroundShadows(scene, renderer_, ellipseShadowTex_, callbacks.resolveTexture);
	renderer_.submitScene(scene, callbacks.resolveTexture);
	if (callbacks.submitExtraWorld)
		callbacks.submitExtraWorld(renderer_);
	renderer_.flush(cmdList, gbufferRT_.framebuffer(), true, callbacks.clearColor, true);

	// Pass 2: 2D Shadow Occluder Mask (R8_UNORM)
	shadowSys_.renderOccluderMask(cmdList, scene, camera, shadowMaskRT_);

	// Pass 3: Per-pixel 2D Normal-Mapped Lighting (or clean bypass copy for debugging)
	if (callbacks.bypassLighting)
	{
		cmdList->copyTexture(litRT_.colorTexture(), nvrhi::TextureSlice(), gbufferRT_.colorTexture(), nvrhi::TextureSlice());
	}
	else
	{
		nvrhi::ITexture *lightmapTex = callbacks.lightmapTexture;
		if (!lightmapTex && scene.lighting().lightmap.isValid() && callbacks.resolveTexture)
			lightmapTex = callbacks.resolveTexture(scene.lighting().lightmap, AssetRef{}).albedo;

		lightingPass_.render(
		    cmdList,
		    scene,
		    camera,
		    gbufferRT_.colorTexture(),
		    gbufferRT_.secondaryTexture(),
		    shadowMaskRT_.colorTexture(),
		    litRT_.framebuffer(),
		    lightmapTex,
		    callbacks.shadowStrength);
	}

	// Pass 4: Lightweight Post-Processing (or neutral passthrough when bypassed)
	Vec2 shakeOff;
	float shakeAng = 0.0f;
	PostProcessSettings neutralPost;
	const PostProcessSettings &ppSettings = callbacks.bypassPostProcess ? neutralPost : scene.postProcess();
	if (!callbacks.bypassPostProcess)
		PostProcessPass::updateShake(scene.postProcess(), dt, elapsedTimeSec, shakeOff, shakeAng);
	postProcessPass_.render(cmdList, ppSettings, litRT_.colorTexture(), finalRT_.framebuffer(), elapsedTimeSec, shakeOff, shakeAng);

	// Pass 5: World-Space Text2DComponent (after post-processing so UI/world labels stay legible)
	renderWorldText2D(device, cmdList, scene, camera, callbacks.defaultFont);

	// Pass 6: Screen-Space UI / Debug Overlay
	if (callbacks.renderOverlay)
		callbacks.renderOverlay(cmdList, finalRT_.framebuffer(), renderer_, textRenderer_, callbacks.defaultFont);
}

void RenderPipeline2D::shutdown()
{
	initialized_ = false;
	invalidateTargets();
	finalRT_ = RenderTarget2D();
	litRT_ = RenderTarget2D();
	shadowMaskRT_ = RenderTarget2D();
	gbufferRT_ = RenderTarget2D();
	ellipseShadowTex_ = Texture2D();
	textRenderer_.shutdown();
	postProcessPass_.shutdown();
	lightingPass_.shutdown();
	shadowSys_.shutdown();
	renderer_.shutdown();
	device_ = nullptr;
}

nvrhi::ITexture *RenderPipeline2D::debugViewTexture(RenderDebugView view) const
{
	switch (view)
	{
		case RenderDebugView::FINAL: return finalRT_.colorTexture();
		case RenderDebugView::GBUFFER_ALBEDO: return gbufferRT_.colorTexture();
		case RenderDebugView::GBUFFER_NORMAL: return gbufferRT_.secondaryTexture();
		case RenderDebugView::SHADOW_MASK: return shadowMaskRT_.colorTexture();
		case RenderDebugView::LIT: return litRT_.colorTexture();
	}
	return finalRT_.colorTexture();
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

void RenderPipeline2D::renderWorldText2D(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    const Scene &scene,
    const Camera2D &camera,
    SDFFont *font)
{
	if (!font || !font->isLoaded())
		return;

	const Registry &reg = scene.registry();
	const Rectf viewBounds = camera.worldBounds();
	worldTextScratch_.clear();
	reg.each<Text2DComponent>([&](Entity e, const Text2DComponent &t2d) {
		if (!t2d.visible)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(e))
		{
			if (!tag->active)
				return;
		}
		const WorldTransform2DComponent *wt = reg.tryGet<WorldTransform2DComponent>(e);
		if (wt && !wt->activeInHierarchy)
			return;

		const auto *tr = reg.tryGet<Transform2DComponent>(e);
		const Vec2 pos = wt ? wt->position : (reg.has<HierarchyComponent>(e) ? scene.computeWorldTransform(e).position : (tr ? tr->position : Vec2(0.0f)));
		const Vec2 scl = wt ? wt->scale : (tr ? tr->scale : Vec2(1.0f));
		const float effSize = t2d.fontSize * std::max(0.1f, std::abs(scl.y));

		// Broad frustum culling in world space
		const float marginX = (t2d.maxWidth > 0.0f) ? t2d.maxWidth : std::max(256.0f, effSize * 12.0f);
		const float marginY = std::max(128.0f, effSize * 4.0f);
		if ((pos.x + marginX) < viewBounds.x || (pos.x - marginX) > (viewBounds.x + viewBounds.w) ||
		    (pos.y + marginY) < viewBounds.y || (pos.y - marginY) > (viewBounds.y + viewBounds.h))
			return;

		const std::string resolvedText = !t2d.i18nKey.empty() ? Localization::instance().get(t2d.i18nKey) : t2d.text;
		if (resolvedText.empty())
			return;

		worldTextScratch_.push_back({ SortKey::make(t2d.layer, t2d.depth, pos.y),
		                              resolvedText,
		                              pos,
		                              effSize,
		                              t2d.color,
		                              t2d.outlineColor,
		                              t2d.outlineWidth,
		                              t2d.maxWidth });
	});

	if (worldTextScratch_.empty())
		return;

	std::stable_sort(worldTextScratch_.begin(), worldTextScratch_.end(), [](const WorldTextItem &a, const WorldTextItem &b) {
		return a.sortKey < b.sortKey;
	});

	textRenderer_.beginSDFBatch();
	for (const WorldTextItem &item : worldTextScratch_)
	{
		if (item.outlineWidth > 0.05f)
		{
			const float ow = item.outlineWidth;
			textRenderer_.submitSDFText(*font, item.text, item.pos + Vec2(-ow, 0.0f), item.fontSize, item.outlineColor, item.maxWidth);
			textRenderer_.submitSDFText(*font, item.text, item.pos + Vec2(ow, 0.0f), item.fontSize, item.outlineColor, item.maxWidth);
			textRenderer_.submitSDFText(*font, item.text, item.pos + Vec2(0.0f, -ow), item.fontSize, item.outlineColor, item.maxWidth);
			textRenderer_.submitSDFText(*font, item.text, item.pos + Vec2(0.0f, ow), item.fontSize, item.outlineColor, item.maxWidth);
		}
		textRenderer_.submitSDFText(*font, item.text, item.pos, item.fontSize, item.color, item.maxWidth);
	}
	textRenderer_.flushSDFBatch(device, cmdList, finalRT_.framebuffer(), camera, *font);
}

}
