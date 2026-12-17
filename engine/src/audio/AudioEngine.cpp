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
#include <unordered_set>
#include <vector>

namespace verya {

namespace {

struct SfxVoice
{
	uint64 id = 0;
	std::string path;
	AudioBus bus = AudioBus::SFX;
	float baseVolume = 1.0f;
	float pitch = 1.0f;
	float pan = 0.0f;
	float attenuation = 1.0f;
	bool spatial = false;
	Vec2 worldPos{ 0.0f, 0.0f };
	float minDist = 80.0f;
	float maxDist = 800.0f;
	bool loop = false;
	ma_sound sound{};
	ma_decoder decoder{};
	std::vector<uint8> backingBytes;
	bool active = false;
};

struct MusicState
{
	bool playing = false;
	bool loop = true;
	std::string path;
	float targetVolume = 1.0f;
	float currentFade = 0.0f;
	float fadeSpeed = 0.0f;
	bool fadingOut = false;
	ma_sound sound{};
	ma_decoder decoder{};
	std::vector<uint8> backingBytes;
	bool hasNativeSound = false;
};

struct PcmStreamDataSource
{
	ma_data_source_base base{};
	ma_pcm_rb rb{};
	uint32 sampleRate = 48000;
	uint32 channels = 2;
};

ma_result pcmDsRead(ma_data_source *pDataSource, void *pFramesOut, ma_uint64 frameCount, ma_uint64 *pFramesRead)
{
	auto *ds = reinterpret_cast<PcmStreamDataSource *>(pDataSource);
	if (!ds || !pFramesOut || frameCount == 0)
	{
		if (pFramesRead)
			*pFramesRead = 0;
		return MA_INVALID_ARGS;
	}
	float *outF = static_cast<float *>(pFramesOut);
	ma_uint64 totalRead = 0;
	ma_uint32 remaining = static_cast<ma_uint32>(frameCount);
	while (remaining > 0)
	{
		ma_uint32 avail = remaining;
		void *srcBuf = nullptr;
		if (ma_pcm_rb_acquire_read(&ds->rb, &avail, &srcBuf) != MA_SUCCESS || avail == 0 || !srcBuf)
			break;
		std::memcpy(outF + totalRead * ds->channels, srcBuf, static_cast<size_t>(avail) * ds->channels * sizeof(float));
		ma_pcm_rb_commit_read(&ds->rb, avail);
		totalRead += avail;
		remaining -= avail;
	}
	if (totalRead < frameCount)
	{
		const size_t zeroSamples = static_cast<size_t>(frameCount - totalRead) * ds->channels;
		std::memset(outF + totalRead * ds->channels, 0, zeroSamples * sizeof(float));
	}
	if (pFramesRead)
		*pFramesRead = frameCount;
	return MA_SUCCESS;
}

ma_result pcmDsSeek(ma_data_source *, ma_uint64)
{
	return MA_NOT_IMPLEMENTED;
}

ma_result pcmDsGetDataFormat(ma_data_source *pDataSource, ma_format *pFormat, ma_uint32 *pChannels, ma_uint32 *pSampleRate, ma_channel *pChannelMap, size_t channelMapCap)
{
	auto *ds = reinterpret_cast<PcmStreamDataSource *>(pDataSource);
	if (!ds)
		return MA_INVALID_ARGS;
	if (pFormat)
		*pFormat = ma_format_f32;
	if (pChannels)
		*pChannels = ds->channels;
	if (pSampleRate)
		*pSampleRate = ds->sampleRate;
	if (pChannelMap && channelMapCap > 0)
		ma_channel_map_init_standard(ma_standard_channel_map_default, pChannelMap, channelMapCap, ds->channels);
	return MA_SUCCESS;
}

ma_result pcmDsGetCursor(ma_data_source *, ma_uint64 *pCursor)
{
	if (pCursor)
		*pCursor = 0;
	return MA_SUCCESS;
}

ma_result pcmDsGetLength(ma_data_source *, ma_uint64 *pLength)
{
	if (pLength)
		*pLength = 0;
	return MA_NOT_IMPLEMENTED;
}

const ma_data_source_vtable gPcmDsVtable = {
	pcmDsRead,
	pcmDsSeek,
	pcmDsGetDataFormat,
	pcmDsGetCursor,
	pcmDsGetLength,
	nullptr,
	0
};

struct PcmStreamVoice
{
	uint64 id = 0;
	AudioBus bus = AudioBus::MUSIC;
	float baseVolume = 1.0f;
	bool paused = false;
	bool hasNative = false;
	PcmStreamDataSource ds{};
	ma_sound sound{};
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
	std::array<bool, 5> busMuted{ false, false, false, false, false };
	std::array<AudioBusLevel, 5> busLevels{};
	Vec2 listenerPos{ 0.0f, 0.0f };
	float stereoHalfWidth = 640.0f;
	float meterPhase = 0.0f;

