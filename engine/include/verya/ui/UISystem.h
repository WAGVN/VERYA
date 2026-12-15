#ifndef CLASS_VERYA_UI_SYSTEM
#define CLASS_VERYA_UI_SYSTEM

#include <verya/core/Types.h>
#include <verya/ecs/Scene.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/TextRenderer.h>
#include <verya/platform/Input.h>
#include <functional>
#include <string>
#include <vector>

namespace verya {

struct UIEvent
{
	Entity entity = INVALID_ENTITY;
	std::string elementName;
	std::string action;
	std::string eventType; // "click", "hover_enter", "hover_exit"
};

using UIEventCallback = std::function<void(const UIEvent &)>;

/// Screen-space 2D UI layout, hit-testing, and rendering system (supports 9-slice panels, buttons, bars, i18n labels)
class UISystem
{
  public:
	void reset();

	/// Computes screen-space rectangle for a UIElementComponent inside a reference canvas size
	static Rectf computeElementRect(const UIElementComponent &elem, uint32 canvasW, uint32 canvasH);

	/// Processes mouse hover/press/click interactions and returns emitted UI events
	std::vector<UIEvent> update(Scene &scene, const Input &input, uint32 screenWidth, uint32 screenHeight, const UIEventCallback &callback = nullptr);

	/// Renders all visible UICanvas/UIElement widgets onto targetFramebuffer using Renderer2D + SDFFont
	void render(
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    nvrhi::IFramebuffer *targetFramebuffer,
	    const Scene &scene,
	    Renderer2D &renderer,
	    TextRenderer &textRenderer,
	    SDFFont *sdfFont,
	    uint32 screenWidth,
	    uint32 screenHeight,
	    const TextureResolverFn &resolver = nullptr);

  private:
	Entity hoveredEntity_ = INVALID_ENTITY;
	Entity pressedEntity_ = INVALID_ENTITY;
};

}

#endif
