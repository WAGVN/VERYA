#include <verya/editor/EditorSession.h>
#include <verya/core/ActionHistory.h>
#include <verya/core/Log.h>
#include <verya/ecs/Prefab.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/graphics/Animation.h>
#include <verya/graphics/ParallaxLayer.h>
#include <verya/graphics/Shadow2D.h>
#include <filesystem>
#include <fstream>

namespace verya {

namespace {

class CreateEntityCmd final : public IEditorCommand
{
  public:
	CreateEntityCmd(Scene &scene, const std::string &name, Entity parent)
	    : scene_(scene), name_(name), parent_(parent)
	{
	}

	bool execute() override
	{
		if (snapshot_.is_null())
		{
			created_ = scene_.createEntity(name_, parent_);
			snapshot_ = SceneSerializer::serializeEntity(scene_.registry(), created_);
			uuid_ = scene_.registry().get<TagComponent>(created_).uuid;
		}
		else
		{
			created_ = SceneSerializer::deserializeEntity(scene_.registry(), snapshot_, false);
			if (parent_.isValid() && scene_.registry().isAlive(parent_))
				scene_.setParent(created_, parent_);
		}
		return created_.isValid();
	}

	bool undo() override
	{
		const Entity target = scene_.findByUUID(uuid_);
		if (!target.isValid())
			return false;
		scene_.destroyEntity(target);
		return true;
	}

	std::string description() const override { return "CreateEntity(" + name_ + ")"; }
	Entity created() const { return created_; }

  private:
	Scene &scene_;
	std::string name_;
	Entity parent_;
	Entity created_ = INVALID_ENTITY;
	UUID uuid_;
	nlohmann::json snapshot_;
};

class DeleteEntityCmd final : public IEditorCommand
{
  public:
	DeleteEntityCmd(Scene &scene, Entity entity)
	    : scene_(scene), uuid_(scene.registry().get<TagComponent>(entity).uuid)
	{
		snapshot_ = SceneSerializer::serializeEntity(scene_.registry(), entity);
		if (const auto *h = scene_.registry().tryGet<HierarchyComponent>(entity))
			parentUuid_ = h->parentUuid;
	}

	bool execute() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid())
			return false;
		scene_.destroyEntity(e);
		return true;
	}

	bool undo() override
	{
		const Entity restored = SceneSerializer::deserializeEntity(scene_.registry(), snapshot_, false);
		if (!restored.isValid())
			return false;
		if (parentUuid_.isValid())
		{
			const Entity p = scene_.findByUUID(parentUuid_);
			if (p.isValid())
				scene_.setParent(restored, p);
		}
		return true;
	}

	std::string description() const override { return "DeleteEntity(" + uuid_.toString() + ")"; }

  private:
	Scene &scene_;
	UUID uuid_;
	UUID parentUuid_;
	nlohmann::json snapshot_;
};

class SetComponentCmd final : public IEditorCommand
{
  public:
	SetComponentCmd(Scene &scene, Entity entity, const std::string &typeName, const nlohmann::json &newFields)
	    : scene_(scene), uuid_(scene.registry().get<TagComponent>(entity).uuid), typeName_(typeName), newFields_(newFields)
	{
		hadBefore_ = SceneSerializer::serializeComponentByName(scene_.registry(), entity, typeName_, prevFields_);
	}

	bool execute() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid())
			return false;
		return SceneSerializer::deserializeComponentByName(scene_.registry(), e, typeName_, newFields_);
	}

	bool undo() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid())
			return false;
		if (hadBefore_)
			return SceneSerializer::deserializeComponentByName(scene_.registry(), e, typeName_, prevFields_);
		return SceneSerializer::removeComponentByName(scene_.registry(), e, typeName_);
	}

	std::string description() const override { return "SetComponent(" + typeName_ + ")"; }

  private:
	Scene &scene_;
	UUID uuid_;
	std::string typeName_;
	nlohmann::json newFields_;
	nlohmann::json prevFields_;
	bool hadBefore_ = false;
};

class RemoveComponentCmd final : public IEditorCommand
{
  public:
	RemoveComponentCmd(Scene &scene, Entity entity, const std::string &typeName)
	    : scene_(scene), uuid_(scene.registry().get<TagComponent>(entity).uuid), typeName_(typeName)
	{
		hadBefore_ = SceneSerializer::serializeComponentByName(scene_.registry(), entity, typeName_, prevFields_);
	}

