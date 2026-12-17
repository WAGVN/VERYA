#include <verya/animation/TweenSystem.h>
#include <verya/ecs/Components.h>
#include <verya/ecs/Scene.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_map>

namespace verya {

namespace {

constexpr float PI_F = 3.14159265358979323846f;

float easeBounceOutImpl(float t)
{
	if (t < 1.0f / 2.75f)
		return 7.5625f * t * t;
	if (t < 2.0f / 2.75f)
	{
		t -= 1.5f / 2.75f;
		return 7.5625f * t * t + 0.75f;
	}
	if (t < 2.5f / 2.75f)
	{
		t -= 2.25f / 2.75f;
		return 7.5625f * t * t + 0.9375f;
	}
	t -= 2.625f / 2.75f;
	return 7.5625f * t * t + 0.984375f;
}

Vec4 readEntityProperty(Scene &scene, Entity entity, TweenProperty prop, const Vec4 &fallback)
{
	auto &reg = scene.registry();
	if (!entity.isValid() || !reg.isAlive(entity))
		return fallback;

	switch (prop)
	{
		case TweenProperty::POSITION_XY:
			if (const auto *tr = reg.tryGet<Transform2DComponent>(entity))
				return Vec4(tr->position.x, tr->position.y, 0.0f, 0.0f);
			break;
		case TweenProperty::ROTATION_DEG:
			if (const auto *tr = reg.tryGet<Transform2DComponent>(entity))
				return Vec4(tr->rotationDeg, 0.0f, 0.0f, 0.0f);
			break;
		case TweenProperty::SCALE_XY:
			if (const auto *tr = reg.tryGet<Transform2DComponent>(entity))
				return Vec4(tr->scale.x, tr->scale.y, 0.0f, 0.0f);
			break;
		case TweenProperty::SPRITE_ALPHA:
			if (const auto *sp = reg.tryGet<SpriteComponent>(entity))
				return Vec4(sp->tint.a, 0.0f, 0.0f, 0.0f);
			if (const auto *tx = reg.tryGet<Text2DComponent>(entity))
				return Vec4(tx->color.a, 0.0f, 0.0f, 0.0f);
			if (const auto *ui = reg.tryGet<UIElementComponent>(entity))
				return Vec4(ui->tint.a, 0.0f, 0.0f, 0.0f);
			break;
		case TweenProperty::SPRITE_COLOR:
			if (const auto *sp = reg.tryGet<SpriteComponent>(entity))
				return Vec4(sp->tint.r, sp->tint.g, sp->tint.b, sp->tint.a);
			if (const auto *tx = reg.tryGet<Text2DComponent>(entity))
				return Vec4(tx->color.r, tx->color.g, tx->color.b, tx->color.a);
			if (const auto *ui = reg.tryGet<UIElementComponent>(entity))
				return Vec4(ui->tint.r, ui->tint.g, ui->tint.b, ui->tint.a);
			break;
		case TweenProperty::TEXT_ALPHA:
			if (const auto *tx = reg.tryGet<Text2DComponent>(entity))
				return Vec4(tx->color.a, 0.0f, 0.0f, 0.0f);
			break;
		case TweenProperty::LIGHT_INTENSITY:
			if (const auto *li = reg.tryGet<Light2DComponent>(entity))
				return Vec4(li->intensity, 0.0f, 0.0f, 0.0f);
			break;
		case TweenProperty::UI_POSITION_XY:
			if (const auto *ui = reg.tryGet<UIElementComponent>(entity))
				return Vec4(ui->position.x, ui->position.y, 0.0f, 0.0f);
			break;
		case TweenProperty::UI_PROGRESS:
			if (const auto *ui = reg.tryGet<UIElementComponent>(entity))
				return Vec4(ui->progress, 0.0f, 0.0f, 0.0f);
			break;
		case TweenProperty::CUSTOM_FLOAT:
		default:
			break;
	}
	return fallback;
}

void writeEntityProperty(Scene &scene, Entity entity, TweenProperty prop, const Vec4 &val)
{
	auto &reg = scene.registry();
	if (!entity.isValid() || !reg.isAlive(entity))
		return;

	switch (prop)
	{
		case TweenProperty::POSITION_XY:
			if (auto *tr = reg.tryGet<Transform2DComponent>(entity))
				tr->position = Vec2(val.x, val.y);
			break;
		case TweenProperty::ROTATION_DEG:
			if (auto *tr = reg.tryGet<Transform2DComponent>(entity))
				tr->rotationDeg = val.x;
			break;
		case TweenProperty::SCALE_XY:
			if (auto *tr = reg.tryGet<Transform2DComponent>(entity))
				tr->scale = Vec2(val.x, val.y);
			break;
		case TweenProperty::SPRITE_ALPHA:
			if (auto *sp = reg.tryGet<SpriteComponent>(entity))
				sp->tint.a = val.x;
			else if (auto *tx = reg.tryGet<Text2DComponent>(entity))
				tx->color.a = val.x;
			else if (auto *ui = reg.tryGet<UIElementComponent>(entity))
				ui->tint.a = val.x;
			break;
		case TweenProperty::SPRITE_COLOR:
			if (auto *sp = reg.tryGet<SpriteComponent>(entity))
				sp->tint = Color(val.x, val.y, val.z, val.w);
			else if (auto *tx = reg.tryGet<Text2DComponent>(entity))
				tx->color = Color(val.x, val.y, val.z, val.w);
			else if (auto *ui = reg.tryGet<UIElementComponent>(entity))
				ui->tint = Color(val.x, val.y, val.z, val.w);
			break;
		case TweenProperty::TEXT_ALPHA:
			if (auto *tx = reg.tryGet<Text2DComponent>(entity))
				tx->color.a = val.x;
			break;
		case TweenProperty::LIGHT_INTENSITY:
			if (auto *li = reg.tryGet<Light2DComponent>(entity))
				li->intensity = val.x;
			break;
		case TweenProperty::UI_POSITION_XY:
			if (auto *ui = reg.tryGet<UIElementComponent>(entity))
				ui->position = Vec2(val.x, val.y);
			break;
		case TweenProperty::UI_PROGRESS:
			if (auto *ui = reg.tryGet<UIElementComponent>(entity))
				ui->progress = val.x;
			break;
		case TweenProperty::CUSTOM_FLOAT:
		default:
			break;
	}
}

void collectTargetEntitiesFromStep(const TweenSequenceStep &step, std::vector<Entity> &out)
{
	if (step.kind == TweenStepKind::PROPERTY && step.spec.target.isValid())
		out.push_back(step.spec.target);
	for (const TweenSequenceStep &sub : step.parallelSteps)
		collectTargetEntitiesFromStep(sub, out);
}

bool stepEntitiesAlive(const Scene &scene, const TweenSequenceStep &step)
{
	if (step.kind == TweenStepKind::PROPERTY && step.spec.target.isValid())
	{
		if (!scene.registry().isAlive(step.spec.target))
			return false;
	}
	for (const TweenSequenceStep &sub : step.parallelSteps)
	{
		if (!stepEntitiesAlive(scene, sub))
			return false;
	}
	return true;
}

float stepDuration(const TweenSequenceStep &step)
{
	if (step.kind == TweenStepKind::PROPERTY || step.kind == TweenStepKind::DELAY)
		return std::max(0.0f, step.spec.delay) + std::max(0.0001f, step.spec.duration);
	if (step.kind == TweenStepKind::CALLBACK)
		return 0.0f;
	float maxD = 0.0f;
	for (const TweenSequenceStep &sub : step.parallelSteps)
		maxD = std::max(maxD, stepDuration(sub));
	return maxD;
}

void applyPropertyStepAtTime(Scene &scene, TweenSequenceStep &step, bool &startedFlag, float localT, bool &finishedOut)
{
	if (step.spec.delay > 0.0f && localT < step.spec.delay)
	{
		finishedOut = false;
		return;
	}

	if (!startedFlag)
	{
		startedFlag = true;
		if (step.spec.captureStartOnBegin && step.spec.target.isValid())
			step.spec.fromValue = readEntityProperty(scene, step.spec.target, step.spec.property, step.spec.fromValue);
		if (step.spec.onStart)
			step.spec.onStart();
	}

	const float activeTime = std::max(0.0f, localT - std::max(0.0f, step.spec.delay));
	const float dur = std::max(0.0f, step.spec.duration);
	const float u = (dur <= 0.00001f) ? 1.0f : std::clamp(activeTime / dur, 0.0f, 1.0f);
	const float e = evaluateEase(step.spec.ease, u);
	const Vec4 cur = step.spec.fromValue + (step.spec.toValue - step.spec.fromValue) * e;
	if (step.spec.target.isValid())
		writeEntityProperty(scene, step.spec.target, step.spec.property, cur);
	if (step.spec.onUpdate)
		step.spec.onUpdate(u, cur);
	finishedOut = (activeTime >= dur);
}

struct ActiveTweenInstance
{
	TweenHandle id = 0;
	bool isSequence = false;
	TweenSpec singleSpec;
	TweenSequenceSpec seqSpec;

