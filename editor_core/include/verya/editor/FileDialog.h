#ifndef CLASS_VERYA_FILE_DIALOG
#define CLASS_VERYA_FILE_DIALOG

#include <verya/core/Types.h>
#include <functional>
#include <string>
#include <vector>

namespace verya {

struct FileFilter
{
	std::string label;
	std::string pattern; // e.g. "*.png;*.jpg;*.jpeg;*.bmp;*.tga"
};

struct FileDialogResult
{
	bool accepted = false;
	std::string path;
};

enum class FileDialogKind : uint8
{
	OPEN_FILE = 0,
	SAVE_FILE,
	SELECT_FOLDER
};

using FileDialogOverrideFn = std::function<FileDialogResult(
    FileDialogKind kind,
    const std::string &title,
    const std::vector<FileFilter> &filters,
    const std::string &defaultName,
    const std::string &initialDir)>;

/// Native OS open/save file and folder selection dialogs (no external libraries)
class FileDialog
{
  public:
	/// Shows a single-file selection dialog
	static FileDialogResult openFile(
	    const std::string &title,
	    const std::vector<FileFilter> &filters = {},
	    const std::string &initialDir = "",
	    void *ownerNativeWindow = nullptr);

	/// Shows a single-file save dialog
	static FileDialogResult saveFile(
	    const std::string &title,
	    const std::vector<FileFilter> &filters = {},
	    const std::string &defaultName = "",
	    const std::string &initialDir = "",
	    void *ownerNativeWindow = nullptr);

	/// Shows a folder selection dialog
	static FileDialogResult selectFolder(
	    const std::string &title,
	    const std::string &initialDir = "",
	    void *ownerNativeWindow = nullptr);

	/// Standard filter list for asset importing (images/audio/video/tilemaps/scripts/fonts/all)
	static std::vector<FileFilter> assetImportFilters(bool chinese = false);

	/// Standard filter list for Verya scenes (.vscene)
	static std::vector<FileFilter> sceneFilters(bool chinese = false);

	/// Opens OS file explorer highlighting path (no-op returning true in headless mode)
	static bool revealInExplorer(const std::string &path);

	/// Opens path with the OS default associated application (no-op returning true in headless mode)
	static bool openWithDefaultApp(const std::string &path);

	/// Enables/disables headless bypass (returns cancelled cleanly when true without blocking)
	static void setHeadlessMode(bool enabled);
	static bool isHeadlessMode();

	/// Installs/clears a test override callback used instead of OS modal UI
	static void setTestOverride(FileDialogOverrideFn fn);

	/// Non-blocking verification that native COM STA file dialog instantiation succeeds (even if caller thread is MTA)
	static bool verifyNativeComReady();
};

}

#endif
