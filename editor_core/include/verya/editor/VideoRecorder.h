#ifndef CLASS_VERYA_VIDEO_RECORDER
#define CLASS_VERYA_VIDEO_RECORDER

#include <verya/core/Types.h>
#include <fstream>
#include <string>
#include <vector>

namespace verya {

enum class RecordingFormat : uint8
{
	MJPEG_AVI = 0,
	PNG_SEQUENCE
};

/// Zero-dependency pure-2D frame capture recorder (MJPEG AVI container or PNG image sequence)
class VideoRecorder
{
  public:
	VideoRecorder() = default;
	~VideoRecorder();

	VideoRecorder(const VideoRecorder &) = delete;
	VideoRecorder &operator=(const VideoRecorder &) = delete;

	bool start(const std::string &outputPathOrDir, uint32 width, uint32 height, uint32 fps = 30, RecordingFormat format = RecordingFormat::MJPEG_AVI);
	bool pushFrameRGBA8(const uint8 *rgbaPixels, uint32 width, uint32 height);
	bool stop();

	bool isRecording() const { return recording_; }
	uint32 frameCount() const { return frameCount_; }
	uint32 width() const { return width_; }
	uint32 height() const { return height_; }
	uint32 fps() const { return fps_; }
	RecordingFormat format() const { return format_; }
	const std::string &outputPath() const { return outputPath_; }

  private:
	struct AviIndexEntry
	{
		uint32 offsetFromMovi = 0;
		uint32 size = 0;
	};

	bool recording_ = false;
	RecordingFormat format_ = RecordingFormat::MJPEG_AVI;
	std::string outputPath_;
	uint32 width_ = 0;
	uint32 height_ = 0;
	uint32 fps_ = 30;
	uint32 frameCount_ = 0;
	uint32 maxFrameBytes_ = 0;

	std::ofstream aviFile_;
	uint64 riffSizePos_ = 0;
	uint64 avihFramesPos_ = 0;
	uint64 avihBufSizePos_ = 0;
	uint64 strhLengthPos_ = 0;
	uint64 moviStartPos_ = 0;
	uint64 moviSizePos_ = 0;
	std::vector<AviIndexEntry> aviIndex_;
};

}

#endif
