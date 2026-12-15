#ifndef CLASS_VERYA_POST_PROCESS
#define CLASS_VERYA_POST_PROCESS

#include <verya/ecs/Scene.h>
#include <verya/rhi/Texture2D.h>
#include <nvrhi/nvrhi.h>
#include <memory>
#include <string>

namespace verya {

/// Lightweight 2D post-processing pass: tone mapping, color grading, vignette, screen shake, glitch/underwater filters
class PostProcessPass
{
  public:
	PostProcessPass();
	~PostProcessPass();

	PostProcessPass(const PostProcessPass &) = delete;
	PostProcessPass &operator=(const PostProcessPass &) = delete;

	bool initialize(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const std::string &shaderDir = "");
	void invalidateTargets();
	void shutdown();

	/// Advances trauma decay & updates current shake offset/angle
	static void updateShake(PostProcessSettings &settings, float dt, float elapsedSec, Vec2 &outUvOffset, float &outAngleRad);

	/// Applies post-processing from sourceTex onto targetFramebuffer (zero depth buffer)
	void render(
	    nvrhi::ICommandList *cmdList,
	    const PostProcessSettings &settings,
	    nvrhi::ITexture *sourceTex,
	    nvrhi::IFramebuffer *targetFramebuffer,
	    float elapsedTimeSec,
	    const Vec2 &shakeUvOffset = Vec2(0.0f),
	    float shakeAngleRad = 0.0f);

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}

#endif
