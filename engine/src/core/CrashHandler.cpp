#include <verya/core/CrashHandler.h>
#include <verya/core/ActionHistory.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#include <chrono>
#include <cstdlib>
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
PVOID gFirstChanceHandler = nullptr;
bool gReportInProgress = false;

/// Hardware faults that are never recoverable by design; C++ exceptions (0xE06D7363) are excluded.
bool isFatalExceptionCode(unsigned long code)
{
	switch (code)
	{
		case EXCEPTION_ACCESS_VIOLATION:
		case EXCEPTION_IN_PAGE_ERROR:
		case EXCEPTION_ILLEGAL_INSTRUCTION:
		case STATUS_PRIVILEGED_INSTRUCTION:
		case EXCEPTION_STACK_OVERFLOW:
		case EXCEPTION_DATATYPE_MISALIGNMENT:
		case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
		case EXCEPTION_GUARD_PAGE:
		case EXCEPTION_INVALID_DISPOSITION:
			return true;
		default:
			return false;
	}
}

void writeSehCrashReport(EXCEPTION_POINTERS *exInfo, const char *suffix)
{
	const unsigned long code = exInfo && exInfo->ExceptionRecord ? exInfo->ExceptionRecord->ExceptionCode : 0;
	const std::string reason = "Windows SEH Exception " + formatExceptionCode(code) + suffix;
	// Unwind from the faulting context so the report shows the real crash site, not the handler itself.
	const std::string stack = CrashHandler::captureStackTraceFromContext(exInfo ? exInfo->ContextRecord : nullptr);
	const std::string path = CrashHandler::writeCrashReportToFile(reason, stack);
	std::fprintf(stderr, "[FATAL][CrashHandler] %s -> %s\n", reason.c_str(), path.c_str());
	std::fflush(stderr);
}

LONG WINAPI unhandledSehFilter(EXCEPTION_POINTERS *exInfo)
{
	if (gReportInProgress)
		return EXCEPTION_CONTINUE_SEARCH;
	gReportInProgress = true;
	writeSehCrashReport(exInfo, "");
	return EXCEPTION_EXECUTE_HANDLER;
}

/// Opt-in fallback (VERYA_CRASH_FIRST_CHANCE=1) for hosts that suppress the unhandled exception
/// filter (sandboxes, supervised CI agents): reports hardware faults at first chance.
LONG WINAPI firstChanceVector(EXCEPTION_POINTERS *exInfo)
{
	if (gReportInProgress || !exInfo || !exInfo->ExceptionRecord || !isFatalExceptionCode(exInfo->ExceptionRecord->ExceptionCode))
		return EXCEPTION_CONTINUE_SEARCH;
	gReportInProgress = true;
	writeSehCrashReport(exInfo, " (first-chance)");
	return EXCEPTION_CONTINUE_SEARCH;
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
	if (const char *env = std::getenv("VERYA_CRASH_FIRST_CHANCE"); env && *env && std::string(env) != "0")
		gFirstChanceHandler = AddVectoredExceptionHandler(1, firstChanceVector);
#endif
	gPrevTerminate = std::set_terminate(onTerminate);
	std::signal(SIGABRT, onSignalAbort);
#ifndef _WIN32
	// On Windows access violations must reach the SEH filter above: only it receives the faulting
	// CONTEXT, which the crash report needs to unwind the real call stack.
	std::signal(SIGSEGV, onSignalAbort);
#endif
	gInstalled = true;
}

