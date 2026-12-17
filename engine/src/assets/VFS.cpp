#include <verya/assets/VFS.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <unordered_map>

namespace verya {

namespace {

bool isSafeRelativeVirtualPathImpl(const std::string &norm, bool allowEmpty)
{
	if (norm.empty())
		return allowEmpty;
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

bool isWithinRoot(const std::filesystem::path &rootPath, const std::filesystem::path &candidate, bool allowEqual = false)
{
	const std::filesystem::path lexRoot = rootPath.lexically_normal();
	const std::filesystem::path lexCand = candidate.lexically_normal();
	const std::filesystem::path rel = lexCand.lexically_relative(lexRoot);
	if (rel.empty())
		return allowEqual;
	if (rel == ".")
		return allowEqual;
	for (const auto &part : rel)
	{
		if (part == "..")
			return false;
	}
	return true;
}

bool isMetaFilename(const std::string &name)
{
	return name.size() > 5 && name.compare(name.size() - 5, 5, ".meta") == 0;
}

} // namespace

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
	if (!isSafeRelativeVirtualPathImpl(norm, false))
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
	if (!isSafeRelativeVirtualPathImpl(norm, false))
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
		const std::string rel = VFS::normalizePath(Paths::toUtf8(std::filesystem::relative(entry.path(), rootPath, ec).generic_wstring()));
		if (normPrefix.empty() || rel.rfind(normPrefix, 0) == 0)
			results.push_back(rel);
	}
	std::sort(results.begin(), results.end());
	return results;
}

std::vector<VfsDirEntry> DirectoryMount::listDirectory(const std::string &dirVirtualPath, bool includeMeta) const
{
	std::vector<VfsDirEntry> entries;
	const std::string normDir = VFS::normalizePath(dirVirtualPath);
	if (!isSafeRelativeVirtualPathImpl(normDir, true))
		return entries;

	std::error_code ec;
	const std::filesystem::path rootPath = Paths::fromUtf8(rootDir_);
	const std::filesystem::path targetDir = normDir.empty() ? rootPath : (rootPath / Paths::fromUtf8(normDir));
	if (!isWithinRoot(rootPath, targetDir, true))
		return entries;
	if (!std::filesystem::exists(targetDir, ec) || !std::filesystem::is_directory(targetDir, ec))
		return entries;

	for (const auto &it : std::filesystem::directory_iterator(targetDir, ec))
	{
		const std::string name = Paths::toUtf8(it.path().filename());
		if (name.empty() || (!includeMeta && isMetaFilename(name)))
			continue;

		VfsDirEntry e;
		e.name = name;
		e.virtualPath = normDir.empty() ? name : VFS::normalizePath(normDir + "/" + name);
		e.isDirectory = it.is_directory(ec);
		if (!e.isDirectory)
		{
			std::error_code szEc;
			const uintmax_t sz = it.file_size(szEc);
			e.fileSize = szEc ? 0ULL : static_cast<uint64>(sz);
		}
		entries.push_back(std::move(e));
	}

	std::sort(entries.begin(), entries.end(), [](const VfsDirEntry &a, const VfsDirEntry &b) {
		if (a.isDirectory != b.isDirectory)
			return a.isDirectory > b.isDirectory;
		return a.name < b.name;
	});
	return entries;
}

bool DirectoryMount::directoryExists(const std::string &virtualPath) const
{
	const std::string norm = VFS::normalizePath(virtualPath);
	if (!isSafeRelativeVirtualPathImpl(norm, true))
		return false;
	const std::filesystem::path root = Paths::fromUtf8(rootDir_);
	const std::filesystem::path full = norm.empty() ? root : (root / Paths::fromUtf8(norm));
	if (!isWithinRoot(root, full, true))
		return false;
	std::error_code ec;
	return std::filesystem::is_directory(full, ec);
}

bool DirectoryMount::createDirectory(const std::string &virtualPath)
{
	const std::string norm = VFS::normalizePath(virtualPath);
	if (!isSafeRelativeVirtualPathImpl(norm, false))
		return false;
	const std::filesystem::path root = Paths::fromUtf8(rootDir_);
	const std::filesystem::path full = root / Paths::fromUtf8(norm);
	if (!isWithinRoot(root, full, false))
		return false;
	std::error_code ec;
	if (std::filesystem::is_directory(full, ec))
		return true;
	return std::filesystem::create_directories(full, ec);
}

