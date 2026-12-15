#ifndef CLASS_VERYA_PATHS
#define CLASS_VERYA_PATHS

#include <verya/core/Types.h>
#include <filesystem>
#include <string>
#include <vector>

namespace verya {

/// Cross-platform / Win32-Unicode portable path helpers (never relies on argv[0] or CWD)
class Paths
{
  public:
	/// Returns absolute path to the running executable (via GetModuleFileNameW on Windows)
	static std::filesystem::path executablePath();

	/// Returns absolute directory containing the running executable
	static std::filesystem::path executableDir();

	/// Returns a writable per-user data directory for the game/app (%LOCALAPPDATA%/Verya/<appName>)
	static std::filesystem::path userDataDir(const std::string &appName = "Verya");

	/// Returns a writable logs directory inside userDataDir (falls back to executableDir/logs)
	static std::filesystem::path logsDir(const std::string &appName = "Verya");

	/// Converts process command-line arguments into UTF-8 (via GetCommandLineW/CommandLineToArgvW on Windows)
	static std::vector<std::string> commandLineArgsUtf8(int argc, char **argv);

	/// Converts a UTF-8 string into a native filesystem::path supporting Unicode and long paths
	static std::filesystem::path fromUtf8(const std::string &utf8);

	/// Converts a native filesystem::path into a UTF-8 string
	static std::string toUtf8(const std::filesystem::path &path);

	/// Keeps at most maxFiles newest .log files inside dir
	static void pruneOldLogs(const std::filesystem::path &dir, size_t maxFiles = 10);
};

}

#endif
