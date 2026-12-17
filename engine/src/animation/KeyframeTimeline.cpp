#include <verya/animation/KeyframeTimeline.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/VFS.h>
#include <verya/ecs/Components.h>
#include <verya/ecs/Scene.h>
#include <algorithm>
#include <cmath>

namespace verya {

namespace {

float evalSegment(const Keyframe &a, const Keyframe &b, float time)
{
	const float span = b.time - a.time;
	if (span <= 0.00001f || a.interp == KeyframeInterp::STEP)
		return a.value;

	const float u = std::clamp((time - a.time) / span, 0.0f, 1.0f);
	switch (a.interp)
	{
		case KeyframeInterp::LINEAR:
			return a.value + (b.value - a.value) * u;
		case KeyframeInterp::EASE_IN:
		{
			const float e = u * u;
			return a.value + (b.value - a.value) * e;
		}
		case KeyframeInterp::EASE_OUT:
		{
			const float inv = 1.0f - u;
			const float e = 1.0f - inv * inv;
			return a.value + (b.value - a.value) * e;
		}
		case KeyframeInterp::EASE_IN_OUT:
		{
			const float e = (u < 0.5f) ? (2.0f * u * u) : (1.0f - std::pow(-2.0f * u + 2.0f, 2.0f) * 0.5f);
			return a.value + (b.value - a.value) * e;
		}
		case KeyframeInterp::CUBIC_BEZIER:
		{
			const float u2 = u * u;
			const float u3 = u2 * u;
			const float h00 = 2.0f * u3 - 3.0f * u2 + 1.0f;
			const float h10 = u3 - 2.0f * u2 + u;
			const float h01 = -2.0f * u3 + 3.0f * u2;
			const float h11 = u3 - u2;
			return h00 * a.value + h10 * span * a.outTangent + h01 * b.value + h11 * span * b.inTangent;
		}
		case KeyframeInterp::STEP:
		default:
			return a.value;
	}
}

void applyTrackValue(Scene &scene, Entity entity, TimelineTrackProperty prop, float val)
{
	auto &reg = scene.registry();
	if (!reg.isAlive(entity))
		return;

	switch (prop)
	{
		case TimelineTrackProperty::POSITION_X:
			if (auto *tr = reg.tryGet<Transform2DComponent>(entity))
				tr->position.x = val;
			break;
		case TimelineTrackProperty::POSITION_Y:
			if (auto *tr = reg.tryGet<Transform2DComponent>(entity))
				tr->position.y = val;
			break;
		case TimelineTrackProperty::ROTATION_DEG:
			if (auto *tr = reg.tryGet<Transform2DComponent>(entity))
				tr->rotationDeg = val;
			break;
		case TimelineTrackProperty::SCALE_X:
			if (auto *tr = reg.tryGet<Transform2DComponent>(entity))
				tr->scale.x = val;
			break;
		case TimelineTrackProperty::SCALE_Y:
			if (auto *tr = reg.tryGet<Transform2DComponent>(entity))
				tr->scale.y = val;
			break;
		case TimelineTrackProperty::SPRITE_ALPHA:
			if (auto *sp = reg.tryGet<SpriteComponent>(entity))
				sp->tint.a = val;
			else if (auto *tx = reg.tryGet<Text2DComponent>(entity))
				tx->color.a = val;
			break;
	}
}

} // namespace

///////////////////////////////////////////////////////////
// KeyframeTrack PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void KeyframeTrack::sortKeyframes()
{
	std::sort(keyframes.begin(), keyframes.end(), [](const Keyframe &a, const Keyframe &b) {
		return a.time < b.time;
	});
}

float KeyframeTrack::evaluate(float time) const
{
	if (keyframes.empty())
		return 0.0f;
	if (keyframes.size() == 1 || time <= keyframes.front().time)
		return keyframes.front().value;
	if (time >= keyframes.back().time)
		return keyframes.back().value;

	for (size_t i = 0; i + 1 < keyframes.size(); ++i)
	{
		if (time >= keyframes[i].time && time <= keyframes[i + 1].time)
			return evalSegment(keyframes[i], keyframes[i + 1], time);
	}
	return keyframes.back().value;
}

///////////////////////////////////////////////////////////
// KeyframeClipData PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

std::string KeyframeClipData::toJsonString() const
{
	return toJson().dump(2) + "\n";
}

bool KeyframeClipData::fromJsonString(const std::string &jsonText)
{
	try
	{
		return fromJson(nlohmann::json::parse(jsonText));
	}
	catch (...)
	{
		return false;
	}
}

nlohmann::json KeyframeClipData::toJson() const
{
	nlohmann::json j;
	j["name"] = name;
	j["duration"] = duration;
	nlohmann::json tArr = nlohmann::json::array();
	for (const KeyframeTrack &tr : tracks)
	{
		nlohmann::json kArr = nlohmann::json::array();
		for (const Keyframe &kf : tr.keyframes)
		{
			kArr.push_back({
			    { "time",       kf.time                           },
			    { "value",      kf.value                          },
			    { "interp",     keyframeInterpToString(kf.interp) },
			    { "inTangent",  kf.inTangent                      },
			    { "outTangent", kf.outTangent                     }
            });
		}
		tArr.push_back({
		    { "property",  timelinePropertyToString(tr.property) },
		    { "keyframes", kArr		                          }
        });
	}
	j["tracks"] = tArr;
	return j;
}

bool KeyframeClipData::fromJson(const nlohmann::json &j)
{
	if (!j.is_object())
		return false;
	name = j.value("name", std::string("TimelineClip"));
	duration = std::max(0.05f, j.value("duration", 2.0f));
	tracks.clear();
	if (j.contains("tracks") && j["tracks"].is_array())
	{
		for (const auto &tj : j["tracks"])
		{
			if (!tj.is_object())
				continue;
			KeyframeTrack tr;
			tr.property = timelinePropertyFromString(tj.value("property", std::string("PositionX")));
			if (tj.contains("keyframes") && tj["keyframes"].is_array())
			{
				for (const auto &kj : tj["keyframes"])
				{
					if (!kj.is_object())
						continue;
					Keyframe kf;
					kf.time = kj.value("time", 0.0f);
					kf.value = kj.value("value", 0.0f);
					kf.interp = keyframeInterpFromString(kj.value("interp", std::string("Linear")));
					kf.inTangent = kj.value("inTangent", 0.0f);
					kf.outTangent = kj.value("outTangent", 0.0f);
					tr.keyframes.push_back(kf);
				}
			}
			tr.sortKeyframes();
			tracks.push_back(std::move(tr));
		}
	}
	return true;
}

std::string timelinePropertyToString(TimelineTrackProperty prop)
{
	switch (prop)
	{
		case TimelineTrackProperty::POSITION_X: return "PositionX";
		case TimelineTrackProperty::POSITION_Y: return "PositionY";
		case TimelineTrackProperty::ROTATION_DEG: return "Rotation";
		case TimelineTrackProperty::SCALE_X: return "ScaleX";
		case TimelineTrackProperty::SCALE_Y: return "ScaleY";
		case TimelineTrackProperty::SPRITE_ALPHA: return "SpriteAlpha";
	}
	return "PositionX";
}

TimelineTrackProperty timelinePropertyFromString(const std::string &s)
{
	if (s == "PositionY")
		return TimelineTrackProperty::POSITION_Y;
	if (s == "Rotation")
		return TimelineTrackProperty::ROTATION_DEG;
	if (s == "ScaleX")
		return TimelineTrackProperty::SCALE_X;
	if (s == "ScaleY")
		return TimelineTrackProperty::SCALE_Y;
	if (s == "SpriteAlpha")
		return TimelineTrackProperty::SPRITE_ALPHA;
	return TimelineTrackProperty::POSITION_X;
}

std::string keyframeInterpToString(KeyframeInterp interp)
{
	switch (interp)
	{
		case KeyframeInterp::STEP: return "Step";
		case KeyframeInterp::LINEAR: return "Linear";
		case KeyframeInterp::EASE_IN: return "EaseIn";
		case KeyframeInterp::EASE_OUT: return "EaseOut";
		case KeyframeInterp::EASE_IN_OUT: return "EaseInOut";
		case KeyframeInterp::CUBIC_BEZIER: return "CubicBezier";
	}
	return "Linear";
}

KeyframeInterp keyframeInterpFromString(const std::string &s)
{
	if (s == "Step")
		return KeyframeInterp::STEP;
	if (s == "EaseIn")
		return KeyframeInterp::EASE_IN;
	if (s == "EaseOut")
		return KeyframeInterp::EASE_OUT;
	if (s == "EaseInOut")
		return KeyframeInterp::EASE_IN_OUT;
	if (s == "CubicBezier")
		return KeyframeInterp::CUBIC_BEZIER;
	return KeyframeInterp::LINEAR;
}

///////////////////////////////////////////////////////////
// KeyframeTimelineSystem PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void KeyframeTimelineSystem::applyClipAtTime(Scene &scene, Entity entity, const KeyframeClipData &clip, float time)
{
	for (const KeyframeTrack &tr : clip.tracks)
	{
		if (tr.keyframes.empty())
			continue;
		applyTrackValue(scene, entity, tr.property, tr.evaluate(time));
	}
}

void KeyframeTimelineSystem::update(Scene &scene, VFS *vfs, AssetDatabase *assetDb, float dt)
{
	auto &reg = scene.registry();
	reg.each<TimelinePlayerComponent>([&](Entity ent, TimelinePlayerComponent &tp) {
		if (!tp.playing)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(ent))
		{
			if (!tag->active)
				return;
		}

		KeyframeClipData clip;
		bool loaded = false;
		if (!tp.inlineClipJson.empty() && tp.inlineClipJson != "{}")
			loaded = clip.fromJsonString(tp.inlineClipJson);
		if (!loaded && vfs && assetDb && tp.clip.isValid())
		{
			const std::string vpath = assetDb->resolvePath(tp.clip);
			std::string jsonText;
			if (!vpath.empty() && vfs->readString(vpath, jsonText))
				loaded = clip.fromJsonString(jsonText);
		}
		if (!loaded)
			return;

		tp.elapsed += dt * tp.speed;
		const float dur = std::max(0.05f, clip.duration);
		if (tp.elapsed >= dur)
		{
			if (tp.loop)
			{
				tp.elapsed = std::fmod(tp.elapsed, dur);
			}
			else
			{
				tp.elapsed = dur;
				tp.playing = false;
			}
		}
		if (tp.elapsed < 0.0f)
			tp.elapsed = 0.0f;

		applyClipAtTime(scene, ent, clip, tp.elapsed);
	});
}

}
