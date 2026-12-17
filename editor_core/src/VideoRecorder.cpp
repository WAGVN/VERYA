#include <verya/editor/VideoRecorder.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#include <stb_image_write.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace verya {

namespace {

void writeU16LE(std::ofstream &out, uint16 v)
{
	const uint8 b[2] = {
		static_cast<uint8>(v & 0xFFu),
		static_cast<uint8>((v >> 8) & 0xFFu)
	};
	out.write(reinterpret_cast<const char *>(b), 2);
}

void writeU32LE(std::ofstream &out, uint32 v)
{
	const uint8 b[4] = {
		static_cast<uint8>(v & 0xFFu),
		static_cast<uint8>((v >> 8) & 0xFFu),
		static_cast<uint8>((v >> 16) & 0xFFu),
		static_cast<uint8>((v >> 24) & 0xFFu)
	};
	out.write(reinterpret_cast<const char *>(b), 4);
}

void writeFourCC(std::ofstream &out, const char cc[4])
{
	out.write(cc, 4);
}

void byteCollectCallback(void *ctx, void *data, int size)
{
	if (!ctx || !data || size <= 0)
		return;
	auto *buf = static_cast<std::vector<uint8> *>(ctx);
	const uint8 *src = static_cast<const uint8 *>(data);
	buf->insert(buf->end(), src, src + size);
}

} // namespace

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

