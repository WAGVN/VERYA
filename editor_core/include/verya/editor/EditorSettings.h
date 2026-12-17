#ifndef CLASS_VERYA_EDITOR_SETTINGS
#define CLASS_VERYA_EDITOR_SETTINGS

#include <verya/core/Types.h>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

enum class EditorTheme : uint8
{
	DARK_SLATE = 0,
	LIGHT_STUDIO = 1,
	MIDNIGHT_BLUE = 2
};

struct RecentProjectEntry
{
	std::string name;
	std::string path;
	uint64 lastOpenedUnixSec = 0;
	std::string lastOpenedDisplay;
};

struct EditorSettingsData
{
	std::string language = "en";
	bool followSystemDpi = true;
	float uiScale = 1.0f;
	bool showViewportGrid = true;
	EditorTheme theme = EditorTheme::DARK_SLATE;
	std::string windowMode = "windowed";
	uint32 layoutSchemaVersion = 3;
	std::string defaultProjectDir;
	std::string defaultExportDir = "dist";
	std::vector<RecentProjectEntry> recentProjects;
	std::unordered_map<std::string, bool> moduleVisibility;
	std::unordered_map<std::string, std::string> customShortcuts;
	std::vector<std::string> fsExpandedDirs;
	bool fsGridView = false;
	float fsLeftPaneWidth = 210.0f;
};

/// Persistent editor preferences and recent project registry stored in per-user data dir
class EditorSettings
{
  public:
	static constexpr uint32 FORMAT_VERSION = 1;
	static constexpr uint32 CURRENT_LAYOUT_SCHEMA_VERSION = 3;
	static constexpr size_t MAX_RECENT_PROJECTS = 15;

	EditorSettings();

	static std::filesystem::path defaultFilePath();
	static bool isProjectValid(const std::string &projectDir);
	static std::string themeToString(EditorTheme theme);
	static EditorTheme themeFromString(const std::string &str);

	/// Loads settings from filePath (or defaultFilePath if empty); falls back cleanly to defaults on error
	bool load(const std::filesystem::path &filePath = {});
	/// Saves settings cleanly to filePath (or storagePath_ / defaultFilePath if empty)
	bool save(const std::filesystem::path &filePath = {}) const;

	/// Resets preferences (language, scaling, theme, grid, default paths) while keeping recent project history
	void resetPreferences();

	/// Inserts or moves a project to the front of recentProjects_ with timestamp
	void recordRecentProject(const std::string &name, const std::string &projectDir);
	/// Removes a project matching projectDir (case-insensitive normalized path on Windows)
	bool removeRecentProject(const std::string &projectDir);
	/// Removes all recent project entries whose directory or project.vproj no longer exists
	size_t pruneInvalidRecentProjects();
	/// Clears all recent project entries
	void clearRecentProjects();

	EditorSettingsData &data() { return data_; }
	const EditorSettingsData &data() const { return data_; }
	const std::filesystem::path &storagePath() const { return storagePath_; }

  private:
	EditorSettingsData data_;
	std::filesystem::path storagePath_;
};

}

#endif
