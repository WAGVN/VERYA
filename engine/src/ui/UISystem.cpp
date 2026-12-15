#include <verya/ui/UISystem.h>
#include <verya/core/Localization.h>
#include <algorithm>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void UISystem::reset()
{
	hoveredEntity_ = INVALID_ENTITY;
	pressedEntity_ = INVALID_ENTITY;
}

Rectf UISystem::computeElementRect(const UIElementComponent &elem, uint32 canvasW, uint32 canvasH)
{
	const float cw = static_cast<float>(std::max(1u, canvasW));
	const float ch = static_cast<float>(std::max(1u, canvasH));
	const float anchorX = (elem.anchorMin.x + elem.anchorMax.x) * 0.5f * cw;
	const float anchorY = (elem.anchorMin.y + elem.anchorMax.y) * 0.5f * ch;
	return Rectf(anchorX + elem.position.x, anchorY + elem.position.y, elem.size.x, elem.size.y);
}

std::vector<UIEvent> UISystem::update(Scene &scene, const Input &input, uint32 screenWidth, uint32 screenHeight, const UIEventCallback &callback)
{
	std::vector<UIEvent> events;
	Registry &reg = scene.registry();
	const Vec2 mousePos = input.mousePosition();
	// Convert screen top-left Y to bottom-up UI coordinates if needed, or match canvas (0,0) top-left!
	// Using top-left (0..screenWidth, 0..screenHeight) directly for UI hit-testing:
	const Vec2 uiMouse(mousePos.x, mousePos.y);

	Entity topHover = INVALID_ENTITY;
	reg.each<UIElementComponent>([&](Entity entity, const UIElementComponent &elem) {
		if (!elem.visible || !elem.interactive)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(entity))
		{
			if (!tag->active)
				return;
		}
		const Rectf r = computeElementRect(elem, screenWidth, screenHeight);
		if (r.contains(uiMouse))
			topHover = entity;
	});

	if (topHover != hoveredEntity_)
	{
		if (hoveredEntity_.isValid() && reg.isAlive(hoveredEntity_))
		{
			UIEvent ev;
			ev.entity = hoveredEntity_;
			if (const auto *t = reg.tryGet<TagComponent>(hoveredEntity_))
				ev.elementName = t->name;
			if (const auto *el = reg.tryGet<UIElementComponent>(hoveredEntity_))
				ev.action = el->onClickAction;
			ev.eventType = "hover_exit";
			events.push_back(ev);
			if (callback)
				callback(ev);
		}
		hoveredEntity_ = topHover;
		if (hoveredEntity_.isValid())
		{
			UIEvent ev;
			ev.entity = hoveredEntity_;
			if (const auto *t = reg.tryGet<TagComponent>(hoveredEntity_))
				ev.elementName = t->name;
			if (const auto *el = reg.tryGet<UIElementComponent>(hoveredEntity_))
				ev.action = el->onClickAction;
			ev.eventType = "hover_enter";
			events.push_back(ev);
			if (callback)
				callback(ev);
		}
	}

	if (input.isMousePressed(MouseButton::LEFT) && hoveredEntity_.isValid())
		pressedEntity_ = hoveredEntity_;

	if (input.isMouseReleased(MouseButton::LEFT))
	{
		if (pressedEntity_.isValid() && pressedEntity_ == hoveredEntity_ && reg.isAlive(pressedEntity_))
		{
			UIEvent ev;
			ev.entity = pressedEntity_;
			if (const auto *t = reg.tryGet<TagComponent>(pressedEntity_))
				ev.elementName = t->name;
			if (const auto *el = reg.tryGet<UIElementComponent>(pressedEntity_))
				ev.action = el->onClickAction;
			ev.eventType = "click";
			events.push_back(ev);
			if (callback)
				callback(ev);
		}
		pressedEntity_ = INVALID_ENTITY;
	}

	return events;
}

void UISystem::render(
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    nvrhi::IFramebuffer *targetFramebuffer,
    const Scene &scene,
    Renderer2D &renderer,
    TextRenderer &textRenderer,
    SDFFont *sdfFont,
    uint32 screenWidth,
    uint32 screenHeight,
    const TextureResolverFn &resolver)
{
	if (!cmdList || !targetFramebuffer)
		return;

	// Screen-space orthographic camera where (0,0) is top-left and (+screenW, -screenH) maps cleanly:
	Camera2D uiCam(screenWidth, screenHeight);
	uiCam.setPosition(Vec2(static_cast<float>(screenWidth) * 0.5f, -static_cast<float>(screenHeight) * 0.5f));

	renderer.beginScene(uiCam);

	struct TextDrawReq
	{
		std::string text;
		Vec2 pos;
		float fontSize;
		Color color;
	};
	std::vector<TextDrawReq> textReqs;

	const Registry &reg = scene.registry();
	int16 order = 0;
	reg.each<UIElementComponent>([&](Entity entity, const UIElementComponent &elem) {
		if (!elem.visible)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(entity))
		{
			if (!tag->active)
				return;
		}

		const Rectf r = computeElementRect(elem, screenWidth, screenHeight);
		const Vec2 worldCenter(r.x + r.w * 0.5f, -(r.y + r.h * 0.5f));

		Color tint = elem.tint;
		if (elem.widgetType == UIWidgetType::BUTTON && elem.interactive)
		{
			if (entity == pressedEntity_)
				tint = elem.pressedTint;
			else if (entity == hoveredEntity_)
				tint = elem.hoverTint;
		}

		ResolvedSpriteTextures tex;
		if (resolver && elem.texture.isValid())
			tex = resolver(elem.texture, AssetRef{});

		if (elem.widgetType != UIWidgetType::LABEL)
		{
			SpriteDrawItem bg;
			bg.position = worldCenter;
			bg.size = Vec2(r.w, r.h);
			bg.tint = tint;
			bg.albedoTexture = tex.albedo;
			bg.sampler = tex.sampler;
			bg.texturePixelSize = tex.pixelSize;
			bg.useNineSlice = (elem.nineSlice.left > 0.0f || elem.nineSlice.top > 0.0f);
			bg.nineSlice = elem.nineSlice;
			bg.sortKey = SortKey::make(100, order++, 0.0f);
			renderer.submitSprite(bg);
		}

		if (elem.widgetType == UIWidgetType::PROGRESS_BAR)
		{
			const float prog = std::clamp(elem.progress, 0.0f, 1.0f);
			if (prog > 0.001f)
			{
				const float fillW = std::max(0.0f, (r.w - 4.0f) * prog);
				SpriteDrawItem fill;
				fill.position = Vec2(r.x + 2.0f + fillW * 0.5f, -(r.y + r.h * 0.5f));
				fill.size = Vec2(fillW, std::max(2.0f, r.h - 4.0f));
				fill.tint = elem.fillColor;
				fill.sortKey = SortKey::make(100, order++, 0.0f);
				renderer.submitSprite(fill);
			}
		}

		std::string displayText = !elem.i18nKey.empty() ? Localization::instance().get(elem.i18nKey) : elem.text;
		if (!displayText.empty())
		{
			textReqs.push_back({ displayText, Vec2(r.x + 8.0f, -(r.y + elem.fontSize * 0.9f)), elem.fontSize, Color::white() });
		}
	});

	renderer.flush(cmdList, targetFramebuffer, false);

	if (sdfFont && sdfFont->isLoaded())
	{
		for (const auto &tr : textReqs)
		{
			textRenderer.drawSDFText(device, cmdList, targetFramebuffer, uiCam, *sdfFont, tr.text, tr.pos, tr.fontSize, tr.color);
		}
	}
}

}
