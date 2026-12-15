#include <verya/core/CrashHandler.h>
#include <verya/core/ActionHistory.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>

#ifdef _WIN32
	#include <windows.h>
	#include <dbghelp.h>
#endif

namespace verya {

namespace {

std::mutex gCrashMutex;
std::string gCrashLogDir = ".";
bool gInstalled = false;
std::terminate_handler gPrevTerminate = nullptr;
#ifdef _WIN32
LPTOP_LEVEL_EXCEPTION_FILTER gPrevSehFilter = nullptr;
#endif

std::string formatExceptionCode(unsigned long code)
{
	std::ostringstream oss;
	oss << "0x" << std::hex << std::uppercase << code;
	return oss.str();
}

#ifdef _WIN32
LONG WINAPI unhandledSehFilter(EXCEPTION_POINTERS *exInfo)
{
	const unsigned long code = exInfo && exInfo->ExceptionRecord ? exInfo->ExceptionRecord->ExceptionCode : 0;
	const std::string reason = "Windows SEH Exception " + formatExceptionCode(code);
	const std::string path = CrashHandler::writeCrashReportToFile(reason);
	std::fprintf(stderr, "[FATAL][CrashHandler] %s -> %s\n", reason.c_str(), path.c_str());
	std::fflush(stderr);
	return EXCEPTION_EXECUTE_HANDLER;
}
#endif

void onSignalAbort(int sig)
{
	const std::string reason = "Fatal signal " + std::to_string(sig);
	const std::string path = CrashHandler::writeCrashReportToFile(reason);
	std::fprintf(stderr, "[FATAL][CrashHandler] %s -> %s\n", reason.c_str(), path.c_str());
	std::fflush(stderr);
	std::signal(sig, SIG_DFL);
	std::raise(sig);
}

void onTerminate()
{
	std::string reason = "std::terminate called";
	if (const std::exception_ptr ex = std::current_exception())
	{
		try
		{
			std::rethrow_exception(ex);
		}
		catch (const std::exception &e)
		{
			reason += std::string(": ") + e.what();
		}
		catch (...)
		{
			reason += ": unknown exception";
		}
	}
	const std::string path = CrashHandler::writeCrashReportToFile(reason);
	std::fprintf(stderr, "[FATAL][CrashHandler] %s -> %s\n", reason.c_str(), path.c_str());
	std::fflush(stderr);
	std::abort();
}

}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void CrashHandler::install(const std::string &crashLogDir)
{
	std::lock_guard<std::mutex> lock(gCrashMutex);
	gCrashLogDir = crashLogDir.empty() ? "." : crashLogDir;
	if (gInstalled)
		return;

#ifdef _WIN32
	gPrevSehFilter = SetUnhandledExceptionFilter(unhandledSehFilter);
#endif
	gPrevTerminate = std::set_terminate(onTerminate);
	std::signal(SIGABRT, onSignalAbort);
	std::signal(SIGSEGV, onSignalAbort);
	gInstalled = true;
}

void CrashHandler::uninstall()
{
	std::lock_guard<std::mutex> lock(gCrashMutex);
	if (!gInstalled)
		return;

#ifdef _WIN32
	SetUnhandledExceptionFilter(gPrevSehFilter);
	gPrevSehFilter = nullptr;
#endif
	std::set_terminate(gPrevTerminate);
	gPrevTerminate = nullptr;
	std::signal(SIGABRT, SIG_DFL);
	std::signal(SIGSEGV, SIG_DFL);
	gInstalled = false;
}

std::string CrashHandler::captureStackTrace(unsigned int skipFrames, unsigned int maxFrames)
{
#ifdef _WIN32
	std::ostringstream oss;
	HANDLE process = GetCurrentProcess();
	SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
	SymInitialize(process, nullptr, TRUE);

	constexpr unsigned int MAX_CAP = 64;
	if (maxFrames > MAX_CAP)
		maxFrames = MAX_CAP;

	void *stack[MAX_CAP] = {};
	const USHORT frames = CaptureStackBackTrace(static_cast<DWORD>(skipFrames + 1), static_cast<DWORD>(maxFrames), stack, nullptr);

	alignas(SYMBOL_INFO) char symbolBuf[sizeof(SYMBOL_INFO) + 256] = {};
	SYMBOL_INFO *symbol = reinterpret_cast<SYMBOL_INFO *>(symbolBuf);
	symbol->MaxNameLen = 255;
	symbol->SizeOfStruct = sizeof(SYMBOL_INFO);

	IMAGEHLP_LINE64 lineInfo = {};
	lineInfo.SizeOfStruct = sizeof(IMAGEHLP_LINE64);

	for (USHORT i = 0; i < frames; ++i)
	{
		const DWORD64 addr = reinterpret_cast<DWORD64>(stack[i]);
		DWORD64 displacement64 = 0;
		DWORD displacement32 = 0;

		oss << "  [" << i << "] ";
		if (SymFromAddr(process, addr, &displacement64, symbol))
			oss << symbol->Name;
		else
			oss << "0x" << std::hex << addr << std::dec;

		if (SymGetLineFromAddr64(process, addr, &displacement32, &lineInfo))
			oss << " (" << lineInfo.FileName << ":" << lineInfo.LineNumber << ")";

		oss << "\n";
	}

	return oss.str();
#else
	(void)skipFrames;
	(void)maxFrames;
	return "  <stack capture unavailable on non-Windows>\n";
#endif
}

std::string CrashHandler::buildCrashReport(const std::string &reason, const std::string &stackTraceOverride)
{
	std::ostringstream oss;
	oss << "=== VERYA ENGINE CRASH REPORT ===\n";
	oss << "Reason: " << reason << "\n\n";
	oss << "Call Stack:\n";
	oss << (stackTraceOverride.empty() ? captureStackTrace(1, 48) : stackTraceOverride) << "\n";
	oss << ActionHistory::instance().formatReport() << "\n";

	const std::vector<LogEntry> logs = Log::instance().recentEntries();
	oss << "Recent Logs (" << logs.size() << "):\n";
	const size_t start = logs.size() > 32 ? logs.size() - 32 : 0;
	for (size_t i = start; i < logs.size(); ++i)
	{
		oss << "  [" << Log::levelToString(logs[i].level) << "][" << logs[i].module << "] " << logs[i].message << "\n";
	}
	return oss.str();
}

std::string CrashHandler::writeCrashReportToFile(const std::string &reason, const std::string &stackTraceOverride)
{
	std::string dirCopy;
	{
		std::lock_guard<std::mutex> lock(gCrashMutex);
		dirCopy = gCrashLogDir;
	}

	std::error_code ec;
	const std::filesystem::path nativeDir = Paths::fromUtf8(dirCopy);
	std::filesystem::create_directories(nativeDir, ec);

	const auto now = std::chrono::system_clock::now();
	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
	const std::filesystem::path filePath = nativeDir / ("verya_crash_" + std::to_string(ms) + ".log");

	const std::string report = buildCrashReport(reason, stackTraceOverride);
	std::ofstream out(filePath, std::ios::out | std::ios::binary);
	if (out.is_open())
	{
		out.write(report.data(), static_cast<std::streamsize>(report.size()));
		out.flush();
	}
	return Paths::toUtf8(filePath);
}

bool CrashHandler::isInstalled()
{
	std::lock_guard<std::mutex> lock(gCrashMutex);
	return gInstalled;
}

}
