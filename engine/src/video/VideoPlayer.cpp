#include <verya/video/VideoPlayer.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/VFS.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/Log.h>
#include <verya/ecs/Components.h>
#include <verya/ecs/Scene.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Renderer2D.h>

#ifdef _MSC_VER
	#pragma warning(push)
	#pragma warning(disable: 4244 4996)
#endif
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#ifdef _MSC_VER
	#pragma warning(pop)
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

namespace verya {

namespace {

constexpr size_t MAX_QUEUED_VIDEO_FRAMES = 6;
constexpr uint32 VIDEO_AUDIO_SAMPLE_RATE = 48000;
constexpr uint32 VIDEO_AUDIO_CHANNELS = 2;

struct DecodedVideoFrame
{
	double ptsSec = 0.0;
	std::vector<uint8> rgba;
};

struct MemoryAvioState
{
	const uint8 *data = nullptr;
	size_t size = 0;
	size_t pos = 0;
};

int readMemoryAvio(void *opaque, uint8 *buf, int bufSize)
{
	auto *mem = static_cast<MemoryAvioState *>(opaque);
	if (!mem || !mem->data || mem->pos >= mem->size)
		return AVERROR_EOF;
	const size_t avail = mem->size - mem->pos;
	const size_t toRead = std::min(avail, static_cast<size_t>(std::max(0, bufSize)));
	if (toRead == 0)
		return AVERROR_EOF;
	std::memcpy(buf, mem->data + mem->pos, toRead);
	mem->pos += toRead;
	return static_cast<int>(toRead);
}

int64_t seekMemoryAvio(void *opaque, int64_t offset, int whence)
{
	auto *mem = static_cast<MemoryAvioState *>(opaque);
	if (!mem)
		return -1;
	if (whence == AVSEEK_SIZE)
		return static_cast<int64_t>(mem->size);

	int64_t target = 0;
	if (whence == SEEK_SET)
		target = offset;
	else if (whence == SEEK_CUR)
		target = static_cast<int64_t>(mem->pos) + offset;
	else if (whence == SEEK_END)
		target = static_cast<int64_t>(mem->size) + offset;
	else
		return -1;

	if (target < 0)
		return -1;
	mem->pos = std::min(static_cast<size_t>(target), mem->size);
	return static_cast<int64_t>(mem->pos);
}

} // namespace

struct VideoPlayer::Impl
{
	std::vector<uint8> backingBytes;
	MemoryAvioState avioState{};
	AVIOContext *avioCtx = nullptr;
	AVFormatContext *fmtCtx = nullptr;
	AVCodecContext *videoCodecCtx = nullptr;
	AVCodecContext *audioCodecCtx = nullptr;
	SwsContext *swsCtx = nullptr;
	SwrContext *swrCtx = nullptr;
	int videoStreamIndex = -1;
	int audioStreamIndex = -1;

	AudioEngine *audioEngine = nullptr;
	uint64 pcmStreamId = 0;

	std::string sourcePath;
	std::string lastError;
	uint32 width = 0;
	uint32 height = 0;
	double durationSec = 0.0;
	double currentTimeSec = 0.0;
	double videoTimeBase = 0.0;

	std::atomic<bool> loaded{ false };
	std::atomic<bool> playing{ false };
	std::atomic<bool> paused{ false };
	std::atomic<bool> finished{ false };
	std::atomic<bool> looping{ false };
	std::atomic<bool> stopThread{ false };
	std::atomic<bool> seekRequested{ false };
	std::atomic<bool> decoderEof{ false };
	std::atomic<double> pendingSeekSec{ 0.0 };

	float volume = 1.0f;
	bool muted = false;
	float playbackRate = 1.0f;
	std::function<void()> onComplete;

	mutable std::mutex frameMutex;
	std::condition_variable queueCv;
	std::deque<DecodedVideoFrame> decodedQueue;
	std::vector<uint8> currentRgba;
	bool textureNeedsCreate = false;
	bool textureDirty = false;
	Texture2D texture;

	std::thread decodeThread;

	void stopDecodeThread()
	{
		stopThread.store(true);
		queueCv.notify_all();
		if (decodeThread.joinable())
			decodeThread.join();
		stopThread.store(false);
	}