bool DirectoryMount::writeBytes(const std::string &virtualPath, const std::vector<uint8> &bytes)
{
	const std::string norm = VFS::normalizePath(virtualPath);
	if (!isSafeRelativeVirtualPathImpl(norm, false))
		return false;
	const std::filesystem::path root = Paths::fromUtf8(rootDir_);
	const std::filesystem::path full = root / Paths::fromUtf8(norm);
	if (!isWithinRoot(root, full, false))
		return false;

	std::error_code ec;
	if (full.has_parent_path())
		std::filesystem::create_directories(full.parent_path(), ec);

	std::ofstream out(full, std::ios::out | std::ios::binary | std::ios::trunc);
	if (!out.is_open())
		return false;
	if (!bytes.empty())
		out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	return out.good();
}

bool DirectoryMount::removePath(const std::string &virtualPath, bool recursive)
{
	const std::string norm = VFS::normalizePath(virtualPath);
	if (!isSafeRelativeVirtualPathImpl(norm, false))
		return false;
	const std::filesystem::path root = Paths::fromUtf8(rootDir_);
	const std::filesystem::path full = root / Paths::fromUtf8(norm);
	if (!isWithinRoot(root, full, false))
		return false;

	std::error_code ec;
	if (!std::filesystem::exists(full, ec))
		return false;
	if (std::filesystem::is_directory(full, ec))
	{
		if (recursive)
			std::filesystem::remove_all(full, ec);
		else
			std::filesystem::remove(full, ec);
	}
	else
	{
		std::filesystem::remove(full, ec);
	}
	return !ec && !std::filesystem::exists(full, ec);
}

bool DirectoryMount::movePath(const std::string &oldVirtualPath, const std::string &newVirtualPath)
{
	const std::string oldNorm = VFS::normalizePath(oldVirtualPath);
	const std::string newNorm = VFS::normalizePath(newVirtualPath);
	if (!isSafeRelativeVirtualPathImpl(oldNorm, false) || !isSafeRelativeVirtualPathImpl(newNorm, false))
		return false;
	if (oldNorm == newNorm)
		return false;

	const std::filesystem::path root = Paths::fromUtf8(rootDir_);
	const std::filesystem::path oldFull = root / Paths::fromUtf8(oldNorm);
	const std::filesystem::path newFull = root / Paths::fromUtf8(newNorm);
	if (!isWithinRoot(root, oldFull, false) || !isWithinRoot(root, newFull, false))
		return false;

	std::error_code ec;
	if (!std::filesystem::exists(oldFull, ec) || std::filesystem::exists(newFull, ec))
		return false;
	if (newFull.has_parent_path())
		std::filesystem::create_directories(newFull.parent_path(), ec);
	std::filesystem::rename(oldFull, newFull, ec);
	return !ec;
}

