#ifndef CLASS_VERYA_TIME
#define CLASS_VERYA_TIME

#include "Types.h"
#include <chrono>
#include <functional>

namespace verya {

/// Bounded-catchup fixed-timestep accumulator for deterministic physics and gameplay ticks
class FixedStepRunner
{
  public:
	explicit FixedStepRunner(float fixedDt = 1.0f / 60.0f, uint32 maxStepsPerFrame = 5)
	    : fixedDt_(fixedDt > 0.0f ? fixedDt : 1.0f / 60.0f), maxStepsPerFrame_(maxStepsPerFrame > 0 ? maxStepsPerFrame : 1)
	{
	}

	uint32 advance(float dt, const std::function<void(float)> &stepFn);
	float interpolationAlpha() const { return (fixedDt_ > 0.0f) ? (accumulator_ / fixedDt_) : 0.0f; }
	void reset() { accumulator_ = 0.0f; }

	void setFixedDeltaTime(float fixedDt) { fixedDt_ = fixedDt > 0.0f ? fixedDt : (1.0f / 60.0f); }
	float fixedDeltaTime() const { return fixedDt_; }

	void setMaxStepsPerFrame(uint32 maxSteps) { maxStepsPerFrame_ = maxSteps > 0 ? maxSteps : 1; }
	uint32 maxStepsPerFrame() const { return maxStepsPerFrame_; }

  private:
	float fixedDt_ = 1.0f / 60.0f;
	uint32 maxStepsPerFrame_ = 5;
	float accumulator_ = 0.0f;
};

/// High-resolution frame timer and fixed-timestep accumulator
class Time
{
  public:
	Time();

	/// Advances the clock at the start of a frame and returns unscaled delta seconds
	float tick();

	/// Returns current unscaled delta time in seconds
	float deltaTime() const { return deltaTime_; }
	/// Returns scaled delta time in seconds
	float scaledDeltaTime() const { return deltaTime_ * timeScale_; }
	/// Returns total elapsed unscaled time in seconds since initialization
	double elapsedTime() const { return elapsedTime_; }
	/// Returns total frame count
	uint64 frameCount() const { return frameCount_; }
	/// Returns smoothed frames per second
	float fps() const { return smoothedFps_; }

	void setTimeScale(float scale) { timeScale_ = scale >= 0.0f ? scale : 0.0f; }
	float timeScale() const { return timeScale_; }

	void setMaxDeltaTime(float maxDt) { maxDeltaTime_ = maxDt; }
	float maxDeltaTime() const { return maxDeltaTime_; }

	/// Returns current steady clock milliseconds
	static uint64 nowMs();

  private:
	using Clock = std::chrono::steady_clock;

	Clock::time_point startTime_;
	Clock::time_point lastFrameTime_;
	float deltaTime_ = 0.0f;
	float timeScale_ = 1.0f;
	float maxDeltaTime_ = 0.1f;
	double elapsedTime_ = 0.0;
	uint64 frameCount_ = 0;
	float smoothedFps_ = 60.0f;
};

}

#endif
