#include <verya/ui/UISystem.h>
#include <verya/core/Localization.h>
#include <algorithm>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

namespace {

std::pair<uint32, uint32> resolveCanvasSize(const Scene &scene, uint32 screenW, uint32 screenH)
{
	uint32 cw = std::max(1u, screenW);
	uint32 ch = std::max(1u, screenH);
	scene.registry().each<UICanvasComponent>([&](Entity, const UICanvasComponent &c) {
		if (c.visible && c.referenceWidth > 0 && c.referenceHeight > 0)
		{
			cw = c.referenceWidth;
			ch = c.referenceHeight;
		}
	});
	return { cw, ch };
}

}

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
	const auto [canvasW, canvasH] = resolveCanvasSize(scene, screenWidth, screenHeight);
	const float sw = static_cast<float>(std::max(1u, screenWidth));
	const float sh = static_cast<float>(std::max(1u, screenHeight));
	const Vec2 mousePos = input.mousePosition();
	const Vec2 uiMouse(mousePos.x * (static_cast<float>(canvasW) / sw), mousePos.y * (static_cast<float>(canvasH) / sh));

	Entity topHover = INVALID_ENTITY;
	reg.each<UIElementComponent>([&](Entity entity, const UIElementComponent &elem) {
		if (!elem.visible || !elem.interactive)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(entity))
		{
			if (!tag->active)
				return;
		}
		if (const auto *wt = reg.tryGet<WorldTransform2DComponent>(entity))
		{
			if (!wt->activeInHierarchy)
				return;
		}
		const Rectf r = computeElementRect(elem, canvasW, canvasH);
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

	const auto [canvasW, canvasH] = resolveCanvasSize(scene, screenWidth, screenHeight);

	// Screen-space orthographic camera where (0,0) is top-left and (+canvasW, -canvasH) is bottom-right
	Camera2D uiCam(canvasW, canvasH);
	uiCam.setPosition(Vec2(static_cast<float>(canvasW) * 0.5f, -static_cast<float>(canvasH) * 0.5f));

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
	const float sdfRatio = (sdfFont && sdfFont->isLoaded() && sdfFont->lineHeight() > 0.0f)
	    ? (sdfFont->ascent() / sdfFont->lineHeight())
	    : 0.78f;

	reg.each<UIElementComponent>([&](Entity entity, const UIElementComponent &elem) {
		if (!elem.visible)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(entity))
		{
			if (!tag->active)
				return;
		}
		if (const auto *wt = reg.tryGet<WorldTransform2DComponent>(entity))
		{
			if (!wt->activeInHierarchy)
				return;
		}

		const Rectf r = computeElementRect(elem, canvasW, canvasH);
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

		if (elem.widgetType == UIWidgetType::PROGRESS_BAR)
		{
			if (tex.albedo)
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
			else
			{
				// Sleek dark recessed progress track with subtle slate border
				SpriteDrawItem border;
				border.position = worldCenter;
				border.size = Vec2(r.w, r.h);
				border.tint = Color(0.26f, 0.31f, 0.40f, 0.90f);
				border.sortKey = SortKey::make(100, order++, 0.0f);
				renderer.submitSprite(border);

				SpriteDrawItem track;
				track.position = worldCenter;
				track.size = Vec2(std::max(1.0f, r.w - 2.0f), std::max(1.0f, r.h - 2.0f));
				track.tint = Color(0.08f, 0.10f, 0.14f, 0.94f);
				track.sortKey = SortKey::make(100, order++, 0.0f);
				renderer.submitSprite(track);
			}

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
		else if (elem.widgetType != UIWidgetType::LABEL)
		{
			SpriteDrawItem bg;
			bg.position = worldCenter;
			bg.size = Vec2(r.w, r.h);
			bg.tint = (!tex.albedo && tint == Color::white()) ? Color(0.11f, 0.13f, 0.18f, 0.88f) : tint;
			bg.albedoTexture = tex.albedo;
			bg.sampler = tex.sampler;
			bg.texturePixelSize = tex.pixelSize;
			bg.useNineSlice = tex.albedo && (elem.nineSlice.left > 0.0f || elem.nineSlice.top > 0.0f);
			bg.nineSlice = elem.nineSlice;
			bg.sortKey = SortKey::make(100, order++, 0.0f);
			renderer.submitSprite(bg);
		}

		const std::string localized = !elem.i18nKey.empty() ? Localization::instance().get(elem.i18nKey) : std::string();
		const std::string &displayText = !elem.i18nKey.empty() ? localized : elem.text;
		if (!displayText.empty())
		{
			const float ascentPx = elem.fontSize * sdfRatio;
			const bool centerText = (elem.widgetType == UIWidgetType::BUTTON || elem.widgetType == UIWidgetType::SLOT);
			float textX = r.x + 8.0f;
			if (centerText && sdfFont && sdfFont->isLoaded())
			{
				const Vec2 measured = TextRenderer::measureText(*sdfFont, displayText, elem.fontSize);
				textX = r.x + std::max(4.0f, (r.w - measured.x) * 0.5f);
			}
			const float textBaselineY = -(r.y + r.h * 0.5f + ascentPx * 0.42f);
			const Color textCol = (elem.widgetType == UIWidgetType::BUTTON)
			    ? Color(0.95f, 0.97f, 1.0f, 1.0f)
			    : Color(0.92f, 0.94f, 0.98f, 1.0f);
			textReqs.push_back({ displayText, Vec2(textX, textBaselineY), elem.fontSize, textCol });
		}
	});

	renderer.flush(cmdList, targetFramebuffer, false);

	if (sdfFont && sdfFont->isLoaded() && !textReqs.empty())
	{
		textRenderer.beginSDFBatch();
		for (const auto &tr : textReqs)
			textRenderer.submitSDFText(*sdfFont, tr.text, tr.pos, tr.fontSize, tr.color);
		textRenderer.flushSDFBatch(device, cmdList, targetFramebuffer, uiCam, *sdfFont);
	}
}

}
