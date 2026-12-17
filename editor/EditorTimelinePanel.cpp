#include "EditorApp.h"
#include <verya/animation/KeyframeTimeline.h>
#include <verya/core/Localization.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace verya {

namespace {

TimelineTrackProperty trackPropertyByIndex(int idx)
{
	switch (idx)
	{
		case 0: return TimelineTrackProperty::POSITION_X;
		case 1: return TimelineTrackProperty::POSITION_Y;
		case 2: return TimelineTrackProperty::ROTATION_DEG;
		case 3: return TimelineTrackProperty::SCALE_X;
		case 4: return TimelineTrackProperty::SCALE_Y;
		case 5: return TimelineTrackProperty::SPRITE_ALPHA;
	}
	return TimelineTrackProperty::POSITION_X;
}

float readCurrentPropertyForEntity(Scene &scene, Entity ent, TimelineTrackProperty prop)
{
	auto &reg = scene.registry();
	if (!reg.isAlive(ent))
		return 0.0f;
	switch (prop)
	{
		case TimelineTrackProperty::POSITION_X:
			return reg.has<Transform2DComponent>(ent) ? reg.get<Transform2DComponent>(ent).position.x : 0.0f;
		case TimelineTrackProperty::POSITION_Y:
			return reg.has<Transform2DComponent>(ent) ? reg.get<Transform2DComponent>(ent).position.y : 0.0f;
		case TimelineTrackProperty::ROTATION_DEG:
			return reg.has<Transform2DComponent>(ent) ? reg.get<Transform2DComponent>(ent).rotationDeg : 0.0f;
		case TimelineTrackProperty::SCALE_X:
			return reg.has<Transform2DComponent>(ent) ? reg.get<Transform2DComponent>(ent).scale.x : 1.0f;
		case TimelineTrackProperty::SCALE_Y:
			return reg.has<Transform2DComponent>(ent) ? reg.get<Transform2DComponent>(ent).scale.y : 1.0f;
		case TimelineTrackProperty::SPRITE_ALPHA:
			return reg.has<SpriteComponent>(ent) ? reg.get<SpriteComponent>(ent).tint.a : 1.0f;
	}
	return 0.0f;
}

} // namespace

///////////////////////////////////////////////////////////
// PUBLIC / MEMBER FUNCTIONS
///////////////////////////////////////////////////////////

