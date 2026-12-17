#include <verya/editor/FileDialog.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#include <filesystem>
#include <thread>

#ifdef _WIN32
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
	#include <shellapi.h>
	#include <shobjidl.h>
#endif

namespace verya {

namespace {

bool gHeadlessDialogs = false;
FileDialogOverrideFn gDialogOverride;

#ifdef _WIN32

struct ComInitGuard
{
	HRESULT hr = E_FAIL;
	bool shouldUninit = false;

	ComInitGuard()
	{
		hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		shouldUninit = (hr == S_OK || hr == S_FALSE);
	}

	~ComInitGuard()
	{
		if (shouldUninit)
			CoUninitialize();
	}

	bool ok() const
	{
		return SUCCEEDED(hr);
	}

	bool changedMode() const
	{
		return hr == RPC_E_CHANGED_MODE;
	}
};

template <typename T>
class ScopedComPtr
{
  public:
	ScopedComPtr() = default;
	~ScopedComPtr() { reset(); }

	ScopedComPtr(const ScopedComPtr &) = delete;
	ScopedComPtr &operator=(const ScopedComPtr &) = delete;

	void reset()
	{
		if (ptr_)
		{
			ptr_->Release();
			ptr_ = nullptr;
		}
	}

	T **put()
	{
		reset();
		return &ptr_;
	}

	T *get() const { return ptr_; }
	T *operator->() const { return ptr_; }
	explicit operator bool() const { return ptr_ != nullptr; }

  private:
	T *ptr_ = nullptr;
};

std::wstring utf8ToWide(const std::string &str)
{
	if (str.empty())
		return {};
	const int needed = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), static_cast<int>(str.size()), nullptr, 0);
	if (needed <= 0)
		return Paths::fromUtf8(str).wstring();
	std::wstring wide(static_cast<size_t>(needed), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, str.c_str(), static_cast<int>(str.size()), wide.data(), needed);
	return wide;
}

std::string wideToUtf8(const wchar_t *wstr)
{
	if (!wstr || !*wstr)
		return {};
	const int needed = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
	if (needed <= 1)
		return Paths::toUtf8(std::filesystem::path(wstr));
	std::string out(static_cast<size_t>(needed - 1), '\0');
	WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), needed - 1, nullptr, nullptr);
	return out;
}