void CrashHandler::uninstall()
{
	std::lock_guard<std::mutex> lock(gCrashMutex);
	if (!gInstalled)
		return;

#ifdef _WIN32
	if (gFirstChanceHandler)
	{
		RemoveVectoredExceptionHandler(gFirstChanceHandler);
		gFirstChanceHandler = nullptr;
	}
	SetUnhandledExceptionFilter(gPrevSehFilter);
	gPrevSehFilter = nullptr;
#endif
	std::set_terminate(gPrevTerminate);
	gPrevTerminate = nullptr;
	std::signal(SIGABRT, SIG_DFL);
#ifndef _WIN32
	std::signal(SIGSEGV, SIG_DFL);
#endif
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

#ifdef _WIN32
	#ifdef _M_AMD64
/// POD-only helper guarded by SEH so that a failing DbgHelp call can never turn a crash report
/// into a second crash. Formats "<Module>!<Symbol>+0x<disp> (base+0x<rva>) file:line" lines.
void unwindContextIntoBuffer(CONTEXT *ctx, unsigned int maxFrames, char *out, size_t cap)
{
	HANDLE process = GetCurrentProcess();
	HANDLE thread = GetCurrentThread();
	SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
	SymInitialize(process, nullptr, TRUE);

	STACKFRAME64 frame = {};
	frame.AddrPC.Offset = ctx->Rip;
	frame.AddrPC.Mode = AddrModeFlat;
	frame.AddrFrame.Offset = ctx->Rbp;
	frame.AddrFrame.Mode = AddrModeFlat;
	frame.AddrStack.Offset = ctx->Rsp;
	frame.AddrStack.Mode = AddrModeFlat;

	alignas(SYMBOL_INFO) char symbolBuf[sizeof(SYMBOL_INFO) + 256] = {};
	SYMBOL_INFO *symbol = reinterpret_cast<SYMBOL_INFO *>(symbolBuf);
	symbol->MaxNameLen = 255;
	symbol->SizeOfStruct = sizeof(SYMBOL_INFO);

	IMAGEHLP_MODULE64 moduleInfo = {};
	moduleInfo.SizeOfStruct = sizeof(IMAGEHLP_MODULE64);
	IMAGEHLP_LINE64 lineInfo = {};
	lineInfo.SizeOfStruct = sizeof(IMAGEHLP_LINE64);

	size_t len = 0;
	DWORD64 lastAddr = 0;
	__try
	{
		for (unsigned int i = 0; i < maxFrames && (cap - len) > 1024; ++i)
		{
			if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, ctx, nullptr,
			                 SymFunctionTableAccess64, SymGetModuleBase64, nullptr))
				break;
			const DWORD64 addr = frame.AddrPC.Offset;
			if (!addr || addr == lastAddr)
				continue;
			lastAddr = addr;

			char module[33] = "?";
			moduleInfo.SizeOfStruct = sizeof(IMAGEHLP_MODULE64);
			if (SymGetModuleInfo64(process, addr, &moduleInfo))
			{
				strncpy(module, moduleInfo.ModuleName, 32);
				module[32] = '\0';
			}

			DWORD64 displacement = 0;
			char symbolText[320];
			symbol->MaxNameLen = 255;
			if (SymFromAddr(process, addr, &displacement, symbol))
				snprintf(symbolText, sizeof(symbolText), "%s+0x%llx", symbol->Name,
				         static_cast<unsigned long long>(displacement));
			else
				snprintf(symbolText, sizeof(symbolText), "0x%llx", static_cast<unsigned long long>(addr));

			char lineText[512] = "";
			DWORD lineDisplacement = 0;
			if (SymGetLineFromAddr64(process, addr, &lineDisplacement, &lineInfo))
				snprintf(lineText, sizeof(lineText), " %s:%lu", lineInfo.FileName, lineInfo.LineNumber);

			const int written = snprintf(out + len, cap - len, "  [%u] %s!%s (base+0x%llx)%s\n", i, module, symbolText,
			                             static_cast<unsigned long long>(addr - SymGetModuleBase64(process, addr)), lineText);
			if (written <= 0)
				break;
			if (static_cast<size_t>(written) >= cap - len)
			{
				len = cap - 1;
				break;
			}
			len += static_cast<size_t>(written);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		snprintf(out + len, cap - len, "  <stack walk aborted with exception 0x%08lX>\n", GetExceptionCode());
	}
	out[cap - 1] = '\0';
}
	#endif // _M_AMD64
#endif // _WIN32

std::string CrashHandler::captureStackTraceFromContext(void *contextRecord, unsigned int maxFrames)
{
#ifdef _WIN32
	if (!contextRecord)
		return captureStackTrace(1, maxFrames);
	constexpr unsigned int MAX_CAP = 64;
	if (maxFrames > MAX_CAP)
		maxFrames = MAX_CAP;
	#ifdef _M_AMD64
	// The faulting instruction itself first, so the report identifies the crash site even if
	// unwinding fails afterwards.
	char buffer[16 * 1024] = {};
	CONTEXT ctx = *static_cast<CONTEXT *>(contextRecord); // StackWalk64 mutates the context
	unwindContextIntoBuffer(&ctx, maxFrames, buffer, sizeof(buffer));
	return std::string(buffer);
	#else
	return captureStackTrace(1, maxFrames); // non-x64: fall back to the filter's own stack
	#endif
#else
	(void)contextRecord;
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
