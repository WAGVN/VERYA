#ifndef CLASS_VERYA_CRASH_HANDLER
#define CLASS_VERYA_CRASH_HANDLER

#include <string>

namespace verya {

/// Installs Windows SEH/terminate/signal crash handlers and produces stack + action dumps
class CrashHandler
{
  public:
	/// Installs process-wide crash hooks and sets output directory for crash logs
	static void install(const std::string &crashLogDir = ".");

	/// Restores default handlers (useful in controlled tests)
	static void uninstall();

	/// Captures the current thread's call stack using DbgHelp
	static std::string captureStackTrace(unsigned int skipFrames = 0, unsigned int maxFrames = 48);

	/// Generates a complete crash report (reason + stack trace + recent ActionHistory)
	static std::string buildCrashReport(const std::string &reason, const std::string &stackTraceOverride = "");

	/// Writes a crash report to disk and returns the generated file path
	static std::string writeCrashReportToFile(const std::string &reason, const std::string &stackTraceOverride = "");

	/// Returns whether handlers are currently installed
	static bool isInstalled();
};

}

#endif