FileDialogResult runWin32DialogOnStaThread(
    FileDialogKind kind,
    const std::string &title,
    const std::vector<FileFilter> &filters,
    const std::string &defaultName,
    const std::string &initialDir,
    void *ownerNativeWindow)
{
	FileDialogResult result;

	ComInitGuard com;
	if (!com.ok())
	{
		VERYA_LOG_WARN("FileDialog", "COM STA initialization failed (HRESULT=", static_cast<long>(com.hr), ")");
		return result;
	}

	ScopedComPtr<IFileDialog> dialog;
	const CLSID clsid = (kind == FileDialogKind::SAVE_FILE) ? CLSID_FileSaveDialog : CLSID_FileOpenDialog;
	const IID iid = (kind == FileDialogKind::SAVE_FILE) ? IID_IFileSaveDialog : IID_IFileOpenDialog;
	HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, iid, reinterpret_cast<void **>(dialog.put()));
	if (FAILED(hr) || !dialog)
	{
		VERYA_LOG_WARN("FileDialog", "CoCreateInstance failed for system file dialog");
		return result;
	}

	DWORD options = 0;
	if (SUCCEEDED(dialog->GetOptions(&options)))
	{
		options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
		if (kind == FileDialogKind::SELECT_FOLDER)
			options |= FOS_PICKFOLDERS | FOS_PATHMUSTEXIST;
		else if (kind == FileDialogKind::OPEN_FILE)
			options |= FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST;
		else
			options |= FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST;
		dialog->SetOptions(options);
	}

	if (!title.empty())
	{
		const std::wstring wTitle = utf8ToWide(title);
		dialog->SetTitle(wTitle.c_str());
	}

	std::vector<std::wstring> wideLabels;
	std::vector<std::wstring> widePatterns;
	std::vector<COMDLG_FILTERSPEC> specs;
	if (kind != FileDialogKind::SELECT_FOLDER && !filters.empty())
	{
		wideLabels.reserve(filters.size());
		widePatterns.reserve(filters.size());
		specs.reserve(filters.size());
		for (const FileFilter &f : filters)
		{
			wideLabels.push_back(utf8ToWide(f.label));
			widePatterns.push_back(utf8ToWide(f.pattern));
			COMDLG_FILTERSPEC sp;
			sp.pszName = wideLabels.back().c_str();
			sp.pszSpec = widePatterns.back().c_str();
			specs.push_back(sp);
		}
		dialog->SetFileTypes(static_cast<UINT>(specs.size()), specs.data());
		dialog->SetFileTypeIndex(1);
	}

	if (kind == FileDialogKind::SAVE_FILE && !defaultName.empty())
	{
		const std::wstring wName = utf8ToWide(defaultName);
		dialog->SetFileName(wName.c_str());
		const std::filesystem::path np = Paths::fromUtf8(defaultName);
		if (np.has_extension())
		{
			std::wstring ext = np.extension().wstring();
			if (!ext.empty() && ext.front() == L'.')
				ext.erase(ext.begin());
			dialog->SetDefaultExtension(ext.c_str());
		}
	}

	if (!initialDir.empty())
	{
		std::error_code ec;
		std::filesystem::path dirPath = Paths::fromUtf8(initialDir);
		if (std::filesystem::is_regular_file(dirPath, ec))
			dirPath = dirPath.parent_path();
		if (std::filesystem::exists(dirPath, ec))
		{
			ScopedComPtr<IShellItem> folderItem;
			const std::wstring absWide = std::filesystem::absolute(dirPath, ec).wstring();
			if (SUCCEEDED(SHCreateItemFromParsingName(absWide.c_str(), nullptr, IID_PPV_ARGS(folderItem.put()))) && folderItem)
				dialog->SetFolder(folderItem.get());
		}
	}

	hr = dialog->Show(static_cast<HWND>(ownerNativeWindow));
	if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
		return result;

	if (FAILED(hr))
	{
		VERYA_LOG_WARN("FileDialog", "Dialog show returned failure HRESULT=", static_cast<long>(hr));
		return result;
	}

	ScopedComPtr<IShellItem> chosenItem;
	if (SUCCEEDED(dialog->GetResult(chosenItem.put())) && chosenItem)
	{
		PWSTR rawPath = nullptr;
		if (SUCCEEDED(chosenItem->GetDisplayName(SIGDN_FILESYSPATH, &rawPath)) && rawPath)
		{
			result.accepted = true;
			result.path = wideToUtf8(rawPath);
			CoTaskMemFree(rawPath);
		}
	}

	return result;
}

FileDialogResult runWin32Dialog(
    FileDialogKind kind,
    const std::string &title,
    const std::vector<FileFilter> &filters,
    const std::string &defaultName,
    const std::string &initialDir,
    void *ownerNativeWindow)
{
	ComInitGuard probe;
	if (probe.changedMode())
	{
		// Current thread is MTA (IFileDialog requires STA); offload safely to a dedicated STA thread
		FileDialogResult workerResult;
		std::thread staWorker([&]() {
			workerResult = runWin32DialogOnStaThread(kind, title, filters, defaultName, initialDir, nullptr);
		});
		staWorker.join();
		return workerResult;
	}
	if (!probe.ok())
	{
		VERYA_LOG_WARN("FileDialog", "COM initialization failed (HRESULT=", static_cast<long>(probe.hr), ")");
		return {};
	}
	return runWin32DialogOnStaThread(kind, title, filters, defaultName, initialDir, ownerNativeWindow);
}

