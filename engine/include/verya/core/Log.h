#ifndef CLASS_VERYA_LOG
#define CLASS_VERYA_LOG

#include "Types.h"
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

/// Severity level for tiered logging
enum class LogLevel : uint8
{
	TRACE = 0,
	DEBUG,
	INFO,
	WARN,
	ERR,
	FATAL,
	OFF
};

/// Structured log entry delivered to sinks and stored in the recent buffer
struct LogEntry
{
	LogLevel level = LogLevel::INFO;
	std::string module;
	std::string message;
	std::string file;
	int line = 0;
	uint64 timestampMs = 0;
};

using LogSinkCallback = std::function<void(const LogEntry &)>;

/// Thread-safe tiered logger supporting per-module level filters and custom sinks
class Log
{
  public:
	static Log &instance();

	/// Sets the global minimum log level
	void setGlobalLevel(LogLevel level);
	/// Returns the global minimum log level
	LogLevel globalLevel() const;

	/// Sets a minimum log level override for a specific module name
	void setModuleLevel(const std::string &module, LogLevel level);
	/// Clears a module-specific level override
	void clearModuleLevel(const std::string &module);
	/// Returns the effective minimum log level for a module
	LogLevel effectiveLevel(const std::string &module) const;

	/// Enables or disables console stdout/stderr output
	void setConsoleOutput(bool enabled);

	/// Opens or switches a log file sink
	bool setLogFile(const std::string &filePath);

	/// Registers a custom sink callback and returns its handle ID
	uint32 addSink(LogSinkCallback callback);
	/// Unregisters a previously registered sink callback
	void removeSink(uint32 sinkId);

	/// Emits a log record if it passes module and global filters
	void write(LogLevel level, const std::string &module, const std::string &message, const char *file = "", int line = 0);

	/// Returns a snapshot of recent log entries (up to maxRecentEntries_)
	std::vector<LogEntry> recentEntries() const;
	/// Clears stored recent log entries and module overrides (primarily for tests)
	void reset();

	static const char *levelToString(LogLevel level);

  private:
	Log();
	~Log();

	Log(const Log &) = delete;
	Log &operator=(const Log &) = delete;

	mutable std::mutex mutex_;
	LogLevel globalLevel_ = LogLevel::INFO;
	std::unordered_map<std::string, LogLevel> moduleLevels_;
	std::vector<std::pair<uint32, LogSinkCallback>> sinks_;
	std::vector<LogEntry> recent_;
	size_t recentHead_ = 0;
	size_t recentCount_ = 0;
	uint32 nextSinkId_ = 1;
	size_t maxRecentEntries_ = 512;
	bool consoleEnabled_ = true;
	FILE *logFile_ = nullptr;
};

namespace detail {

template <typename... Args>
inline std::string formatArgs(Args &&...args)
{
	std::ostringstream oss;
	(oss << ... << std::forward<Args>(args));
	return oss.str();
}

}

}

#define VERYA_LOG_TRACE(mod, ...) ::verya::Log::instance().write(::verya::LogLevel::TRACE, (mod), ::verya::detail::formatArgs(__VA_ARGS__), __FILE__, __LINE__)
#define VERYA_LOG_DEBUG(mod, ...) ::verya::Log::instance().write(::verya::LogLevel::DEBUG, (mod), ::verya::detail::formatArgs(__VA_ARGS__), __FILE__, __LINE__)
#define VERYA_LOG_INFO(mod, ...) ::verya::Log::instance().write(::verya::LogLevel::INFO, (mod), ::verya::detail::formatArgs(__VA_ARGS__), __FILE__, __LINE__)
#define VERYA_LOG_WARN(mod, ...) ::verya::Log::instance().write(::verya::LogLevel::WARN, (mod), ::verya::detail::formatArgs(__VA_ARGS__), __FILE__, __LINE__)
#define VERYA_LOG_ERROR(mod, ...) ::verya::Log::instance().write(::verya::LogLevel::ERR, (mod), ::verya::detail::formatArgs(__VA_ARGS__), __FILE__, __LINE__)
#define VERYA_LOG_FATAL(mod, ...) ::verya::Log::instance().write(::verya::LogLevel::FATAL, (mod), ::verya::detail::formatArgs(__VA_ARGS__), __FILE__, __LINE__)

#endif