bool DirectoryMount::copyPath(const std::string &srcVirtualPath, const std::string &dstVirtualPath)
{
	const std::string srcNorm = VFS::normalizePath(srcVirtualPath);
	const std::string dstNorm = VFS::normalizePath(dstVirtualPath);
	if (!isSafeRelativeVirtualPathImpl(srcNorm, false) || !isSafeRelativeVirtualPathImpl(dstNorm, false))
		return false;
	if (srcNorm == dstNorm)
		return false;

	const std::filesystem::path root = Paths::fromUtf8(rootDir_);
	const std::filesystem::path srcFull = root / Paths::fromUtf8(srcNorm);
	const std::filesystem::path dstFull = root / Paths::fromUtf8(dstNorm);
	if (!isWithinRoot(root, srcFull, false) || !isWithinRoot(root, dstFull, false))
		return false;

	std::error_code ec;
	if (!std::filesystem::exists(srcFull, ec) || std::filesystem::exists(dstFull, ec))
		return false;

	if (std::filesystem::is_directory(srcFull, ec))
	{
		// Reject copying a directory into itself
		if (dstNorm.rfind(srcNorm + "/", 0) == 0)
			return false;
		std::filesystem::create_directories(dstFull, ec);
		if (ec)
			return false;
		std::filesystem::copy(srcFull, dstFull, std::filesystem::copy_options::recursive, ec);
		return !ec;
	}

	if (dstFull.has_parent_path())
		std::filesystem::create_directories(dstFull.parent_path(), ec);
	std::filesystem::copy_file(srcFull, dstFull, std::filesystem::copy_options::none, ec);
	return !ec;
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
	if (!isSafeRelativeVirtualPathImpl(normalizePath(virtualPath), false))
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
	if (!isSafeRelativeVirtualPathImpl(normalizePath(virtualPath), false))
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

std::vector<VfsDirEntry> VFS::listDirectory(const std::string &dirVirtualPath, bool includeMeta) const
{
	const std::string normDir = normalizePath(dirVirtualPath);
	if (!isSafeRelativeVirtualPathImpl(normDir, true))
		return {};

	std::unordered_map<std::string, VfsDirEntry> merged;
	for (const auto &m : mounts_)
	{
		for (auto &entry : m->listDirectory(normDir, includeMeta))
			merged[entry.virtualPath] = std::move(entry);
	}

	std::vector<VfsDirEntry> result;
	result.reserve(merged.size());
	for (auto &kv : merged)
		result.push_back(std::move(kv.second));

	std::sort(result.begin(), result.end(), [](const VfsDirEntry &a, const VfsDirEntry &b) {
		if (a.isDirectory != b.isDirectory)
			return a.isDirectory > b.isDirectory;
		return a.name < b.name;
	});
	return result;
}

IEditableVfsMount *VFS::topWritableMount() const
{
	for (auto it = mounts_.rbegin(); it != mounts_.rend(); ++it)
	{
		if ((*it)->isEditable())
			return static_cast<IEditableVfsMount *>(it->get());
	}
	return nullptr;
}

bool VFS::isWritable() const
{
	return topWritableMount() != nullptr;
}

bool VFS::directoryExists(const std::string &virtualPath) const
{
	const std::string norm = normalizePath(virtualPath);
	if (!isSafeRelativeVirtualPathImpl(norm, true))
		return false;
	for (auto it = mounts_.rbegin(); it != mounts_.rend(); ++it)
	{
		if ((*it)->isEditable())
		{
			if (static_cast<const IEditableVfsMount *>(it->get())->directoryExists(norm))
				return true;
		}
		else
		{
			if (norm.empty() || !(*it)->listDirectory(norm, true).empty())
				return true;
		}
	}
	return false;
}

bool VFS::createDirectory(const std::string &virtualPath)
{
	IEditableVfsMount *m = topWritableMount();
	if (!m)
	{
		VERYA_LOG_WARN("VFS", "createDirectory unsupported: active mount is read-only");
		return false;
	}
	return m->createDirectory(virtualPath);
}

bool VFS::writeBytes(const std::string &virtualPath, const std::vector<uint8> &bytes)
{
	IEditableVfsMount *m = topWritableMount();
	if (!m)
	{
		VERYA_LOG_WARN("VFS", "writeBytes unsupported: active mount is read-only");
		return false;
	}
	return m->writeBytes(virtualPath, bytes);
}

bool VFS::writeString(const std::string &virtualPath, const std::string &text)
{
	const std::vector<uint8> bytes(text.begin(), text.end());
	return writeBytes(virtualPath, bytes);
}

bool VFS::removePath(const std::string &virtualPath, bool recursive)
{
	IEditableVfsMount *m = topWritableMount();
	if (!m)
	{
		VERYA_LOG_WARN("VFS", "removePath unsupported: active mount is read-only");
		return false;
	}
	return m->removePath(virtualPath, recursive);
}

bool VFS::movePath(const std::string &oldVirtualPath, const std::string &newVirtualPath)
{
	IEditableVfsMount *m = topWritableMount();
	if (!m)
	{
		VERYA_LOG_WARN("VFS", "movePath unsupported: active mount is read-only");
		return false;
	}
	return m->movePath(oldVirtualPath, newVirtualPath);
}

bool VFS::copyPath(const std::string &srcVirtualPath, const std::string &dstVirtualPath)
{
	IEditableVfsMount *m = topWritableMount();
	if (!m)
	{
		VERYA_LOG_WARN("VFS", "copyPath unsupported: active mount is read-only");
		return false;
	}
	return m->copyPath(srcVirtualPath, dstVirtualPath);
}

std::string VFS::normalizePath(const std::string &path)
{
	std::string out = path;
	std::replace(out.begin(), out.end(), '\\', '/');
	while (out.rfind("./", 0) == 0)
		out.erase(0, 2);
	while (!out.empty() && out.front() == '/')
		out.erase(out.begin());
	while (out.size() > 1 && out.back() == '/')
		out.pop_back();
	return out;
}

bool VFS::isSafeRelativePath(const std::string &virtualPath, bool allowEmptyRoot)
{
	return isSafeRelativeVirtualPathImpl(normalizePath(virtualPath), allowEmptyRoot);
}

}