	bool playing = true;
	bool paused = false;
	bool finished = false;
	bool cancelled = false;
	bool pingPongReverse = false;
	int32 completedLoops = 0;

	// Sequence state
	size_t stepIndex = 0;
	float stepElapsed = 0.0f;
	bool currentStepStarted = false;
	std::vector<uint8> parallelDone;
	std::vector<uint8> parallelStarted;

	// Single-tween runtime state
	float singleElapsed = 0.0f;
	bool singleStarted = false;
};

} // namespace

float evaluateEase(EaseType ease, float t)
{
	t = std::clamp(t, 0.0f, 1.0f);
	switch (ease)
	{
		case EaseType::LINEAR:
			return t;
		case EaseType::QUAD_IN:
			return t * t;
		case EaseType::QUAD_OUT:
			return 1.0f - (1.0f - t) * (1.0f - t);
		case EaseType::QUAD_IN_OUT:
			return (t < 0.5f) ? (2.0f * t * t) : (1.0f - std::pow(-2.0f * t + 2.0f, 2.0f) * 0.5f);
		case EaseType::CUBIC_IN:
			return t * t * t;
		case EaseType::CUBIC_OUT:
			return 1.0f - std::pow(1.0f - t, 3.0f);
		case EaseType::CUBIC_IN_OUT:
			return (t < 0.5f) ? (4.0f * t * t * t) : (1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) * 0.5f);
		case EaseType::QUART_IN:
			return t * t * t * t;
		case EaseType::QUART_OUT:
			return 1.0f - std::pow(1.0f - t, 4.0f);
		case EaseType::QUART_IN_OUT:
			return (t < 0.5f) ? (8.0f * t * t * t * t) : (1.0f - std::pow(-2.0f * t + 2.0f, 4.0f) * 0.5f);
		case EaseType::SINE_IN:
			return 1.0f - std::cos((t * PI_F) * 0.5f);
		case EaseType::SINE_OUT:
			return std::sin((t * PI_F) * 0.5f);
		case EaseType::SINE_IN_OUT:
			return -(std::cos(PI_F * t) - 1.0f) * 0.5f;
		case EaseType::ELASTIC_IN:
		{
			if (t <= 0.0f)
				return 0.0f;
			if (t >= 1.0f)
				return 1.0f;
			const float c4 = (2.0f * PI_F) / 3.0f;
			return -std::pow(2.0f, 10.0f * t - 10.0f) * std::sin((t * 10.0f - 10.75f) * c4);
		}
		case EaseType::ELASTIC_OUT:
		{
			if (t <= 0.0f)
				return 0.0f;
			if (t >= 1.0f)
				return 1.0f;
			const float c4 = (2.0f * PI_F) / 3.0f;
			return std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * c4) + 1.0f;
		}
		case EaseType::ELASTIC_IN_OUT:
		{
			if (t <= 0.0f)
				return 0.0f;
			if (t >= 1.0f)
				return 1.0f;
			const float c5 = (2.0f * PI_F) / 4.5f;
			return (t < 0.5f)
			    ? -(std::pow(2.0f, 20.0f * t - 10.0f) * std::sin((20.0f * t - 11.125f) * c5)) * 0.5f
			    : (std::pow(2.0f, -20.0f * t + 10.0f) * std::sin((20.0f * t - 11.125f) * c5)) * 0.5f + 1.0f;
		}
		case EaseType::BACK_IN:
		{
			constexpr float c1 = 1.70158f;
			constexpr float c3 = c1 + 1.0f;
			return c3 * t * t * t - c1 * t * t;
		}
		case EaseType::BACK_OUT:
		{
			constexpr float c1 = 1.70158f;
			constexpr float c3 = c1 + 1.0f;
			const float tm = t - 1.0f;
			return 1.0f + c3 * tm * tm * tm + c1 * tm * tm;
		}
		case EaseType::BACK_IN_OUT:
		{
			constexpr float c1 = 1.70158f;
			constexpr float c2 = c1 * 1.525f;
			return (t < 0.5f)
			    ? (std::pow(2.0f * t, 2.0f) * ((c2 + 1.0f) * 2.0f * t - c2)) * 0.5f
			    : (std::pow(2.0f * t - 2.0f, 2.0f) * ((c2 + 1.0f) * (t * 2.0f - 2.0f) + c2) + 2.0f) * 0.5f;
		}
		case EaseType::BOUNCE_IN:
			return 1.0f - easeBounceOutImpl(1.0f - t);
		case EaseType::BOUNCE_OUT:
			return easeBounceOutImpl(t);
		case EaseType::BOUNCE_IN_OUT:
			return (t < 0.5f)
			    ? (1.0f - easeBounceOutImpl(1.0f - 2.0f * t)) * 0.5f
			    : (1.0f + easeBounceOutImpl(2.0f * t - 1.0f)) * 0.5f;
	}
	return t;
}

