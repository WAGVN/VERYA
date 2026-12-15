#ifndef CLASS_VERYA_GAME_EXPORTER
#define CLASS_VERYA_GAME_EXPORTER

#include <verya/core/Types.h>
#include <string>

namespace verya {

struct ExportConfig
{
	std::string projectDir;
	std::string outputDir;
	std::string executableName = "VeryaGame";
	std::string runtimeBinaryPath; // Path to verya_runtime.exe; auto-located beside current exe if empty
	bool compressAssets = true;
	bool validateReferences = true;
};

struct ExportResult
{
	bool success = false;
	std::string executablePath;
	std::string pakPath;
	std::string configPath;
	uint32 packedAssetCount = 0;
	std::string errorMessage;
};

/// Packages a Verya project into a standalone distributable build (stripped runtime exe + game.vpak + manifest)
class GameExporter
{
  public:
	static ExportResult exportProject(const ExportConfig &config);
	static std::string locateRuntimeExecutable();
};

}

#endif
