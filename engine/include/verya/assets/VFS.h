#ifndef CLASS_VERYA_VFS
#define CLASS_VERYA_VFS

#include <verya/core/Types.h>
#include <memory>
#include <string>
#include <vector>

namespace verya {

/// Abstract filesystem mount (DirectoryMount in Editor, ArchiveMount .vpak in Exported Runtime)
class IVfsMount
{
  public:
	virtual ~IVfsMount() = default;
	virtual bool exists(const std::string &virtualPath) const = 0;
	virtual bool readBytes(const std::string &virtualPath, std::vector<uint8> &outBytes) const = 0;
	virtual std::vector<std::string> listFiles(const std::string &prefix = "") const = 0;
};

/// Mounts a host OS directory (used in Editor and unexported dev runs)
class DirectoryMount final : public IVfsMount
{
  public:
	explicit DirectoryMount(const std::string &rootDir);

	bool exists(const std::string &virtualPath) const override;
	bool readBytes(const std::string &virtualPath, std::vector<uint8> &outBytes) const override;
	std::vector<std::string> listFiles(const std::string &prefix = "") const override;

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

	/// Normalizes virtual paths to forward-slash lowercase-clean relative form
	static std::string normalizePath(const std::string &path);

  private:
	std::vector<std::unique_ptr<IVfsMount>> mounts_;
};

}

#endif
