#include <verya/editor/CliRunner.h>
#include <verya/editor/EditorLuaAPI.h>
#include <verya/core/Log.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void CliRunner::printHelp()
{
	std::cout << "Verya 2D Engine CLI (verya_cli)\n"
	          << "Commands:\n"
	          << "  project new <dir> [--name <Title>]\n"
	          << "  project delete <dir>\n"
	          << "  asset scan <projectDir>\n"
	          << "  asset import <projectDir> <sourceFile> [--subdir <dir>]\n"
	          << "  asset rename <projectDir> <oldVirtualPath> <newName>\n"
	          << "  fs ls|mkdir|touch|mv|cp|rm <projectDir> <args...>\n"
	          << "  scene new <projectDir> <scenePath> [--name <SceneName>]\n"
	          << "  scene rename <projectDir> <scenePath> --name <NewName>\n"
	          << "  entity create <projectDir> <scenePath> --name <Name>\n"
	          << "  entity active <projectDir> <scenePath> --entity <Name> --active <0|1>\n"
	          << "  entity type <projectDir> <scenePath> --entity <Name> --type <Preset>\n"
	          << "  component set <projectDir> <scenePath> --entity <Name> --type <Type> --json <Json>\n"
	          << "  script <projectDirOrEmpty> <script.lua>\n"
	          << "  batch <projectDir> <commands.json>\n"
	          << "  export <projectDir> --out <distDir> [--name <ExeName>]\n";
}

int CliRunner::run(int argc, char **argv)
{
	std::vector<std::string> args;
	for (int i = 1; i < argc; ++i)
		args.emplace_back(argv[i]);
	return runArgs(args);
}