VideoRecorder::~VideoRecorder()
{
	if (recording_)
		stop();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool VideoRecorder::start(const std::string &outputPathOrDir, uint32 width, uint32 height, uint32 fps, RecordingFormat format)
{
	if (recording_)
		stop();

	if (outputPathOrDir.empty() || width == 0 || height == 0)
		return false;

	format_ = format;
	outputPath_ = outputPathOrDir;
	width_ = width;
	height_ = height;
	fps_ = std::max(1u, fps);
	frameCount_ = 0;
	maxFrameBytes_ = 0;
	aviIndex_.clear();

	std::error_code ec;
	const std::filesystem::path target = Paths::fromUtf8(outputPathOrDir);
	if (format_ == RecordingFormat::PNG_SEQUENCE)
	{
		if (!std::filesystem::create_directories(target, ec) && !std::filesystem::exists(target, ec))
			return false;
		recording_ = true;
		return true;
	}

	if (target.has_parent_path())
		std::filesystem::create_directories(target.parent_path(), ec);

	aviFile_.open(target, std::ios::out | std::ios::binary | std::ios::trunc);
	if (!aviFile_.is_open())
		return false;

	// RIFF AVI header skeleton (backpatched cleanly on stop())
	writeFourCC(aviFile_, "RIFF");
	riffSizePos_ = static_cast<uint64>(aviFile_.tellp());
	writeU32LE(aviFile_, 0);
	writeFourCC(aviFile_, "AVI ");

	// LIST hdrl
	writeFourCC(aviFile_, "LIST");
	const uint64 hdrlSizePos = static_cast<uint64>(aviFile_.tellp());
	writeU32LE(aviFile_, 0);
	const uint64 hdrlStart = static_cast<uint64>(aviFile_.tellp());
	writeFourCC(aviFile_, "hdrl");

	// avih chunk (56 bytes)
	writeFourCC(aviFile_, "avih");
	writeU32LE(aviFile_, 56);
	writeU32LE(aviFile_, 1000000u / fps_); // dwMicroSecPerFrame
	writeU32LE(aviFile_, width_ * height_ * 3 * fps_); // dwMaxBytesPerSec
	writeU32LE(aviFile_, 0); // dwPaddingGranularity
	writeU32LE(aviFile_, 0x10u); // dwFlags = AVIF_HASINDEX
	avihFramesPos_ = static_cast<uint64>(aviFile_.tellp());
	writeU32LE(aviFile_, 0); // dwTotalFrames
	writeU32LE(aviFile_, 0); // dwInitialFrames
	writeU32LE(aviFile_, 1); // dwStreams
	avihBufSizePos_ = static_cast<uint64>(aviFile_.tellp());
	writeU32LE(aviFile_, width_ * height_ * 3); // dwSuggestedBufferSize
	writeU32LE(aviFile_, width_);
	writeU32LE(aviFile_, height_);
	for (int i = 0; i < 4; ++i)
		writeU32LE(aviFile_, 0);

	// LIST strl
	writeFourCC(aviFile_, "LIST");
	const uint64 strlSizePos = static_cast<uint64>(aviFile_.tellp());
	writeU32LE(aviFile_, 0);
	const uint64 strlStart = static_cast<uint64>(aviFile_.tellp());
	writeFourCC(aviFile_, "strl");

	// strh (56 bytes)
	writeFourCC(aviFile_, "strh");
	writeU32LE(aviFile_, 56);
	writeFourCC(aviFile_, "vids");
	writeFourCC(aviFile_, "MJPG");
	writeU32LE(aviFile_, 0); // dwFlags
	writeU16LE(aviFile_, 0); // wPriority
	writeU16LE(aviFile_, 0); // wLanguage
	writeU32LE(aviFile_, 0); // dwInitialFrames
	writeU32LE(aviFile_, 1); // dwScale
	writeU32LE(aviFile_, fps_); // dwRate
	writeU32LE(aviFile_, 0); // dwStart
	strhLengthPos_ = static_cast<uint64>(aviFile_.tellp());
	writeU32LE(aviFile_, 0); // dwLength
	writeU32LE(aviFile_, width_ * height_ * 3); // dwSuggestedBufferSize
	writeU32LE(aviFile_, 10000); // dwQuality
	writeU32LE(aviFile_, 0); // dwSampleSize
	writeU16LE(aviFile_, 0); // rcFrame.left
	writeU16LE(aviFile_, 0); // rcFrame.top
	writeU16LE(aviFile_, static_cast<uint16>(width_));
	writeU16LE(aviFile_, static_cast<uint16>(height_));

	// strf (40 bytes BITMAPINFOHEADER)
	writeFourCC(aviFile_, "strf");
	writeU32LE(aviFile_, 40);
	writeU32LE(aviFile_, 40);
	writeU32LE(aviFile_, width_);
	writeU32LE(aviFile_, height_);
	writeU16LE(aviFile_, 1); // biPlanes
	writeU16LE(aviFile_, 24); // biBitCount
	writeFourCC(aviFile_, "MJPG");
	writeU32LE(aviFile_, width_ * height_ * 3); // biSizeImage
	writeU32LE(aviFile_, 0);
	writeU32LE(aviFile_, 0);
	writeU32LE(aviFile_, 0);
	writeU32LE(aviFile_, 0);

	// Backpatch strl & hdrl sizes
	const uint64 hdrEnd = static_cast<uint64>(aviFile_.tellp());
	aviFile_.seekp(static_cast<std::streamoff>(strlSizePos));
	writeU32LE(aviFile_, static_cast<uint32>(hdrEnd - strlStart));
	aviFile_.seekp(static_cast<std::streamoff>(hdrlSizePos));
	writeU32LE(aviFile_, static_cast<uint32>(hdrEnd - hdrlStart));
	aviFile_.seekp(static_cast<std::streamoff>(hdrEnd));

	// LIST movi
	writeFourCC(aviFile_, "LIST");
	moviSizePos_ = static_cast<uint64>(aviFile_.tellp());
	writeU32LE(aviFile_, 0);
	moviStartPos_ = static_cast<uint64>(aviFile_.tellp());
	writeFourCC(aviFile_, "movi");

	recording_ = aviFile_.good();
	return recording_;
}

bool VideoRecorder::pushFrameRGBA8(const uint8 *rgbaPixels, uint32 width, uint32 height)
{
	if (!recording_ || !rgbaPixels || width == 0 || height == 0)
		return false;

	if (format_ == RecordingFormat::PNG_SEQUENCE)
	{
		std::vector<uint8> pngBytes;
		pngBytes.reserve(static_cast<size_t>(width) * height);
		if (stbi_write_png_to_func(byteCollectCallback, &pngBytes, static_cast<int>(width), static_cast<int>(height), 4, rgbaPixels, static_cast<int>(width * 4)) == 0 || pngBytes.empty())
			return false;

		char nameBuf[64] = {};
		std::snprintf(nameBuf, sizeof(nameBuf), "frame_%05u.png", frameCount_);
		const std::filesystem::path frameFile = Paths::fromUtf8(outputPath_) / nameBuf;
		std::ofstream out(frameFile, std::ios::out | std::ios::binary | std::ios::trunc);
		if (out.is_open())
			out.write(reinterpret_cast<const char *>(pngBytes.data()), static_cast<std::streamsize>(pngBytes.size()));
		if (!out.good())
			return false;
		++frameCount_;
		return true;
	}

	// MJPEG AVI chunk: encode JPEG into memory buffer (ignore resolution mismatch by encoding frame dims if matching)
	std::vector<uint8> jpegBytes;
	jpegBytes.reserve(static_cast<size_t>(width) * height / 2);
	if (stbi_write_jpg_to_func(byteCollectCallback, &jpegBytes, static_cast<int>(width), static_cast<int>(height), 4, rgbaPixels, 88) == 0 || jpegBytes.empty())
		return false;

	const uint32 sz = static_cast<uint32>(jpegBytes.size());
	const uint32 offsetFromMovi = static_cast<uint32>(static_cast<uint64>(aviFile_.tellp()) - moviStartPos_);

	writeFourCC(aviFile_, "00dc");
	writeU32LE(aviFile_, sz);
	aviFile_.write(reinterpret_cast<const char *>(jpegBytes.data()), static_cast<std::streamsize>(sz));
	if (sz & 1u)
	{
		const char zero = 0;
		aviFile_.write(&zero, 1);
	}

	aviIndex_.push_back({ offsetFromMovi, sz });
	maxFrameBytes_ = std::max(maxFrameBytes_, sz);
	++frameCount_;
	return aviFile_.good();
}

bool VideoRecorder::stop()
{
	if (!recording_)
		return false;

	recording_ = false;
	if (format_ == RecordingFormat::PNG_SEQUENCE)
	{
		VERYA_LOG_INFO("VideoRecorder", "Saved PNG sequence (", frameCount_, " frames): ", outputPath_);
		return true;
	}

	if (!aviFile_.is_open())
		return false;

	const uint64 moviEnd = static_cast<uint64>(aviFile_.tellp());
	aviFile_.seekp(static_cast<std::streamoff>(moviSizePos_));
	writeU32LE(aviFile_, static_cast<uint32>(moviEnd - moviStartPos_));
	aviFile_.seekp(static_cast<std::streamoff>(moviEnd));

	// idx1 chunk
	writeFourCC(aviFile_, "idx1");
	writeU32LE(aviFile_, static_cast<uint32>(aviIndex_.size() * 16));
	for (const AviIndexEntry &e : aviIndex_)
	{
		writeFourCC(aviFile_, "00dc");
		writeU32LE(aviFile_, 0x10u); // AVIIF_KEYFRAME
		writeU32LE(aviFile_, e.offsetFromMovi);
		writeU32LE(aviFile_, e.size);
	}

	const uint64 fileEnd = static_cast<uint64>(aviFile_.tellp());
	aviFile_.seekp(static_cast<std::streamoff>(riffSizePos_));
	writeU32LE(aviFile_, static_cast<uint32>(fileEnd - 8));
	aviFile_.seekp(static_cast<std::streamoff>(avihFramesPos_));
	writeU32LE(aviFile_, frameCount_);
	aviFile_.seekp(static_cast<std::streamoff>(avihBufSizePos_));
	writeU32LE(aviFile_, std::max(1024u, maxFrameBytes_));
	aviFile_.seekp(static_cast<std::streamoff>(strhLengthPos_));
	writeU32LE(aviFile_, frameCount_);

	aviFile_.close();
	VERYA_LOG_INFO("VideoRecorder", "Saved MJPEG AVI (", frameCount_, " frames): ", outputPath_);
	return true;
}

}
