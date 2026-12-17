#ifndef CLASS_VERYA_AUDIO_ENGINE
#define CLASS_VERYA_AUDIO_ENGINE

#include <verya/core/Types.h>
#include <verya/ecs/Scene.h>
#include <verya/math/Math2D.h>
#include <memory>
#include <string>
#include <vector>

namespace verya {

class VFS;

enum class AudioBus : uint8
{
	MASTER = 0,
	SFX,
	MUSIC,
	AMBIENCE,
	UI
};

struct AudioSpatialParams
{
	float pan = 0.0f; // [-1 left, +1 right]
	float attenuation = 1.0f; // [0, 1]
};

/// Live voice snapshot for editor audio debugging
struct AudioVoiceInfo
{
	uint64 id = 0;
	std::string path;
	AudioBus bus = AudioBus::SFX;
	float volume = 1.0f;
	float pitch = 1.0f;
	float pan = 0.0f;
	float attenuation = 1.0f;
	bool loop = false;
	bool spatial = false;
	Vec2 worldPos{ 0.0f, 0.0f };
	float minDist = 80.0f;
	float maxDist = 800.0f;
};

/// Per-bus RMS & peak meter levels in [0, 1]
struct AudioBusLevel
{
	float rms = 0.0f;
	float peak = 0.0f;
};

/// Streaming background music status snapshot
struct AudioMusicStatus
{
	bool playing = false;
	bool loop = true;
	std::string path;
	float volume = 0.0f;
	float fade = 0.0f;
};

/// Dual-path miniaudio engine (pooled SFX + streaming Music), bus volumes, fades, and 2D pan/attenuation (NO HRTF)
class AudioEngine
{
  public:
	AudioEngine();
	~AudioEngine();

	AudioEngine(const AudioEngine &) = delete;
	AudioEngine &operator=(const AudioEngine &) = delete;

	/// Initializes miniaudio (automatically degrades to null/silent device in headless environments)
	bool initialize(VFS *vfs = nullptr, uint32 maxConcurrentSfx = 32);
	void shutdown();

	bool isInitialized() const;
	bool isUsingNullDevice() const;

	/// Master & per-bus volume & mute control
	void setBusVolume(AudioBus bus, float volume);
	float busVolume(AudioBus bus) const;
	void setBusMuted(AudioBus bus, bool muted);
	bool isBusMuted(AudioBus bus) const;
	static AudioBus busFromName(const std::string &name);

	/// Sets 2D listener world position and reference horizontal span for stereo panning
	void setListenerPosition(const Vec2 &worldPos, float stereoHalfWidth = 640.0f);
	Vec2 listenerPosition() const;

	/// Plays a short SFX clip (pooled & concurrent); missing/corrupt assets log a warning and return 0 gracefully
	uint64 playSfx(const std::string &virtualPath, AudioBus bus = AudioBus::SFX, float volume = 1.0f, float pitch = 1.0f);

	/// Plays a 2D positional SFX with stereo pan and distance attenuation
	uint64 playSfx2D(
	    const std::string &virtualPath,
	    const Vec2 &worldPos,
	    float minDist = 80.0f,
	    float maxDist = 800.0f,
	    AudioBus bus = AudioBus::SFX,
	    float volume = 1.0f,
	    float pitch = 1.0f);

	/// Starts or switches streaming background music with optional fade-in duration
	bool playMusic(const std::string &virtualPath, bool loop = true, float targetVolume = 1.0f, float fadeInSec = 0.5f);
	void stopMusic(float fadeOutSec = 0.5f);

	/// Updates fades, finished SFX pool cleanup, and ECS AudioListener2D / AudioSource2D entities
	void update(Scene *scene, float dt);

	/// Pure math helper computing 2D pan and distance attenuation (NO HRTF)
	static AudioSpatialParams compute2DSpatial(
	    const Vec2 &listenerPos,
	    const Vec2 &sourcePos,
	    float minDist,
	    float maxDist,
	    float stereoHalfWidth = 640.0f);

	/// Stops a playing SFX voice by ID, all active SFX voices, or everything (SFX + Music)
	void stopVoice(uint64 voiceId);
	void stopAllSfx();
	void stopAll();

	size_t activeSfxCount() const;
	bool isMusicPlaying() const;

	/// Debug introspection for editor Audio Debug panel
	std::vector<AudioVoiceInfo> activeVoices() const;
	AudioMusicStatus musicStatus() const;
	AudioBusLevel busLevel(AudioBus bus) const;
	std::string deviceName() const;
	uint32 sampleRate() const;
	uint32 channels() const;

	/// Real-time interleaved float32 PCM stream channel (used for audio/video playback)
	uint64 createPcmStream(uint32 sampleRate, uint32 channels, AudioBus bus = AudioBus::MUSIC);
	void pushPcmFrames(uint64 streamId, const float *interleavedFrames, uint32 frameCount);
	void clearPcmStream(uint64 streamId);
	void setPcmStreamVolume(uint64 streamId, float volume);
	void setPcmStreamPaused(uint64 streamId, bool paused);
	void destroyPcmStream(uint64 streamId);

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}

#endif
