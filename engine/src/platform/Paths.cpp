#include <verya/platform/Paths.h>
#include <verya/core/Log.h>
#include <algorithm>
#include <cctype>
#include <vector>

#ifdef _WIN32
	#include <windows.h>
	#include <shellapi.h>
#endif

namespace verya {

namespace {

std::string sanitizeAppName(const std::string &appName)
{
	std::string clean;
	for (unsigned char c : appName)
	{
		if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
			clean.push_back('_');
		else if (c >= 32)
			clean.push_back(static_cast<char>(c));
	}
	while (!clean.empty() && (clean.back() == ' ' || clean.back() == '.'))
		clean.pop_back();
	return clean.empty() ? std::string("Verya") : clean;
}

#ifdef _WIN32
std::string wideToUtf8(const wchar_t *wide, int len)
{
	if (!wide || len == 0)
		return "";
	const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, len, nullptr, 0, nullptr, nullptr);
	if (bytes <= 0)
		return "";
	std::string out(static_cast<size_t>(bytes), '\0');
	WideCharToMultiByte(CP_UTF8, 0, wide, len, out.data(), bytes, nullptr, nullptr);
	if (!out.empty() && out.back() == '\0')
		out.pop_back();
	return out;
}

std::wstring utf8ToWide(const std::string &utf8)
{
	if (utf8.empty())
		return L"";
	const int chars = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
	if (chars <= 0)
		return L"";
	std::wstring out(static_cast<size_t>(chars), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), chars);
	return out;
}
#endif

} // namespace

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

std::filesystem::path Paths::executablePath()
{
#ifdef _WIN32
	std::vector<wchar_t> buf(1024, L'\0');
	for (;;)
	{
		const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
		if (len == 0)
			break;
		if (len < buf.size() - 1)
			return std::filesystem::path(std::wstring(buf.data(), len));
		if (buf.size() >= 32768)
			return std::filesystem::path(std::wstring(buf.data(), len));
		buf.resize(buf.size() * 2, L'\0');
	}
#endif
	std::error_code ec;
	return std::filesystem::current_path(ec) / "verya_runtime";
}

std::filesystem::path Paths::executableDir()
{
	return executablePath().parent_path();
}

std::filesystem::path Paths::userDataDir(const std::string &appName)
{
	const std::string cleanName = sanitizeAppName(appName);
	std::error_code ec;

#ifdef _WIN32
	wchar_t envBuf[32768] = {};
	const DWORD envLen = GetEnvironmentVariableW(L"LOCALAPPDATA", envBuf, static_cast<DWORD>(std::size(envBuf)));
	if (envLen > 0 && envLen < std::size(envBuf))
	{
		const std::filesystem::path base = std::filesystem::path(std::wstring(envBuf, envLen)) / L"Verya" / fromUtf8(cleanName);
		std::filesystem::create_directories(base, ec);
		if (!ec && std::filesystem::exists(base, ec))
			return base;
	}
#endif

	const std::filesystem::path exeFallback = executableDir() / "userdata" / fromUtf8(cleanName);
	std::filesystem::create_directories(exeFallback, ec);
	if (!ec && std::filesystem::exists(exeFallback, ec))
		return exeFallback;

	VERYA_LOG_WARN("Paths", "Unable to create userDataDir; falling back to current working directory");
	return std::filesystem::current_path(ec);
}

std::filesystem::path Paths::logsDir(const std::string &appName)
{
	const std::filesystem::path dir = userDataDir(appName) / "logs";
	std::error_code ec;
	std::filesystem::create_directories(dir, ec);
	if (!ec && std::filesystem::exists(dir, ec))
		return dir;

	const std::filesystem::path fallback = executableDir() / "logs";
	std::filesystem::create_directories(fallback, ec);
	return fallback;
}

std::vector<std::string> Paths::commandLineArgsUtf8(int argc, char **argv)
{
	std::vector<std::string> out;
#ifdef _WIN32
	int wArgc = 0;
	LPWSTR *wArgv = CommandLineToArgvW(GetCommandLineW(), &wArgc);
	if (wArgv && wArgc > 0)
	{
		out.reserve(static_cast<size_t>(wArgc));
		for (int i = 0; i < wArgc; ++i)
			out.push_back(wideToUtf8(wArgv[i], -1));
		LocalFree(wArgv);
		return out;
	}
	if (wArgv)
		LocalFree(wArgv);
#endif
	out.reserve(argc > 0 ? static_cast<size_t>(argc) : 0);
	for (int i = 0; i < argc; ++i)
		out.emplace_back(argv[i] ? argv[i] : "");
	return out;
}

std::filesystem::path Paths::fromUtf8(const std::string &utf8)
{
#ifdef _WIN32
	if (utf8.empty())
		return {};
	return std::filesystem::path(utf8ToWide(utf8));
#else
	return std::filesystem::path(utf8);
#endif
}

std::string Paths::toUtf8(const std::filesystem::path &path)
{
#ifdef _WIN32
	const std::wstring &w = path.native();
	return wideToUtf8(w.data(), static_cast<int>(w.size()));
#else
	return path.string();
#endif
}

void Paths::pruneOldLogs(const std::filesystem::path &dir, size_t maxFiles)
{
	if (maxFiles == 0)
		return;
	std::error_code ec;
	if (!std::filesystem::exists(dir, ec))
		return;

	struct LogEntryInfo
	{
		std::filesystem::path path;
		std::filesystem::file_time_type mtime;
	};
	std::vector<LogEntryInfo> files;
	for (const auto &e : std::filesystem::directory_iterator(dir, ec))
	{
		if (!e.is_regular_file(ec))
			continue;
		if (e.path().extension() != ".log")
			continue;
		const auto mt = e.last_write_time(ec);
		if (!ec)
			files.push_back({ e.path(), mt });
	}
	if (files.size() <= maxFiles)
		return;

	std::sort(files.begin(), files.end(), [](const LogEntryInfo &a, const LogEntryInfo &b) {
		return a.mtime > b.mtime;
	});
	for (size_t i = maxFiles; i < files.size(); ++i)
		std::filesystem::remove(files[i].path, ec);
}

}
