#ifndef CLASS_VERYA_TWEEN_SYSTEM
#define CLASS_VERYA_TWEEN_SYSTEM

#include <verya/core/Types.h>
#include <verya/ecs/Entity.h>
#include <verya/math/Math2D.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace verya {

class Scene;

/// Standard easing curves for procedural tweens
enum class EaseType : uint8
{
	LINEAR = 0,
	QUAD_IN,
	QUAD_OUT,
	QUAD_IN_OUT,
	CUBIC_IN,
	CUBIC_OUT,
	CUBIC_IN_OUT,
	QUART_IN,
	QUART_OUT,
	QUART_IN_OUT,
	SINE_IN,
	SINE_OUT,
	SINE_IN_OUT,
	ELASTIC_IN,
	ELASTIC_OUT,
	ELASTIC_IN_OUT,
	BACK_IN,
	BACK_OUT,
	BACK_IN_OUT,
	BOUNCE_IN,
	BOUNCE_OUT,
	BOUNCE_IN_OUT
};

/// Evaluates an easing function at normalized t in [0, 1]
float evaluateEase(EaseType ease, float t);
EaseType easeFromName(const std::string &name);
std::string easeToName(EaseType ease);

enum class TweenLoopMode : uint8
{
	NONE = 0,
	COUNT,
	INFINITE,
	PING_PONG
};

enum class TweenProperty : uint8
{
	CUSTOM_FLOAT = 0,
	POSITION_XY,
	ROTATION_DEG,
	SCALE_XY,
	SPRITE_ALPHA,
	SPRITE_COLOR,
	TEXT_ALPHA,
	LIGHT_INTENSITY,
	UI_POSITION_XY,
	UI_PROGRESS
};

using TweenHandle = uint64;

struct TweenSpec
{
	Entity target = INVALID_ENTITY;
	TweenProperty property = TweenProperty::CUSTOM_FLOAT;
	EaseType ease = EaseType::QUAD_OUT;
	TweenLoopMode loopMode = TweenLoopMode::NONE;
	int32 loopCount = 1; // For COUNT / PING_PONG (>1 loops; <=0 means infinite when PING_PONG)
	float duration = 0.5f;
	float delay = 0.0f;

	Vec4 fromValue{ 0.0f, 0.0f, 0.0f, 0.0f };
	Vec4 toValue{ 1.0f, 1.0f, 1.0f, 1.0f };
	bool captureStartOnBegin = false;

	std::function<void()> onStart;
	std::function<void(float progress, const Vec4 &current)> onUpdate;
	std::function<void(int32 loopIndex)> onLoop;
	std::function<void()> onComplete;
};

enum class TweenStepKind : uint8
{
	PROPERTY = 0,
	DELAY,
	CALLBACK,
	PARALLEL_GROUP
};

struct TweenSequenceStep
{
	TweenStepKind kind = TweenStepKind::PROPERTY;
	TweenSpec spec;
	std::vector<TweenSequenceStep> parallelSteps;
};

struct TweenSequenceSpec
{
	TweenLoopMode loopMode = TweenLoopMode::NONE;
	int32 loopCount = 1;
	std::vector<TweenSequenceStep> steps;
	std::function<void()> onStart;
	std::function<void(int32 loopIndex)> onLoop;
	std::function<void()> onComplete;
};

/// Procedural tween & composite Sequence/Parallel controller updated identically in Editor and Runtime
class TweenSystem
{
  public:
	TweenSystem();
	~TweenSystem();

	TweenSystem(const TweenSystem &) = delete;
	TweenSystem &operator=(const TweenSystem &) = delete;

	TweenHandle start(const TweenSpec &spec, bool startPlaying = true);
	TweenHandle startSequence(const TweenSequenceSpec &spec, bool startPlaying = true);

	/// Convenience creators for common entity properties (always capture initial state when start begins)
	TweenHandle tweenPosition(Entity target, const Vec2 &to, float duration, EaseType ease = EaseType::QUAD_OUT);
	TweenHandle tweenRotation(Entity target, float toDeg, float duration, EaseType ease = EaseType::QUAD_OUT);
	TweenHandle tweenScale(Entity target, const Vec2 &to, float duration, EaseType ease = EaseType::QUAD_OUT);
	TweenHandle tweenAlpha(Entity target, float toAlpha, float duration, EaseType ease = EaseType::QUAD_OUT);
	TweenHandle tweenColor(Entity target, const Color &toColor, float duration, EaseType ease = EaseType::QUAD_OUT);
	TweenHandle tweenValue(float from, float to, float duration, EaseType ease, std::function<void(float)> onUpdate);

	void play(TweenHandle handle);
	void pause(TweenHandle handle);
	void stop(TweenHandle handle);
	void seek(TweenHandle handle, float seconds);
	void cancel(TweenHandle handle);
	void cancelEntity(Entity entity);
	void clear();

	bool isAlive(TweenHandle handle) const;
	bool isPlaying(TweenHandle handle) const;
	bool isPaused(TweenHandle handle) const;
	bool isFinished(TweenHandle handle) const;
	size_t activeCount() const;

	/// Advances all running tweens and prunes tweens bound to destroyed entities
	void update(Scene &scene, float dt);

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}

#endif
