#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include <verya/audio/AudioEngine.h>
#include <verya/assets/VFS.h>
#include <verya/core/Log.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace verya {

namespace {

struct SfxVoice
{
	uint64 id = 0;
	AudioBus bus = AudioBus::SFX;
	float baseVolume = 1.0f;
	float pan = 0.0f;
	float attenuation = 1.0f;
	bool spatial = false;
	Vec2 worldPos{ 0.0f, 0.0f };
	float minDist = 80.0f;
	float maxDist = 800.0f;
	ma_sound sound{};
	ma_decoder decoder{};
	std::vector<uint8> backingBytes;
	bool active = false;
};

struct MusicState
{
	bool playing = false;
	bool loop = true;
	float targetVolume = 1.0f;
	float currentFade = 0.0f;
	float fadeSpeed = 0.0f;
	bool fadingOut = false;
	ma_sound sound{};
	ma_decoder decoder{};
	std::vector<uint8> backingBytes;
	bool hasNativeSound = false;
};

}

struct AudioEngine::Impl
{
	VFS *vfs = nullptr;
	ma_engine engine{};
	bool initialized = false;
	bool engineReady = false;
	bool nullMode = false;
	uint32 maxSfx = 32;
	uint64 nextVoiceId = 1;

	std::array<float, 5> busVolumes{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
	Vec2 listenerPos{ 0.0f, 0.0f };
	float stereoHalfWidth = 640.0f;

	std::vector<std::unique_ptr<SfxVoice>> voices;
	MusicState music;
	std::unordered_map<std::string, std::vector<uint8>> cachedAudioBytes;

	bool loadAudioBytes(const std::string &path, std::vector<uint8> &outBytes)
	{
		auto cacheIt = cachedAudioBytes.find(path);
		if (cacheIt != cachedAudioBytes.end())
		{
			outBytes = cacheIt->second;
			return !outBytes.empty();
		}

		bool ok = false;
		if (vfs)
			ok = vfs->readBytes(path, outBytes);

		if (!ok && std::filesystem::exists(path))
		{
			FILE *f = std::fopen(path.c_str(), "rb");
			if (f)
			{
				std::fseek(f, 0, SEEK_END);
				const long sz = std::ftell(f);
				std::fseek(f, 0, SEEK_SET);
				if (sz > 0)
				{
					outBytes.resize(static_cast<size_t>(sz));
					std::fread(outBytes.data(), 1, static_cast<size_t>(sz), f);
					ok = true;
				}
				std::fclose(f);
			}
		}

		if (ok && !outBytes.empty())
			cachedAudioBytes[path] = outBytes;
		return ok && !outBytes.empty();
	}

	float effectiveGain(AudioBus bus, float itemVol, float atten) const
	{
		return std::clamp(busVolumes[0] * busVolumes[static_cast<size_t>(bus)] * itemVol * atten, 0.0f, 2.0f);
	}
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

AudioEngine::AudioEngine()
    : impl_(std::make_unique<Impl>())
{
}

AudioEngine::~AudioEngine()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool AudioEngine::initialize(VFS *vfs, uint32 maxConcurrentSfx)
{
	shutdown();
	impl_->vfs = vfs;
	impl_->maxSfx = std::max(1u, maxConcurrentSfx);

	ma_engine_config cfg = ma_engine_config_init();
	const ma_result res = ma_engine_init(&cfg, &impl_->engine);
	if (res == MA_SUCCESS)
	{
		impl_->engineReady = true;
		impl_->nullMode = false;
		VERYA_LOG_INFO("Audio", "miniaudio initialized (max SFX voices=", impl_->maxSfx, ")");
	}
	else
	{
		// Headless / CI / no-audio-device graceful fallback to silent null mode
		impl_->engineReady = false;
		impl_->nullMode = true;
		VERYA_LOG_WARN("Audio", "No audio playback device available (ma_result=", static_cast<int>(res), "); running in silent null mode");
	}

	impl_->initialized = true;
	return true;
}

void AudioEngine::shutdown()
{
	if (!impl_ || !impl_->initialized)
		return;

	for (auto &v : impl_->voices)
	{
		if (v && v->active && impl_->engineReady)
		{
			ma_sound_uninit(&v->sound);
			ma_decoder_uninit(&v->decoder);
		}
	}
	impl_->voices.clear();

	if (impl_->music.hasNativeSound && impl_->engineReady)
	{
		ma_sound_uninit(&impl_->music.sound);
		ma_decoder_uninit(&impl_->music.decoder);
		impl_->music.hasNativeSound = false;
	}
	impl_->music.playing = false;

	if (impl_->engineReady)
	{
		ma_engine_uninit(&impl_->engine);
		impl_->engineReady = false;
	}

	impl_->cachedAudioBytes.clear();
	impl_->initialized = false;
}

bool AudioEngine::isInitialized() const
{
	return impl_->initialized;
}

bool AudioEngine::isUsingNullDevice() const
{
	return impl_->nullMode;
}

void AudioEngine::setBusVolume(AudioBus bus, float volume)
{
	impl_->busVolumes[static_cast<size_t>(bus)] = std::clamp(volume, 0.0f, 1.0f);
}

float AudioEngine::busVolume(AudioBus bus) const
{
	return impl_->busVolumes[static_cast<size_t>(bus)];
}

AudioBus AudioEngine::busFromName(const std::string &name)
{
	if (name == "Master" || name == "MASTER")
		return AudioBus::MASTER;
	if (name == "Music" || name == "MUSIC")
		return AudioBus::MUSIC;
	if (name == "Ambience" || name == "AMBIENCE")
		return AudioBus::AMBIENCE;
	if (name == "UI")
		return AudioBus::UI;
	return AudioBus::SFX;
}

void AudioEngine::setListenerPosition(const Vec2 &worldPos, float stereoHalfWidth)
{
	impl_->listenerPos = worldPos;
	impl_->stereoHalfWidth = std::max(1.0f, stereoHalfWidth);
}

Vec2 AudioEngine::listenerPosition() const
{
	return impl_->listenerPos;
}

uint64 AudioEngine::playSfx(const std::string &virtualPath, AudioBus bus, float volume, float pitch)
{
	if (!impl_->initialized)
		return 0;

	std::vector<uint8> bytes;
	if (!impl_->loadAudioBytes(virtualPath, bytes))
	{
		VERYA_LOG_WARN("Audio", "Missing or unreadable SFX asset (degrading to silence): ", virtualPath);
		return 0;
	}

	if (impl_->voices.size() >= impl_->maxSfx)
	{
		if (impl_->engineReady && impl_->voices.front()->active)
		{
			ma_sound_uninit(&impl_->voices.front()->sound);
			ma_decoder_uninit(&impl_->voices.front()->decoder);
		}
		impl_->voices.erase(impl_->voices.begin());
	}

	auto voice = std::make_unique<SfxVoice>();
	voice->id = impl_->nextVoiceId++;
	voice->bus = bus;
	voice->baseVolume = volume;
	voice->backingBytes = std::move(bytes);

	if (impl_->engineReady)
	{
		if (ma_decoder_init_memory(voice->backingBytes.data(), voice->backingBytes.size(), nullptr, &voice->decoder) != MA_SUCCESS)
		{
			VERYA_LOG_WARN("Audio", "Failed to decode SFX audio (degrading to silence): ", virtualPath);
			return 0;
		}
		if (ma_sound_init_from_data_source(&impl_->engine, &voice->decoder, 0, nullptr, &voice->sound) != MA_SUCCESS)
		{
			ma_decoder_uninit(&voice->decoder);
			VERYA_LOG_WARN("Audio", "Failed to init SFX sound (degrading to silence): ", virtualPath);
			return 0;
		}
		ma_sound_set_volume(&voice->sound, impl_->effectiveGain(bus, volume, 1.0f));
		ma_sound_set_pitch(&voice->sound, std::max(0.1f, pitch));
		ma_sound_start(&voice->sound);
	}

	voice->active = true;
	const uint64 assignedId = voice->id;
	impl_->voices.push_back(std::move(voice));
	return assignedId;
}

uint64 AudioEngine::playSfx2D(
    const std::string &virtualPath,
    const Vec2 &worldPos,
    float minDist,
    float maxDist,
    AudioBus bus,
    float volume,
    float pitch)
{
	const uint64 id = playSfx(virtualPath, bus, volume, pitch);
	if (id == 0)
		return 0;

	const AudioSpatialParams sp = compute2DSpatial(impl_->listenerPos, worldPos, minDist, maxDist, impl_->stereoHalfWidth);
	for (auto &v : impl_->voices)
	{
		if (v && v->id == id)
		{
			v->spatial = true;
			v->worldPos = worldPos;
			v->minDist = minDist;
			v->maxDist = maxDist;
			v->pan = sp.pan;
			v->attenuation = sp.attenuation;
			if (impl_->engineReady)
			{
				ma_sound_set_pan(&v->sound, sp.pan);
				ma_sound_set_volume(&v->sound, impl_->effectiveGain(bus, volume, sp.attenuation));
			}
			break;
		}
	}
	return id;
}

bool AudioEngine::playMusic(const std::string &virtualPath, bool loop, float targetVolume, float fadeInSec)
{
	if (!impl_->initialized)
		return false;

	stopMusic(0.0f);

	std::vector<uint8> bytes;
	if (!impl_->loadAudioBytes(virtualPath, bytes))
	{
		VERYA_LOG_WARN("Audio", "Missing music asset (degrading to silence): ", virtualPath);
		return false;
	}

	impl_->music.backingBytes = std::move(bytes);
	impl_->music.loop = loop;
	impl_->music.targetVolume = std::clamp(targetVolume, 0.0f, 1.0f);
	impl_->music.fadingOut = false;
	impl_->music.currentFade = (fadeInSec > 0.0f) ? 0.0f : 1.0f;
	impl_->music.fadeSpeed = (fadeInSec > 0.0f) ? (1.0f / fadeInSec) : 100.0f;

	if (impl_->engineReady)
	{
		if (ma_decoder_init_memory(impl_->music.backingBytes.data(), impl_->music.backingBytes.size(), nullptr, &impl_->music.decoder) != MA_SUCCESS)
		{
			VERYA_LOG_WARN("Audio", "Failed to decode music stream (degrading to silence): ", virtualPath);
			return false;
		}
		if (ma_sound_init_from_data_source(&impl_->engine, &impl_->music.decoder, MA_SOUND_FLAG_STREAM, nullptr, &impl_->music.sound) != MA_SUCCESS)
		{
			ma_decoder_uninit(&impl_->music.decoder);
			VERYA_LOG_WARN("Audio", "Failed to start music stream: ", virtualPath);
			return false;
		}
		ma_sound_set_looping(&impl_->music.sound, loop ? MA_TRUE : MA_FALSE);
		ma_sound_set_volume(&impl_->music.sound, impl_->effectiveGain(AudioBus::MUSIC, impl_->music.targetVolume, impl_->music.currentFade));
		ma_sound_start(&impl_->music.sound);
		impl_->music.hasNativeSound = true;
	}

	impl_->music.playing = true;
	return true;
}

void AudioEngine::stopMusic(float fadeOutSec)
{
	if (!impl_->music.playing)
		return;

	if (fadeOutSec > 0.0f)
	{
		impl_->music.fadingOut = true;
		impl_->music.fadeSpeed = 1.0f / fadeOutSec;
		return;
	}

	if (impl_->music.hasNativeSound && impl_->engineReady)
	{
		ma_sound_stop(&impl_->music.sound);
		ma_sound_uninit(&impl_->music.sound);
		ma_decoder_uninit(&impl_->music.decoder);
		impl_->music.hasNativeSound = false;
	}
	impl_->music.playing = false;
	impl_->music.fadingOut = false;
}

void AudioEngine::update(Scene *scene, float dt)
{
	if (!impl_->initialized)
		return;

	// Sync active AudioListener2D from scene if present
	if (scene)
	{
		const Registry &reg = scene->registry();
		reg.each<AudioListener2DComponent>([&](Entity entity, const AudioListener2DComponent &listener) {
			if (!listener.active)
				return;
			setBusVolume(AudioBus::MASTER, listener.masterVolume);
			if (const auto *tr = reg.tryGet<Transform2DComponent>(entity))
				setListenerPosition(tr->position, impl_->stereoHalfWidth);
		});
	}

	// Update music fades
	if (impl_->music.playing)
	{
		if (impl_->music.fadingOut)
		{
			impl_->music.currentFade = std::max(0.0f, impl_->music.currentFade - impl_->music.fadeSpeed * dt);
			if (impl_->music.currentFade <= 0.0f)
				stopMusic(0.0f);
		}
		else if (impl_->music.currentFade < 1.0f)
		{
			impl_->music.currentFade = std::min(1.0f, impl_->music.currentFade + impl_->music.fadeSpeed * dt);
		}

		if (impl_->music.playing && impl_->music.hasNativeSound && impl_->engineReady)
		{
			ma_sound_set_volume(&impl_->music.sound, impl_->effectiveGain(AudioBus::MUSIC, impl_->music.targetVolume, impl_->music.currentFade));
		}
	}

	// Clean up finished SFX voices and refresh volumes/pan
	for (auto it = impl_->voices.begin(); it != impl_->voices.end();)
	{
		SfxVoice *v = it->get();
		if (impl_->engineReady && v->active && !ma_sound_is_playing(&v->sound))
		{
			ma_sound_uninit(&v->sound);
			ma_decoder_uninit(&v->decoder);
			it = impl_->voices.erase(it);
			continue;
		}
		if (v->spatial)
		{
			const AudioSpatialParams sp = compute2DSpatial(impl_->listenerPos, v->worldPos, v->minDist, v->maxDist, impl_->stereoHalfWidth);
			v->pan = sp.pan;
			v->attenuation = sp.attenuation;
			if (impl_->engineReady)
			{
				ma_sound_set_pan(&v->sound, sp.pan);
				ma_sound_set_volume(&v->sound, impl_->effectiveGain(v->bus, v->baseVolume, sp.attenuation));
			}
		}
		++it;
	}
}

AudioSpatialParams AudioEngine::compute2DSpatial(
    const Vec2 &listenerPos,
    const Vec2 &sourcePos,
    float minDist,
    float maxDist,
    float stereoHalfWidth)
{
	AudioSpatialParams out;
	const Vec2 delta = sourcePos - listenerPos;
	out.pan = std::clamp(delta.x / std::max(1.0f, stereoHalfWidth), -1.0f, 1.0f);

	const float dist = glm::length(delta);
	if (dist <= minDist)
		out.attenuation = 1.0f;
	else if (dist >= maxDist || maxDist <= minDist)
		out.attenuation = 0.0f;
	else
		out.attenuation = 1.0f - (dist - minDist) / (maxDist - minDist);
	return out;
}

size_t AudioEngine::activeSfxCount() const
{
	return impl_->voices.size();
}

bool AudioEngine::isMusicPlaying() const
{
	return impl_->music.playing;
}

}