	void freeFFmpegResources()
	{
		stopDecodeThread();

		if (audioEngine && pcmStreamId != 0)
		{
			audioEngine->destroyPcmStream(pcmStreamId);
			pcmStreamId = 0;
		}
		audioEngine = nullptr;

		if (swsCtx)
		{
			sws_freeContext(swsCtx);
			swsCtx = nullptr;
		}
		if (swrCtx)
		{
			swr_free(&swrCtx);
			swrCtx = nullptr;
		}
		if (videoCodecCtx)
		{
			avcodec_free_context(&videoCodecCtx);
			videoCodecCtx = nullptr;
		}
		if (audioCodecCtx)
		{
			avcodec_free_context(&audioCodecCtx);
			audioCodecCtx = nullptr;
		}
		if (fmtCtx)
		{
			avformat_close_input(&fmtCtx);
			fmtCtx = nullptr;
		}
		if (avioCtx)
		{
			av_freep(&avioCtx->buffer);
			avio_context_free(&avioCtx);
			avioCtx = nullptr;
		}
		backingBytes.clear();

		std::lock_guard<std::mutex> lock(frameMutex);
		decodedQueue.clear();
		currentRgba.clear();
		texture = Texture2D();
		textureNeedsCreate = false;
		textureDirty = false;
		loaded.store(false);
		playing.store(false);
		paused.store(false);
		finished.store(false);
		decoderEof.store(false);
		width = 0;
		height = 0;
		durationSec = 0.0;
		currentTimeSec = 0.0;
	}