int CliRunner::runArgs(const std::vector<std::string> &args)
{
	if (args.empty() || args[0] == "--help" || args[0] == "-h")
	{
		printHelp();
		return 0;
	}

	EditorSession session;

	auto getFlag = [&](const std::string &flag, const std::string &def = "") -> std::string {
		for (size_t i = 0; i + 1 < args.size(); ++i)
		{
			if (args[i] == flag)
				return args[i + 1];
		}
		return def;
	};

	const std::string &cmd = args[0];

	if (cmd == "project" && args.size() >= 3 && args[1] == "new")
	{
		const std::string name = getFlag("--name", "VeryaGame");
		return session.createProject(args[2], name) ? 0 : 1;
	}

	if (cmd == "project" && args.size() >= 3 && args[1] == "delete")
	{
		const ProjectDeleteResult r = session.deleteProject(args[2]);
		if (!r.success)
		{
			VERYA_LOG_ERROR("CLI", r.errorMessage);
			return 1;
		}
		return 0;
	}

	if (cmd == "asset" && args.size() >= 3 && args[1] == "scan")
	{
		if (!session.openProject(args[2]))
			return 1;
		const size_t n = session.scanAssets();
		VERYA_LOG_INFO("CLI", "Scanned ", n, " assets");
		return 0;
	}

	if (cmd == "asset" && args.size() >= 4 && args[1] == "import")
	{
		if (!session.openProject(args[2]))
			return 1;
		const std::string subdir = getFlag("--subdir", "");
		const AssetImportResult r = session.importAsset(args[3], subdir);
		if (!r.success)
		{
			VERYA_LOG_ERROR("CLI", r.errorMessage);
			return 1;
		}
		return 0;
	}

	if (cmd == "asset" && args.size() >= 5 && args[1] == "rename")
	{
		if (!session.openProject(args[2]))
			return 1;
		const AssetRenameResult r = session.renameAsset(args[3], args[4]);
		if (!r.success)
		{
			VERYA_LOG_ERROR("CLI", r.errorMessage);
			return 1;
		}
		return 0;
	}

	if (cmd == "fs" && args.size() >= 3)
	{
		const std::string &sub = args[1];
		if (!session.openProject(args[2]))
			return 1;
		if (sub == "ls")
		{
			const std::string dir = (args.size() >= 4) ? args[3] : "";
			for (const VfsDirEntry &e : session.vfs().listDirectory(dir))
				std::cout << (e.isDirectory ? "[D] " : "[F] ") << e.virtualPath << "\n";
			return 0;
		}
		if (sub == "mkdir" && args.size() >= 4)
			return session.createFolder(args[3]).success ? 0 : 1;
		if (sub == "touch" && args.size() >= 4)
			return session.createFile(args[3], getFlag("--content", "")).success ? 0 : 1;
		if (sub == "mv" && args.size() >= 5)
			return session.movePath(args[3], args[4]).success ? 0 : 1;
		if (sub == "cp" && args.size() >= 5)
			return session.copyPath(args[3], args[4]).success ? 0 : 1;
		if (sub == "rm" && args.size() >= 4)
			return session.deletePath(args[3]).success ? 0 : 1;
		return 1;
	}

	if (cmd == "scene" && args.size() >= 4 && args[1] == "new")
	{
		if (!session.openProject(args[2]))
			return 1;
		session.newScene(getFlag("--name", "NewScene"));
		return session.saveScene(args[3]) ? 0 : 1;
	}

	if (cmd == "scene" && args.size() >= 4 && args[1] == "rename")
	{
		if (!session.openProject(args[2]) || !session.loadScene(args[3]))
			return 1;
		const std::string newName = getFlag("--name");
		if (newName.empty() || !session.renameScene(newName))
			return 1;
		return session.saveScene(args[3]) ? 0 : 1;
	}

	if (cmd == "entity" && args.size() >= 4 && args[1] == "create")
	{
		if (!session.openProject(args[2]) || !session.loadScene(args[3]))
			return 1;
		const std::string name = getFlag("--name", "Entity");
		const Entity e = session.createEntity(name);
		return (e.isValid() && session.saveScene(args[3])) ? 0 : 1;
	}

	if (cmd == "entity" && args.size() >= 4 && args[1] == "active")
	{
		if (!session.openProject(args[2]) || !session.loadScene(args[3]))
			return 1;
		const Entity e = session.scene().findByName(getFlag("--entity"));
		if (!e.isValid())
			return 1;
		const bool act = (getFlag("--active", "1") != "0");
		return (session.setEntityActive(e, act) && session.saveScene(args[3])) ? 0 : 1;
	}

	if (cmd == "entity" && args.size() >= 4 && args[1] == "type")
	{
		if (!session.openProject(args[2]) || !session.loadScene(args[3]))
			return 1;
		const Entity e = session.scene().findByName(getFlag("--entity"));
		const std::string preset = getFlag("--type");
		if (!e.isValid() || preset.empty())
			return 1;
		return (session.changeEntityType(e, preset) && session.saveScene(args[3])) ? 0 : 1;
	}

	if (cmd == "component" && args.size() >= 4 && args[1] == "set")
	{
		if (!session.openProject(args[2]) || !session.loadScene(args[3]))
			return 1;
		const std::string entName = getFlag("--entity");
		const std::string compType = getFlag("--type");
		const std::string jsonStr = getFlag("--json", "{}");
		const Entity e = session.scene().findByName(entName);
		if (!e.isValid())
		{
			VERYA_LOG_ERROR("CLI", "Entity not found: ", entName);
			return 1;
		}
		try
		{
			const nlohmann::json fields = nlohmann::json::parse(jsonStr);
			if (!session.setComponent(e, compType, fields))
				return 1;
		}
		catch (const std::exception &ex)
		{
			VERYA_LOG_ERROR("CLI", "Invalid JSON: ", ex.what());
			return 1;
		}
		return session.saveScene(args[3]) ? 0 : 1;
	}

	if (cmd == "script" && args.size() >= 3)
	{
		if (args[1] != "-" && !args[1].empty())
		{
			if (!session.openProject(args[1]))
				session.createProject(args[1], "ScriptProject");
		}
		std::string err;
		if (!EditorLuaRunner::executeFile(session, args[2], err))
		{
			VERYA_LOG_ERROR("CLI", "Lua automation failed: ", err);
			return 1;
		}
		return 0;
	}

	if (cmd == "batch" && args.size() >= 3)
	{
		if (!session.openProject(args[1]))
			return 1;
		try
		{
			std::ifstream in(args[2]);
			nlohmann::json batch;
			in >> batch;
			if (!batch.is_array())
				return 1;
			for (const auto &op : batch)
			{
				const std::string opType = op.value("op", "");
				if (opType == "scene_load")
					session.loadScene(op.value("scene", ""));
				else if (opType == "scene_save")
					session.saveScene(op.value("scene", ""));
				else if (opType == "entity_create")
					session.createEntity(op.value("name", "Entity"));
				else if (opType == "component_set")
				{
					const Entity e = session.scene().findByName(op.value("entity", ""));
					if (e.isValid())
						session.setComponent(e, op.value("type", ""), op.value("fields", nlohmann::json::object()));
				}
				else if (opType == "export")
				{
					session.exportGame(op.value("out", "dist"), op.value("name", ""));
				}
			}
			return 0;
		}
		catch (const std::exception &ex)
		{
			VERYA_LOG_ERROR("CLI", "Batch failed: ", ex.what());
			return 1;
		}
	}

	if (cmd == "export" && args.size() >= 2)
	{
		if (!session.openProject(args[1]))
			return 1;
		const std::string outDir = getFlag("--out", "dist");
		const std::string exeName = getFlag("--name", "");
		const ExportResult res = session.exportGame(outDir, exeName);
		if (!res.success)
		{
			VERYA_LOG_ERROR("CLI", "Export failed: ", res.errorMessage);
			return 1;
		}
		return 0;
	}

	printHelp();
	return 1;
}

}
