#include <verya/editor/EditorSettings.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#include <verya/platform/Window.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <fstream>

namespace verya {

namespace {

std::string normalizeComparePath(const std::string &p)
{
	if (p.empty())
		return {};
	std::error_code ec;
	std::filesystem::path fsPath = Paths::fromUtf8(p).lexically_normal();
	if (fsPath.is_relative())
		fsPath = std::filesystem::absolute(fsPath, ec).lexically_normal();
	std::string utf8 = Paths::toUtf8(fsPath);
	std::replace(utf8.begin(), utf8.end(), '\\', '/');
	while (utf8.size() > 1 && utf8.back() == '/')
		utf8.pop_back();
#ifdef _WIN32
	std::transform(utf8.begin(), utf8.end(), utf8.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
#endif
	return utf8;
}

std::string cleanDisplayPath(const std::string &p)
{
	if (p.empty())
		return {};
	std::error_code ec;
	std::filesystem::path fsPath = Paths::fromUtf8(p).lexically_normal();
	if (fsPath.is_relative())
		fsPath = std::filesystem::absolute(fsPath, ec).lexically_normal();
	std::string out = Paths::toUtf8(fsPath);
	while (out.size() > 3 && (out.back() == '\\' || out.back() == '/'))
		out.pop_back();
	return out;
}

std::string formatLocalTimestamp(uint64 unixSec)
{
	if (unixSec == 0)
		return "";
	const std::time_t t = static_cast<std::time_t>(unixSec);
	std::tm localTm{};
#ifdef _WIN32
	if (localtime_s(&localTm, &t) != 0)
		return "";
#else
	if (!localtime_r(&t, &localTm))
		return "";
#endif
	char buf[32] = {};
	std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d",
	              localTm.tm_year + 1900, localTm.tm_mon + 1, localTm.tm_mday,
	              localTm.tm_hour, localTm.tm_min);
	return std::string(buf);
}

std::string defaultProjectsRoot()
{
	return Paths::toUtf8(Paths::userDataDir("Verya") / "Projects");
}

} // namespace

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

EditorSettings::EditorSettings()
{
	resetPreferences();
	storagePath_ = defaultFilePath();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

std::filesystem::path EditorSettings::defaultFilePath()
{
	return Paths::userDataDir("VeryaEditor") / "editor_settings.json";
}

bool EditorSettings::isProjectValid(const std::string &projectDir)
{
	if (projectDir.empty())
		return false;
	std::error_code ec;
	const std::filesystem::path root = Paths::fromUtf8(projectDir);
	return std::filesystem::is_directory(root, ec) && std::filesystem::is_regular_file(root / "project.vproj", ec);
}

std::string EditorSettings::themeToString(EditorTheme theme)
{
	switch (theme)
	{
		case EditorTheme::DARK_SLATE: return "dark_slate";
		case EditorTheme::LIGHT_STUDIO: return "light_studio";
		case EditorTheme::MIDNIGHT_BLUE: return "midnight_blue";
	}
	return "dark_slate";
}

EditorTheme EditorSettings::themeFromString(const std::string &str)
{
	if (str == "light_studio" || str == "light")
		return EditorTheme::LIGHT_STUDIO;
	if (str == "midnight_blue" || str == "midnight")
		return EditorTheme::MIDNIGHT_BLUE;
	return EditorTheme::DARK_SLATE;
}

bool EditorSettings::load(const std::filesystem::path &filePath)
{
	const std::filesystem::path target = filePath.empty() ? defaultFilePath() : filePath;
	storagePath_ = target;

	std::error_code ec;
	if (!std::filesystem::exists(target, ec))
	{
		resetPreferences();
		data_.recentProjects.clear();
		return false;
	}

	std::ifstream in(target, std::ios::in | std::ios::binary);
	if (!in.is_open())
	{
		resetPreferences();
		data_.recentProjects.clear();
		return false;
	}

	try
	{
		nlohmann::json doc;
		in >> doc;

		EditorSettingsData loaded;
		loaded.language = doc.value("language", std::string("en"));
		if (loaded.language != "zh-CN" && loaded.language != "en")
			loaded.language = "en";
		loaded.followSystemDpi = doc.value("followSystemDpi", true);
		loaded.uiScale = std::clamp(doc.value("uiScale", 1.0f), 0.75f, 2.5f);
		loaded.showViewportGrid = doc.value("showViewportGrid", true);
		loaded.theme = themeFromString(doc.value("theme", std::string("dark_slate")));
		loaded.windowMode = Window::modeToString(Window::modeFromString(doc.value("windowMode", std::string("windowed"))));
		loaded.layoutSchemaVersion = doc.value("layoutSchemaVersion", uint32(1));
		loaded.defaultProjectDir = doc.value("defaultProjectDir", defaultProjectsRoot());
		if (loaded.defaultProjectDir.empty())
			loaded.defaultProjectDir = defaultProjectsRoot();
		loaded.defaultExportDir = doc.value("defaultExportDir", std::string("dist"));
		if (loaded.defaultExportDir.empty())
			loaded.defaultExportDir = "dist";

		if (doc.contains("recentProjects") && doc["recentProjects"].is_array())
		{
			for (const auto &rj : doc["recentProjects"])
			{
				if (!rj.is_object())
					continue;
				RecentProjectEntry entry;
				entry.name = rj.value("name", std::string("VeryaProject"));
				entry.path = cleanDisplayPath(rj.value("path", std::string("")));
				entry.lastOpenedUnixSec = rj.value("lastOpenedUnixSec", uint64(0));
				entry.lastOpenedDisplay = rj.value("lastOpenedDisplay", formatLocalTimestamp(entry.lastOpenedUnixSec));
				if (!entry.path.empty())
					loaded.recentProjects.push_back(std::move(entry));
				if (loaded.recentProjects.size() >= MAX_RECENT_PROJECTS)
					break;
			}
		}

		if (doc.contains("moduleVisibility") && doc["moduleVisibility"].is_object())
		{
			for (auto it = doc["moduleVisibility"].begin(); it != doc["moduleVisibility"].end(); ++it)
			{
				if (it.value().is_boolean())
					loaded.moduleVisibility[it.key()] = it.value().get<bool>();
			}
		}

		if (doc.contains("shortcuts") && doc["shortcuts"].is_object())
		{
			for (auto it = doc["shortcuts"].begin(); it != doc["shortcuts"].end(); ++it)
			{
				if (it.value().is_string())
					loaded.customShortcuts[it.key()] = it.value().get<std::string>();
			}
		}

		if (doc.contains("fsExpandedDirs") && doc["fsExpandedDirs"].is_array())
		{
			for (const auto &d : doc["fsExpandedDirs"])
			{
				if (d.is_string())
					loaded.fsExpandedDirs.push_back(d.get<std::string>());
			}
		}
		loaded.fsGridView = doc.value("fsGridView", false);
		loaded.fsLeftPaneWidth = std::clamp(doc.value("fsLeftPaneWidth", 210.0f), 110.0f, 520.0f);

		data_ = std::move(loaded);
		return true;
	}
	catch (const std::exception &e)
	{
		VERYA_LOG_WARN("Settings", "Corrupt editor settings JSON (falling back to defaults): ", e.what());
		resetPreferences();
		data_.recentProjects.clear();
		return false;
	}
}

bool EditorSettings::save(const std::filesystem::path &filePath) const
{
	const std::filesystem::path target = filePath.empty() ? (storagePath_.empty() ? defaultFilePath() : storagePath_) : filePath;
	std::error_code ec;
	if (target.has_parent_path())
		std::filesystem::create_directories(target.parent_path(), ec);

	nlohmann::json doc;
	doc["formatVersion"] = FORMAT_VERSION;
	doc["language"] = data_.language;
	doc["followSystemDpi"] = data_.followSystemDpi;
	doc["uiScale"] = std::clamp(data_.uiScale, 0.75f, 2.5f);
	doc["showViewportGrid"] = data_.showViewportGrid;
	doc["theme"] = themeToString(data_.theme);
	doc["windowMode"] = Window::modeToString(Window::modeFromString(data_.windowMode));
	doc["layoutSchemaVersion"] = data_.layoutSchemaVersion;
	doc["defaultProjectDir"] = data_.defaultProjectDir;
	doc["defaultExportDir"] = data_.defaultExportDir;

	nlohmann::json recArr = nlohmann::json::array();
	for (const RecentProjectEntry &e : data_.recentProjects)
	{
		recArr.push_back({
		    { "name",              e.name              },
		    { "path",              e.path              },
		    { "lastOpenedUnixSec", e.lastOpenedUnixSec },
		    { "lastOpenedDisplay", e.lastOpenedDisplay }
        });
	}
	doc["recentProjects"] = recArr;

	nlohmann::json modObj = nlohmann::json::object();
	for (const auto &kv : data_.moduleVisibility)
		modObj[kv.first] = kv.second;
	doc["moduleVisibility"] = modObj;

	nlohmann::json scObj = nlohmann::json::object();
	for (const auto &kv : data_.customShortcuts)
		scObj[kv.first] = kv.second;
	doc["shortcuts"] = scObj;

	doc["fsExpandedDirs"] = data_.fsExpandedDirs;
	doc["fsGridView"] = data_.fsGridView;
	doc["fsLeftPaneWidth"] = data_.fsLeftPaneWidth;

	const std::string dump = doc.dump(2) + "\n";
	std::ofstream out(target, std::ios::out | std::ios::binary | std::ios::trunc);
	if (!out.is_open())
		return false;
	out.write(dump.data(), static_cast<std::streamsize>(dump.size()));
	return out.good();
}

void EditorSettings::resetPreferences()
{
	data_.language = "en";
	data_.followSystemDpi = true;
	data_.uiScale = 1.0f;
	data_.showViewportGrid = true;
	data_.theme = EditorTheme::DARK_SLATE;
	data_.windowMode = "windowed";
	data_.layoutSchemaVersion = CURRENT_LAYOUT_SCHEMA_VERSION;
	data_.defaultProjectDir = defaultProjectsRoot();
	data_.defaultExportDir = "dist";
	data_.moduleVisibility.clear();
	data_.customShortcuts.clear();
	data_.fsExpandedDirs.clear();
	data_.fsGridView = false;
	data_.fsLeftPaneWidth = 210.0f;
}

void EditorSettings::recordRecentProject(const std::string &name, const std::string &projectDir)
{
	const std::string norm = normalizeComparePath(projectDir);
	if (norm.empty())
		return;

	data_.recentProjects.erase(
	    std::remove_if(data_.recentProjects.begin(), data_.recentProjects.end(), [&](const RecentProjectEntry &e) {
		    return normalizeComparePath(e.path) == norm;
	    }),
	    data_.recentProjects.end());

	const auto now = std::chrono::system_clock::now();
	const uint64 unixSec = static_cast<uint64>(std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count());

	RecentProjectEntry entry;
	entry.name = name.empty() ? Paths::toUtf8(Paths::fromUtf8(projectDir).filename()) : name;
	entry.path = cleanDisplayPath(projectDir);
	entry.lastOpenedUnixSec = unixSec;
	entry.lastOpenedDisplay = formatLocalTimestamp(unixSec);

	data_.recentProjects.insert(data_.recentProjects.begin(), std::move(entry));
	if (data_.recentProjects.size() > MAX_RECENT_PROJECTS)
		data_.recentProjects.resize(MAX_RECENT_PROJECTS);
}

bool EditorSettings::removeRecentProject(const std::string &projectDir)
{
	const std::string norm = normalizeComparePath(projectDir);
	const size_t prev = data_.recentProjects.size();
	data_.recentProjects.erase(
	    std::remove_if(data_.recentProjects.begin(), data_.recentProjects.end(), [&](const RecentProjectEntry &e) {
		    return normalizeComparePath(e.path) == norm;
	    }),
	    data_.recentProjects.end());
	return data_.recentProjects.size() != prev;
}

size_t EditorSettings::pruneInvalidRecentProjects()
{
	const size_t prev = data_.recentProjects.size();
	data_.recentProjects.erase(
	    std::remove_if(data_.recentProjects.begin(), data_.recentProjects.end(), [](const RecentProjectEntry &e) {
		    return !isProjectValid(e.path);
	    }),
	    data_.recentProjects.end());
	return prev - data_.recentProjects.size();
}

void EditorSettings::clearRecentProjects()
{
	data_.recentProjects.clear();
}

}