EaseType easeFromName(const std::string &name)
{
	std::string low = name;
	std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	static const std::unordered_map<std::string, EaseType> kMap = {
		{ "linear",       EaseType::LINEAR         },
		{ "quadin",       EaseType::QUAD_IN        },
		{ "quadout",      EaseType::QUAD_OUT       },
		{ "quadinout",    EaseType::QUAD_IN_OUT    },
		{ "cubicin",      EaseType::CUBIC_IN       },
		{ "cubicout",     EaseType::CUBIC_OUT      },
		{ "cubicinout",   EaseType::CUBIC_IN_OUT   },
		{ "quartin",      EaseType::QUART_IN       },
		{ "quartout",     EaseType::QUART_OUT      },
		{ "quartinout",   EaseType::QUART_IN_OUT   },
		{ "sinein",       EaseType::SINE_IN        },
		{ "sineout",      EaseType::SINE_OUT       },
		{ "sineinout",    EaseType::SINE_IN_OUT    },
		{ "elasticin",    EaseType::ELASTIC_IN     },
		{ "elasticout",   EaseType::ELASTIC_OUT    },
		{ "elasticinout", EaseType::ELASTIC_IN_OUT },
		{ "backin",       EaseType::BACK_IN        },
		{ "backout",      EaseType::BACK_OUT       },
		{ "backinout",    EaseType::BACK_IN_OUT    },
		{ "bouncein",     EaseType::BOUNCE_IN      },
		{ "bounceout",    EaseType::BOUNCE_OUT     },
		{ "bounceinout",  EaseType::BOUNCE_IN_OUT  }
	};
	auto it = kMap.find(low);
	return (it != kMap.end()) ? it->second : EaseType::QUAD_OUT;
}