void EditorApp::drawTimelinePanel()
{
	if (!moduleRegistry_.isVisible("timeline"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.timeline") + "###Timeline";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();

		const Entity sel = session_.selectedEntity();
		auto &reg = session_.scene().registry();
		if (!sel.isValid() || !reg.isAlive(sel))
		{
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			ImGui::TextWrapped("%s", loc.get("inspector.select_entity").c_str());
			ImGui::PopStyleColor();
			drawPanelBlankContextMenu("timeline");
			ImGui::End();
			if (!visible)
			{
				moduleRegistry_.setVisible("timeline", false);
				saveModuleVisibilitySettings();
			}
			return;
		}

		if (!reg.has<TimelinePlayerComponent>(sel))
		{
			ImGui::TextWrapped("%s", loc.get("timeline.attach_prompt").c_str());
			if (ImGui::Button(loc.get("timeline.attach_btn").c_str()))
			{
				KeyframeClipData defClip;
				defClip.name = "DefaultClip";
				defClip.duration = 2.0f;
				session_.setComponent(sel, "TimelinePlayer", nlohmann::json{
				                                                 { "inlineClipJson", defClip.toJsonString() },
                                                                 { "playing",        false                  },
                                                                 { "loop",           true                   }
                });
			}
			drawPanelBlankContextMenu("timeline");
			ImGui::End();
			if (!visible)
			{
				moduleRegistry_.setVisible("timeline", false);
				saveModuleVisibilitySettings();
			}
			return;
		}

		auto &tp = reg.get<TimelinePlayerComponent>(sel);
		KeyframeClipData clip;
		if (!tp.inlineClipJson.empty() && tp.inlineClipJson != "{}")
			clip.fromJsonString(tp.inlineClipJson);

		bool clipChanged = false;

		// Transport bar
		const float tlRightEdge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		if (tp.playing)
		{
			if (ImGui::SmallButton(loc.get("action.pause").c_str()))
				session_.setComponent(sel, "TimelinePlayer", nlohmann::json{
				                                                 { "playing", false }
                });
		}
		else
		{
			if (ImGui::SmallButton(loc.get("action.play").c_str()))
				session_.setComponent(sel, "TimelinePlayer", nlohmann::json{
				                                                 { "playing", true }
                });
		}
		ImGui::SameLine();
		if (ImGui::SmallButton(loc.get("action.stop").c_str()))
		{
			session_.setComponent(sel, "TimelinePlayer", nlohmann::json{
			                                                 { "playing", false },
                                                             { "elapsed", 0.0f  }
            });
			KeyframeTimelineSystem::applyClipAtTime(session_.scene(), sel, clip, 0.0f);
		}
		auto wrapTlSameLine = [&](float needW) {
			if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + needW <= tlRightEdge)
				ImGui::SameLine();
		};
		wrapTlSameLine(ImGui::CalcTextSize(loc.get("prop.loop").c_str()).x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
		bool lp = tp.loop;
		if (ImGui::Checkbox((loc.get("prop.loop") + "##TlPanelLoop").c_str(), &lp))
			session_.setComponent(sel, "TimelinePlayer", nlohmann::json{
			                                                 { "loop", lp }
            });

		wrapTlSameLine(85.0f * appliedUiScale_ + ImGui::CalcTextSize(loc.get("timeline.duration").c_str()).x + ImGui::GetStyle().ItemInnerSpacing.x);
		ImGui::SetNextItemWidth(85.0f * appliedUiScale_);
		if (ImGui::DragFloat(loc.get("timeline.duration").c_str(), &clip.duration, 0.05f, 0.1f, 120.0f, "%.2f"))
			clipChanged = true;

		wrapTlSameLine(160.0f * appliedUiScale_ + ImGui::CalcTextSize(loc.get("timeline.time").c_str()).x + ImGui::GetStyle().ItemInnerSpacing.x);
		ImGui::SetNextItemWidth(160.0f * appliedUiScale_);
		if (ImGui::SliderFloat(loc.get("timeline.time").c_str(), &tp.elapsed, 0.0f, clip.duration, "%.2f"))
		{
			KeyframeTimelineSystem::applyClipAtTime(session_.scene(), sel, clip, tp.elapsed);
		}

		// Track Selector & Add Keyframe
		static constexpr const char *kTrackNames[] = {
			"Position X", "Position Y", "Rotation", "Scale X", "Scale Y", "Sprite Alpha"
		};
		ImGui::SetNextItemWidth(140.0f * appliedUiScale_);
		if (ImGui::Combo(loc.get("timeline.track").c_str(), &timelineSelectedTrack_, kTrackNames, 6))
			timelineSelectedKey_ = -1;

		const TimelineTrackProperty activeProp = trackPropertyByIndex(timelineSelectedTrack_);
		KeyframeTrack *activeTrack = nullptr;
		for (KeyframeTrack &tr : clip.tracks)
		{
			if (tr.property == activeProp)
			{
				activeTrack = &tr;
				break;
			}
		}

		ImGui::SameLine();
		if (ImGui::SmallButton(loc.get("timeline.add_key").c_str()))
		{
			if (!activeTrack)
			{
				clip.tracks.push_back(KeyframeTrack{ activeProp, {} });
				activeTrack = &clip.tracks.back();
			}
			Keyframe kf;
			kf.time = std::clamp(tp.elapsed, 0.0f, clip.duration);
			kf.value = readCurrentPropertyForEntity(session_.scene(), sel, activeProp);
			kf.interp = KeyframeInterp::LINEAR;
			activeTrack->keyframes.push_back(kf);
			activeTrack->sortKeyframes();
			clipChanged = true;
		}

		if (activeTrack && timelineSelectedKey_ >= 0 && static_cast<size_t>(timelineSelectedKey_) < activeTrack->keyframes.size())
		{
			Keyframe &kf = activeTrack->keyframes[static_cast<size_t>(timelineSelectedKey_)];
			ImGui::SameLine();
			ImGui::SetNextItemWidth(90.0f * appliedUiScale_);
			if (ImGui::DragFloat(loc.get("timeline.value").c_str(), &kf.value, 0.5f))
			{
				clipChanged = true;
				KeyframeTimelineSystem::applyClipAtTime(session_.scene(), sel, clip, tp.elapsed);
			}
			ImGui::SameLine();
			static constexpr const char *kInterpNames[] = { "Step", "Linear", "EaseIn", "EaseOut", "EaseInOut", "CubicBezier" };
			int interpIdx = static_cast<int>(kf.interp);
			ImGui::SetNextItemWidth(105.0f * appliedUiScale_);
			if (ImGui::Combo(loc.get("timeline.interp").c_str(), &interpIdx, kInterpNames, 6))
			{
				kf.interp = static_cast<KeyframeInterp>(std::clamp(interpIdx, 0, 5));
				clipChanged = true;
			}
			ImGui::SameLine();
			if (ImGui::SmallButton(loc.get("timeline.del_key").c_str()))
			{
				activeTrack->keyframes.erase(activeTrack->keyframes.begin() + timelineSelectedKey_);
				timelineSelectedKey_ = -1;
				clipChanged = true;
			}
		}

		// Timeline Ruler, Scrubber, Keyframe Diamonds & Curve Plot
		ImGui::BeginChild("TimelineCanvas", ImVec2(0.0f, 0.0f), true);
		checkChildBlankRightClick("timeline");
		const ImVec2 canvasPos = ImGui::GetCursorScreenPos();
		const ImVec2 canvasAvail = ImGui::GetContentRegionAvail();
		const float canvasW = std::max(120.0f, canvasAvail.x);
		const float canvasH = std::max(80.0f, canvasAvail.y);
		ImGui::InvisibleButton("##TlCanvasInteract", ImVec2(canvasW, canvasH));
		ImDrawList *dl = ImGui::GetWindowDrawList();

		const float padX = 12.0f * appliedUiScale_;
		const float trackLeft = canvasPos.x + padX;
		const float trackRight = canvasPos.x + canvasW - padX;
		const float trackW = std::max(40.0f, trackRight - trackLeft);
		const float rulerY = canvasPos.y + 20.0f * appliedUiScale_;
		const float diamondY = canvasPos.y + 38.0f * appliedUiScale_;
		const float curveTop = canvasPos.y + 54.0f * appliedUiScale_;
		const float curveBot = canvasPos.y + canvasH - 10.0f * appliedUiScale_;

		dl->AddLine(ImVec2(trackLeft, rulerY), ImVec2(trackRight, rulerY), IM_COL32(120, 130, 150, 200), 1.0f);
		for (int t = 0; t <= 10; ++t)
		{
			const float u = static_cast<float>(t) / 10.0f;
			const float tx = trackLeft + trackW * u;
			dl->AddLine(ImVec2(tx, rulerY - 6.0f), ImVec2(tx, rulerY), IM_COL32(160, 170, 190, 200), 1.0f);
			char tbuf[16] = {};
			std::snprintf(tbuf, sizeof(tbuf), "%.1fs", clip.duration * u);
			dl->AddText(ImVec2(tx + 2.0f, canvasPos.y + 2.0f), IM_COL32(170, 180, 198, 220), tbuf);
		}

		// Playhead scrubber
		const float playU = std::clamp(tp.elapsed / std::max(0.05f, clip.duration), 0.0f, 1.0f);
		const float playX = trackLeft + trackW * playU;
		dl->AddLine(ImVec2(playX, canvasPos.y), ImVec2(playX, canvasPos.y + canvasH), IM_COL32(240, 92, 92, 230), 1.8f);

		const ImVec2 mp = ImGui::GetIO().MousePos;
		const bool hoveredCanvas = ImGui::IsItemHovered();
		if (hoveredCanvas && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			timelineDraggingKey_ = -1;
			if (activeTrack)
			{
				for (size_t i = 0; i < activeTrack->keyframes.size(); ++i)
				{
					const float ku = std::clamp(activeTrack->keyframes[i].time / std::max(0.05f, clip.duration), 0.0f, 1.0f);
					const float kx = trackLeft + trackW * ku;
					if (std::abs(mp.x - kx) <= 9.0f * appliedUiScale_ && std::abs(mp.y - diamondY) <= 10.0f * appliedUiScale_)
					{
						timelineSelectedKey_ = static_cast<int>(i);
						timelineDraggingKey_ = static_cast<int>(i);
						break;
					}
				}
			}
			if (timelineDraggingKey_ < 0 && mp.y <= rulerY + 8.0f)
			{
				const float nu = std::clamp((mp.x - trackLeft) / trackW, 0.0f, 1.0f);
				tp.elapsed = nu * clip.duration;
				KeyframeTimelineSystem::applyClipAtTime(session_.scene(), sel, clip, tp.elapsed);
			}
		}

		if (timelineDraggingKey_ >= 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && activeTrack && static_cast<size_t>(timelineDraggingKey_) < activeTrack->keyframes.size())
		{
			const float nu = std::clamp((mp.x - trackLeft) / trackW, 0.0f, 1.0f);
			activeTrack->keyframes[static_cast<size_t>(timelineDraggingKey_)].time = nu * clip.duration;
			clipChanged = true;
		}
		if (timelineDraggingKey_ >= 0 && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
		{
			if (activeTrack)
			{
				activeTrack->sortKeyframes();
				clipChanged = true;
			}
			timelineDraggingKey_ = -1;
		}

		if (activeTrack && !activeTrack->keyframes.empty())
		{
			float minV = activeTrack->keyframes.front().value;
			float maxV = activeTrack->keyframes.front().value;
			for (const Keyframe &k : activeTrack->keyframes)
			{
				minV = std::min(minV, k.value);
				maxV = std::max(maxV, k.value);
			}
			if (std::abs(maxV - minV) < 1.0f)
			{
				minV -= 1.0f;
				maxV += 1.0f;
			}

			// Curve preview polyline
			if (curveBot > curveTop + 12.0f)
			{
				constexpr int SAMPLES = 64;
				ImVec2 prevPt{};
				const ImU32 curveCol = ImGui::ColorConvertFloat4ToU32(ImVec4(accentColor_.x, accentColor_.y, accentColor_.z, 0.95f));
				for (int s = 0; s <= SAMPLES; ++s)
				{
					const float u = static_cast<float>(s) / static_cast<float>(SAMPLES);
					const float v = activeTrack->evaluate(u * clip.duration);
					const float yn = std::clamp((v - minV) / (maxV - minV), 0.0f, 1.0f);
					const ImVec2 pt(trackLeft + trackW * u, curveBot - yn * (curveBot - curveTop));
					if (s > 0)
						dl->AddLine(prevPt, pt, curveCol, 1.8f);
					prevPt = pt;
				}
			}

			// Keyframe diamonds
			const float r = 6.0f * appliedUiScale_;
			for (size_t i = 0; i < activeTrack->keyframes.size(); ++i)
			{
				const float ku = std::clamp(activeTrack->keyframes[i].time / std::max(0.05f, clip.duration), 0.0f, 1.0f);
				const float kx = trackLeft + trackW * ku;
				const bool isKeySel = (static_cast<int>(i) == timelineSelectedKey_);
				const ImU32 col = isKeySel ? IM_COL32(255, 200, 72, 255) : IM_COL32(95, 195, 255, 240);
				dl->AddQuadFilled(
				    ImVec2(kx, diamondY - r),
				    ImVec2(kx + r, diamondY),
				    ImVec2(kx, diamondY + r),
				    ImVec2(kx - r, diamondY),
				    col);
			}
		}
		ImGui::EndChild();

		if (clipChanged)
			session_.setComponent(sel, "TimelinePlayer", nlohmann::json{
			                                                 { "inlineClipJson", clip.toJsonString() }
            });

		drawPanelBlankContextMenu("timeline");
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("timeline", false);
		saveModuleVisibilitySettings();
	}
}

}
