#ifndef CLASS_VERYA_VFS
#define CLASS_VERYA_VFS

#include <verya/core/Types.h>
#include <memory>
#include <string>
#include <vector>

namespace verya {

/// Directory entry metadata returned by VFS::listDirectory
struct VfsDirEntry
{
	std::string name;
	std::string virtualPath;
	bool isDirectory = false;
	uint64 fileSize = 0;
};

/// Abstract filesystem mount (DirectoryMount in Editor, ArchiveMount .vpak in Exported Runtime)
class IVfsMount
{
  public:
	virtual ~IVfsMount() = default;
	virtual bool exists(const std::string &virtualPath) const = 0;
	virtual bool readBytes(const std::string &virtualPath, std::vector<uint8> &outBytes) const = 0;
	virtual std::vector<std::string> listFiles(const std::string &prefix = "") const = 0;
	virtual std::vector<VfsDirEntry> listDirectory(const std::string &dirVirtualPath = "", bool includeMeta = false) const = 0;
	virtual bool isEditable() const { return false; }
};

/// Optional writable VFS mount interface implemented by disk-backed mounts (never .vpak archives)
class IEditableVfsMount : public IVfsMount
{
  public:
	bool isEditable() const override { return true; }

	virtual bool directoryExists(const std::string &virtualPath) const = 0;
	virtual bool createDirectory(const std::string &virtualPath) = 0;
	virtual bool writeBytes(const std::string &virtualPath, const std::vector<uint8> &bytes) = 0;
	virtual bool removePath(const std::string &virtualPath, bool recursive = true) = 0;
	virtual bool movePath(const std::string &oldVirtualPath, const std::string &newVirtualPath) = 0;
	virtual bool copyPath(const std::string &srcVirtualPath, const std::string &dstVirtualPath) = 0;
};

/// Mounts a host OS directory (used in Editor and unexported dev runs)
class DirectoryMount final : public IEditableVfsMount
{
  public:
	explicit DirectoryMount(const std::string &rootDir);

	bool exists(const std::string &virtualPath) const override;
	bool readBytes(const std::string &virtualPath, std::vector<uint8> &outBytes) const override;
	std::vector<std::string> listFiles(const std::string &prefix = "") const override;
	std::vector<VfsDirEntry> listDirectory(const std::string &dirVirtualPath = "", bool includeMeta = false) const override;

	bool directoryExists(const std::string &virtualPath) const override;
	bool createDirectory(const std::string &virtualPath) override;
	bool writeBytes(const std::string &virtualPath, const std::vector<uint8> &bytes) override;
	bool removePath(const std::string &virtualPath, bool recursive = true) override;
	bool movePath(const std::string &oldVirtualPath, const std::string &newVirtualPath) override;
	bool copyPath(const std::string &srcVirtualPath, const std::string &dstVirtualPath) override;

	const std::string &rootDir() const { return rootDir_; }

  private:
	std::string rootDir_;
};

/// Unified Virtual File System ensuring Editor (directory) and Runtime (.vpak) behave identically
class VFS
{
  public:
	void mount(std::unique_ptr<IVfsMount> mountPoint);
	void clearMounts();

	bool exists(const std::string &virtualPath) const;
	bool readBytes(const std::string &virtualPath, std::vector<uint8> &outBytes) const;
	bool readString(const std::string &virtualPath, std::string &outString) const;
	std::vector<std::string> listFiles(const std::string &prefix = "") const;
	std::vector<VfsDirEntry> listDirectory(const std::string &dirVirtualPath = "", bool includeMeta = false) const;

	bool isWritable() const;
	bool directoryExists(const std::string &virtualPath) const;
	bool createDirectory(const std::string &virtualPath);
	bool writeBytes(const std::string &virtualPath, const std::vector<uint8> &bytes);
	bool writeString(const std::string &virtualPath, const std::string &text);
	bool removePath(const std::string &virtualPath, bool recursive = true);
	bool movePath(const std::string &oldVirtualPath, const std::string &newVirtualPath);
	bool copyPath(const std::string &srcVirtualPath, const std::string &dstVirtualPath);

	/// Normalizes virtual paths to forward-slash clean relative form
	static std::string normalizePath(const std::string &path);
	/// Validates that path contains no '..', drive letters, NULs, or illegal traversal
	static bool isSafeRelativePath(const std::string &virtualPath, bool allowEmptyRoot = false);

  private:
	IEditableVfsMount *topWritableMount() const;
	std::vector<std::unique_ptr<IVfsMount>> mounts_;
};

}

#endif
