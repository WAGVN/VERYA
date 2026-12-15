#include <verya/platform/FileWatcher.h>
#include <filesystem>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

FileWatcher::FileWatcher(const std::string &rootDir)
{
	if (!rootDir.empty())
		setRootDir(rootDir);
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void FileWatcher::setRootDir(const std::string &rootDir)
{
	rootDir_ = rootDir;
	known_.clear();
	initialized_ = false;
	snapshotInitial();
}

std::vector<FileChangeEvent> FileWatcher::poll(const FileWatchCallback &callback)
{
	std::vector<FileChangeEvent> events;
	if (rootDir_.empty())
		return events;

	std::error_code ec;
	if (!std::filesystem::exists(rootDir_, ec))
		return events;

	if (!initialized_)
	{
		snapshotInitial();
		return events;
	}

	std::unordered_map<std::string, FileStamp> current;
	const std::filesystem::path root(rootDir_);
	for (const auto &entry : std::filesystem::recursive_directory_iterator(root, ec))
	{
		if (!entry.is_regular_file(ec))
			continue;

		const std::string rel = std::filesystem::relative(entry.path(), root, ec).generic_string();
		const auto ftime = entry.last_write_time(ec).time_since_epoch().count();
		const uint64 fsize = entry.file_size(ec);
		current[rel] = FileStamp{ static_cast<int64>(ftime), fsize };

		auto it = known_.find(rel);
		if (it == known_.end())
		{
			events.push_back({ rel, FileChangeType::CREATED });
		}
		else if (it->second.mtimeNs != static_cast<int64>(ftime) || it->second.size != fsize)
		{
			events.push_back({ rel, FileChangeType::MODIFIED });
		}
	}

	for (const auto &kv : known_)
	{
		if (current.find(kv.first) == current.end())
			events.push_back({ kv.first, FileChangeType::DELETED });
	}

	known_ = std::move(current);
	if (callback)
	{
		for (const FileChangeEvent &ev : events)
			callback(ev);
	}
	return events;
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

void FileWatcher::snapshotInitial()
{
	if (rootDir_.empty())
		return;
	std::error_code ec;
	if (!std::filesystem::exists(rootDir_, ec))
		return;

	const std::filesystem::path root(rootDir_);
	for (const auto &entry : std::filesystem::recursive_directory_iterator(root, ec))
	{
		if (!entry.is_regular_file(ec))
			continue;
		const std::string rel = std::filesystem::relative(entry.path(), root, ec).generic_string();
		const auto ftime = entry.last_write_time(ec).time_since_epoch().count();
		const uint64 fsize = entry.file_size(ec);
		known_[rel] = FileStamp{ static_cast<int64>(ftime), fsize };
	}
	initialized_ = true;
}

}