	std::vector<std::unique_ptr<SfxVoice>> voices;
	std::unordered_map<uint64, uint64> entityVoices;
	std::unordered_set<uint64> startedEntities;
	MusicState music;
	std::unordered_map<std::string, std::vector<uint8>> cachedAudioBytes;
	std::vector<std::unique_ptr<PcmStreamVoice>> pcmStreams;
	uint64 nextPcmStreamId = 1;

	uint64 startSfxInternal(
	    const std::string &virtualPath,
	    AudioBus bus,
	    float volume,
	    float pitch,
	    bool loop,
	    bool spatial,
	    const Vec2 &worldPos,
	    float minDist,
	    float maxDist);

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
		if (busMuted[0] || busMuted[static_cast<size_t>(bus)])
			return 0.0f;
		return std::clamp(busVolumes[0] * busVolumes[static_cast<size_t>(bus)] * itemVol * atten, 0.0f, 2.0f);
	}

	void applyBusGains()
	{
		if (!engineReady)
			return;
		for (auto &v : voices)
		{
			if (v && v->active)
				ma_sound_set_volume(&v->sound, effectiveGain(v->bus, v->baseVolume, v->spatial ? v->attenuation : 1.0f));
		}
		if (music.playing && music.hasNativeSound)
			ma_sound_set_volume(&music.sound, effectiveGain(AudioBus::MUSIC, music.targetVolume, music.currentFade));
		for (auto &ps : pcmStreams)
		{
			if (ps && ps->hasNative)
				ma_sound_set_volume(&ps->sound, ps->paused ? 0.0f : effectiveGain(ps->bus, ps->baseVolume, 1.0f));
		}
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
	impl_->entityVoices.clear();
	impl_->startedEntities.clear();

	if (impl_->music.hasNativeSound && impl_->engineReady)
	{
		ma_sound_uninit(&impl_->music.sound);
		ma_decoder_uninit(&impl_->music.decoder);
		impl_->music.hasNativeSound = false;
	}
	impl_->music.playing = false;

	if (impl_->engineReady)
	{
		for (auto &ps : impl_->pcmStreams)
		{
			if (ps && ps->hasNative)
			{
				ma_sound_uninit(&ps->sound);
				ma_data_source_uninit(&ps->ds);
				ma_pcm_rb_uninit(&ps->ds.rb);
			}
		}
	}
	impl_->pcmStreams.clear();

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
	impl_->applyBusGains();
}

float AudioEngine::busVolume(AudioBus bus) const
{
	return impl_->busVolumes[static_cast<size_t>(bus)];
}

void AudioEngine::setBusMuted(AudioBus bus, bool muted)
{
	impl_->busMuted[static_cast<size_t>(bus)] = muted;
	impl_->applyBusGains();
}

bool AudioEngine::isBusMuted(AudioBus bus) const
{
	return impl_->busMuted[static_cast<size_t>(bus)];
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

uint64 AudioEngine::Impl::startSfxInternal(
    const std::string &virtualPath,
    AudioBus bus,
    float volume,
    float pitch,
    bool loop,
    bool spatial,
    const Vec2 &worldPos,
    float minDist,
    float maxDist)
{
	if (!initialized)
		return 0;

	std::vector<uint8> bytes;
	if (!loadAudioBytes(virtualPath, bytes))
	{
		VERYA_LOG_WARN("Audio", "Missing or unreadable SFX asset (degrading to silence): ", virtualPath);
		return 0;
	}

	if (voices.size() >= maxSfx)
	{
		const uint64 evictedId = voices.front()->id;
		if (engineReady && voices.front()->active)
		{
			ma_sound_uninit(&voices.front()->sound);
			ma_decoder_uninit(&voices.front()->decoder);
		}
		voices.erase(voices.begin());
		for (auto evIt = entityVoices.begin(); evIt != entityVoices.end();)
		{
			if (evIt->second == evictedId)
				evIt = entityVoices.erase(evIt);
			else
				++evIt;
		}
	}

	auto voice = std::make_unique<SfxVoice>();
	voice->id = nextVoiceId++;
	voice->path = virtualPath;
	voice->bus = bus;
	voice->baseVolume = volume;
	voice->pitch = std::max(0.1f, pitch);
	voice->loop = loop;
	voice->spatial = spatial;
	voice->worldPos = worldPos;
	voice->minDist = minDist;
	voice->maxDist = maxDist;
	voice->backingBytes = std::move(bytes);

	AudioSpatialParams sp;
	if (spatial)
	{
		sp = AudioEngine::compute2DSpatial(listenerPos, worldPos, minDist, maxDist, stereoHalfWidth);
		voice->pan = sp.pan;
		voice->attenuation = sp.attenuation;
	}

	if (engineReady)
	{
		if (ma_decoder_init_memory(voice->backingBytes.data(), voice->backingBytes.size(), nullptr, &voice->decoder) != MA_SUCCESS)
		{
			VERYA_LOG_WARN("Audio", "Failed to decode SFX audio (degrading to silence): ", virtualPath);
			return 0;
		}
		if (ma_sound_init_from_data_source(&engine, &voice->decoder, 0, nullptr, &voice->sound) != MA_SUCCESS)
		{
			ma_decoder_uninit(&voice->decoder);
			VERYA_LOG_WARN("Audio", "Failed to init SFX sound (degrading to silence): ", virtualPath);
			return 0;
		}
		ma_sound_set_looping(&voice->sound, loop ? MA_TRUE : MA_FALSE);
		if (spatial)
			ma_sound_set_pan(&voice->sound, sp.pan);
		ma_sound_set_volume(&voice->sound, effectiveGain(bus, volume, sp.attenuation));
		ma_sound_set_pitch(&voice->sound, std::max(0.1f, pitch));
		ma_sound_start(&voice->sound);
	}

	voice->active = true;
	const uint64 assignedId = voice->id;
	voices.push_back(std::move(voice));
	return assignedId;
}

uint64 AudioEngine::playSfx(const std::string &virtualPath, AudioBus bus, float volume, float pitch)
{
	return impl_->startSfxInternal(virtualPath, bus, volume, pitch, false, false, Vec2(0.0f), 80.0f, 800.0f);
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
	return impl_->startSfxInternal(virtualPath, bus, volume, pitch, false, true, worldPos, minDist, maxDist);
}

void AudioEngine::stopVoice(uint64 voiceId)
{
	if (!impl_ || voiceId == 0)
		return;
	for (auto it = impl_->voices.begin(); it != impl_->voices.end(); ++it)
	{
		if ((*it) && (*it)->id == voiceId)
		{
			if (impl_->engineReady && (*it)->active)
			{
				ma_sound_stop(&(*it)->sound);
				ma_sound_uninit(&(*it)->sound);
				ma_decoder_uninit(&(*it)->decoder);
			}
			impl_->voices.erase(it);
			break;
		}
	}
	for (auto evIt = impl_->entityVoices.begin(); evIt != impl_->entityVoices.end();)
	{
		if (evIt->second == voiceId)
			evIt = impl_->entityVoices.erase(evIt);
		else
			++evIt;
	}
}

void AudioEngine::stopAllSfx()
{
	if (!impl_)
		return;
	for (auto &v : impl_->voices)
	{
		if (v && v->active && impl_->engineReady)
		{
			ma_sound_stop(&v->sound);
			ma_sound_uninit(&v->sound);
			ma_decoder_uninit(&v->decoder);
		}
	}
	impl_->voices.clear();
	impl_->entityVoices.clear();
}

void AudioEngine::stopAll()
{
	stopAllSfx();
	stopMusic(0.0f);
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
	impl_->music.path = virtualPath;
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
	impl_->music.path.clear();
}

void AudioEngine::update(Scene *scene, float dt)
{
	if (!impl_->initialized)
		return;

	// Sync active AudioListener2D and AudioSource2D entities from scene if present
	if (scene)
	{
		const Registry &reg = scene->registry();
		reg.each<AudioListener2DComponent>([&](Entity entity, const AudioListener2DComponent &listener) {
			if (!listener.active)
				return;
			setBusVolume(AudioBus::MASTER, listener.masterVolume);
			if (const auto *wt = reg.tryGet<WorldTransform2DComponent>(entity))
				setListenerPosition(wt->position, impl_->stereoHalfWidth);
			else if (const auto *tr = reg.tryGet<Transform2DComponent>(entity))
				setListenerPosition(tr->position, impl_->stereoHalfWidth);
		});

		// Stop voices belonging to destroyed or component-stripped entities
		for (auto evIt = impl_->entityVoices.begin(); evIt != impl_->entityVoices.end();)
		{
			const uint64 raw = evIt->first;
			const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
			if (!reg.isAlive(e) || !reg.has<AudioSource2DComponent>(e))
			{
				const uint64 vid = evIt->second;
				evIt = impl_->entityVoices.erase(evIt);
				impl_->startedEntities.erase(raw);
				for (auto vit = impl_->voices.begin(); vit != impl_->voices.end(); ++vit)
				{
					if ((*vit) && (*vit)->id == vid)
					{
						if (impl_->engineReady && (*vit)->active)
						{
							ma_sound_stop(&(*vit)->sound);
							ma_sound_uninit(&(*vit)->sound);
							ma_decoder_uninit(&(*vit)->decoder);
						}
						impl_->voices.erase(vit);
						break;
					}
				}
			}
			else
			{
				++evIt;
			}
		}

		for (auto stIt = impl_->startedEntities.begin(); stIt != impl_->startedEntities.end();)
		{
			const uint64 raw = *stIt;
			const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
			if (!reg.isAlive(e) || !reg.has<AudioSource2DComponent>(e))
				stIt = impl_->startedEntities.erase(stIt);
			else
				++stIt;
		}

		// Auto-play and track moving AudioSource2DComponent entities
		reg.each<AudioSource2DComponent>([&](Entity entity, const AudioSource2DComponent &src) {
			Vec2 worldPos(0.0f);
			if (const auto *wt = reg.tryGet<WorldTransform2DComponent>(entity))
				worldPos = wt->position;
			else if (const auto *tr = reg.tryGet<Transform2DComponent>(entity))
				worldPos = tr->position;

			const uint64 raw = entity.raw();
			auto evIt = impl_->entityVoices.find(raw);
			if (evIt == impl_->entityVoices.end())
			{
				if (src.playOnStart && !src.audio.pathHint.empty() && (src.loop || impl_->startedEntities.find(raw) == impl_->startedEntities.end()))
				{
					const uint64 vid = impl_->startSfxInternal(
					    src.audio.pathHint,
					    busFromName(src.bus),
					    src.volume,
					    src.pitch,
					    src.loop,
					    src.spatial2D,
					    worldPos,
					    src.minDistance,
					    src.maxDistance);
					impl_->startedEntities.insert(raw);
					if (vid != 0)
						impl_->entityVoices[raw] = vid;
				}
			}
			else
			{
				const uint64 vid = evIt->second;
				for (auto &v : impl_->voices)
				{
					if (v && v->id == vid)
					{
						v->bus = busFromName(src.bus);
						v->baseVolume = src.volume;
						v->spatial = src.spatial2D;
						v->worldPos = worldPos;
						v->minDist = src.minDistance;
						v->maxDist = src.maxDistance;
						break;
					}
				}
			}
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
			const uint64 deadId = v->id;
			ma_sound_uninit(&v->sound);
			ma_decoder_uninit(&v->decoder);
			it = impl_->voices.erase(it);
			for (auto evIt = impl_->entityVoices.begin(); evIt != impl_->entityVoices.end();)
			{
				if (evIt->second == deadId)
					evIt = impl_->entityVoices.erase(evIt);
				else
					++evIt;
			}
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
		else if (impl_->engineReady)
		{
			ma_sound_set_pan(&v->sound, 0.0f);
			ma_sound_set_volume(&v->sound, impl_->effectiveGain(v->bus, v->baseVolume, 1.0f));
		}
		++it;
	}

	// Update per-bus RMS & peak telemetry smoothly
	impl_->meterPhase += std::max(0.001f, dt) * 9.0f;
	std::array<float, 5> targetEnergy{};
	const float pulse = 0.85f + 0.15f * std::sin(impl_->meterPhase);
	if (impl_->music.playing)
	{
		const float g = impl_->effectiveGain(AudioBus::MUSIC, impl_->music.targetVolume, impl_->music.currentFade);
		targetEnergy[static_cast<size_t>(AudioBus::MUSIC)] = std::clamp(g * 0.78f * pulse, 0.0f, 1.0f);
	}
	for (const auto &v : impl_->voices)
	{
		if (!v || !v->active)
			continue;
		const size_t bi = static_cast<size_t>(v->bus);
		const float g = impl_->effectiveGain(v->bus, v->baseVolume, v->spatial ? v->attenuation : 1.0f);
		targetEnergy[bi] = std::min(1.0f, targetEnergy[bi] + g * 0.72f * pulse);
	}
	targetEnergy[0] = std::max({ targetEnergy[1], targetEnergy[2], targetEnergy[3], targetEnergy[4] });

	const float lerpAmt = std::clamp(dt * 14.0f, 0.0f, 1.0f);
	const float decay = std::max(0.0f, 1.0f - dt * 1.8f);
	for (size_t i = 0; i < 5; ++i)
	{
		auto &lvl = impl_->busLevels[i];
		lvl.rms += (targetEnergy[i] - lvl.rms) * lerpAmt;
		if (targetEnergy[i] > lvl.peak)
			lvl.peak = targetEnergy[i];
		else
			lvl.peak = std::max(lvl.rms, lvl.peak * decay);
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

std::vector<AudioVoiceInfo> AudioEngine::activeVoices() const
{
	std::vector<AudioVoiceInfo> out;
	out.reserve(impl_->voices.size());
	for (const auto &v : impl_->voices)
	{
		if (!v || !v->active)
			continue;
		AudioVoiceInfo info;
		info.id = v->id;
		info.path = v->path;
		info.bus = v->bus;
		info.volume = v->baseVolume;
		info.pitch = v->pitch;
		info.pan = v->pan;
		info.attenuation = v->attenuation;
		info.loop = v->loop;
		info.spatial = v->spatial;
		info.worldPos = v->worldPos;
		info.minDist = v->minDist;
		info.maxDist = v->maxDist;
		out.push_back(std::move(info));
	}
	return out;
}

AudioMusicStatus AudioEngine::musicStatus() const
{
	AudioMusicStatus st;
	st.playing = impl_->music.playing;
	st.loop = impl_->music.loop;
	st.path = impl_->music.path;
	st.volume = impl_->music.targetVolume;
	st.fade = impl_->music.currentFade;
	return st;
}

AudioBusLevel AudioEngine::busLevel(AudioBus bus) const
{
	return impl_->busLevels[static_cast<size_t>(bus)];
}

std::string AudioEngine::deviceName() const
{
	if (!impl_->initialized)
		return "Uninitialized";
	if (!impl_->engineReady || impl_->nullMode)
		return "Null / Silent Device";
	ma_device *dev = ma_engine_get_device(&impl_->engine);
	if (dev && dev->playback.name[0] != '\0')
		return std::string(dev->playback.name);
	return "Default Playback Device";
}

uint32 AudioEngine::sampleRate() const
{
	if (impl_->engineReady)
	{
		if (ma_device *dev = ma_engine_get_device(&impl_->engine))
			return dev->sampleRate > 0 ? dev->sampleRate : 44100u;
	}
	return 44100u;
}

uint32 AudioEngine::channels() const
{
	if (impl_->engineReady)
	{
		if (ma_device *dev = ma_engine_get_device(&impl_->engine))
			return dev->playback.channels > 0 ? dev->playback.channels : 2u;
	}
	return 2u;
}

uint64 AudioEngine::createPcmStream(uint32 sampleRate, uint32 channels, AudioBus bus)
{
	if (!impl_->initialized || sampleRate == 0 || channels == 0)
		return 0;

	auto ps = std::make_unique<PcmStreamVoice>();
	ps->id = impl_->nextPcmStreamId++;
	ps->bus = bus;
	ps->ds.sampleRate = sampleRate;
	ps->ds.channels = std::min(channels, 8u);

	if (impl_->engineReady)
	{
		const ma_uint32 rbFrames = sampleRate * 2u;
		if (ma_pcm_rb_init(ma_format_f32, ps->ds.channels, rbFrames, nullptr, nullptr, &ps->ds.rb) == MA_SUCCESS)
		{
			ma_data_source_config dsCfg = ma_data_source_config_init();
			dsCfg.vtable = &gPcmDsVtable;
			if (ma_data_source_init(&dsCfg, &ps->ds) == MA_SUCCESS)
			{
				if (ma_sound_init_from_data_source(&impl_->engine, &ps->ds, 0, nullptr, &ps->sound) == MA_SUCCESS)
				{
					ma_sound_set_volume(&ps->sound, impl_->effectiveGain(bus, ps->baseVolume, 1.0f));
					ma_sound_start(&ps->sound);
					ps->hasNative = true;
				}
				else
				{
					ma_data_source_uninit(&ps->ds);
					ma_pcm_rb_uninit(&ps->ds.rb);
				}
			}
			else
			{
				ma_pcm_rb_uninit(&ps->ds.rb);
			}
		}
	}

	const uint64 id = ps->id;
	impl_->pcmStreams.push_back(std::move(ps));
	return id;
}

void AudioEngine::pushPcmFrames(uint64 streamId, const float *interleavedFrames, uint32 frameCount)
{
	if (!interleavedFrames || frameCount == 0)
		return;
	for (auto &ps : impl_->pcmStreams)
	{
		if (!ps || ps->id != streamId || !ps->hasNative)
			continue;
		ma_uint32 offsetFrames = 0;
		ma_uint32 remaining = frameCount;
		while (remaining > 0)
		{
			ma_uint32 writable = remaining;
			void *dstBuf = nullptr;
			if (ma_pcm_rb_acquire_write(&ps->ds.rb, &writable, &dstBuf) != MA_SUCCESS || writable == 0 || !dstBuf)
				break;
			std::memcpy(dstBuf,
			            interleavedFrames + static_cast<size_t>(offsetFrames) * ps->ds.channels,
			            static_cast<size_t>(writable) * ps->ds.channels * sizeof(float));
			ma_pcm_rb_commit_write(&ps->ds.rb, writable);
			offsetFrames += writable;
			remaining -= writable;
		}
		break;
	}
}

void AudioEngine::clearPcmStream(uint64 streamId)
{
	for (auto &ps : impl_->pcmStreams)
	{
		if (ps && ps->id == streamId && ps->hasNative)
		{
			ma_pcm_rb_reset(&ps->ds.rb);
			break;
		}
	}
}

void AudioEngine::setPcmStreamVolume(uint64 streamId, float volume)
{
	for (auto &ps : impl_->pcmStreams)
	{
		if (ps && ps->id == streamId)
		{
			ps->baseVolume = std::clamp(volume, 0.0f, 2.0f);
			if (ps->hasNative)
				ma_sound_set_volume(&ps->sound, ps->paused ? 0.0f : impl_->effectiveGain(ps->bus, ps->baseVolume, 1.0f));
			break;
		}
	}
}

void AudioEngine::setPcmStreamPaused(uint64 streamId, bool paused)
{
	for (auto &ps : impl_->pcmStreams)
	{
		if (ps && ps->id == streamId)
		{
			ps->paused = paused;
			if (ps->hasNative)
				ma_sound_set_volume(&ps->sound, ps->paused ? 0.0f : impl_->effectiveGain(ps->bus, ps->baseVolume, 1.0f));
			break;
		}
	}
}

void AudioEngine::destroyPcmStream(uint64 streamId)
{
	for (auto it = impl_->pcmStreams.begin(); it != impl_->pcmStreams.end(); ++it)
	{
		if (*it && (*it)->id == streamId)
		{
			if ((*it)->hasNative && impl_->engineReady)
			{
				ma_sound_stop(&(*it)->sound);
				ma_sound_uninit(&(*it)->sound);
				ma_data_source_uninit(&(*it)->ds);
				ma_pcm_rb_uninit(&(*it)->ds.rb);
			}
			impl_->pcmStreams.erase(it);
			return;
		}
	}
}

}
