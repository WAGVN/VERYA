#include "EditorApp.h"
#include <verya/core/Localization.h>
#include <verya/graphics/DebugDraw2D.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace verya {

namespace {

ImVec4 toImVec4(const Vec4 &v)
{
	return ImVec4(v.x, v.y, v.z, v.w);
}

const char *busDisplayName(AudioBus bus)
{
	switch (bus)
	{
		case AudioBus::MASTER: return "Master";
		case AudioBus::SFX: return "SFX";
		case AudioBus::MUSIC: return "Music";
		case AudioBus::AMBIENCE: return "Ambience";
		case AudioBus::UI: return "UI";
	}
	return "SFX";
}

void drawLevelMeterBar(float rms, float peak, const ImVec4 &accentCol, const ImVec4 &dangerCol, float height)
{
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const float availW = std::max(40.0f, ImGui::GetContentRegionAvail().x);
	ImGui::Dummy(ImVec2(availW, height));

	ImDrawList *dl = ImGui::GetWindowDrawList();
	dl->AddRectFilled(pos, ImVec2(pos.x + availW, pos.y + height), IM_COL32(28, 32, 40, 220), 3.0f);

	const float clampedRms = std::clamp(rms, 0.0f, 1.0f);
	if (clampedRms > 0.005f)
	{
		const ImU32 barCol = clampedRms > 0.85f ? ImGui::ColorConvertFloat4ToU32(dangerCol) : ImGui::ColorConvertFloat4ToU32(accentCol);
		dl->AddRectFilled(pos, ImVec2(pos.x + availW * clampedRms, pos.y + height), barCol, 3.0f);
	}

	const float clampedPeak = std::clamp(peak, 0.0f, 1.0f);
	if (clampedPeak > 0.01f)
	{
		const float px = pos.x + availW * clampedPeak;
		dl->AddLine(ImVec2(px, pos.y + 1.0f), ImVec2(px, pos.y + height - 1.0f), IM_COL32(255, 220, 90, 255), 2.0f);
	}

	dl->AddRect(pos, ImVec2(pos.x + availW, pos.y + height), IM_COL32(90, 100, 120, 150), 3.0f);
}

} // namespace

///////////////////////////////////////////////////////////
// PUBLIC / MEMBER FUNCTIONS
///////////////////////////////////////////////////////////