std::string easeToName(EaseType ease)
{
	switch (ease)
	{
		case EaseType::LINEAR: return "Linear";
		case EaseType::QUAD_IN: return "QuadIn";
		case EaseType::QUAD_OUT: return "QuadOut";
		case EaseType::QUAD_IN_OUT: return "QuadInOut";
		case EaseType::CUBIC_IN: return "CubicIn";
		case EaseType::CUBIC_OUT: return "CubicOut";
		case EaseType::CUBIC_IN_OUT: return "CubicInOut";
		case EaseType::QUART_IN: return "QuartIn";
		case EaseType::QUART_OUT: return "QuartOut";
		case EaseType::QUART_IN_OUT: return "QuartInOut";
		case EaseType::SINE_IN: return "SineIn";
		case EaseType::SINE_OUT: return "SineOut";
		case EaseType::SINE_IN_OUT: return "SineInOut";
		case EaseType::ELASTIC_IN: return "ElasticIn";
		case EaseType::ELASTIC_OUT: return "ElasticOut";
		case EaseType::ELASTIC_IN_OUT: return "ElasticInOut";
		case EaseType::BACK_IN: return "BackIn";
		case EaseType::BACK_OUT: return "BackOut";
		case EaseType::BACK_IN_OUT: return "BackInOut";
		case EaseType::BOUNCE_IN: return "BounceIn";
		case EaseType::BOUNCE_OUT: return "BounceOut";
		case EaseType::BOUNCE_IN_OUT: return "BounceInOut";
	}
	return "QuadOut";
}

