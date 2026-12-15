#include <verya/assets/VFS.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#include <algorithm>
#include <filesystem>
#include <fstream>

namespace verya {

namespace {

bool isSafeRelativeVirtualPath(const std::string &norm)
{
	if (norm.empty())
		return false;
	if (norm.find(':') != std::string::npos || norm.find('\0') != std::string::npos)
		return false;

	size_t start = 0;
	while (start < norm.size())
	{
		size_t slash = norm.find('/', start);
		if (slash == std::string::npos)
			slash = norm.size();
		const size_t len = slash - start;
		if (len == 2 && norm[start] == '.' && norm[start + 1] == '.')
			return false;
		start = slash + 1;
	}
	return true;
}

bool isWithinRoot(const std::filesystem::path &rootPath, const std::filesystem::path &candidate)
{
	std::error_code ec;
	const std::filesystem::path lexRoot = rootPath.lexically_normal();
	const std::filesystem::path lexCand = candidate.lexically_normal();
	const std::filesystem::path rel = lexCand.lexically_relative(lexRoot);
	if (rel.empty() || rel == ".")
		return false;
	for (const auto &part : rel)
	{
		if (part == "..")
			return false;
	}
	return true;
}

}

///////////////////////////////////////////////////////////
// DirectoryMount PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

DirectoryMount::DirectoryMount(const std::string &rootDir)
    : rootDir_(rootDir)
{
}

bool DirectoryMount::exists(const std::string &virtualPath) const
{
	const std::string norm = VFS::normalizePath(virtualPath);
	if (!isSafeRelativeVirtualPath(norm))
		return false;
	const std::filesystem::path root = Paths::fromUtf8(rootDir_);
	const std::filesystem::path full = root / Paths::fromUtf8(norm);
	if (!isWithinRoot(root, full))
		return false;
	std::error_code ec;
	return std::filesystem::is_regular_file(full, ec);
}

bool DirectoryMount::readBytes(const std::string &virtualPath, std::vector<uint8> &outBytes) const
{
	const std::string norm = VFS::normalizePath(virtualPath);
	if (!isSafeRelativeVirtualPath(norm))
	{
		VERYA_LOG_WARN("VFS", "Rejected unsafe virtual path: ", virtualPath);
		return false;
	}
	const std::filesystem::path root = Paths::fromUtf8(rootDir_);
	const std::filesystem::path full = root / Paths::fromUtf8(norm);
	if (!isWithinRoot(root, full))
	{
		VERYA_LOG_WARN("VFS", "Rejected path escaping mount root: ", virtualPath);
		return false;
	}
	std::ifstream in(full, std::ios::in | std::ios::binary | std::ios::ate);
	if (!in.is_open())
		return false;

	const std::streamsize sz = in.tellg();
	in.seekg(0, std::ios::beg);
	if (sz < 0)
		return false;

	outBytes.resize(static_cast<size_t>(sz));
	if (sz > 0)
		in.read(reinterpret_cast<char *>(outBytes.data()), sz);
	return in.good() || in.eof();
}

std::vector<std::string> DirectoryMount::listFiles(const std::string &prefix) const
{
	std::vector<std::string> results;
	const std::string normPrefix = VFS::normalizePath(prefix);
	std::error_code ec;
	const std::filesystem::path rootPath = Paths::fromUtf8(rootDir_);
	if (!std::filesystem::exists(rootPath, ec))
		return results;

	for (const auto &entry : std::filesystem::recursive_directory_iterator(rootPath, ec))
	{
		if (!entry.is_regular_file(ec))
			continue;
		const std::string rel = VFS::normalizePath(std::filesystem::relative(entry.path(), rootPath, ec).generic_string());
		if (normPrefix.empty() || rel.rfind(normPrefix, 0) == 0)
			results.push_back(rel);
	}
	std::sort(results.begin(), results.end());
	return results;
}

///////////////////////////////////////////////////////////
// VFS PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void VFS::mount(std::unique_ptr<IVfsMount> mountPoint)
{
	if (mountPoint)
		mounts_.push_back(std::move(mountPoint));
}

void VFS::clearMounts()
{
	mounts_.clear();
}

bool VFS::exists(const std::string &virtualPath) const
{
	if (!isSafeRelativeVirtualPath(normalizePath(virtualPath)))
		return false;
	for (auto it = mounts_.rbegin(); it != mounts_.rend(); ++it)
	{
		if ((*it)->exists(virtualPath))
			return true;
	}
	return false;
}

bool VFS::readBytes(const std::string &virtualPath, std::vector<uint8> &outBytes) const
{
	if (!isSafeRelativeVirtualPath(normalizePath(virtualPath)))
		return false;
	for (auto it = mounts_.rbegin(); it != mounts_.rend(); ++it)
	{
		if ((*it)->readBytes(virtualPath, outBytes))
			return true;
	}
	return false;
}

bool VFS::readString(const std::string &virtualPath, std::string &outString) const
{
	std::vector<uint8> bytes;
	if (!readBytes(virtualPath, bytes))
		return false;
	outString.assign(reinterpret_cast<const char *>(bytes.data()), bytes.size());
	return true;
}

std::vector<std::string> VFS::listFiles(const std::string &prefix) const
{
	std::vector<std::string> all;
	for (const auto &m : mounts_)
	{
		const auto files = m->listFiles(prefix);
		all.insert(all.end(), files.begin(), files.end());
	}
	std::sort(all.begin(), all.end());
	all.erase(std::unique(all.begin(), all.end()), all.end());
	return all;
}

std::string VFS::normalizePath(const std::string &path)
{
	std::string out = path;
	std::replace(out.begin(), out.end(), '\\', '/');
	while (out.rfind("./", 0) == 0)
		out.erase(0, 2);
	while (!out.empty() && out.front() == '/')
		out.erase(out.begin());
	return out;
}

}
