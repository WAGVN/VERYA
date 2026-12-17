#ifndef CLASS_VERYA_VIDEO_PLAYER
#define CLASS_VERYA_VIDEO_PLAYER

#include <verya/core/Types.h>
#include <verya/rhi/Texture2D.h>
#include <nvrhi/nvrhi.h>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

class AssetDatabase;
class AudioEngine;
class Camera2D;
class Renderer2D;
class Scene;
class VFS;

/// Hardware/software FFmpeg video player decoding from VFS (.vpak compatible) with background async thread and AudioEngine sync
class VideoPlayer
{
  public:
	VideoPlayer();
	~VideoPlayer();

	VideoPlayer(const VideoPlayer &) = delete;
	VideoPlayer &operator=(const VideoPlayer &) = delete;

	bool openFromVFS(const VFS &vfs, const std::string &virtualPath, AudioEngine *audio = nullptr);
	bool openFromMemory(const std::vector<uint8> &encodedBytes, const std::string &debugName = "memory_video", AudioEngine *audio = nullptr);
	void close();

	void play();
	void pause();
	void stop();
	bool seek(double seconds);

	void setLoop(bool loop);
	void setVolume(float volume);
	void setMuted(bool muted);
	void setPlaybackRate(float rate);
	void setOnComplete(std::function<void()> cb);

	bool isLoaded() const;
	bool isPlaying() const;
	bool isPaused() const;
	bool isFinished() const;
	bool isLooping() const;
	uint32 width() const;
	uint32 height() const;
	double duration() const;
	double currentTime() const;
	float volume() const;
	bool isMuted() const;
	float playbackRate() const;
	const std::string &lastError() const;
	const std::string &sourcePath() const;

	/// Advances playback clock, consumes decoded frames from async thread, and fires loop/completion events
	void update(float dt);

	/// Uploads any newly presented RGBA8 frame into the GPU Texture2D (must run on render thread outside open cmdList)
	bool uploadFrameToTexture(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList);

	/// Copies the latest presented CPU RGBA8 frame (width * height * 4 bytes) for headless testing/inspection
	bool copyCurrentFrameRGBA8(std::vector<uint8> &outPixels, uint32 &outW, uint32 &outH) const;

	const Texture2D &texture() const;
	Texture2D &texture();

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

using VideoHandle = uint64;

/// Scene + Lua manager owning VideoPlayer instances for ECS VideoPlayerComponent and script cutscenes
class VideoSystem
{
  public:
	VideoSystem() = default;
	~VideoSystem();

	VideoSystem(const VideoSystem &) = delete;
	VideoSystem &operator=(const VideoSystem &) = delete;

	VideoHandle playScriptVideo(const VFS &vfs, AudioEngine *audio, const std::string &virtualPath, bool loop = false, float volume = 1.0f);
	VideoPlayer *findScriptVideo(VideoHandle handle);
	void stopScriptVideo(VideoHandle handle);
	void clear();

	void update(Scene &scene, VFS &vfs, AssetDatabase &assetDb, AudioEngine *audio, float dt);
	void uploadAndSubmit(
	    Scene &scene,
	    nvrhi::IDevice *device,
	    nvrhi::ICommandList *cmdList,
	    Renderer2D &renderer,
	    const Camera2D &camera,
	    bool submitVisuals = true);

  private:
	struct ScriptEntry
	{
		VideoHandle id = 0;
		std::unique_ptr<VideoPlayer> player;
	};
	VideoHandle nextId_ = 1;
	std::vector<ScriptEntry> scriptVideos_;
	std::unordered_map<uint64, std::unique_ptr<VideoPlayer>> entityPlayers_;
};

}

#endif