	void decodeLoop()
	{
		AVPacket *pkt = av_packet_alloc();
		AVFrame *frame = av_frame_alloc();
		AVFrame *rgbaFrame = av_frame_alloc();
		std::vector<uint8> tmpRgba(static_cast<size_t>(width) * height * 4);
		int dstLinesize[4] = { static_cast<int>(width) * 4, 0, 0, 0 };
		uint8 *dstData[4] = { tmpRgba.data(), nullptr, nullptr, nullptr };
		std::vector<float> audioResampleBuf(16384 * VIDEO_AUDIO_CHANNELS);

		auto pushFrame = [&](double ptsSec) {
			DecodedVideoFrame out;
			out.ptsSec = ptsSec;
			out.rgba = tmpRgba;

			std::unique_lock<std::mutex> lock(frameMutex);
			queueCv.wait(lock, [&]() {
				return stopThread.load() || seekRequested.load() || decodedQueue.size() < MAX_QUEUED_VIDEO_FRAMES;
			});
			if (stopThread.load() || seekRequested.load())
				return;
			decodedQueue.push_back(std::move(out));
			// Ensure very first decoded frame appears immediately even before play()
			if (currentRgba.empty() && !decodedQueue.empty())
			{
				currentRgba = decodedQueue.front().rgba;
				textureDirty = true;
			}
		};

		while (!stopThread.load())
		{
			if (seekRequested.exchange(false))
			{
				const double targetSec = std::max(0.0, pendingSeekSec.load());
				const int64_t ts = (videoTimeBase > 0.0)
				    ? static_cast<int64_t>(targetSec / videoTimeBase)
				    : static_cast<int64_t>(targetSec * AV_TIME_BASE);
				const int streamIdx = (videoTimeBase > 0.0) ? videoStreamIndex : -1;
				av_seek_frame(fmtCtx, streamIdx, ts, AVSEEK_FLAG_BACKWARD);
				if (videoCodecCtx)
					avcodec_flush_buffers(videoCodecCtx);
				if (audioCodecCtx)
					avcodec_flush_buffers(audioCodecCtx);
				if (audioEngine && pcmStreamId != 0)
					audioEngine->clearPcmStream(pcmStreamId);
				{
					std::lock_guard<std::mutex> lock(frameMutex);
					decodedQueue.clear();
				}
				decoderEof.store(false);
			}

			if (decoderEof.load())
			{
				std::unique_lock<std::mutex> lock(frameMutex);
				queueCv.wait_for(lock, std::chrono::milliseconds(15), [&]() {
					return stopThread.load() || seekRequested.load();
				});
				continue;
			}

			const int readRet = av_read_frame(fmtCtx, pkt);
			if (readRet < 0)
			{
				// Flush video decoder
				avcodec_send_packet(videoCodecCtx, nullptr);
				while (!stopThread.load() && !seekRequested.load() && avcodec_receive_frame(videoCodecCtx, frame) == 0)
				{
					sws_scale(swsCtx, frame->data, frame->linesize, 0, static_cast<int>(height), dstData, dstLinesize);
					const int64_t bestTs = (frame->best_effort_timestamp != AV_NOPTS_VALUE) ? frame->best_effort_timestamp : 0;
					pushFrame(static_cast<double>(bestTs) * videoTimeBase);
					av_frame_unref(frame);
				}
				decoderEof.store(true);
				continue;
			}

			if (pkt->stream_index == videoStreamIndex)
			{
				if (avcodec_send_packet(videoCodecCtx, pkt) >= 0)
				{
					while (!stopThread.load() && !seekRequested.load() && avcodec_receive_frame(videoCodecCtx, frame) == 0)
					{
						sws_scale(swsCtx, frame->data, frame->linesize, 0, static_cast<int>(height), dstData, dstLinesize);
						const int64_t bestTs = (frame->best_effort_timestamp != AV_NOPTS_VALUE) ? frame->best_effort_timestamp : 0;
						pushFrame(static_cast<double>(bestTs) * videoTimeBase);
						av_frame_unref(frame);
					}
				}
			}
			else if (audioCodecCtx && swrCtx && pkt->stream_index == audioStreamIndex)
			{
				if (avcodec_send_packet(audioCodecCtx, pkt) >= 0)
				{
					while (!stopThread.load() && !seekRequested.load() && avcodec_receive_frame(audioCodecCtx, frame) == 0)
					{
						const int maxOut = swr_get_out_samples(swrCtx, frame->nb_samples);
						if (maxOut > 0)
						{
							if (audioResampleBuf.size() < static_cast<size_t>(maxOut) * VIDEO_AUDIO_CHANNELS)
								audioResampleBuf.resize(static_cast<size_t>(maxOut) * VIDEO_AUDIO_CHANNELS);
							uint8 *outPlanes[1] = { reinterpret_cast<uint8 *>(audioResampleBuf.data()) };
							const int converted = swr_convert(swrCtx, outPlanes, maxOut, const_cast<const uint8 **>(frame->data), frame->nb_samples);
							if (converted > 0 && audioEngine && pcmStreamId != 0 && playing.load() && !paused.load())
								audioEngine->pushPcmFrames(pcmStreamId, audioResampleBuf.data(), static_cast<uint32>(converted));
						}
						av_frame_unref(frame);
					}
				}
			}
			av_packet_unref(pkt);
		}

		av_frame_free(&rgbaFrame);
		av_frame_free(&frame);
		av_packet_free(&pkt);
	}
};

///////////////////////////////////////////////////////////
// VideoPlayer CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

VideoPlayer::VideoPlayer()
    : impl_(std::make_unique<Impl>())
{
}

VideoPlayer::~VideoPlayer()
{
	close();
}

///////////////////////////////////////////////////////////
// VideoPlayer PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool VideoPlayer::openFromVFS(const VFS &vfs, const std::string &virtualPath, AudioEngine *audio)
{
	std::vector<uint8> bytes;
	if (!vfs.readBytes(virtualPath, bytes) || bytes.empty())
	{
		close();
		impl_->lastError = "Missing or unreadable video asset: " + virtualPath;
		VERYA_LOG_WARN("Video", impl_->lastError);
		return false;
	}
	return openFromMemory(bytes, virtualPath, audio);
}

bool VideoPlayer::openFromMemory(const std::vector<uint8> &encodedBytes, const std::string &debugName, AudioEngine *audio)
{
	close();
	if (encodedBytes.empty())
	{
		impl_->lastError = "Empty video payload: " + debugName;
		VERYA_LOG_WARN("Video", impl_->lastError);
		return false;
	}

	impl_->backingBytes = encodedBytes;
	impl_->sourcePath = debugName;
	impl_->lastError.clear();
	impl_->audioEngine = audio;
	impl_->avioState = { impl_->backingBytes.data(), impl_->backingBytes.size(), 0 };

	constexpr int AVIO_BUF_SIZE = 32768;
	uint8 *avioBuf = static_cast<uint8 *>(av_malloc(AVIO_BUF_SIZE));
	if (!avioBuf)
	{
		impl_->lastError = "Out of memory allocating AVIO buffer";
		impl_->freeFFmpegResources();
		return false;
	}

	impl_->avioCtx = avio_alloc_context(avioBuf, AVIO_BUF_SIZE, 0, &impl_->avioState, &readMemoryAvio, nullptr, &seekMemoryAvio);
	if (!impl_->avioCtx)
	{
		av_free(avioBuf);
		impl_->lastError = "Failed to allocate AVIOContext";
		impl_->freeFFmpegResources();
		return false;
	}

	impl_->fmtCtx = avformat_alloc_context();
	if (!impl_->fmtCtx)
	{
		impl_->lastError = "Failed to allocate AVFormatContext";
		impl_->freeFFmpegResources();
		return false;
	}
	impl_->fmtCtx->pb = impl_->avioCtx;

	if (avformat_open_input(&impl_->fmtCtx, nullptr, nullptr, nullptr) < 0)
	{
		impl_->lastError = "Failed to parse video container: " + debugName;
		VERYA_LOG_WARN("Video", impl_->lastError);
		impl_->freeFFmpegResources();
		return false;
	}

	if (avformat_find_stream_info(impl_->fmtCtx, nullptr) < 0)
	{
		impl_->lastError = "Failed to read stream metadata: " + debugName;
		VERYA_LOG_WARN("Video", impl_->lastError);
		impl_->freeFFmpegResources();
		return false;
	}

	impl_->videoStreamIndex = av_find_best_stream(impl_->fmtCtx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
	if (impl_->videoStreamIndex < 0)
	{
		impl_->lastError = "No video stream found in: " + debugName;
		VERYA_LOG_WARN("Video", impl_->lastError);
		impl_->freeFFmpegResources();
		return false;
	}

	AVStream *vStream = impl_->fmtCtx->streams[impl_->videoStreamIndex];
	const AVCodec *vCodec = avcodec_find_decoder(vStream->codecpar->codec_id);
	if (!vCodec)
	{
		impl_->lastError = "Unsupported video codec in: " + debugName;
		VERYA_LOG_WARN("Video", impl_->lastError);
		impl_->freeFFmpegResources();
		return false;
	}

	impl_->videoCodecCtx = avcodec_alloc_context3(vCodec);
	if (!impl_->videoCodecCtx || avcodec_parameters_to_context(impl_->videoCodecCtx, vStream->codecpar) < 0 ||
	    avcodec_open2(impl_->videoCodecCtx, vCodec, nullptr) < 0)
	{
		impl_->lastError = "Failed to open video decoder for: " + debugName;
		VERYA_LOG_WARN("Video", impl_->lastError);
		impl_->freeFFmpegResources();
		return false;
	}

	if (impl_->videoCodecCtx->width <= 0 || impl_->videoCodecCtx->height <= 0)
	{
		impl_->lastError = "Invalid video dimensions in: " + debugName;
		VERYA_LOG_WARN("Video", impl_->lastError);
		impl_->freeFFmpegResources();
		return false;
	}

	impl_->width = static_cast<uint32>(impl_->videoCodecCtx->width);
	impl_->height = static_cast<uint32>(impl_->videoCodecCtx->height);
	impl_->videoTimeBase = av_q2d(vStream->time_base);
	if (impl_->fmtCtx->duration > 0)
		impl_->durationSec = static_cast<double>(impl_->fmtCtx->duration) / AV_TIME_BASE;
	else if (vStream->duration > 0 && impl_->videoTimeBase > 0.0)
		impl_->durationSec = static_cast<double>(vStream->duration) * impl_->videoTimeBase;
	else if (vStream->nb_frames > 0 && vStream->avg_frame_rate.num > 0 && vStream->avg_frame_rate.den > 0)
		impl_->durationSec = static_cast<double>(vStream->nb_frames) / av_q2d(vStream->avg_frame_rate);

	impl_->swsCtx = sws_getContext(
	    static_cast<int>(impl_->width),
	    static_cast<int>(impl_->height),
	    impl_->videoCodecCtx->pix_fmt,
	    static_cast<int>(impl_->width),
	    static_cast<int>(impl_->height),
	    AV_PIX_FMT_RGBA,
	    SWS_BILINEAR,
	    nullptr, nullptr, nullptr);
	if (!impl_->swsCtx)
	{
		impl_->lastError = "Failed to initialize pixel converter (RGBA) for: " + debugName;
		VERYA_LOG_WARN("Video", impl_->lastError);
		impl_->freeFFmpegResources();
		return false;
	}

	// Optional audio stream
	impl_->audioStreamIndex = av_find_best_stream(impl_->fmtCtx, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
	if (impl_->audioStreamIndex >= 0 && impl_->audioEngine && impl_->audioEngine->isInitialized())
	{
		AVStream *aStream = impl_->fmtCtx->streams[impl_->audioStreamIndex];
		const AVCodec *aCodec = avcodec_find_decoder(aStream->codecpar->codec_id);
		if (aCodec)
		{
			impl_->audioCodecCtx = avcodec_alloc_context3(aCodec);
			if (impl_->audioCodecCtx && avcodec_parameters_to_context(impl_->audioCodecCtx, aStream->codecpar) >= 0 &&
			    avcodec_open2(impl_->audioCodecCtx, aCodec, nullptr) >= 0)
			{
				AVChannelLayout outLayout{};
				av_channel_layout_default(&outLayout, VIDEO_AUDIO_CHANNELS);
				AVChannelLayout inLayout = impl_->audioCodecCtx->ch_layout;
				if (inLayout.nb_channels <= 0)
					av_channel_layout_default(&inLayout, 2);

				if (swr_alloc_set_opts2(
				        &impl_->swrCtx,
				        &outLayout,
				        AV_SAMPLE_FMT_FLT,
				        static_cast<int>(VIDEO_AUDIO_SAMPLE_RATE),
				        &inLayout,
				        impl_->audioCodecCtx->sample_fmt,
				        impl_->audioCodecCtx->sample_rate > 0 ? impl_->audioCodecCtx->sample_rate : static_cast<int>(VIDEO_AUDIO_SAMPLE_RATE),
				        0, nullptr) >= 0 &&
				    swr_init(impl_->swrCtx) >= 0)
				{
					impl_->pcmStreamId = impl_->audioEngine->createPcmStream(VIDEO_AUDIO_SAMPLE_RATE, VIDEO_AUDIO_CHANNELS, AudioBus::MUSIC);
					impl_->audioEngine->setPcmStreamVolume(impl_->pcmStreamId, impl_->muted ? 0.0f : impl_->volume);
					impl_->audioEngine->setPcmStreamPaused(impl_->pcmStreamId, true);
				}
				else
				{
					if (impl_->swrCtx)
						swr_free(&impl_->swrCtx);
					avcodec_free_context(&impl_->audioCodecCtx);
				}
			}
			else
			{
				avcodec_free_context(&impl_->audioCodecCtx);
			}
		}
	}

	{
		std::lock_guard<std::mutex> lock(impl_->frameMutex);
		impl_->currentRgba.assign(static_cast<size_t>(impl_->width) * impl_->height * 4, 0);
		for (size_t px = 3; px < impl_->currentRgba.size(); px += 4)
			impl_->currentRgba[px] = 255;
		impl_->textureNeedsCreate = true;
		impl_->textureDirty = true;
	}

	impl_->loaded.store(true);
	impl_->playing.store(false);
	impl_->paused.store(false);
	impl_->finished.store(false);
	impl_->currentTimeSec = 0.0;
	impl_->decodeThread = std::thread([this]() { impl_->decodeLoop(); });

	VERYA_LOG_INFO("Video", "Opened video '", debugName, "' (", impl_->width, "x", impl_->height, ", ", impl_->durationSec, "s)");
	return true;
}

void VideoPlayer::close()
{
	if (impl_)
	{
		impl_->freeFFmpegResources();
		impl_->sourcePath.clear();
	}
}

void VideoPlayer::play()
{
	if (!impl_->loaded.load())
		return;
	if (impl_->finished.load())
	{
		seek(0.0);
		impl_->finished.store(false);
	}
	impl_->playing.store(true);
	impl_->paused.store(false);
	if (impl_->audioEngine && impl_->pcmStreamId != 0)
		impl_->audioEngine->setPcmStreamPaused(impl_->pcmStreamId, impl_->muted);
}

void VideoPlayer::pause()
{
	if (!impl_->loaded.load())
		return;
	impl_->playing.store(false);
	impl_->paused.store(true);
	if (impl_->audioEngine && impl_->pcmStreamId != 0)
		impl_->audioEngine->setPcmStreamPaused(impl_->pcmStreamId, true);
}

void VideoPlayer::stop()
{
	if (!impl_->loaded.load())
		return;
	impl_->playing.store(false);
	impl_->paused.store(false);
	impl_->finished.store(false);
	impl_->currentTimeSec = 0.0;
	impl_->pendingSeekSec.store(0.0);
	impl_->seekRequested.store(true);
	impl_->queueCv.notify_all();
	if (impl_->audioEngine && impl_->pcmStreamId != 0)
	{
		impl_->audioEngine->setPcmStreamPaused(impl_->pcmStreamId, true);
		impl_->audioEngine->clearPcmStream(impl_->pcmStreamId);
	}
}

bool VideoPlayer::seek(double seconds)
{
	if (!impl_->loaded.load())
		return false;
	const double clamped = (impl_->durationSec > 0.0)
	    ? std::clamp(seconds, 0.0, impl_->durationSec)
	    : std::max(0.0, seconds);
	impl_->currentTimeSec = clamped;
	impl_->finished.store(false);
	impl_->pendingSeekSec.store(clamped);
	impl_->seekRequested.store(true);
	impl_->queueCv.notify_all();
	return true;
}

void VideoPlayer::setLoop(bool loop)
{
	impl_->looping.store(loop);
}

void VideoPlayer::setVolume(float volume)
{
	impl_->volume = std::clamp(volume, 0.0f, 2.0f);
	if (impl_->audioEngine && impl_->pcmStreamId != 0)
		impl_->audioEngine->setPcmStreamVolume(impl_->pcmStreamId, impl_->muted ? 0.0f : impl_->volume);
}

void VideoPlayer::setMuted(bool muted)
{
	impl_->muted = muted;
	if (impl_->audioEngine && impl_->pcmStreamId != 0)
		impl_->audioEngine->setPcmStreamVolume(impl_->pcmStreamId, impl_->muted ? 0.0f : impl_->volume);
}

void VideoPlayer::setPlaybackRate(float rate)
{
	impl_->playbackRate = std::clamp(rate, 0.1f, 8.0f);
}

void VideoPlayer::setOnComplete(std::function<void()> cb)
{
	impl_->onComplete = std::move(cb);
}

bool VideoPlayer::isLoaded() const
{
	return impl_->loaded.load();
}
bool VideoPlayer::isPlaying() const
{
	return impl_->playing.load() && !impl_->paused.load();
}
bool VideoPlayer::isPaused() const
{
	return impl_->paused.load();
}
bool VideoPlayer::isFinished() const
{
	return impl_->finished.load();
}
bool VideoPlayer::isLooping() const
{
	return impl_->looping.load();
}
uint32 VideoPlayer::width() const
{
	return impl_->width;
}
uint32 VideoPlayer::height() const
{
	return impl_->height;
}
double VideoPlayer::duration() const
{
	return impl_->durationSec;
}
double VideoPlayer::currentTime() const
{
	return impl_->currentTimeSec;
}
float VideoPlayer::volume() const
{
	return impl_->volume;
}
bool VideoPlayer::isMuted() const
{
	return impl_->muted;
}
float VideoPlayer::playbackRate() const
{
	return impl_->playbackRate;
}
const std::string &VideoPlayer::lastError() const
{
	return impl_->lastError;
}
const std::string &VideoPlayer::sourcePath() const
{
	return impl_->sourcePath;
}

void VideoPlayer::update(float dt)
{
	if (!impl_->loaded.load() || !impl_->playing.load() || impl_->paused.load())
		return;

	impl_->currentTimeSec += static_cast<double>(std::max(0.0f, dt)) * static_cast<double>(impl_->playbackRate);

	bool emptyAndEof = false;
	{
		std::lock_guard<std::mutex> lock(impl_->frameMutex);
		while (!impl_->decodedQueue.empty() && impl_->decodedQueue.front().ptsSec <= impl_->currentTimeSec)
		{
			impl_->currentRgba = std::move(impl_->decodedQueue.front().rgba);
			impl_->decodedQueue.pop_front();
			impl_->textureDirty = true;
		}
		emptyAndEof = (impl_->decodedQueue.empty() && impl_->decoderEof.load());
	}
	impl_->queueCv.notify_all();

	const bool pastDuration = (impl_->durationSec > 0.0 && impl_->currentTimeSec >= impl_->durationSec);
	if (emptyAndEof || pastDuration)
	{
		if (impl_->looping.load())
		{
			seek(0.0);
			impl_->playing.store(true);
		}
		else
		{
			impl_->playing.store(false);
			impl_->finished.store(true);
			if (impl_->durationSec > 0.0)
				impl_->currentTimeSec = impl_->durationSec;
			if (impl_->audioEngine && impl_->pcmStreamId != 0)
				impl_->audioEngine->setPcmStreamPaused(impl_->pcmStreamId, true);
			if (impl_->onComplete)
			{
				auto cb = impl_->onComplete;
				cb();
			}
		}
	}
}

bool VideoPlayer::uploadFrameToTexture(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList)
{
	if (!device || !cmdList || !impl_->loaded.load() || impl_->width == 0 || impl_->height == 0)
		return false;

	std::vector<uint8> uploadBytes;
	bool needCreate = false;
	{
		std::lock_guard<std::mutex> lock(impl_->frameMutex);
		if (!impl_->textureDirty && !impl_->textureNeedsCreate)
			return impl_->texture.isValid();
		if (impl_->currentRgba.empty())
			return false;
		uploadBytes = impl_->currentRgba;
		needCreate = impl_->textureNeedsCreate || !impl_->texture.isValid();
		impl_->textureNeedsCreate = false;
		impl_->textureDirty = false;
	}

	if (needCreate)
		return impl_->texture.createFromRGBA8(device, cmdList, impl_->width, impl_->height, uploadBytes.data(), TextureFilter::LINEAR, "VideoFrameTex");
	return impl_->texture.updateRGBA8(device, cmdList, uploadBytes.data());
}

bool VideoPlayer::copyCurrentFrameRGBA8(std::vector<uint8> &outPixels, uint32 &outW, uint32 &outH) const
{
	std::lock_guard<std::mutex> lock(impl_->frameMutex);
	if (impl_->currentRgba.empty() || impl_->width == 0 || impl_->height == 0)
		return false;
	outPixels = impl_->currentRgba;
	outW = impl_->width;
	outH = impl_->height;
	return true;
}

const Texture2D &VideoPlayer::texture() const
{
	return impl_->texture;
}
Texture2D &VideoPlayer::texture()
{
	return impl_->texture;
}

///////////////////////////////////////////////////////////
// VideoSystem PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

VideoSystem::~VideoSystem()
{
	clear();
}

VideoHandle VideoSystem::playScriptVideo(const VFS &vfs, AudioEngine *audio, const std::string &virtualPath, bool loop, float volume)
{
	auto player = std::make_unique<VideoPlayer>();
	if (!player->openFromVFS(vfs, virtualPath, audio))
		return 0;
	player->setLoop(loop);
	player->setVolume(volume);
	player->play();
	const VideoHandle id = nextId_++;
	scriptVideos_.push_back({ id, std::move(player) });
	return id;
}

VideoPlayer *VideoSystem::findScriptVideo(VideoHandle handle)
{
	for (auto &entry : scriptVideos_)
	{
		if (entry.id == handle)
			return entry.player.get();
	}
	return nullptr;
}

void VideoSystem::stopScriptVideo(VideoHandle handle)
{
	for (auto it = scriptVideos_.begin(); it != scriptVideos_.end(); ++it)
	{
		if (it->id == handle)
		{
			if (it->player)
				it->player->close();
			scriptVideos_.erase(it);
			return;
		}
	}
}

void VideoSystem::clear()
{
	for (auto &s : scriptVideos_)
	{
		if (s.player)
			s.player->close();
	}
	scriptVideos_.clear();
	for (auto &kv : entityPlayers_)
	{
		if (kv.second)
			kv.second->close();
	}
	entityPlayers_.clear();
}

void VideoSystem::update(Scene &scene, VFS &vfs, AssetDatabase &assetDb, AudioEngine *audio, float dt)
{
	for (auto &entry : scriptVideos_)
	{
		if (entry.player)
			entry.player->update(dt);
	}

	const auto &reg = scene.registry();
	for (auto it = entityPlayers_.begin(); it != entityPlayers_.end();)
	{
		const Entity e(static_cast<uint32>(it->first & 0xFFFFFFFFU), static_cast<uint32>(it->first >> 32));
		if (!reg.isAlive(e) || !reg.has<VideoPlayerComponent>(e))
			it = entityPlayers_.erase(it);
		else
			++it;
	}

	reg.each<VideoPlayerComponent>([&](Entity ent, const VideoPlayerComponent &vp) {
		const std::string resolved = assetDb.resolvePath(vp.video);
		auto &playerPtr = entityPlayers_[ent.raw()];
		if (resolved.empty())
		{
			if (playerPtr)
				playerPtr->close();
			return;
		}
		if (!playerPtr)
			playerPtr = std::make_unique<VideoPlayer>();
		if (playerPtr->sourcePath() != resolved)
		{
			if (playerPtr->openFromVFS(vfs, resolved, audio) && vp.playOnStart)
				playerPtr->play();
		}
		if (playerPtr->isLoaded())
		{
			playerPtr->setLoop(vp.loop);
			playerPtr->setVolume(vp.volume);
			playerPtr->setMuted(vp.muted);
			playerPtr->setPlaybackRate(vp.playbackRate);
			playerPtr->update(dt);
		}
	});
}

void VideoSystem::uploadAndSubmit(
    Scene &scene,
    nvrhi::IDevice *device,
    nvrhi::ICommandList *cmdList,
    Renderer2D &renderer,
    const Camera2D &camera,
    bool submitVisuals)
{
	for (auto &kv : entityPlayers_)
	{
		if (kv.second && kv.second->isLoaded())
			kv.second->uploadFrameToTexture(device, cmdList);
	}
	for (auto &s : scriptVideos_)
	{
		if (s.player && s.player->isLoaded())
			s.player->uploadFrameToTexture(device, cmdList);
	}

	if (!submitVisuals)
		return;

	const auto &reg = scene.registry();
	for (const auto &kv : entityPlayers_)
	{
		if (!kv.second || !kv.second->isLoaded() || !kv.second->texture().isValid())
			continue;

		const Entity ent(static_cast<uint32>(kv.first & 0xFFFFFFFFU), static_cast<uint32>(kv.first >> 32));
		if (!reg.isAlive(ent))
			continue;
		const auto *vp = reg.tryGet<VideoPlayerComponent>(ent);
		if (!vp || !vp->visible)
			continue;
		if (const auto *tag = reg.tryGet<TagComponent>(ent))
		{
			if (!tag->active)
				continue;
		}
		const auto *wt = reg.tryGet<WorldTransform2DComponent>(ent);
		if (wt && !wt->activeInHierarchy)
			continue;

		const auto &tex = kv.second->texture();
		Vec2 drawPos(0.0f, 0.0f);
		float rotDeg = 0.0f;
		Vec2 drawSize = vp->size;
		if (vp->fullscreen)
		{
			const Rectf bounds = camera.worldBounds();
			drawPos = Vec2(bounds.x + bounds.w * 0.5f, bounds.y + bounds.h * 0.5f);
			drawSize = Vec2(bounds.w, bounds.h);
		}
		else if (wt)
		{
			drawPos = wt->position;
			rotDeg = wt->rotationDeg;
			drawSize = Vec2(vp->size.x * wt->scale.x, vp->size.y * wt->scale.y);
		}
		else if (const auto *tr = reg.tryGet<Transform2DComponent>(ent))
		{
			drawPos = tr->position;
			rotDeg = tr->rotationDeg;
			drawSize = Vec2(vp->size.x * tr->scale.x, vp->size.y * tr->scale.y);
		}

		SpriteDrawItem item;
		item.albedoTexture = tex.handle();
		item.sampler = tex.sampler();
		item.texturePixelSize = Vec2(static_cast<float>(tex.width()), static_cast<float>(tex.height()));
		item.position = drawPos;
		item.size = drawSize;
		item.rotationDeg = rotDeg;
		item.tint = vp->tint;
		item.sortKey = SortKey::make(vp->layer, vp->depth, 0.0f);
		renderer.submitSprite(item);
	}
}

}
