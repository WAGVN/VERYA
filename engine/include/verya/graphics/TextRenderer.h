#ifndef CLASS_VERYA_TEXT_RENDERER
#define CLASS_VERYA_TEXT_RENDERER

#include <verya/ecs/Scene.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/Renderer2D.h>
#include <memory>

namespace verya {

/// Renders UTF-8 / CJK text using either SDFFont (smooth SDF shader) or BitmapFont (Renderer2D sprite batch)
class TextRenderer
{
  public:
	TextRenderer();
	~TextRenderer();

	TextRenderer(const TextRenderer &) = delete;
	TextRenderer &operator=(const TextRenderer &) = delete;

	bool initialize(nvrhi::IDevice *device, const std::string &shaderDir = "");
	void invalidateTargets();
	void shutdown();

	/// Submits BitmapFont text quads directly into Renderer2D
	static void submitBitmapText(
	    Renderer2D &renderer,
	    const BitmapFont &font,
	    const std::string &utf8Text,
	    const Vec2 &position,
	    float fontSize,
	    const Color &color,
	    int16 layer = 10,
	    int16 depth = 0,
	    float maxWidth = 0.0f);

	/// Measures bounding box (width, height) of UTF-8 text in an SDFFont
	static Vec2 measureText(SDFFont &font, const std::string &utf8Text, float fontSize);

	/// Begins a batched SDF text pass
	void beginSDFBatch();

	/// Queues a UTF-8 / CJK string into the current SDF text batch
	void submitSDFText(
	    SDFFont &font,
	    const std::string &utf8Text,
	    const Vec2 &position,
	    float fontSize,
	    const Color &color,
	    float maxWidth = 0.0f);

	/// Flushes all queued SDF text strings in a single GPU draw call
	void flushSDFBatch(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    nvrhi::IFramebuffer *targetFramebuffer,
	    const Camera2D &camera,
	    SDFFont &font);

	/// Draws UTF-8 / CJK text using SDFFont directly onto targetFramebuffer
	void drawSDFText(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    nvrhi::IFramebuffer *targetFramebuffer,
	    const Camera2D &camera,
	    SDFFont &font,
	    const std::string &utf8Text,
	    const Vec2 &position,
	    float fontSize,
	    const Color &color,
	    float maxWidth = 0.0f);

	/// Number of GPU draw calls issued by the most recent flushSDFBatch / drawSDFText
	uint32 lastDrawCalls() const;

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}

#endif
