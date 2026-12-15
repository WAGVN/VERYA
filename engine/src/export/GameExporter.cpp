#include <verya/export/GameExporter.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/PakArchive.h>
#include <verya/core/Log.h>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef _WIN32
	#include <windows.h>
#endif

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

std::string GameExporter::locateRuntimeExecutable()
{
#ifdef _WIN32
	char buf[MAX_PATH] = {};
	const DWORD len = GetModuleFileNameA(nullptr, buf, MAX_PATH);
	if (len > 0)
	{
		const std::filesystem::path exeDir = std::filesystem::path(buf).parent_path();
		const std::filesystem::path candidate = exeDir / "verya_runtime.exe";
		if (std::filesystem::exists(candidate))
			return candidate.string();
	}
#endif
	if (std::filesystem::exists("build/bin/Debug/verya_runtime.exe"))
		return "build/bin/Debug/verya_runtime.exe";
	if (std::filesystem::exists("build/bin/Release/verya_runtime.exe"))
		return "build/bin/Release/verya_runtime.exe";
	return "";
}

ExportResult GameExporter::exportProject(const ExportConfig &config)
{
	ExportResult res;
	if (config.projectDir.empty() || config.outputDir.empty())
	{
		res.errorMessage = "Project directory and output directory are required";
		return res;
	}

	std::error_code ec;
	const std::filesystem::path projRoot(config.projectDir);
	if (!std::filesystem::exists(projRoot, ec))
	{
		res.errorMessage = "Project directory does not exist: " + config.projectDir;
		return res;
	}

	const std::string runtimeSrc = config.runtimeBinaryPath.empty() ? locateRuntimeExecutable() : config.runtimeBinaryPath;
	if (runtimeSrc.empty() || !std::filesystem::exists(runtimeSrc, ec))
	{
		res.errorMessage = "Could not locate verya_runtime.exe";
		return res;
	}

	// Scan project directory to ensure every asset has a .meta UUID sidecar
	AssetDatabase db;
	db.scanDirectory(config.projectDir);

	std::vector<PakBuildInput> pakEntries;
	for (const auto &entry : std::filesystem::recursive_directory_iterator(projRoot, ec))
	{
		if (!entry.is_regular_file(ec))
			continue;

		const std::string rel = VFS::normalizePath(std::filesystem::relative(entry.path(), projRoot, ec).generic_string());
		// Skip build/export artifacts if inside project
		if (rel.rfind("dist/", 0) == 0 || rel.rfind("build/", 0) == 0)
			continue;

		std::ifstream in(entry.path(), std::ios::in | std::ios::binary | std::ios::ate);
		if (!in.is_open())
			continue;
		const std::streamsize sz = in.tellg();
		in.seekg(0, std::ios::beg);
		std::vector<uint8> bytes(sz > 0 ? static_cast<size_t>(sz) : 0);
		if (sz > 0)
			in.read(reinterpret_cast<char *>(bytes.data()), sz);

		PakBuildInput pbi;
		pbi.virtualPath = rel;
		pbi.uuid = db.findUuidByPath(rel);
		if (!pbi.uuid.isValid())
			pbi.uuid = UUID::fromSeed(rel);
		pbi.bytes = std::move(bytes);
		pbi.compress = config.compressAssets;
		pakEntries.push_back(std::move(pbi));
	}

	const std::filesystem::path outDir(config.outputDir);
	std::filesystem::create_directories(outDir, ec);

	const std::string exeName = config.executableName.empty() ? "VeryaGame" : config.executableName;
	const std::filesystem::path outExe = outDir / (exeName + ".exe");
	const std::filesystem::path outPak = outDir / "game.vpak";
	const std::filesystem::path outCfg = outDir / "verya_game.json";

	if (!PakArchive::writeArchive(outPak.string(), pakEntries))
	{
		res.errorMessage = "Failed to write game.vpak";
		return res;
	}

	if (!std::filesystem::copy_file(runtimeSrc, outExe, std::filesystem::copy_options::overwrite_existing, ec))
	{
		res.errorMessage = "Failed to copy runtime binary: " + ec.message();
		return res;
	}

	// Copy or write game launch manifest
	nlohmann::json cfgJson;
	const std::filesystem::path srcProjCfg = projRoot / "project.vproj";
	if (std::filesystem::exists(srcProjCfg, ec))
	{
		std::ifstream pin(srcProjCfg);
		try
		{
			pin >> cfgJson;
		}
		catch (...)
		{
		}
	}
	if (!cfgJson.is_object())
		cfgJson = nlohmann::json::object();
	cfgJson["formatVersion"] = PROJECT_FORMAT_VERSION;
	cfgJson["name"] = exeName;
	cfgJson["pakFile"] = "game.vpak";
	if (!cfgJson.contains("startScene"))
		cfgJson["startScene"] = "scenes/main.vscene";

	std::ofstream cfgOut(outCfg, std::ios::out | std::ios::binary);
	const std::string cfgStr = cfgJson.dump(2) + "\n";
	cfgOut.write(cfgStr.data(), static_cast<std::streamsize>(cfgStr.size()));

	res.success = true;
	res.executablePath = outExe.string();
	res.pakPath = outPak.string();
	res.configPath = outCfg.string();
	res.packedAssetCount = static_cast<uint32>(pakEntries.size());
	VERYA_LOG_INFO("Exporter", "Exported ", res.packedAssetCount, " assets to ", outDir.string());
	return res;
}

}