bool verifyWin32ComSta()
{
	ComInitGuard com;
	if (com.changedMode())
	{
		bool ok = false;
		std::thread staWorker([&]() {
			ComInitGuard workerCom;
			if (!workerCom.ok())
				return;
			ScopedComPtr<IFileDialog> dialog;
			const HRESULT hr = CoCreateInstance(
			    CLSID_FileOpenDialog,
			    nullptr,
			    CLSCTX_INPROC_SERVER,
			    IID_IFileOpenDialog,
			    reinterpret_cast<void **>(dialog.put()));
			ok = SUCCEEDED(hr) && static_cast<bool>(dialog);
		});
		staWorker.join();
		return ok;
	}
	if (!com.ok())
		return false;
	ScopedComPtr<IFileDialog> dialog;
	const HRESULT hr = CoCreateInstance(
	    CLSID_FileOpenDialog,
	    nullptr,
	    CLSCTX_INPROC_SERVER,
	    IID_IFileOpenDialog,
	    reinterpret_cast<void **>(dialog.put()));
	return SUCCEEDED(hr) && static_cast<bool>(dialog);
}

#endif // _WIN32

FileDialogResult dispatchDialog(
    FileDialogKind kind,
    const std::string &title,
    const std::vector<FileFilter> &filters,
    const std::string &defaultName,
    const std::string &initialDir,
    void *ownerNativeWindow)
{
	if (gDialogOverride)
		return gDialogOverride(kind, title, filters, defaultName, initialDir);
	if (gHeadlessDialogs)
		return {};
#ifdef _WIN32
	return runWin32Dialog(kind, title, filters, defaultName, initialDir, ownerNativeWindow);
#else
	(void)title;
	(void)filters;
	(void)defaultName;
	(void)initialDir;
	(void)ownerNativeWindow;
	return {};
#endif
}

} // namespace

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

FileDialogResult FileDialog::openFile(
    const std::string &title,
    const std::vector<FileFilter> &filters,
    const std::string &initialDir,
    void *ownerNativeWindow)
{
	return dispatchDialog(FileDialogKind::OPEN_FILE, title, filters, "", initialDir, ownerNativeWindow);
}

FileDialogResult FileDialog::saveFile(
    const std::string &title,
    const std::vector<FileFilter> &filters,
    const std::string &defaultName,
    const std::string &initialDir,
    void *ownerNativeWindow)
{
	return dispatchDialog(FileDialogKind::SAVE_FILE, title, filters, defaultName, initialDir, ownerNativeWindow);
}

FileDialogResult FileDialog::selectFolder(
    const std::string &title,
    const std::string &initialDir,
    void *ownerNativeWindow)
{
	return dispatchDialog(FileDialogKind::SELECT_FOLDER, title, {}, "", initialDir, ownerNativeWindow);
}