void EditorApp::drawAudioDebugPanel()
{
	if (!moduleRegistry_.isVisible("audio_debug"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.audio_debug") + "###AudioDebug";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();

		AudioEngine &audio = session_.audio();
		ImGui::TextWrapped(loc.get("audio.device").c_str(), audio.deviceName().c_str(), audio.sampleRate(), audio.channels());
		if (audio.isUsingNullDevice())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(dangerColor_));
			ImGui::TextWrapped("%s", loc.get("audio.null_warning").c_str());
			ImGui::PopStyleColor();
		}

		if (ImGui::Button(loc.get("audio.stop_all").c_str()))
		{
			audio.stopAll();
			audioFeedbackMsg_.clear();
		}
		if (!audioFeedbackMsg_.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(dangerColor_));
			ImGui::TextWrapped("%s", audioFeedbackMsg_.c_str());
			ImGui::PopStyleColor();
		}

		ImGui::Separator();
		if (ImGui::CollapsingHeader(loc.get("audio.buses").c_str(), ImGuiTreeNodeFlags_DefaultOpen))
		{
			static constexpr AudioBus kBuses[] = {
				AudioBus::MASTER, AudioBus::SFX, AudioBus::MUSIC, AudioBus::AMBIENCE, AudioBus::UI
			};
			for (AudioBus bus : kBuses)
			{
				ImGui::PushID(static_cast<int>(bus));
				bool muted = audio.isBusMuted(bus);
				if (ImGui::Checkbox(loc.get("audio.mute").c_str(), &muted))
					audio.setBusMuted(bus, muted);
				ImGui::SameLine();
				float vol = audio.busVolume(bus);
				ImGui::SetNextItemWidth(std::max(100.0f, ImGui::GetContentRegionAvail().x * 0.48f));
				if (ImGui::SliderFloat(busDisplayName(bus), &vol, 0.0f, 1.0f, "%.2f"))
					audio.setBusVolume(bus, vol);
				const AudioBusLevel lvl = audio.busLevel(bus);
				drawLevelMeterBar(lvl.rms, lvl.peak, toImVec4(successColor_), toImVec4(dangerColor_), 7.0f * appliedUiScale_);
				ImGui::PopID();
			}
		}

		ImGui::Separator();
		if (ImGui::CollapsingHeader(loc.get("audio.music").c_str(), ImGuiTreeNodeFlags_DefaultOpen))
		{
			const AudioMusicStatus mst = audio.musicStatus();
			if (mst.playing)
			{
				ImGui::TextWrapped("%s (vol: %.2f, fade: %.2f%s)", mst.path.c_str(), mst.volume, mst.fade, mst.loop ? ", loop" : "");
				if (ImGui::Button(loc.get("audio.stop_music").c_str()))
					audio.stopMusic(0.0f);
			}
			else
			{
				ImGui::TextDisabled("%s", loc.get("audio.music_idle").c_str());
			}
		}

		const auto voices = audio.activeVoices();
		const std::string voicesHeader = loc.format("audio.voices", std::to_string(voices.size())) + "###AudioVoicesHeader";
		if (ImGui::CollapsingHeader(voicesHeader.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (voices.empty())
			{
				ImGui::TextDisabled("-");
			}
			else
			{
				for (const AudioVoiceInfo &v : voices)
				{
					ImGui::PushID(static_cast<int>(v.id & 0x7FFFFFFF));
					ImGui::Text("#%llu %s [%s] v:%.2f pan:%.2f",
					            static_cast<unsigned long long>(v.id),
					            v.path.c_str(),
					            busDisplayName(v.bus),
					            v.volume,
					            v.pan);
					ImGui::SameLine();
					if (ImGui::SmallButton(loc.get("audio.stop").c_str()))
						audio.stopVoice(v.id);
					ImGui::PopID();
				}
			}
		}

		ImGui::Separator();
		if (ImGui::CollapsingHeader(loc.get("audio.audition_entity").c_str(), ImGuiTreeNodeFlags_DefaultOpen))
		{
			const Entity sel = session_.selectedEntity();
			auto &reg = session_.scene().registry();
			if (!sel.isValid() || !reg.isAlive(sel) || !reg.has<AudioSource2DComponent>(sel))
			{
				ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
				ImGui::TextWrapped("%s", loc.get("inspector.select_entity").c_str());
				ImGui::PopStyleColor();
			}
			else
			{
				const auto &src = reg.get<AudioSource2DComponent>(sel);
				ImGui::TextWrapped("%s: %s", loc.get("prop.audio_path").c_str(), src.audio.pathHint.empty() ? "-" : src.audio.pathHint.c_str());

				float vol = src.volume;
				if (ImGui::SliderFloat((loc.get("prop.volume") + "##AudDbgVol").c_str(), &vol, 0.0f, 2.0f, "%.2f"))
					session_.setComponent(sel, "AudioSource2D", nlohmann::json{
					                                                { "volume", vol }
                    });

				bool lp = src.loop;
				if (ImGui::Checkbox((loc.get("prop.loop") + "##AudDbgLoop").c_str(), &lp))
					session_.setComponent(sel, "AudioSource2D", nlohmann::json{
					                                                { "loop", lp }
                    });

				Vec2 srcPos(0.0f);
				if (const auto *wt = reg.tryGet<WorldTransform2DComponent>(sel))
					srcPos = wt->position;
				else if (const auto *tr = reg.tryGet<Transform2DComponent>(sel))
					srcPos = tr->position;

				const AudioSpatialParams sp = AudioEngine::compute2DSpatial(audio.listenerPosition(), srcPos, src.minDistance, src.maxDistance);
				ImGui::TextWrapped(loc.get("audio.spatial_info").c_str(), sp.pan, sp.attenuation * 100.0f, src.minDistance, src.maxDistance);

				// Visual 2D pan & attenuation bar
				const ImVec2 barPos = ImGui::GetCursorScreenPos();
				const float barW = std::max(80.0f, ImGui::GetContentRegionAvail().x);
				const float barH = 14.0f * appliedUiScale_;
				ImGui::Dummy(ImVec2(barW, barH));
				ImDrawList *dl = ImGui::GetWindowDrawList();
				dl->AddRectFilled(barPos, ImVec2(barPos.x + barW, barPos.y + barH), IM_COL32(30, 35, 44, 220), 3.0f);
				const float midX = barPos.x + barW * 0.5f;
				dl->AddLine(ImVec2(midX, barPos.y), ImVec2(midX, barPos.y + barH), IM_COL32(130, 140, 160, 180), 1.0f);
				const float panX = barPos.x + barW * ((sp.pan + 1.0f) * 0.5f);
				dl->AddCircleFilled(ImVec2(panX, barPos.y + barH * 0.5f), barH * 0.36f, ImGui::ColorConvertFloat4ToU32(toImVec4(accentColor_)));

				if (ImGui::Button((loc.get("audio.play_preview") + "##EntityAudio").c_str()))
				{
					const uint64 vid = src.spatial2D
					    ? audio.playSfx2D(src.audio.pathHint, srcPos, src.minDistance, src.maxDistance, AudioEngine::busFromName(src.bus), src.volume, src.pitch)
					    : audio.playSfx(src.audio.pathHint, AudioEngine::busFromName(src.bus), src.volume, src.pitch);
					if (vid == 0)
						audioFeedbackMsg_ = loc.get("audio.preview_missing") + src.audio.pathHint;
					else
						audioFeedbackMsg_.clear();
				}
				ImGui::SameLine();
				if (ImGui::Button((loc.get("audio.stop_all") + "##EntityAudioStop").c_str()))
					audio.stopAllSfx();
			}
		}
		drawPanelBlankContextMenu("audio_debug");
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("audio_debug", false);
		saveModuleVisibilitySettings();
	}
}

