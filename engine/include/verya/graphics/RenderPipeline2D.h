#ifndef CLASS_VERYA_RENDER_PIPELINE_2D
#define CLASS_VERYA_RENDER_PIPELINE_2D

#include <verya/core/Types.h>
#include <verya/ecs/Scene.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/Lighting2D.h>
#include <verya/graphics/PostProcess.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/Shadow2D.h>
#include <verya/graphics/TextRenderer.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/Texture2D.h>
#include <nvrhi/nvrhi.h>
#include <functional>
#include <string>

namespace verya {

/// Intermediate/final render target selector for render debugging
enum class RenderDebugView : uint8
{
	FINAL = 0,
	GBUFFER_ALBEDO,
	GBUFFER_NORMAL,
	SHADOW_MASK,
	LIT
};

/// Frame submission callbacks passed into unified RenderPipeline2D (shared by Runtime and Editor)
struct RenderFrameCallbacks
{
	TextureResolverFn resolveTexture;
	std::function<void(Renderer2D &)> submitExtraWorld;
	std::function<void(nvrhi::ICommandList *, nvrhi::IFramebuffer *, Renderer2D &, TextRenderer &, SDFFont *)> renderOverlay;
	SDFFont *defaultFont = nullptr;
	nvrhi::ITexture *lightmapTexture = nullptr;
	Color clearColor{ 0.08f, 0.10f, 0.14f, 1.0f };
	float shadowStrength = 0.75f;
	bool bypassLighting = false;
	bool bypassPostProcess = false;
};

/// Unified pure-2D multi-pass pipeline: G-Buffer MRT -> Shadow Mask -> 2D Lighting -> PostProcess -> World Text2D -> Overlay
class RenderPipeline2D
{
  public:
	RenderPipeline2D() = default;
	~RenderPipeline2D();

	RenderPipeline2D(const RenderPipeline2D &) = delete;
	RenderPipeline2D &operator=(const RenderPipeline2D &) = delete;

	/// Initializes all rendering passes and fallback shadow resources (zero depth buffer)
	bool initialize(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const std::string &shaderDir = "");

	/// Clears cached pipelines/binding sets on every pass after target resize/recreation
	void invalidateTargets();

	/// Ensures offscreen render targets match requested dimensions and final format
	bool ensureSize(uint32 width, uint32 height, nvrhi::Format finalFormat = nvrhi::Format::RGBA8_UNORM);

	/// Executes the complete pure-2D frame graph into finalRT()
	void renderFrame(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    Scene &scene,
	    const Camera2D &camera,
	    float dt,
	    float elapsedTimeSec,
	    const RenderFrameCallbacks &callbacks);

	void shutdown();

	bool isInitialized() const { return initialized_; }

	Renderer2D &renderer() { return renderer_; }
	const Renderer2D &renderer() const { return renderer_; }
	TextRenderer &textRenderer() { return textRenderer_; }
	const Texture2D &ellipseShadowTexture() const { return ellipseShadowTex_; }
	RenderTarget2D &finalRT() { return finalRT_; }
	const RenderTarget2D &finalRT() const { return finalRT_; }
	const RenderTarget2D &gbufferRT() const { return gbufferRT_; }
	const RenderTarget2D &shadowMaskRT() const { return shadowMaskRT_; }
	const RenderTarget2D &litRT() const { return litRT_; }
	nvrhi::ITexture *debugViewTexture(RenderDebugView view) const;

  private:
	void renderWorldText2D(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    const Scene &scene,
	    const Camera2D &camera,
	    SDFFont *font);

	bool initialized_ = false;
	nvrhi::IDevice *device_ = nullptr;
	Renderer2D renderer_;
	Shadow2DSystem shadowSys_;
	Lighting2DPass lightingPass_;
	PostProcessPass postProcessPass_;
	TextRenderer textRenderer_;
	Texture2D ellipseShadowTex_;

	RenderTarget2D gbufferRT_;
	RenderTarget2D shadowMaskRT_;
	RenderTarget2D litRT_;
	RenderTarget2D finalRT_;
	nvrhi::Format finalFormat_ = nvrhi::Format::RGBA8_UNORM;

	struct WorldTextItem
	{
		SortKey sortKey;
		std::string text;
		Vec2 pos;
		float fontSize = 24.0f;
		Color color;
		Color outlineColor;
		float outlineWidth = 0.0f;
		float maxWidth = 0.0f;
	};
	std::vector<WorldTextItem> worldTextScratch_;
};

}

#endif
