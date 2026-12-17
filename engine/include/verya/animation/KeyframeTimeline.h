#ifndef CLASS_VERYA_KEYFRAME_TIMELINE
#define CLASS_VERYA_KEYFRAME_TIMELINE

#include <verya/core/Types.h>
#include <verya/ecs/Entity.h>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace verya {

class AssetDatabase;
class Scene;
class VFS;

enum class KeyframeInterp : uint8
{
	STEP = 0,
	LINEAR,
	EASE_IN,
	EASE_OUT,
	EASE_IN_OUT,
	CUBIC_BEZIER
};

enum class TimelineTrackProperty : uint8
{
	POSITION_X = 0,
	POSITION_Y,
	ROTATION_DEG,
	SCALE_X,
	SCALE_Y,
	SPRITE_ALPHA
};

struct Keyframe
{
	float time = 0.0f;
	float value = 0.0f;
	KeyframeInterp interp = KeyframeInterp::LINEAR;
	float inTangent = 0.0f;
	float outTangent = 0.0f;
};

struct KeyframeTrack
{
	TimelineTrackProperty property = TimelineTrackProperty::POSITION_X;
	std::vector<Keyframe> keyframes;

	void sortKeyframes();
	float evaluate(float time) const;
};

struct KeyframeClipData
{
	std::string name = "TimelineClip";
	float duration = 2.0f;
	std::vector<KeyframeTrack> tracks;

	std::string toJsonString() const;
	bool fromJsonString(const std::string &jsonText);
	nlohmann::json toJson() const;
	bool fromJson(const nlohmann::json &j);
};

std::string timelinePropertyToString(TimelineTrackProperty prop);
TimelineTrackProperty timelinePropertyFromString(const std::string &s);
std::string keyframeInterpToString(KeyframeInterp interp);
KeyframeInterp keyframeInterpFromString(const std::string &s);

/// Advances all active TimelinePlayerComponent animations across the scene
class KeyframeTimelineSystem
{
  public:
	static void update(Scene &scene, VFS *vfs, AssetDatabase *assetDb, float dt);
	static void applyClipAtTime(Scene &scene, Entity entity, const KeyframeClipData &clip, float time);
};

}

#endif