std::vector<FileFilter> FileDialog::assetImportFilters(bool chinese)
{
	if (chinese)
	{
		return {
			{ "全部支持素材",			                  "*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.wav;*.ogg;*.mp3;*.flac;*.mp4;*.webm;*.mkv;*.avi;*.mov;*.tmx;*.json;*.lua;*.ttf;*.otf;*.ttc;*.fnt" },
			{ "图片素材 (*.png;*.jpg;*.jpeg;*.bmp;*.tga)", "*.png;*.jpg;*.jpeg;*.bmp;*.tga"			                                                                                        },
			{ "音频素材 (*.wav;*.ogg;*.mp3;*.flac)",       "*.wav;*.ogg;*.mp3;*.flac"			                                                                                              },
			{ "视频素材 (*.mp4;*.webm;*.mkv;*.avi;*.mov)", "*.mp4;*.webm;*.mkv;*.avi;*.mov"			                                                                                        },
			{ "瓦片地图 / JSON (*.tmx;*.json)",            "*.tmx;*.json"			                                                                                                          },
			{ "Lua 脚本 (*.lua)",                          "*.lua"			                                                                                                                 },
			{ "字体 (*.ttf;*.otf;*.ttc;*.fnt)",            "*.ttf;*.otf;*.ttc;*.fnt"			                                                                                               },
			{ "所有文件 (*.*)",                            "*.*"			                                                                                                                   }
		};
	}
	return {
		{ "All Supported Assets",                    "*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.wav;*.ogg;*.mp3;*.flac;*.mp4;*.webm;*.mkv;*.avi;*.mov;*.tmx;*.json;*.lua;*.ttf;*.otf;*.ttc;*.fnt" },
		{ "Images (*.png;*.jpg;*.jpeg;*.bmp;*.tga)", "*.png;*.jpg;*.jpeg;*.bmp;*.tga"		                                                                                            },
		{ "Audio (*.wav;*.ogg;*.mp3;*.flac)",        "*.wav;*.ogg;*.mp3;*.flac"		                                                                                                  },
		{ "Video (*.mp4;*.webm;*.mkv;*.avi;*.mov)",  "*.mp4;*.webm;*.mkv;*.avi;*.mov"		                                                                                            },
		{ "Tilemaps / JSON (*.tmx;*.json)",          "*.tmx;*.json"		                                                                                                              },
		{ "Lua Scripts (*.lua)",                     "*.lua"		                                                                                                                     },
		{ "Fonts (*.ttf;*.otf;*.ttc;*.fnt)",         "*.ttf;*.otf;*.ttc;*.fnt"		                                                                                                   },
		{ "All Files (*.*)",                         "*.*"		                                                                                                                       }
	};
}

std::vector<FileFilter> FileDialog::sceneFilters(bool chinese)
{
	if (chinese)
	{
		return {
			{ "Verya 场景 (*.vscene)", "*.vscene" },
			{ "所有文件 (*.*)",        "*.*"      }
		};
	}
	return {
		{ "Verya Scene (*.vscene)", "*.vscene" },
		{ "All Files (*.*)",        "*.*"      }
	};
}

void FileDialog::setHeadlessMode(bool enabled)
{
	gHeadlessDialogs = enabled;
}

bool FileDialog::isHeadlessMode()
{
	return gHeadlessDialogs;
}

void FileDialog::setTestOverride(FileDialogOverrideFn fn)
{
	gDialogOverride = std::move(fn);
}

bool FileDialog::verifyNativeComReady()
{
#ifdef _WIN32
	return verifyWin32ComSta();
#else
	return true;
#endif
}

bool FileDialog::revealInExplorer(const std::string &path)
{
	if (path.empty())
		return false;
	if (gHeadlessDialogs)
		return true;
#ifdef _WIN32
	std::error_code ec;
	const std::filesystem::path native = Paths::fromUtf8(path).lexically_normal();
	if (!std::filesystem::exists(native, ec))
		return false;
	if (std::filesystem::is_directory(native, ec))
	{
		const HINSTANCE res = ShellExecuteW(nullptr, L"open", native.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		return reinterpret_cast<uintptr_t>(res) > 32;
	}
	const std::wstring arg = L"/select,\"" + native.wstring() + L"\"";
	const HINSTANCE res = ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
	return reinterpret_cast<uintptr_t>(res) > 32;
#else
	return false;
#endif
}

bool FileDialog::openWithDefaultApp(const std::string &path)
{
	if (path.empty())
		return false;
	if (gHeadlessDialogs)
		return true;
#ifdef _WIN32
	std::error_code ec;
	const std::filesystem::path native = Paths::fromUtf8(path).lexically_normal();
	if (!std::filesystem::exists(native, ec))
		return false;
	const HINSTANCE res = ShellExecuteW(nullptr, L"open", native.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	return reinterpret_cast<uintptr_t>(res) > 32;
#else
	return false;
#endif
}

}
