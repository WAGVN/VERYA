#include <verya/graphics/Animation.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/VFS.h>
#include <verya/core/Log.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

float AnimationClip::totalDuration() const
{
	float sum = 0.0f;
	for (const AnimationFrame &f : frames)
		sum += std::max(0.0001f, f.duration);
	return sum;
}

void AnimationLibrary::addClip(const AnimationClip &clip)
{
	clips_[clip.name] = clip;
}

const AnimationClip *AnimationLibrary::findClip(const std::string &name) const
{
	auto it = clips_.find(name);
	return (it != clips_.end()) ? &it->second : nullptr;
}

bool AnimationLibrary::loadFromJsonString(const std::string &jsonText, const TextureAtlas *atlas)
{
	try
	{
		const nlohmann::json doc = nlohmann::json::parse(jsonText);
		if (!doc.contains("clips") || !doc["clips"].is_object())
			return false;

		for (auto it = doc["clips"].begin(); it != doc["clips"].end(); ++it)
		{
			const auto &cj = it.value();
			AnimationClip clip;
			clip.name = it.key();
			const std::string modeStr = cj.value("playMode", "loop");
			if (modeStr == "once")
				clip.playMode = AnimationPlayMode::ONCE;
			else if (modeStr == "ping_pong")
				clip.playMode = AnimationPlayMode::PING_PONG;
			else
				clip.playMode = AnimationPlayMode::LOOP;

			if (cj.contains("frames") && cj["frames"].is_array())
			{
				for (const auto &fj : cj["frames"])
				{
					AnimationFrame frame;
					frame.regionName = fj.value("region", "");
					frame.duration = fj.value("duration", 0.1f);
					if (atlas && !frame.regionName.empty())
					{
						if (const AtlasRegion *reg = atlas->findRegion(frame.regionName))
							frame.uvRect = reg->uvRect;
					}
					if (fj.contains("uv") && fj["uv"].is_array() && fj["uv"].size() >= 4)
						frame.uvRect = Rectf(fj["uv"][0].get<float>(), fj["uv"][1].get<float>(), fj["uv"][2].get<float>(), fj["uv"][3].get<float>());
					clip.frames.push_back(std::move(frame));
				}
			}

			if (cj.contains("events") && cj["events"].is_array())
			{
				for (const auto &ej : cj["events"])
				{
					AnimationEvent ev;
					ev.frameIndex = ej.value("frame", 0u);
					ev.eventName = ej.value("name", "");
					ev.payload = ej.value("payload", "");
					clip.events.push_back(std::move(ev));
				}
			}

			clips_[clip.name] = std::move(clip);
		}
		return true;
	}
	catch (const std::exception &e)
	{
		VERYA_LOG_ERROR("Animation", "Failed to parse animation clips JSON: ", e.what());
		return false;
	}
}

bool AnimationLibrary::loadFromFile(const std::string &filePath, const TextureAtlas *atlas)
{
	std::ifstream in(filePath, std::ios::in | std::ios::binary);
	if (!in.is_open())
		return false;
	std::ostringstream oss;
	oss << in.rdbuf();
	return loadFromJsonString(oss.str(), atlas);
}

