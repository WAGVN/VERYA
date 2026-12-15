#include <verya/core/Time.h>
#include <algorithm>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Time::Time()
    : startTime_(Clock::now()), lastFrameTime_(startTime_)
{
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

float Time::tick()
{
	const Clock::time_point now = Clock::now();
	const std::chrono::duration<double> diff = now - lastFrameTime_;
	lastFrameTime_ = now;

	double dt = diff.count();
	if (dt < 0.0)
		dt = 0.0;

	elapsedTime_ += dt;
	deltaTime_ = static_cast<float>(std::min<double>(dt, static_cast<double>(maxDeltaTime_)));
	++frameCount_;

	if (dt > 0.0001)
	{
		const float instFps = static_cast<float>(1.0 / dt);
		smoothedFps_ = smoothedFps_ * 0.9f + instFps * 0.1f;
	}
	return deltaTime_;
}

uint64 Time::nowMs()
{
	const auto dur = Clock::now().time_since_epoch();
	return static_cast<uint64>(std::chrono::duration_cast<std::chrono::milliseconds>(dur).count());
}

uint32 FixedStepRunner::advance(float dt, const std::function<void(float)> &stepFn)
{
	if (dt > 0.0f)
		accumulator_ += dt;

	uint32 steps = 0;
	while (accumulator_ >= fixedDt_ && steps < maxStepsPerFrame_)
	{
		if (stepFn)
			stepFn(fixedDt_);
		accumulator_ -= fixedDt_;
		++steps;
	}

	if (steps >= maxStepsPerFrame_ && accumulator_ >= fixedDt_)
		accumulator_ = 0.0f;

	return steps;
}

}
