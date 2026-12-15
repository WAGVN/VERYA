#ifndef CLASS_VERYA_RENDERER2D
#define CLASS_VERYA_RENDERER2D

#include <verya/core/Types.h>
#include <verya/ecs/Scene.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/SpriteBatch.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/Texture2D.h>
#include <nvrhi/nvrhi.h>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace verya {

struct ResolvedSpriteTextures
{
	nvrhi::ITexture *albedo = nullptr;
	nvrhi::ITexture *normal = nullptr;
	nvrhi::ISampler *sampler = nullptr;
	Vec2 pixelSize{ 64.0f, 64.0f };
};

using TextureResolverFn = std::function<ResolvedSpriteTextures(const AssetRef &albedoRef, const AssetRef &normalRef)>;

/// Pure-2D NVRHI Renderer managing batched sprites, pipelines (no depth buffer), and screenshot readback
class Renderer2D
{
  public:
	Renderer2D();
	~Renderer2D();

	Renderer2D(const Renderer2D &) = delete;
	Renderer2D &operator=(const Renderer2D &) = delete;

	/// Initializes pipelines, dynamic buffers, and fallback textures
	bool initialize(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const std::string &shaderDir = "");
	/// Clears cached pipelines and binding sets when render targets resize/recreate
	void invalidateTargets();
	/// Releases all NVRHI resources
	void shutdown();

	bool isInitialized() const;

	/// Begins a 2D scene pass with the specified orthographic camera
	void beginScene(const Camera2D &camera);

	/// Submits a raw SpriteDrawItem
	void submitSprite(const SpriteDrawItem &item);

	/// Collects and submits visible SpriteComponent entities from an ECS scene
	void submitScene(const Scene &scene, const TextureResolverFn &resolver = nullptr);

	/// Uploads batches and records pure-2D draw commands into the target framebuffer (NO depth buffer)
	void flush(
	    nvrhi::ICommandList *cmdList,
	    nvrhi::IFramebuffer *targetFramebuffer,
	    bool clearTarget = true,
	    const Color &clearColor = Color(0.08f, 0.10f, 0.14f, 1.0f),
	    bool mrtMode = false);

	/// Saves an offscreen RenderTarget2D to a PNG image via stb_image_write
	static bool saveRenderTargetPNG(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const RenderTarget2D &rt, const std::string &pngPath);

	void setFrustumCulling(bool enabled) { frustumCullEnabled_ = enabled; }
	bool isFrustumCullingEnabled() const { return frustumCullEnabled_; }

	const SpriteBatchStats &lastStats() const { return batch_.stats(); }
	const Texture2D &defaultWhiteTexture() const { return whiteTex_; }
	const Texture2D &defaultFlatNormalTexture() const { return flatNormalTex_; }

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
	SpriteBatch batch_;
	Texture2D whiteTex_;
	Texture2D flatNormalTex_;
	Camera2D activeCamera_;
	bool frustumCullEnabled_ = true;
};

}

#endif
