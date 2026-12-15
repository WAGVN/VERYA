#include <verya/core/Log.h>
#include <verya/core/Time.h>
#include <verya/platform/Paths.h>
#include <cstdio>
#include <filesystem>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Log::Log()
{
	recent_.reserve(maxRecentEntries_);
}

Log::~Log()
{
	if (logFile_)
	{
		std::fclose(logFile_);
		logFile_ = nullptr;
	}
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

Log &Log::instance()
{
	static Log sInstance;
	return sInstance;
}

void Log::setGlobalLevel(LogLevel level)
{
	std::lock_guard<std::mutex> lock(mutex_);
	globalLevel_ = level;
}

LogLevel Log::globalLevel() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return globalLevel_;
}

void Log::setModuleLevel(const std::string &module, LogLevel level)
{
	std::lock_guard<std::mutex> lock(mutex_);
	moduleLevels_[module] = level;
}

void Log::clearModuleLevel(const std::string &module)
{
	std::lock_guard<std::mutex> lock(mutex_);
	moduleLevels_.erase(module);
}

LogLevel Log::effectiveLevel(const std::string &module) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	auto it = moduleLevels_.find(module);
	if (it != moduleLevels_.end())
		return it->second;
	return globalLevel_;
}

void Log::setConsoleOutput(bool enabled)
{
	std::lock_guard<std::mutex> lock(mutex_);
	consoleEnabled_ = enabled;
}

bool Log::setLogFile(const std::string &filePath)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (logFile_)
	{
		std::fclose(logFile_);
		logFile_ = nullptr;
	}

	if (filePath.empty())
		return true;

	std::error_code ec;
	const std::filesystem::path nativePath = Paths::fromUtf8(filePath);
	const std::filesystem::path parent = nativePath.parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, ec);

#ifdef _WIN32
	logFile_ = _wfopen(nativePath.c_str(), L"w");
#else
	logFile_ = std::fopen(filePath.c_str(), "w");
#endif
	return logFile_ != nullptr;
}

uint32 Log::addSink(LogSinkCallback callback)
{
	std::lock_guard<std::mutex> lock(mutex_);
	const uint32 id = nextSinkId_++;
	sinks_.emplace_back(id, std::move(callback));
	return id;
}

void Log::removeSink(uint32 sinkId)
{
	std::lock_guard<std::mutex> lock(mutex_);
	for (auto it = sinks_.begin(); it != sinks_.end(); ++it)
	{
		if (it->first == sinkId)
		{
			sinks_.erase(it);
			return;
		}
	}
}

void Log::write(LogLevel level, const std::string &module, const std::string &message, const char *file, int line)
{
	std::vector<LogSinkCallback> sinksCopy;
	LogEntry entry;

	{
		std::lock_guard<std::mutex> lock(mutex_);
		LogLevel minLevel = globalLevel_;
		auto it = moduleLevels_.find(module);
		if (it != moduleLevels_.end())
			minLevel = it->second;

		if (static_cast<uint8>(level) < static_cast<uint8>(minLevel) || minLevel == LogLevel::OFF)
			return;

		entry.level = level;
		entry.module = module;
		entry.message = message;
		entry.file = file ? file : "";
		entry.line = line;
		entry.timestampMs = Time::nowMs();

		if (maxRecentEntries_ > 0)
		{
			if (recent_.size() < maxRecentEntries_)
				recent_.resize(maxRecentEntries_);
			const size_t writeIdx = (recentHead_ + recentCount_) % maxRecentEntries_;
			recent_[writeIdx] = entry;
			if (recentCount_ < maxRecentEntries_)
				++recentCount_;
			else
				recentHead_ = (recentHead_ + 1) % maxRecentEntries_;
		}

		if (consoleEnabled_)
		{
			FILE *stream = (level >= LogLevel::ERR) ? stderr : stdout;
			std::fprintf(stream, "[%s][%s] %s\n", levelToString(level), module.c_str(), message.c_str());
			if (level >= LogLevel::ERR)
				std::fflush(stream);
		}

		if (logFile_)
		{
			std::fprintf(logFile_, "[%llu][%s][%s] %s\n", static_cast<unsigned long long>(entry.timestampMs), levelToString(level), module.c_str(), message.c_str());
			std::fflush(logFile_);
		}

		sinksCopy.reserve(sinks_.size());
		for (const auto &s : sinks_)
			sinksCopy.push_back(s.second);
	}

	for (const auto &cb : sinksCopy)
	{
		if (cb)
			cb(entry);
	}
}

std::vector<LogEntry> Log::recentEntries() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	std::vector<LogEntry> out;
	out.reserve(recentCount_);
	if (!recent_.empty() && maxRecentEntries_ > 0)
	{
		for (size_t i = 0; i < recentCount_; ++i)
			out.push_back(recent_[(recentHead_ + i) % recent_.size()]);
	}
	return out;
}

void Log::reset()
{
	std::lock_guard<std::mutex> lock(mutex_);
	globalLevel_ = LogLevel::INFO;
	moduleLevels_.clear();
	recent_.clear();
	recentHead_ = 0;
	recentCount_ = 0;
}

const char *Log::levelToString(LogLevel level)
{
	switch (level)
	{
		case LogLevel::TRACE: return "TRACE";
		case LogLevel::DEBUG: return "DEBUG";
		case LogLevel::INFO: return "INFO";
		case LogLevel::WARN: return "WARN";
		case LogLevel::ERR: return "ERROR";
		case LogLevel::FATAL: return "FATAL";
		case LogLevel::OFF: return "OFF";
	}
	return "UNKNOWN";
}

}