	bool execute() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid() || !hadBefore_)
			return false;
		return SceneSerializer::removeComponentByName(scene_.registry(), e, typeName_);
	}

	bool undo() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid() || !hadBefore_)
			return false;
		return SceneSerializer::deserializeComponentByName(scene_.registry(), e, typeName_, prevFields_);
	}

	std::string description() const override { return "RemoveComponent(" + typeName_ + ")"; }

  private:
	Scene &scene_;
	UUID uuid_;
	std::string typeName_;
	nlohmann::json prevFields_;
	bool hadBefore_ = false;
};

class RenameEntityCmd final : public IEditorCommand
{
  public:
	RenameEntityCmd(Scene &scene, Entity entity, const std::string &newName)
	    : scene_(scene), uuid_(scene.registry().get<TagComponent>(entity).uuid), newName_(newName)
	{
		oldName_ = scene_.registry().get<TagComponent>(entity).name;
	}

	bool execute() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid())
			return false;
		scene_.registry().get<TagComponent>(e).name = newName_;
		return true;
	}

	bool undo() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid())
			return false;
		scene_.registry().get<TagComponent>(e).name = oldName_;
		return true;
	}

	std::string description() const override { return "RenameEntity(" + oldName_ + "->" + newName_ + ")"; }

  private:
	Scene &scene_;
	UUID uuid_;
	std::string oldName_;
	std::string newName_;
};

class SetLightingCmd final : public IEditorCommand
{
  public:
	SetLightingCmd(Scene &scene, const LightingEnvironment &next)
	    : scene_(scene), prev_(scene.lighting()), next_(next)
	{
	}

	bool execute() override
	{
		scene_.lighting() = next_;
		return true;
	}

	bool undo() override
	{
		scene_.lighting() = prev_;
		return true;
	}

	std::string description() const override { return "SetLighting"; }

  private:
	Scene &scene_;
	LightingEnvironment prev_;
	LightingEnvironment next_;
};

class SetPostProcessCmd final : public IEditorCommand
{
  public:
	SetPostProcessCmd(Scene &scene, const PostProcessSettings &next)
	    : scene_(scene), prev_(scene.postProcess()), next_(next)
	{
	}

	bool execute() override
	{
		scene_.postProcess() = next_;
		return true;
	}

	bool undo() override
	{
		scene_.postProcess() = prev_;
		return true;
	}

	std::string description() const override { return "SetPostProcess"; }

  private:
	Scene &scene_;
	PostProcessSettings prev_;
	PostProcessSettings next_;
};

}

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

EditorSession::EditorSession()
{
	audio_.initialize(&vfs_);
	lua_.initialize();
	lua_.bindSubsystems(&scene_, &vfs_, &assetDb_, &input_, &physics_, &audio_, &particles_, nullptr);
}