struct TweenSystem::Impl
{
	TweenHandle nextId = 1;
	std::vector<ActiveTweenInstance> instances;

	ActiveTweenInstance *find(TweenHandle handle)
	{
		for (auto &inst : instances)
		{
			if (inst.id == handle && !inst.cancelled)
				return &inst;
		}
		return nullptr;
	}

	const ActiveTweenInstance *find(TweenHandle handle) const
	{
		for (const auto &inst : instances)
		{
			if (inst.id == handle && !inst.cancelled)
				return &inst;
		}
		return nullptr;
	}
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

TweenSystem::TweenSystem()
    : impl_(std::make_unique<Impl>())
{
}

TweenSystem::~TweenSystem() = default;

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

TweenHandle TweenSystem::start(const TweenSpec &spec, bool startPlaying)
{
	ActiveTweenInstance inst;
	inst.id = impl_->nextId++;
	inst.isSequence = false;
	inst.singleSpec = spec;
	inst.playing = startPlaying;
	inst.paused = !startPlaying;
	impl_->instances.push_back(std::move(inst));
	return impl_->instances.back().id;
}

TweenHandle TweenSystem::startSequence(const TweenSequenceSpec &spec, bool startPlaying)
{
	ActiveTweenInstance inst;
	inst.id = impl_->nextId++;
	inst.isSequence = true;
	inst.seqSpec = spec;
	inst.playing = startPlaying;
	inst.paused = !startPlaying;
	impl_->instances.push_back(std::move(inst));
	return impl_->instances.back().id;
}

TweenHandle TweenSystem::tweenPosition(Entity target, const Vec2 &to, float duration, EaseType ease)
{
	TweenSpec spec;
	spec.target = target;
	spec.property = TweenProperty::POSITION_XY;
	spec.ease = ease;
	spec.duration = duration;
	spec.toValue = Vec4(to.x, to.y, 0.0f, 0.0f);
	spec.captureStartOnBegin = true;
	return start(spec, true);
}

TweenHandle TweenSystem::tweenRotation(Entity target, float toDeg, float duration, EaseType ease)
{
	TweenSpec spec;
	spec.target = target;
	spec.property = TweenProperty::ROTATION_DEG;
	spec.ease = ease;
	spec.duration = duration;
	spec.toValue = Vec4(toDeg, 0.0f, 0.0f, 0.0f);
	spec.captureStartOnBegin = true;
	return start(spec, true);
}

TweenHandle TweenSystem::tweenScale(Entity target, const Vec2 &to, float duration, EaseType ease)
{
	TweenSpec spec;
	spec.target = target;
	spec.property = TweenProperty::SCALE_XY;
	spec.ease = ease;
	spec.duration = duration;
	spec.toValue = Vec4(to.x, to.y, 0.0f, 0.0f);
	spec.captureStartOnBegin = true;
	return start(spec, true);
}

TweenHandle TweenSystem::tweenAlpha(Entity target, float toAlpha, float duration, EaseType ease)
{
	TweenSpec spec;
	spec.target = target;
	spec.property = TweenProperty::SPRITE_ALPHA;
	spec.ease = ease;
	spec.duration = duration;
	spec.toValue = Vec4(toAlpha, 0.0f, 0.0f, 0.0f);
	spec.captureStartOnBegin = true;
	return start(spec, true);
}

TweenHandle TweenSystem::tweenColor(Entity target, const Color &toColor, float duration, EaseType ease)
{
	TweenSpec spec;
	spec.target = target;
	spec.property = TweenProperty::SPRITE_COLOR;
	spec.ease = ease;
	spec.duration = duration;
	spec.toValue = Vec4(toColor.r, toColor.g, toColor.b, toColor.a);
	spec.captureStartOnBegin = true;
	return start(spec, true);
}

TweenHandle TweenSystem::tweenValue(float from, float to, float duration, EaseType ease, std::function<void(float)> onUpdate)
{
	TweenSpec spec;
	spec.property = TweenProperty::CUSTOM_FLOAT;
	spec.ease = ease;
	spec.duration = duration;
	spec.fromValue = Vec4(from, 0.0f, 0.0f, 0.0f);
	spec.toValue = Vec4(to, 0.0f, 0.0f, 0.0f);
	spec.onUpdate = [cb = std::move(onUpdate)](float, const Vec4 &cur) {
		if (cb)
			cb(cur.x);
	};
	return start(spec, true);
}

void TweenSystem::play(TweenHandle handle)
{
	if (auto *inst = impl_->find(handle))
	{
		if (inst->finished)
		{
			inst->finished = false;
			inst->singleElapsed = 0.0f;
			inst->singleStarted = false;
			inst->completedLoops = 0;
			inst->pingPongReverse = false;
			inst->stepIndex = 0;
			inst->stepElapsed = 0.0f;
			inst->currentStepStarted = false;
			inst->parallelDone.clear();
			inst->parallelStarted.clear();
		}
		inst->playing = true;
		inst->paused = false;
	}
}

void TweenSystem::pause(TweenHandle handle)
{
	if (auto *inst = impl_->find(handle))
	{
		inst->playing = false;
		inst->paused = true;
	}
}

void TweenSystem::stop(TweenHandle handle)
{
	if (auto *inst = impl_->find(handle))
	{
		inst->playing = false;
		inst->paused = false;
		inst->singleElapsed = 0.0f;
		inst->singleStarted = false;
		inst->completedLoops = 0;
		inst->pingPongReverse = false;
		inst->stepIndex = 0;
		inst->stepElapsed = 0.0f;
		inst->currentStepStarted = false;
		inst->parallelDone.clear();
		inst->parallelStarted.clear();
	}
}

void TweenSystem::seek(TweenHandle handle, float seconds)
{
	if (auto *inst = impl_->find(handle))
	{
		if (!inst->isSequence)
		{
			const float total = std::max(0.0f, inst->singleSpec.delay) + std::max(0.0f, inst->singleSpec.duration);
			inst->singleElapsed = std::clamp(seconds, 0.0f, total);
		}
		else
		{
			float rem = std::max(0.0f, seconds);
			inst->stepIndex = 0;
			inst->stepElapsed = 0.0f;
			inst->currentStepStarted = false;
			inst->parallelDone.clear();
			inst->parallelStarted.clear();
			while (inst->stepIndex < inst->seqSpec.steps.size())
			{
				const float d = stepDuration(inst->seqSpec.steps[inst->stepIndex]);
				if (rem <= d)
				{
					inst->stepElapsed = rem;
					break;
				}
				rem -= d;
				++inst->stepIndex;
			}
		}
	}
}

void TweenSystem::cancel(TweenHandle handle)
{
	if (auto *inst = impl_->find(handle))
		inst->cancelled = true;
}

void TweenSystem::cancelEntity(Entity entity)
{
	if (!entity.isValid())
		return;
	for (auto &inst : impl_->instances)
	{
		if (inst.cancelled)
			continue;
		if (!inst.isSequence)
		{
			if (inst.singleSpec.target == entity)
				inst.cancelled = true;
		}
		else
		{
			std::vector<Entity> ents;
			for (const auto &s : inst.seqSpec.steps)
				collectTargetEntitiesFromStep(s, ents);
			if (std::find(ents.begin(), ents.end(), entity) != ents.end())
				inst.cancelled = true;
		}
	}
}

void TweenSystem::clear()
{
	impl_->instances.clear();
}

bool TweenSystem::isAlive(TweenHandle handle) const
{
	const auto *inst = impl_->find(handle);
	return inst && !inst->finished;
}

bool TweenSystem::isPlaying(TweenHandle handle) const
{
	const auto *inst = impl_->find(handle);
	return inst && inst->playing && !inst->paused && !inst->finished;
}

bool TweenSystem::isPaused(TweenHandle handle) const
{
	const auto *inst = impl_->find(handle);
	return inst && inst->paused;
}

bool TweenSystem::isFinished(TweenHandle handle) const
{
	const auto *inst = impl_->find(handle);
	return !inst || inst->finished;
}

size_t TweenSystem::activeCount() const
{
	size_t n = 0;
	for (const auto &inst : impl_->instances)
	{
		if (!inst.cancelled && !inst.finished)
			++n;
	}
	return n;
}

void TweenSystem::update(Scene &scene, float dt)
{
	if (dt < 0.0f)
		dt = 0.0f;

	// Iterate by index so callbacks that start/cancel new tweens remain safe
	const size_t initialSize = impl_->instances.size();
	for (size_t i = 0; i < initialSize && i < impl_->instances.size(); ++i)
	{
		ActiveTweenInstance &inst = impl_->instances[i];
		if (inst.cancelled || inst.finished || !inst.playing || inst.paused)
			continue;

		if (!inst.isSequence)
		{
			TweenSpec &spec = inst.singleSpec;
			if (spec.target.isValid() && !scene.registry().isAlive(spec.target))
			{
				inst.cancelled = true;
				continue;
			}

			inst.singleElapsed += dt;
			if (spec.delay > 0.0f && inst.singleElapsed < spec.delay)
				continue;

			if (!inst.singleStarted)
			{
				inst.singleStarted = true;
				if (spec.captureStartOnBegin && spec.target.isValid())
					spec.fromValue = readEntityProperty(scene, spec.target, spec.property, spec.fromValue);
				if (spec.onStart)
					spec.onStart();
			}

			const float dur = std::max(0.0f, spec.duration);
			const float activeTime = std::max(0.0f, inst.singleElapsed - std::max(0.0f, spec.delay));
			float u = (dur <= 0.00001f) ? 1.0f : std::clamp(activeTime / dur, 0.0f, 1.0f);
			const float evalU = inst.pingPongReverse ? (1.0f - u) : u;
			const float eased = evaluateEase(spec.ease, evalU);
			const Vec4 cur = spec.fromValue + (spec.toValue - spec.fromValue) * eased;

			if (spec.target.isValid())
				writeEntityProperty(scene, spec.target, spec.property, cur);
			if (spec.onUpdate)
				spec.onUpdate(evalU, cur);

			if (activeTime >= dur)
			{
				++inst.completedLoops;
				bool shouldContinue = false;
				if (spec.loopMode == TweenLoopMode::INFINITE)
					shouldContinue = true;
				else if (spec.loopMode == TweenLoopMode::COUNT && (spec.loopCount <= 0 || inst.completedLoops < spec.loopCount))
					shouldContinue = true;
				else if (spec.loopMode == TweenLoopMode::PING_PONG && (spec.loopCount <= 0 || inst.completedLoops < spec.loopCount))
				{
					inst.pingPongReverse = !inst.pingPongReverse;
					shouldContinue = true;
				}

				if (shouldContinue)
				{
					inst.singleElapsed = std::max(0.0f, spec.delay);
					if (spec.onLoop)
						spec.onLoop(inst.completedLoops);
				}
				else
				{
					inst.finished = true;
					inst.playing = false;
					if (spec.onComplete)
						spec.onComplete();
				}
			}
		}
		else
		{
			TweenSequenceSpec &seq = inst.seqSpec;
			bool allAlive = true;
			for (const auto &s : seq.steps)
			{
				if (!stepEntitiesAlive(scene, s))
				{
					allAlive = false;
					break;
				}
			}
			if (!allAlive)
			{
				inst.cancelled = true;
				continue;
			}

			if (!inst.singleStarted)
			{
				inst.singleStarted = true;
				if (seq.onStart)
					seq.onStart();
			}

			float remDt = dt;
			int guard = 0;
			while (!inst.finished && !inst.cancelled && guard++ < 64)
			{
				if (inst.stepIndex >= seq.steps.size())
				{
					++inst.completedLoops;
					bool loopMore = false;
					if (seq.loopMode == TweenLoopMode::INFINITE)
						loopMore = true;
					else if ((seq.loopMode == TweenLoopMode::COUNT || seq.loopMode == TweenLoopMode::PING_PONG) &&
					         (seq.loopCount <= 0 || inst.completedLoops < seq.loopCount))
						loopMore = true;

					if (loopMore)
					{
						inst.stepIndex = 0;
						inst.stepElapsed = 0.0f;
						inst.currentStepStarted = false;
						inst.parallelDone.clear();
						inst.parallelStarted.clear();
						if (seq.onLoop)
							seq.onLoop(inst.completedLoops);
						if (remDt <= 0.0f)
							break;
						continue;
					}
					inst.finished = true;
					inst.playing = false;
					if (seq.onComplete)
						seq.onComplete();
					break;
				}

				TweenSequenceStep &step = seq.steps[inst.stepIndex];
				if (step.kind == TweenStepKind::CALLBACK)
				{
					if (step.spec.onComplete)
						step.spec.onComplete();
					++inst.stepIndex;
					inst.stepElapsed = 0.0f;
					inst.currentStepStarted = false;
					continue;
				}

				inst.stepElapsed += remDt;
				remDt = 0.0f;

				if (step.kind == TweenStepKind::DELAY)
				{
					if (inst.stepElapsed >= step.spec.duration)
					{
						remDt = inst.stepElapsed - step.spec.duration;
						++inst.stepIndex;
						inst.stepElapsed = 0.0f;
						inst.currentStepStarted = false;
						continue;
					}
					break;
				}

				if (step.kind == TweenStepKind::PROPERTY)
				{
					bool done = false;
					applyPropertyStepAtTime(scene, step, inst.currentStepStarted, inst.stepElapsed, done);
					if (done)
					{
						if (step.spec.onComplete)
							step.spec.onComplete();
						const float totalStep = std::max(0.0f, step.spec.delay) + std::max(0.0f, step.spec.duration);
						remDt = std::max(0.0f, inst.stepElapsed - totalStep);
						++inst.stepIndex;
						inst.stepElapsed = 0.0f;
						inst.currentStepStarted = false;
						continue;
					}
					break;
				}

				if (step.kind == TweenStepKind::PARALLEL_GROUP)
				{
					if (inst.parallelDone.size() != step.parallelSteps.size())
					{
						inst.parallelDone.assign(step.parallelSteps.size(), 0);
						inst.parallelStarted.assign(step.parallelSteps.size(), 0);
					}
					bool allDone = true;
					for (size_t k = 0; k < step.parallelSteps.size(); ++k)
					{
						if (inst.parallelDone[k])
							continue;
						TweenSequenceStep &sub = step.parallelSteps[k];
						if (sub.kind == TweenStepKind::CALLBACK)
						{
							if (sub.spec.onComplete)
								sub.spec.onComplete();
							inst.parallelDone[k] = 1;
							continue;
						}
						if (sub.kind == TweenStepKind::DELAY)
						{
							if (inst.stepElapsed >= sub.spec.duration)
								inst.parallelDone[k] = 1;
							else
								allDone = false;
							continue;
						}
						bool subStarted = (inst.parallelStarted[k] != 0);
						bool subDone = false;
						applyPropertyStepAtTime(scene, sub, subStarted, inst.stepElapsed, subDone);
						inst.parallelStarted[k] = subStarted ? 1 : 0;
						if (subDone)
						{
							inst.parallelDone[k] = 1;
							if (sub.spec.onComplete)
								sub.spec.onComplete();
						}
						else
						{
							allDone = false;
						}
					}
					if (allDone)
					{
						++inst.stepIndex;
						inst.stepElapsed = 0.0f;
						inst.currentStepStarted = false;
						inst.parallelDone.clear();
						inst.parallelStarted.clear();
						continue;
					}
					break;
				}
			}
		}
	}

	impl_->instances.erase(
	    std::remove_if(impl_->instances.begin(), impl_->instances.end(), [](const ActiveTweenInstance &inst) {
		    return inst.cancelled || inst.finished;
	    }),
	    impl_->instances.end());
}

}