void EditorApp::drawRenderDebugPanel()
{
	if (!moduleRegistry_.isVisible("render_debug"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.render_debug") + "###RenderDebug";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();

		const char *viewKeys[] = {
			"render.target.final",
			"render.target.albedo",
			"render.target.normal",
			"render.target.shadow",
			"render.target.lit"
		};
		const std::string curLabel = loc.get(viewKeys[static_cast<int>(renderDebugView_)]);
		if (ImGui::BeginCombo(loc.get("render.target_view").c_str(), curLabel.c_str()))
		{
			for (int i = 0; i < 5; ++i)
			{
				const bool sel = (static_cast<int>(renderDebugView_) == i);
				if (ImGui::Selectable(loc.get(viewKeys[i]).c_str(), sel))
					renderDebugView_ = static_cast<RenderDebugView>(i);
				if (sel)
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}

		ImGui::Checkbox(loc.get("render.apply_to_viewport").c_str(), &applyDebugViewToViewport_);

		if (nvrhi::ITexture *previewTex = pipeline_.debugViewTexture(renderDebugView_))
		{
			const float availW = std::max(120.0f, ImGui::GetContentRegionAvail().x);
			const float aspect = (pipeline_.finalRT().height() > 0)
			    ? static_cast<float>(pipeline_.finalRT().width()) / static_cast<float>(pipeline_.finalRT().height())
			    : (16.0f / 9.0f);
			const float prevW = std::min(availW, 320.0f * appliedUiScale_);
			const float prevH = std::clamp(prevW / std::max(0.25f, aspect), 80.0f, 200.0f * appliedUiScale_);
			ImGui::Image(reinterpret_cast<ImTextureID>(previewTex), ImVec2(prevW, prevH));
		}

		ImGui::Separator();
		const auto &st = pipeline_.renderer().lastStats();
		ImGui::Text(loc.get("profiler.fps").c_str(), clock_.fps(), clock_.deltaTime() * 1000.0f);
		ImGui::Text("%s (%ux%u)", loc.get("profiler.draw_calls").c_str(), st.drawCalls, pipeline_.finalRT().width(), pipeline_.finalRT().height());
		ImGui::Text(loc.get("profiler.submitted").c_str(), st.submittedSprites);
		ImGui::Text(loc.get("profiler.culled").c_str(), st.culledSprites);
		ImGui::Text(loc.get("profiler.quads").c_str(), st.emittedQuads);
		ImGui::Text("Camera: (%.1f, %.1f) | Zoom: %.0f%%", editorCamera_.position().x, editorCamera_.position().y, editorCamera_.zoom() * 100.0f);

		ImGui::Separator();
		ImGui::Checkbox(loc.get("viewport.colliders").c_str(), &session_.debugDrawFlags().colliders);
		ImGui::SameLine();
		ImGui::Checkbox(loc.get("viewport.lights").c_str(), &session_.debugDrawFlags().lights);
		ImGui::SameLine();
		ImGui::Checkbox(loc.get("viewport.occluders").c_str(), &session_.debugDrawFlags().occluders);

		bool grid = settings_.data().showViewportGrid;
		if (ImGui::Checkbox(loc.get("settings.show_grid").c_str(), &grid))
		{
			settings_.data().showViewportGrid = grid;
			settings_.save();
		}
		ImGui::Checkbox(loc.get("render.bypass_lighting").c_str(), &bypassLighting_);
		ImGui::SameLine();
		ImGui::Checkbox(loc.get("render.bypass_postprocess").c_str(), &bypassPostProcess_);

		if (ImGui::Button(loc.get("action.step").c_str()))
			session_.stepSimulation(1.0f / 60.0f);

		ImGui::Separator();
		if (ImGui::Button(loc.get("render.capture_png").c_str()))
			pendingDialog_ = DeferredDialogRequest::CAPTURE_SCREENSHOT_PNG;

		if (!videoRecorder_.isRecording())
		{
			if (ImGui::Button(loc.get("render.rec_start_avi").c_str()))
				pendingDialog_ = DeferredDialogRequest::RECORD_VIDEO_AVI;
			ImGui::SameLine();
			if (ImGui::Button(loc.get("render.rec_start_png").c_str()))
				pendingDialog_ = DeferredDialogRequest::RECORD_PNG_SEQ_DIR;
		}
		else
		{
			ImGui::PushStyleColor(ImGuiCol_Button, toImVec4(dangerColor_));
			const std::string stopLbl = loc.format("render.rec_stop", std::to_string(videoRecorder_.frameCount()));
			if (ImGui::Button(stopLbl.c_str()))
			{
				const std::string outPath = videoRecorder_.outputPath();
				videoRecorder_.stop();
				captureFeedbackMsg_ = loc.get("render.rec_status") + outPath;
			}
			ImGui::PopStyleColor();
		}

		if (!captureFeedbackMsg_.empty())
			ImGui::TextWrapped("%s", captureFeedbackMsg_.c_str());
		drawPanelBlankContextMenu("render_debug");
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("render_debug", false);
		saveModuleVisibilitySettings();
	}
}

}
