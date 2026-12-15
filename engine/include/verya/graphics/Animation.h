#ifndef CLASS_VERYA_ANIMATION
#define CLASS_VERYA_ANIMATION

#include <verya/core/Types.h>
#include <verya/ecs/Scene.h>
#include <verya/graphics/TextureAtlas.h>
#include <verya/math/Math2D.h>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

class VFS;
class AssetDatabase;

enum class AnimationPlayMode : uint8
{
	LOOP = 0,
	ONCE,
	PING_PONG
};

/// Event fired when animation playback enters or crosses a target frame index
struct AnimationEvent
{
	uint32 frameIndex = 0;
	std::string eventName;
	std::string payload;
};

/// Single frame inside an AnimationClip
struct AnimationFrame
{
	std::string regionName;
	Rectf uvRect{ 0.0f, 0.0f, 1.0f, 1.0f };
	float duration = 0.1f;
};

/// Sequence of animation frames and associated frame events
struct AnimationClip
{
	std::string name;
	AnimationPlayMode playMode = AnimationPlayMode::LOOP;
	std::vector<AnimationFrame> frames;
	std::vector<AnimationEvent> events;

	float totalDuration() const;
};

/// Collection of named animation clips
class AnimationLibrary
{
  public:
	void addClip(const AnimationClip &clip);
	const AnimationClip *findClip(const std::string &name) const;
	bool loadFromJsonString(const std::string &jsonText, const TextureAtlas *atlas = nullptr);
	bool loadFromFile(const std::string &filePath, const TextureAtlas *atlas = nullptr);
	bool loadFromVFS(const VFS &vfs, const AssetDatabase &assetDb, const Scene *scene = nullptr, const TextureAtlas *atlas = nullptr);
	void clear() { clips_.clear(); }
	size_t clipCount() const { return clips_.size(); }

  private:
	std::unordered_map<std::string, AnimationClip> clips_;
};

using AnimationEventCallback = std::function<void(Entity entity, const AnimationEvent &event)>;

/// Advances AnimatorComponent timers, updates SpriteComponent UVs, and emits event frame callbacks
class AnimationSystem
{
  public:
	static void update(Scene &scene, const AnimationLibrary &library, float dt, const AnimationEventCallback &onEvent = nullptr);
};

}

#endif
