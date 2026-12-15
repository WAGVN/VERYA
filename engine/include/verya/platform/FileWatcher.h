#ifndef CLASS_VERYA_FILE_WATCHER
#define CLASS_VERYA_FILE_WATCHER

#include <verya/core/Types.h>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

enum class FileChangeType : uint8
{
	CREATED = 0,
	MODIFIED,
	DELETED
};

struct FileChangeEvent
{
	std::string path;
	FileChangeType type = FileChangeType::MODIFIED;
};

using FileWatchCallback = std::function<void(const FileChangeEvent &)>;

/// Watches a directory tree for file creations, edits, and deletions (polling with high-res timestamps)
class FileWatcher
{
  public:
	explicit FileWatcher(const std::string &rootDir = "");

	void setRootDir(const std::string &rootDir);
	const std::string &rootDir() const { return rootDir_; }

	/// Scans and returns all changes since the previous poll (also invokes optional callback)
	std::vector<FileChangeEvent> poll(const FileWatchCallback &callback = nullptr);

  private:
	struct FileStamp
	{
		int64 mtimeNs = 0;
		uint64 size = 0;
	};

	void snapshotInitial();

	std::string rootDir_;
	std::unordered_map<std::string, FileStamp> known_;
	bool initialized_ = false;
};

}

#endif