bool AnimationLibrary::loadFromVFS(const VFS &vfs, const AssetDatabase &assetDb, const Scene *scene, const TextureAtlas *atlas)
{
	std::vector<std::string> candidates;
	std::unordered_set<std::string> seen;
	auto addCandidate = [&](const std::string &path) {
		const std::string norm = VFS::normalizePath(path);
		if (norm.empty() || !seen.insert(norm).second)
			return;
		candidates.push_back(norm);
	};

	if (scene)
	{
		scene->registry().each<AnimatorComponent>([&](Entity, const AnimatorComponent &anim) {
			const std::string resolved = assetDb.resolvePath(anim.atlas);
			if (!resolved.empty())
				addCandidate(resolved);
		});
	}

	for (const AssetRecord &rec : assetDb.allRecords())
	{
		std::string lower = rec.virtualPath;
		std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
			return static_cast<char>(std::tolower(c));
		});
		if (rec.type == AssetType::ATLAS || lower.ends_with(".anim.json") || lower.ends_with(".clips.json"))
			addCandidate(rec.virtualPath);
	}

	for (const std::string &f : vfs.listFiles("assets/animations"))
		addCandidate(f);
	for (const std::string &f : vfs.listFiles("animations"))
		addCandidate(f);

	bool anyLoaded = false;
	for (const std::string &path : candidates)
	{
		if (path.size() < 5 || path.compare(path.size() - 5, 5, ".json") != 0)
			continue;
		std::string text;
		if (!vfs.readString(path, text))
			continue;
		try
		{
			const nlohmann::json doc = nlohmann::json::parse(text);
			if (doc.contains("clips") && doc["clips"].is_object())
			{
				if (loadFromJsonString(text, atlas))
					anyLoaded = true;
			}
		}
		catch (...)
		{
		}
	}
	return anyLoaded;
}

void AnimationSystem::update(Scene &scene, const AnimationLibrary &library, float dt, const AnimationEventCallback &onEvent)
{
	if (dt < 0.0f)
		dt = 0.0f;

	Registry &reg = scene.registry();
	reg.each<AnimatorComponent>([&](Entity entity, AnimatorComponent &anim) {
		const AnimationClip *clip = library.findClip(anim.currentClip);
		if (!clip || clip->frames.empty())
			return;

		const uint32 frameCount = static_cast<uint32>(clip->frames.size());
		if (anim.frameIndex >= frameCount)
			anim.frameIndex = 0;

		if (anim.playing && dt > 0.0f)
		{
			const AnimationPlayMode mode = anim.loop ? clip->playMode : AnimationPlayMode::ONCE;
			const float totalDur = clip->totalDuration();
			const float prevTime = anim.elapsed;
			const float step = dt * anim.speed;
			anim.elapsed += step;

			auto sampleFrameAt = [&](float t) -> uint32 {
				if (frameCount == 1 || totalDur <= 0.0f)
					return 0;

				float localT = t;
				if (mode == AnimationPlayMode::LOOP)
				{
					localT = std::fmod(t, totalDur);
					if (localT < 0.0f)
						localT += totalDur;
				}
				else if (mode == AnimationPlayMode::PING_PONG)
				{
					const float cycle = totalDur * 2.0f;
					localT = std::fmod(t, cycle);
					if (localT < 0.0f)
						localT += cycle;
					if (localT >= totalDur)
						localT = cycle - localT;
				}
				else // ONCE
				{
					localT = std::clamp(t, 0.0f, totalDur);
				}

				float acc = 0.0f;
				for (uint32 i = 0; i < frameCount; ++i)
				{
					acc += std::max(0.0001f, clip->frames[i].duration);
					if (localT < acc || i == frameCount - 1)
						return i;
				}
				return frameCount - 1;
			};

			const uint32 prevFrame = sampleFrameAt(prevTime);
			const uint32 nextFrame = sampleFrameAt(anim.elapsed);

			if (mode == AnimationPlayMode::ONCE && anim.elapsed >= totalDur)
			{
				anim.elapsed = totalDur;
				anim.playing = false;
			}

			anim.frameIndex = nextFrame;

			// Fire event frames crossed during this step
			if (onEvent && !clip->events.empty())
			{
				const bool wrapped = (nextFrame < prevFrame) && (mode == AnimationPlayMode::LOOP);
				for (const AnimationEvent &ev : clip->events)
				{
					bool triggered = false;
					if (prevFrame != nextFrame)
					{
						if (!wrapped && prevFrame < ev.frameIndex && ev.frameIndex <= nextFrame)
							triggered = true;
						else if (wrapped && (ev.frameIndex > prevFrame || ev.frameIndex <= nextFrame))
							triggered = true;
					}
					if (triggered)
						onEvent(entity, ev);
				}
			}
		}

		if (auto *sprite = reg.tryGet<SpriteComponent>(entity))
		{
			sprite->uvRect = clip->frames[anim.frameIndex].uvRect;
		}
	});
}

}