EditorSession::~EditorSession()
{
	lua_.shutdown();
	audio_.shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool EditorSession::createProject(const std::string &projectDir, const std::string &projectName)
{
	std::error_code ec;
	const std::filesystem::path root(projectDir);
	std::filesystem::create_directories(root / "assets", ec);
	std::filesystem::create_directories(root / "scenes", ec);
	std::filesystem::create_directories(root / "prefabs", ec);
	std::filesystem::create_directories(root / "scripts", ec);

	projectDir_ = std::filesystem::absolute(root).string();
	projectName_ = projectName.empty() ? "VeryaProject" : projectName;
	currentScenePath_ = "scenes/main.vscene";

	nlohmann::json projJson;
	projJson["formatVersion"] = PROJECT_FORMAT_VERSION;
	projJson["name"] = projectName_;
	projJson["startScene"] = currentScenePath_;
	std::ofstream out(root / "project.vproj", std::ios::out | std::ios::binary);
	const std::string dump = projJson.dump(2) + "\n";
	out.write(dump.data(), static_cast<std::streamsize>(dump.size()));

	vfs_.clearMounts();
	vfs_.mount(std::make_unique<DirectoryMount>(projectDir_));
	hotReload_.initialize(projectDir_);
	newScene("MainScene");

	const Entity cam = createEntity("MainCamera");
	setComponent(cam, "Camera2D", nlohmann::json{
	                                  { "primary", true },
                                      { "zoom",    1.0f }
    });
	saveScene(currentScenePath_);
	commandBus_.clear();
	scanAssets();

	ActionHistory::instance().record("Project", "Created project " + projectName_);
	return true;
}

bool EditorSession::openProject(const std::string &projectDir)
{
	const std::filesystem::path root(projectDir);
	if (!std::filesystem::exists(root))
		return false;

	projectDir_ = std::filesystem::absolute(root).string();
	const std::filesystem::path projFile = root / "project.vproj";
	if (std::filesystem::exists(projFile))
	{
		try
		{
			std::ifstream in(projFile);
			nlohmann::json pj;
			in >> pj;
			projectName_ = pj.value("name", root.filename().string());
			currentScenePath_ = pj.value("startScene", "scenes/main.vscene");
		}
		catch (...)
		{
		}
	}

	vfs_.clearMounts();
	vfs_.mount(std::make_unique<DirectoryMount>(projectDir_));
	hotReload_.initialize(projectDir_);
	scanAssets();
	commandBus_.clear();

	const std::string fullScene = resolveProjectPath(currentScenePath_);
	if (std::filesystem::exists(fullScene))
		loadScene(currentScenePath_);
	else
		newScene("MainScene");

	ActionHistory::instance().record("Project", "Opened project " + projectDir_);
	return true;
}

size_t EditorSession::scanAssets()
{
	if (projectDir_.empty())
		return 0;
	return assetDb_.scanDirectory(projectDir_);
}

void EditorSession::newScene(const std::string &sceneName)
{
	stop();
	scene_.clear();
	scene_.setName(sceneName);
	commandBus_.clear();
	selectedEntity_ = INVALID_ENTITY;
}

bool EditorSession::loadScene(const std::string &relativeOrFullPath)
{
	stop();
	const std::string fullPath = resolveProjectPath(relativeOrFullPath);
	if (!SceneSerializer::loadFromFile(scene_, fullPath))
		return false;
	currentScenePath_ = VFS::normalizePath(relativeOrFullPath);
	commandBus_.clear();
	selectedEntity_ = INVALID_ENTITY;
	return true;
}

bool EditorSession::saveScene(const std::string &relativeOrFullPath)
{
	const std::string rel = relativeOrFullPath.empty() ? currentScenePath_ : relativeOrFullPath;
	const std::string fullPath = resolveProjectPath(rel);
	if (!SceneSerializer::saveToFile(scene_, fullPath))
		return false;
	currentScenePath_ = VFS::normalizePath(rel);
	scanAssets();
	ActionHistory::instance().record("Scene", "Saved " + currentScenePath_);
	return true;
}

Entity EditorSession::createEntity(const std::string &name, Entity parent)
{
	auto cmd = std::make_unique<CreateEntityCmd>(scene_, name, parent);
	CreateEntityCmd *raw = cmd.get();
	if (!commandBus_.execute(std::move(cmd)))
		return INVALID_ENTITY;
	selectedEntity_ = raw->created();
	return selectedEntity_;
}

bool EditorSession::deleteEntity(Entity entity)
{
	if (!scene_.registry().isAlive(entity))
		return false;
	if (selectedEntity_ == entity)
		selectedEntity_ = INVALID_ENTITY;
	return commandBus_.execute(std::make_unique<DeleteEntityCmd>(scene_, entity));
}

bool EditorSession::renameEntity(Entity entity, const std::string &newName)
{
	if (!scene_.registry().isAlive(entity))
		return false;
	return commandBus_.execute(std::make_unique<RenameEntityCmd>(scene_, entity, newName));
}

bool EditorSession::setEntityParent(Entity child, Entity newParent)
{
	if (!scene_.registry().isAlive(child))
		return false;
	scene_.setParent(child, newParent);
	ActionHistory::instance().record("EditorCommand", "SetParent");
	return true;
}

bool EditorSession::setComponent(Entity entity, const std::string &typeName, const nlohmann::json &fields)
{
	if (!scene_.registry().isAlive(entity))
		return false;
	return commandBus_.execute(std::make_unique<SetComponentCmd>(scene_, entity, typeName, fields));
}

bool EditorSession::removeComponent(Entity entity, const std::string &typeName)
{
	if (!scene_.registry().isAlive(entity))
		return false;
	return commandBus_.execute(std::make_unique<RemoveComponentCmd>(scene_, entity, typeName));
}

bool EditorSession::setLighting(const LightingEnvironment &lighting)
{
	return commandBus_.execute(std::make_unique<SetLightingCmd>(scene_, lighting));
}

bool EditorSession::setPostProcess(const PostProcessSettings &postProcess)
{
	return commandBus_.execute(std::make_unique<SetPostProcessCmd>(scene_, postProcess));
}

bool EditorSession::savePrefab(Entity rootEntity, const std::string &relativeOrFullPath)
{
	if (!scene_.registry().isAlive(rootEntity))
		return false;
	const std::string fullPath = resolveProjectPath(relativeOrFullPath);
	const bool ok = Prefab::saveSubtreeToFile(scene_, rootEntity, fullPath);
	if (ok)
		scanAssets();
	return ok;
}

Entity EditorSession::instantiatePrefab(const std::string &relativeOrFullPath, Entity parent)
{
	const std::string fullPath = resolveProjectPath(relativeOrFullPath);
	const Entity spawned = Prefab::instantiateFromFile(scene_, fullPath, parent);
	if (spawned.isValid())
		ActionHistory::instance().record("Prefab", "Instantiate " + relativeOrFullPath);
	return spawned;
}

bool EditorSession::undo()
{
	return commandBus_.undo();
}

bool EditorSession::redo()
{
	return commandBus_.redo();
}

void EditorSession::play()
{
	if (playState_ == PlayState::EDITING)
	{
		prePlaySceneSnapshot_ = SceneSerializer::serializeToString(scene_);
		physics_.clear();
		particles_.clear();
		clock_ = Time();
		lua_.shutdown();
		lua_.initialize();
		lua_.bindSubsystems(&scene_, &vfs_, &assetDb_, &input_, &physics_, &audio_, &particles_, &clock_);
		physics_.setContactCallback([this](const PhysicsContactEvent &ev) {
			if (scene_.registry().isAlive(ev.entityA))
				lua_.dispatchCollision(ev.entityA, ev.entityB, ev.isSensor, ev.began);
			if (scene_.registry().isAlive(ev.entityB))
				lua_.dispatchCollision(ev.entityB, ev.entityA, ev.isSensor, ev.began);
		});
		lua_.startSceneScripts();
	}
	playState_ = PlayState::PLAYING;
	ActionHistory::instance().record("Simulation", "Play");
}

void EditorSession::pause()
{
	if (playState_ == PlayState::PLAYING)
		playState_ = PlayState::PAUSED;
}

void EditorSession::stop()
{
	if (playState_ == PlayState::EDITING)
		return;
	playState_ = PlayState::EDITING;
	physics_.setContactCallback(nullptr);
	physics_.clear();
	particles_.clear();
	audio_.stopMusic(0.0f);
	lua_.shutdown();
	lua_.initialize();
	lua_.bindSubsystems(&scene_, &vfs_, &assetDb_, &input_, &physics_, &audio_, &particles_, &clock_);
	if (!prePlaySceneSnapshot_.empty())
	{
		SceneSerializer::deserializeFromString(scene_, prePlaySceneSnapshot_);
		prePlaySceneSnapshot_.clear();
	}
	selectedEntity_ = INVALID_ENTITY;
	ActionHistory::instance().record("Simulation", "Stop");
}

void EditorSession::stepSimulation(float dt)
{
	if (playState_ == PlayState::EDITING)
		play();

	clock_.tick();
	physics_.step(scene_, dt);
	lua_.fixedUpdate(dt);
	PseudoHeightSystem::update(scene_, dt);
	ParallaxSystem::update(scene_, dt);
	particles_.update(scene_, dt);
	lua_.update(dt);
	audio_.update(&scene_, dt);
}

ExportResult EditorSession::exportGame(const std::string &outputDir, const std::string &exeName)
{
	ExportConfig cfg;
	cfg.projectDir = projectDir_;
	cfg.outputDir = outputDir;
	cfg.executableName = exeName.empty() ? projectName_ : exeName;
	return GameExporter::exportProject(cfg);
}

std::string EditorSession::resolveProjectPath(const std::string &relativeOrFullPath) const
{
	const std::filesystem::path p(relativeOrFullPath);
	if (p.is_absolute() || projectDir_.empty())
		return relativeOrFullPath;
	return (std::filesystem::path(projectDir_) / p).lexically_normal().string();
}

}
