#include <verya/export/GameExporter.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/PakArchive.h>
#include <verya/core/Log.h>
#include <verya/platform/Paths.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace verya {

namespace {

std::string toLowerAscii(std::string s)
{
	for (char &c : s)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

bool shouldExcludePath(const std::string &rel)
{
	const std::string low = toLowerAscii(rel);
	static const char *BLACKLIST_PREFIXES[] = {
		".git/", ".github/", ".agents/", ".vs/", ".idea/", "build/", "dist/", "logs/", ".cache/"
	};
	for (const char *p : BLACKLIST_PREFIXES)
	{
		if (low.rfind(p, 0) == 0 || low.find(std::string("/") + p) != std::string::npos)
			return true;
	}

	const size_t slash = low.find_last_of('/');
	const std::string base = (slash == std::string::npos) ? low : low.substr(slash + 1);
	if (base == ".ds_store" || base == "imgui.ini" || base == "thumbs.db")
		return true;

	static const char *BLACKLIST_EXTS[] = { ".pdb", ".log", ".tmp", ".ilk", ".exp", ".lib", ".obj" };
	for (const char *ext : BLACKLIST_EXTS)
	{
		const size_t elen = std::strlen(ext);
		if (low.size() >= elen && low.compare(low.size() - elen, elen, ext) == 0)
			return true;
	}
	return false;
}

bool isWhitelistedProjectPath(const std::string &rel)
{
	const std::string low = toLowerAscii(rel);
	static const char *WHITELIST_PREFIXES[] = {
		"assets/", "scenes/", "scripts/", "prefabs/", "locales/", "shaders/"
	};
	for (const char *p : WHITELIST_PREFIXES)
	{
		if (low.rfind(p, 0) == 0)
			return true;
	}
	return (low == "project.vproj" || low == "project.vproj.meta");
}

void collectJsonAssetRefs(const nlohmann::json &node, std::vector<std::pair<std::string, std::string>> &outRefs)
{
	if (node.is_object())
	{
		if (node.contains("pathHint"))
		{
			std::string pathHint;
			std::string uuidStr;
			if (node["pathHint"].is_string())
				pathHint = VFS::normalizePath(node["pathHint"].get<std::string>());
			if (node.contains("uuid") && node["uuid"].is_string())
				uuidStr = node["uuid"].get<std::string>();
			if (!pathHint.empty() || (!uuidStr.empty() && uuidStr != "00000000-0000-0000-0000-000000000000"))
				outRefs.emplace_back(std::move(pathHint), std::move(uuidStr));
		}
		for (auto it = node.begin(); it != node.end(); ++it)
			collectJsonAssetRefs(it.value(), outRefs);
	}
	else if (node.is_array())
	{
		for (const auto &el : node)
			collectJsonAssetRefs(el, outRefs);
	}
}

} // namespace

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

std::string GameExporter::locateRuntimeExecutable()
{
	std::error_code ec;
	const std::filesystem::path exeCandidate = Paths::executableDir() / L"verya_runtime.exe";
	if (std::filesystem::exists(exeCandidate, ec))
		return Paths::toUtf8(exeCandidate);

	if (std::filesystem::exists("build/bin/Release/verya_runtime.exe", ec))
		return "build/bin/Release/verya_runtime.exe";
	if (std::filesystem::exists("build/bin/Debug/verya_runtime.exe", ec))
		return "build/bin/Debug/verya_runtime.exe";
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
	const std::filesystem::path projRoot = Paths::fromUtf8(config.projectDir);
	if (!std::filesystem::exists(projRoot, ec))
	{
		res.errorMessage = "Project directory does not exist: " + config.projectDir;
		return res;
	}

	const std::string runtimeSrcStr = config.runtimeBinaryPath.empty() ? locateRuntimeExecutable() : config.runtimeBinaryPath;
	const std::filesystem::path runtimeSrc = Paths::fromUtf8(runtimeSrcStr);
	if (runtimeSrcStr.empty() || !std::filesystem::exists(runtimeSrc, ec))
	{
		res.errorMessage = "Could not locate verya_runtime.exe";
		return res;
	}

	// Parse project.vproj if present
	nlohmann::json cfgJson = nlohmann::json::object();
	const std::filesystem::path srcProjCfg = projRoot / L"project.vproj";
	if (std::filesystem::exists(srcProjCfg, ec))
	{
		try
		{
			std::ifstream pin(srcProjCfg, std::ios::in | std::ios::binary);
			pin >> cfgJson;
			if (!cfgJson.is_object())
			{
				res.errorMessage = "Invalid project.vproj (expected JSON object)";
				return res;
			}
		}
		catch (const std::exception &ex)
		{
			res.errorMessage = std::string("Failed to parse project.vproj: ") + ex.what();
			return res;
		}
	}

	// Scan project directory to ensure every asset has a .meta UUID sidecar
	AssetDatabase db;
	db.scanDirectory(config.projectDir);

	std::vector<PakBuildInput> pakEntries;
	for (const auto &entry : std::filesystem::recursive_directory_iterator(projRoot, ec))
	{
		if (!entry.is_regular_file(ec))
			continue;

		const std::string rel = VFS::normalizePath(Paths::toUtf8(std::filesystem::relative(entry.path(), projRoot, ec).generic_wstring()));
		if (rel.empty() || shouldExcludePath(rel) || !isWhitelistedProjectPath(rel))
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

	// Deterministic archive ordering
	std::sort(pakEntries.begin(), pakEntries.end(), [](const PakBuildInput &a, const PakBuildInput &b) {
		return a.virtualPath < b.virtualPath;
	});

	const std::string startScene = VFS::normalizePath(cfgJson.value("startScene", std::string("scenes/main.vscene")));

	if (config.validateReferences)
	{
		std::unordered_set<std::string> packedPaths;
		packedPaths.reserve(pakEntries.size());
		for (const auto &pbi : pakEntries)
			packedPaths.insert(pbi.virtualPath);

		std::vector<std::string> missingItems;
		if (packedPaths.find(startScene) == packedPaths.end())
			missingItems.push_back("startScene: " + startScene);

		for (const auto &pbi : pakEntries)
		{
			const bool isScene = (pbi.virtualPath.size() >= 7 && pbi.virtualPath.compare(pbi.virtualPath.size() - 7, 7, ".vscene") == 0);
			const bool isPrefab = (pbi.virtualPath.size() >= 8 && pbi.virtualPath.compare(pbi.virtualPath.size() - 8, 8, ".vprefab") == 0);
			if (!isScene && !isPrefab)
				continue;

			try
			{
				const nlohmann::json doc = nlohmann::json::parse(pbi.bytes.begin(), pbi.bytes.end());
				std::vector<std::pair<std::string, std::string>> refs;
				collectJsonAssetRefs(doc, refs);
				for (const auto &rf : refs)
				{
					bool found = false;
					if (!rf.second.empty())
					{
						const UUID id = UUID::fromString(rf.second);
						if (id.isValid() && db.findByUuid(id) != nullptr)
						{
							const std::string resolved = db.resolvePath(AssetRef{ id, rf.first });
							if (packedPaths.find(resolved) != packedPaths.end())
								found = true;
						}
					}
					if (!found && !rf.first.empty() && packedPaths.find(rf.first) != packedPaths.end())
						found = true;

					if (!found)
					{
						const std::string label = !rf.first.empty() ? rf.first : rf.second;
						missingItems.push_back(pbi.virtualPath + " -> " + label);
					}
				}
			}
			catch (const std::exception &ex)
			{
				missingItems.push_back(pbi.virtualPath + " (invalid JSON: " + ex.what() + ")");
			}
		}

		if (!missingItems.empty())
		{
			std::ostringstream errOss;
			errOss << "Export validation failed (" << missingItems.size() << " missing/invalid item(s)): ";
			for (size_t i = 0; i < missingItems.size(); ++i)
			{
				if (i > 0)
					errOss << "; ";
				errOss << missingItems[i];
			}
			res.errorMessage = errOss.str();
			VERYA_LOG_ERROR("Exporter", res.errorMessage);
			return res;
		}
	}

	const std::filesystem::path outDir = Paths::fromUtf8(config.outputDir);
	const std::filesystem::path outParent = outDir.parent_path();
	if (!outParent.empty())
		std::filesystem::create_directories(outParent, ec);

	const auto stamp = std::chrono::duration_cast<std::chrono::microseconds>(
	                       std::chrono::steady_clock::now().time_since_epoch())
	                       .count();
	const std::filesystem::path stageDir = (outParent.empty() ? std::filesystem::current_path(ec) : outParent) /
	    (outDir.filename().wstring() + L"_staging_" + std::to_wstring(stamp));
	std::filesystem::remove_all(stageDir, ec);
	std::filesystem::create_directories(stageDir, ec);

	auto cleanupStaging = [&]() {
		std::error_code rmEc;
		std::filesystem::remove_all(stageDir, rmEc);
	};

	const std::string exeName = config.executableName.empty() ? "VeryaGame" : config.executableName;
	const std::filesystem::path stageExe = stageDir / Paths::fromUtf8(exeName + ".exe");
	const std::filesystem::path stagePak = stageDir / L"game.vpak";
	const std::filesystem::path stageCfg = stageDir / L"verya_game.json";

	if (!PakArchive::writeArchive(Paths::toUtf8(stagePak), pakEntries))
	{
		cleanupStaging();
		res.errorMessage = "Failed to write game.vpak";
		return res;
	}

	if (!std::filesystem::copy_file(runtimeSrc, stageExe, std::filesystem::copy_options::overwrite_existing, ec))
	{
		cleanupStaging();
		res.errorMessage = "Failed to copy runtime binary: " + ec.message();
		return res;
	}

	cfgJson["formatVersion"] = PROJECT_FORMAT_VERSION;
	cfgJson["engineVersion"] = "0.2.0";
	cfgJson["name"] = exeName;
	cfgJson["pakFile"] = "game.vpak";
	cfgJson["startScene"] = startScene;

	{
		std::ofstream cfgOut(stageCfg, std::ios::out | std::ios::binary);
		const std::string cfgStr = cfgJson.dump(2) + "\n";
		cfgOut.write(cfgStr.data(), static_cast<std::streamsize>(cfgStr.size()));
		if (!cfgOut.good())
		{
			cleanupStaging();
			res.errorMessage = "Failed to write verya_game.json";
			return res;
		}
	}

	// Swap staged output into outDir atomically
	const std::filesystem::path backupDir = (outParent.empty() ? std::filesystem::current_path(ec) : outParent) /
	    (outDir.filename().wstring() + L"_backup_" + std::to_wstring(stamp));
	bool movedOldToBackup = false;
	if (std::filesystem::exists(outDir, ec))
	{
		std::filesystem::remove_all(backupDir, ec);
		std::filesystem::rename(outDir, backupDir, ec);
		if (ec)
		{
			cleanupStaging();
			res.errorMessage = "Failed to prepare output directory: " + ec.message();
			return res;
		}
		movedOldToBackup = true;
	}

	std::filesystem::rename(stageDir, outDir, ec);
	if (ec)
	{
		if (movedOldToBackup)
		{
			std::error_code restoreEc;
			std::filesystem::rename(backupDir, outDir, restoreEc);
		}
		cleanupStaging();
		res.errorMessage = "Failed to finalize output directory: " + ec.message();
		return res;
	}
	if (movedOldToBackup)
		std::filesystem::remove_all(backupDir, ec);

	const std::filesystem::path finalExe = outDir / Paths::fromUtf8(exeName + ".exe");
	const std::filesystem::path finalPak = outDir / L"game.vpak";
	const std::filesystem::path finalCfg = outDir / L"verya_game.json";

	res.success = true;
	res.executablePath = Paths::toUtf8(finalExe);
	res.pakPath = Paths::toUtf8(finalPak);
	res.configPath = Paths::toUtf8(finalCfg);
	res.packedAssetCount = static_cast<uint32>(pakEntries.size());
	VERYA_LOG_INFO("Exporter", "Exported ", res.packedAssetCount, " assets deterministically to ", Paths::toUtf8(outDir));
	return res;
}

}
