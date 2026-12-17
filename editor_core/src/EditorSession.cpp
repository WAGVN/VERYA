#include <verya/editor/EditorSession.h>
#include <verya/core/ActionHistory.h>
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/ecs/Prefab.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/editor/EditorSettings.h>
#include <verya/graphics/Animation.h>
#include <verya/graphics/ParallaxLayer.h>
#include <verya/graphics/Shadow2D.h>
#include <verya/platform/Paths.h>
#include <algorithm>
#include <cctype>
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
			scene_.indexEntityUuid(created_, uuid_);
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
		scene_.indexEntityUuid(restored, uuid_);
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

class SetParentCmd final : public IEditorCommand
{
  public:
	SetParentCmd(Scene &scene, Entity child, Entity newParent)
	    : scene_(scene), childUuid_(scene.registry().get<TagComponent>(child).uuid)
	{
		if (const auto *h = scene_.registry().tryGet<HierarchyComponent>(child))
			oldParentUuid_ = h->parentUuid;
		if (newParent.isValid() && scene_.registry().isAlive(newParent))
			newParentUuid_ = scene_.registry().get<TagComponent>(newParent).uuid;
	}

	bool execute() override
	{
		const Entity child = scene_.findByUUID(childUuid_);
		if (!child.isValid())
			return false;
		const Entity nextParent = newParentUuid_.isValid() ? scene_.findByUUID(newParentUuid_) : INVALID_ENTITY;
		if (newParentUuid_.isValid() && !nextParent.isValid())
			return false;
		return scene_.setParent(child, nextParent);
	}

	bool undo() override
	{
		const Entity child = scene_.findByUUID(childUuid_);
		if (!child.isValid())
			return false;
		const Entity prevParent = oldParentUuid_.isValid() ? scene_.findByUUID(oldParentUuid_) : INVALID_ENTITY;
		return scene_.setParent(child, prevParent);
	}

	std::string description() const override { return "SetParent"; }

  private:
	Scene &scene_;
	UUID childUuid_;
	UUID oldParentUuid_;
	UUID newParentUuid_;
};

class InstantiatePrefabCmd final : public IEditorCommand
{
  public:
	InstantiatePrefabCmd(Scene &scene, const std::string &fullPath, Entity parent)
	    : scene_(scene), fullPath_(fullPath)
	{
		if (parent.isValid() && scene_.registry().isAlive(parent))
			parentUuid_ = scene_.registry().get<TagComponent>(parent).uuid;
	}

	bool execute() override
	{
		const Entity parent = parentUuid_.isValid() ? scene_.findByUUID(parentUuid_) : INVALID_ENTITY;
		if (subtreeSnapshot_.empty())
		{
			created_ = Prefab::instantiateFromFile(scene_, fullPath_, parent);
			if (!created_.isValid())
				return false;
			scene_.rebuildUuidIndex();
			if (const auto *tag = scene_.registry().tryGet<TagComponent>(created_))
				rootUuid_ = tag->uuid;
			subtreeSnapshot_ = Prefab::serializeSubtreeToString(scene_, created_);
			return true;
		}

		try
		{
			const nlohmann::json doc = nlohmann::json::parse(subtreeSnapshot_);
			if (!doc.contains("entities") || !doc["entities"].is_array() || doc["entities"].empty())
				return false;

			std::vector<std::pair<Entity, UUID>> createdWithParent;
			for (const auto &ej : doc["entities"])
			{
				const Entity e = SceneSerializer::deserializeEntity(scene_.registry(), ej, false);
				if (!e.isValid())
					continue;
				UUID pUuid;
				if (ej.contains("Hierarchy") && ej["Hierarchy"].is_object())
				{
					const std::string ps = ej["Hierarchy"].value("parentUuid", "");
					if (!ps.empty())
						pUuid = UUID::fromString(ps);
				}
				createdWithParent.emplace_back(e, pUuid);
			}
			scene_.rebuildUuidIndex();
			for (const auto &item : createdWithParent)
			{
				if (item.second.isValid())
				{
					const Entity p = scene_.findByUUID(item.second);
					if (p.isValid())
						scene_.setParent(item.first, p);
				}
			}
			created_ = scene_.findByUUID(rootUuid_);
			if (created_.isValid() && parent.isValid())
				scene_.setParent(created_, parent);
			return created_.isValid();
		}
		catch (...)
		{
			return false;
		}
	}

	bool undo() override
	{
		const Entity root = scene_.findByUUID(rootUuid_);
		if (!root.isValid())
			return false;
		scene_.destroyEntity(root);
		created_ = INVALID_ENTITY;
		return true;
	}

	std::string description() const override { return "InstantiatePrefab(" + fullPath_ + ")"; }
	Entity created() const { return created_; }

  private:
	Scene &scene_;
	std::string fullPath_;
	UUID parentUuid_;
	UUID rootUuid_;
	Entity created_ = INVALID_ENTITY;
	std::string subtreeSnapshot_;
};

class RenameSceneCmd final : public IEditorCommand
{
  public:
	RenameSceneCmd(Scene &scene, const std::string &newName)
	    : scene_(scene), oldName_(scene.name()), newName_(newName)
	{
	}

	bool execute() override
	{
		if (newName_.empty())
			return false;
		scene_.setName(newName_);
		return true;
	}

	bool undo() override
	{
		scene_.setName(oldName_);
		return true;
	}

	std::string description() const override { return "RenameScene(" + oldName_ + "->" + newName_ + ")"; }

  private:
	Scene &scene_;
	std::string oldName_;
	std::string newName_;
};

bool isSafeRelativeAssetPath(const std::string &norm)
{
	if (norm.empty() || norm.find(':') != std::string::npos || norm.find('\0') != std::string::npos)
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

bool hasIllegalFilenameChars(const std::string &name)
{
	if (name.empty())
		return true;
	for (unsigned char c : name)
	{
		if (c < 32 || c == '<' || c == '>' || c == ':' || c == '"' || c == '|' || c == '?' || c == '*')
			return true;
	}
	return false;
}

std::string defaultSubdirForAsset(const std::string &filePath)
{
	const AssetType type = AssetMeta::inferTypeFromExtension(filePath);
	switch (type)
	{
		case AssetType::TEXTURE: return "assets/textures";
		case AssetType::AUDIO: return "assets/audio";
		case AssetType::SCRIPT: return "scripts";
		case AssetType::SCENE: return "scenes";
		case AssetType::PREFAB: return "prefabs";
		case AssetType::TILEMAP: return "assets/tilemaps";
		case AssetType::FONT: return "assets/fonts";
		case AssetType::ATLAS: return "assets/animations";
		default: break;
	}
	return "assets";
}

class ImportAssetCmd final : public IEditorCommand
{
  public:
	ImportAssetCmd(EditorSession &session, std::string virtualPath, std::string fullDstPath, std::vector<uint8> payload)
	    : session_(session), virtualPath_(std::move(virtualPath)), fullDstPath_(std::move(fullDstPath)), payload_(std::move(payload))
	{
	}

	bool execute() override
	{
		std::error_code ec;
		const std::filesystem::path dstPath = Paths::fromUtf8(fullDstPath_);
		if (dstPath.has_parent_path())
			std::filesystem::create_directories(dstPath.parent_path(), ec);

		if (firstRun_ && std::filesystem::exists(dstPath, ec))
			return false;

		std::ofstream out(dstPath, std::ios::out | std::ios::binary | std::ios::trunc);
		if (!out.is_open())
			return false;
		if (!payload_.empty())
			out.write(reinterpret_cast<const char *>(payload_.data()), static_cast<std::streamsize>(payload_.size()));
		out.close();

		if (!metaSnapshot_.empty())
		{
			std::ofstream metaOut(dstPath.wstring() + L".meta", std::ios::out | std::ios::binary | std::ios::trunc);
			if (metaOut.is_open())
				metaOut.write(metaSnapshot_.data(), static_cast<std::streamsize>(metaSnapshot_.size()));
		}

		session_.scanAssets();
		if (metaSnapshot_.empty())
		{
			std::ifstream metaIn(dstPath.wstring() + L".meta", std::ios::in | std::ios::binary);
			if (metaIn.is_open())
				metaSnapshot_.assign((std::istreambuf_iterator<char>(metaIn)), std::istreambuf_iterator<char>());
		}
		firstRun_ = false;
		return true;
	}

	bool undo() override
	{
		std::error_code ec;
		const std::filesystem::path dstPath = Paths::fromUtf8(fullDstPath_);
		std::filesystem::remove(dstPath, ec);
		std::filesystem::remove(std::filesystem::path(dstPath.wstring() + L".meta"), ec);
		session_.scanAssets();
		return true;
	}

	std::string description() const override { return "ImportAsset(" + virtualPath_ + ")"; }

  private:
	EditorSession &session_;
	std::string virtualPath_;
	std::string fullDstPath_;
	std::vector<uint8> payload_;
	std::string metaSnapshot_;
	bool firstRun_ = true;
};

void updateProjectStartScene(const std::string &projectDir, const std::string &fromPath, const std::string &toPath)
{
	if (projectDir.empty())
		return;
	const std::filesystem::path projFile = Paths::fromUtf8(projectDir) / "project.vproj";
	std::error_code ec;
	if (!std::filesystem::is_regular_file(projFile, ec))
		return;
	try
	{
		nlohmann::json pj;
		{
			std::ifstream in(projFile, std::ios::in | std::ios::binary);
			if (!in.is_open())
				return;
			in >> pj;
		}
		if (pj.value("startScene", std::string("")) == fromPath)
		{
			pj["startScene"] = toPath;
			const std::string dump = pj.dump(2) + "\n";
			std::ofstream out(projFile, std::ios::out | std::ios::binary | std::ios::trunc);
			out.write(dump.data(), static_cast<std::streamsize>(dump.size()));
		}
	}
	catch (...)
	{
	}
}

class RenameAssetCmd final : public IEditorCommand
{
  public:
	RenameAssetCmd(EditorSession &session, std::string oldRel, std::string newRel, std::string oldFull, std::string newFull)
	    : session_(session), oldRel_(std::move(oldRel)), newRel_(std::move(newRel)), oldFull_(std::move(oldFull)), newFull_(std::move(newFull))
	{
	}

	bool execute() override
	{
		return movePair(oldFull_, newFull_, oldRel_, newRel_);
	}

	bool undo() override
	{
		return movePair(newFull_, oldFull_, newRel_, oldRel_);
	}

	std::string description() const override { return "RenameAsset(" + oldRel_ + "->" + newRel_ + ")"; }

  private:
	bool movePair(const std::string &srcFull, const std::string &dstFull, const std::string &srcRel, const std::string &dstRel)
	{
		std::error_code ec;
		const std::filesystem::path srcPath = Paths::fromUtf8(srcFull);
		const std::filesystem::path dstPath = Paths::fromUtf8(dstFull);
		if (!std::filesystem::exists(srcPath, ec) || std::filesystem::exists(dstPath, ec))
			return false;
		if (dstPath.has_parent_path())
			std::filesystem::create_directories(dstPath.parent_path(), ec);
		std::filesystem::rename(srcPath, dstPath, ec);
		if (ec)
			return false;

		const std::filesystem::path srcMeta(srcPath.wstring() + L".meta");
		const std::filesystem::path dstMeta(dstPath.wstring() + L".meta");
		if (std::filesystem::exists(srcMeta, ec))
			std::filesystem::rename(srcMeta, dstMeta, ec);

		if (session_.currentScenePath() == srcRel)
			session_.updateCurrentScenePathInternal(dstRel);
		updateProjectStartScene(session_.projectDir(), srcRel, dstRel);
		session_.scanAssets();
		return true;
	}

	EditorSession &session_;
	std::string oldRel_;
	std::string newRel_;
	std::string oldFull_;
	std::string newFull_;
};

class SetEntityActiveCmd final : public IEditorCommand
{
  public:
	SetEntityActiveCmd(Scene &scene, Entity entity, bool active)
	    : scene_(scene), uuid_(scene.registry().get<TagComponent>(entity).uuid), newActive_(active)
	{
		oldActive_ = scene_.registry().get<TagComponent>(entity).active;
	}

	bool execute() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid())
			return false;
		scene_.registry().get<TagComponent>(e).active = newActive_;
		scene_.updateWorldTransforms();
		return true;
	}

	bool undo() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid())
			return false;
		scene_.registry().get<TagComponent>(e).active = oldActive_;
		scene_.updateWorldTransforms();
		return true;
	}

	std::string description() const override { return std::string("SetEntityActive(") + (newActive_ ? "1" : "0") + ")"; }

  private:
	Scene &scene_;
	UUID uuid_;
	bool oldActive_ = true;
	bool newActive_ = true;
};

class ChangeEntityTypeCmd final : public IEditorCommand
{
  public:
	ChangeEntityTypeCmd(Scene &scene, Entity entity, std::string presetType)
	    : scene_(scene), uuid_(scene.registry().get<TagComponent>(entity).uuid), preset_(std::move(presetType))
	{
		beforeSnapshot_ = SceneSerializer::serializeEntity(scene_.registry(), entity);
	}

	bool execute() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid())
			return false;

		auto &reg = scene_.registry();
		static constexpr const char *kTypeComps[] = {
			"Sprite", "Light2D", "Camera2D", "Text2D", "AudioSource2D", "ParticleEmitter", "Tilemap", "UIElement"
		};
		for (const char *c : kTypeComps)
		{
			if (c != preset_)
				SceneSerializer::removeComponentByName(reg, e, c);
		}

		if (auto *tag = reg.tryGet<TagComponent>(e))
			tag->tag = preset_;

		if (preset_ == "Sprite" && !reg.has<SpriteComponent>(e))
		{
			SceneSerializer::deserializeComponentByName(reg, e, "Sprite", nlohmann::json{
			                                                                  { "size", { 64.0f, 64.0f }             },
                                                                              { "tint", { 0.45f, 0.78f, 1.0f, 1.0f } }
            });
		}
		else if (preset_ == "Light2D" && !reg.has<Light2DComponent>(e))
		{
			SceneSerializer::deserializeComponentByName(reg, e, "Light2D", nlohmann::json{
			                                                                   { "radius",    260.0f },
                                                                               { "intensity", 1.5f   }
            });
		}
		else if (preset_ == "Camera2D" && !reg.has<Camera2DComponent>(e))
		{
			SceneSerializer::deserializeComponentByName(reg, e, "Camera2D", nlohmann::json{
			                                                                    { "zoom", 1.0f }
            });
		}
		else if (preset_ == "Text2D" && !reg.has<Text2DComponent>(e))
		{
			SceneSerializer::deserializeComponentByName(reg, e, "Text2D", nlohmann::json{
			                                                                  { "text",     "Text2D" },
                                                                              { "fontSize", 24.0f    }
            });
		}
		else if (preset_ == "AudioSource2D" && !reg.has<AudioSource2DComponent>(e))
		{
			SceneSerializer::deserializeComponentByName(reg, e, "AudioSource2D", nlohmann::json::object());
		}
		else if (preset_ == "ParticleEmitter" && !reg.has<ParticleEmitterComponent>(e))
		{
			SceneSerializer::deserializeComponentByName(reg, e, "ParticleEmitter", nlohmann::json::object());
		}
		else if (preset_ == "Tilemap" && !reg.has<TilemapComponent>(e))
		{
			SceneSerializer::deserializeComponentByName(reg, e, "Tilemap", nlohmann::json::object());
		}
		else if (preset_ == "UIElement" && !reg.has<UIElementComponent>(e))
		{
			SceneSerializer::deserializeComponentByName(reg, e, "UIElement", nlohmann::json::object());
		}
		return true;
	}

	bool undo() override
	{
		const Entity e = scene_.findByUUID(uuid_);
		if (!e.isValid())
			return false;
		auto &reg = scene_.registry();
		static constexpr const char *kTypeComps[] = {
			"Sprite", "Light2D", "Camera2D", "Text2D", "AudioSource2D", "ParticleEmitter", "Tilemap", "UIElement"
		};
		for (const char *c : kTypeComps)
			SceneSerializer::removeComponentByName(reg, e, c);

		if (auto *tag = reg.tryGet<TagComponent>(e))
		{
			if (beforeSnapshot_.contains("tag") && beforeSnapshot_["tag"].is_string())
				tag->tag = beforeSnapshot_["tag"].get<std::string>();
		}
		if (beforeSnapshot_.contains("components") && beforeSnapshot_["components"].is_object())
		{
			for (auto it = beforeSnapshot_["components"].begin(); it != beforeSnapshot_["components"].end(); ++it)
				SceneSerializer::deserializeComponentByName(reg, e, it.key(), it.value());
		}
		return true;
	}

	std::string description() const override { return "ChangeEntityType(" + preset_ + ")"; }

  private:
	Scene &scene_;
	UUID uuid_;
	std::string preset_;
	nlohmann::json beforeSnapshot_;
};

class PasteEntityCmd final : public IEditorCommand
{
  public:
	PasteEntityCmd(Scene &scene, nlohmann::json snapshot, Entity parent, Vec2 offset)
	    : scene_(scene), snapshot_(std::move(snapshot)), parentUuid_(parent.isValid() && scene.registry().has<TagComponent>(parent) ? scene.registry().get<TagComponent>(parent).uuid : UUID::null()), offset_(offset)
	{
	}

	bool execute() override
	{
		if (snapshot_.is_null())
			return false;

		if (createdUuid_.isValid())
		{
			nlohmann::json s = snapshot_;
			s["uuid"] = createdUuid_.toString();
			created_ = SceneSerializer::deserializeEntity(scene_.registry(), s, false);
		}
		else
		{
			created_ = SceneSerializer::deserializeEntity(scene_.registry(), snapshot_, true);
			if (created_.isValid())
			{
				createdUuid_ = scene_.registry().get<TagComponent>(created_).uuid;
				if (auto *tr = scene_.registry().tryGet<Transform2DComponent>(created_))
					tr->position += offset_;
				snapshot_ = SceneSerializer::serializeEntity(scene_.registry(), created_);
			}
		}
		if (!created_.isValid())
			return false;

		if (parentUuid_.isValid())
		{
			const Entity p = scene_.findByUUID(parentUuid_);
			if (p.isValid())
				scene_.setParent(created_, p);
		}
		scene_.indexEntityUuid(created_, createdUuid_);
		scene_.updateWorldTransforms();
		return true;
	}

	bool undo() override
	{
		const Entity e = scene_.findByUUID(createdUuid_);
		if (!e.isValid())
			return false;
		scene_.destroyEntity(e);
		created_ = INVALID_ENTITY;
		return true;
	}

	std::string description() const override { return "PasteEntity"; }
	Entity created() const { return created_; }

  private:
	Scene &scene_;
	nlohmann::json snapshot_;
	UUID parentUuid_;
	UUID createdUuid_;
	Vec2 offset_{ 24.0f, 24.0f };
	Entity created_ = INVALID_ENTITY;
};

struct SnapshotFileEntry
{
	std::string relativePath;
	bool isDirectory = false;
	std::vector<uint8> bytes;
};

class CreateFolderCmd final : public IEditorCommand
{
  public:
	CreateFolderCmd(EditorSession &session, std::string vpath)
	    : session_(session), vpath_(std::move(vpath))
	{
	}

	bool execute() override
	{
		if (session_.vfs().directoryExists(vpath_) || session_.vfs().exists(vpath_))
			return false;
		if (!session_.vfs().createDirectory(vpath_))
			return false;
		session_.scanAssets();
		return true;
	}

	bool undo() override
	{
		const bool ok = session_.vfs().removePath(vpath_, false);
		session_.scanAssets();
		return ok;
	}

	std::string description() const override { return "CreateFolder(" + vpath_ + ")"; }

  private:
	EditorSession &session_;
	std::string vpath_;
};

class CreateFileCmd final : public IEditorCommand
{
  public:
	CreateFileCmd(EditorSession &session, std::string vpath, std::vector<uint8> content)
	    : session_(session), vpath_(std::move(vpath)), content_(std::move(content))
	{
	}

	bool execute() override
	{
		if (session_.vfs().exists(vpath_) || session_.vfs().directoryExists(vpath_))
			return false;
		if (!session_.vfs().writeBytes(vpath_, content_))
			return false;
		if (!metaSnapshot_.empty())
			session_.vfs().writeString(vpath_ + ".meta", metaSnapshot_);
		session_.scanAssets();
		session_.vfs().readString(vpath_ + ".meta", metaSnapshot_);
		return true;
	}

	bool undo() override
	{
		session_.vfs().readString(vpath_ + ".meta", metaSnapshot_);
		session_.vfs().removePath(vpath_ + ".meta", false);
		const bool ok = session_.vfs().removePath(vpath_, false);
		session_.scanAssets();
		return ok;
	}

	std::string description() const override { return "CreateFile(" + vpath_ + ")"; }

  private:
	EditorSession &session_;
	std::string vpath_;
	std::vector<uint8> content_;
	std::string metaSnapshot_;
};

class DeletePathCmd final : public IEditorCommand
{
  public:
	DeletePathCmd(EditorSession &session, std::string vpath)
	    : session_(session), vpath_(std::move(vpath))
	{
		captureTarget();
	}

	bool isValidCapture() const { return !snapshots_.empty(); }

	bool execute() override
	{
		bool ok = true;
		if (!isDir_)
		{
			session_.vfs().removePath(vpath_ + ".meta", false);
			ok = session_.vfs().removePath(vpath_, true);
		}
		else
		{
			ok = session_.vfs().removePath(vpath_, true);
		}
		session_.scanAssets();
		return ok;
	}

	bool undo() override
	{
		bool ok = true;
		for (const SnapshotFileEntry &e : snapshots_)
		{
			if (e.isDirectory)
				ok = session_.vfs().createDirectory(e.relativePath) && ok;
		}
		for (const SnapshotFileEntry &e : snapshots_)
		{
			if (!e.isDirectory)
				ok = session_.vfs().writeBytes(e.relativePath, e.bytes) && ok;
		}
		session_.scanAssets();
		return ok;
	}

	std::string description() const override { return "DeletePath(" + vpath_ + ")"; }

  private:
	void captureRecursiveDir(const std::string &dirRel)
	{
		snapshots_.push_back({ dirRel, true, {} });
		for (const VfsDirEntry &entry : session_.vfs().listDirectory(dirRel, true))
		{
			if (entry.isDirectory)
			{
				captureRecursiveDir(entry.virtualPath);
			}
			else
			{
				std::vector<uint8> bytes;
				session_.vfs().readBytes(entry.virtualPath, bytes);
				snapshots_.push_back({ entry.virtualPath, false, std::move(bytes) });
			}
		}
	}

	void captureTarget()
	{
		if (session_.vfs().directoryExists(vpath_))
		{
			isDir_ = true;
			captureRecursiveDir(vpath_);
		}
		else if (session_.vfs().exists(vpath_))
		{
			isDir_ = false;
			std::vector<uint8> bytes;
			if (session_.vfs().readBytes(vpath_, bytes))
				snapshots_.push_back({ vpath_, false, std::move(bytes) });
			std::vector<uint8> metaBytes;
			if (session_.vfs().readBytes(vpath_ + ".meta", metaBytes))
				snapshots_.push_back({ vpath_ + ".meta", false, std::move(metaBytes) });
		}
	}

	EditorSession &session_;
	std::string vpath_;
	bool isDir_ = false;
	std::vector<SnapshotFileEntry> snapshots_;
};

class MovePathCmd final : public IEditorCommand
{
  public:
	MovePathCmd(EditorSession &session, std::string srcRel, std::string dstRel)
	    : session_(session), srcRel_(std::move(srcRel)), dstRel_(std::move(dstRel))
	{
	}

	bool execute() override
	{
		return doMove(srcRel_, dstRel_);
	}

	bool undo() override
	{
		return doMove(dstRel_, srcRel_);
	}

	std::string description() const override { return "MovePath(" + srcRel_ + "->" + dstRel_ + ")"; }

  private:
	bool doMove(const std::string &fromRel, const std::string &toRel)
	{
		const bool isDir = session_.vfs().directoryExists(fromRel);
		if (!session_.vfs().movePath(fromRel, toRel))
			return false;
		if (!isDir && session_.vfs().exists(fromRel + ".meta"))
			session_.vfs().movePath(fromRel + ".meta", toRel + ".meta");

		if (session_.currentScenePath() == fromRel)
		{
			session_.updateCurrentScenePathInternal(toRel);
		}
		else if (isDir && session_.currentScenePath().rfind(fromRel + "/", 0) == 0)
		{
			const std::string updated = toRel + session_.currentScenePath().substr(fromRel.size());
			session_.updateCurrentScenePathInternal(updated);
		}
		updateProjectStartScene(session_.projectDir(), fromRel, toRel);
		session_.scanAssets();
		return true;
	}

	EditorSession &session_;
	std::string srcRel_;
	std::string dstRel_;
};

class CopyPathCmd final : public IEditorCommand
{
  public:
	CopyPathCmd(EditorSession &session, std::string srcRel, std::string dstRel)
	    : session_(session), srcRel_(std::move(srcRel)), dstRel_(std::move(dstRel))
	{
	}

	bool execute() override
	{
		const bool isDir = session_.vfs().directoryExists(srcRel_);
		if (!session_.vfs().copyPath(srcRel_, dstRel_))
			return false;
		if (isDir)
		{
			// Remove copied .meta sidecars so scanAssets() generates fresh UUIDs for duplicates
			for (const std::string &f : session_.vfs().listFiles(dstRel_ + "/"))
			{
				if (f.size() > 5 && f.compare(f.size() - 5, 5, ".meta") == 0)
					session_.vfs().removePath(f, false);
			}
		}
		session_.scanAssets();
		return true;
	}

	bool undo() override
	{
		const bool isDir = session_.vfs().directoryExists(dstRel_);
		if (!isDir)
			session_.vfs().removePath(dstRel_ + ".meta", false);
		const bool ok = session_.vfs().removePath(dstRel_, true);
		session_.scanAssets();
		return ok;
	}

	std::string description() const override { return "CopyPath(" + srcRel_ + "->" + dstRel_ + ")"; }

  private:
	EditorSession &session_;
	std::string srcRel_;
	std::string dstRel_;
};

std::string normalizeCompareProjPath(const std::string &p)
{
	if (p.empty())
		return {};
	std::error_code ec;
	std::filesystem::path fp = Paths::fromUtf8(p).lexically_normal();
	if (fp.is_relative())
		fp = std::filesystem::absolute(fp, ec).lexically_normal();
	std::string s = Paths::toUtf8(fp);
	std::replace(s.begin(), s.end(), '\\', '/');
	while (s.size() > 1 && s.back() == '/')
		s.pop_back();
#ifdef _WIN32
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
#endif
	return s;
}

}

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

EditorSession::EditorSession()
{
	audio_.initialize(&vfs_);
	lua_.initialize();
	lua_.bindSubsystems(&scene_, &vfs_, &assetDb_, &input_, &physics_, &audio_, &particles_, &clock_, &tweens_, &videos_);
}

EditorSession::~EditorSession()
{
	videos_.clear();
	tweens_.clear();
	lua_.shutdown();
	audio_.shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool EditorSession::createProject(const std::string &projectDir, const std::string &projectName)
{
	std::error_code ec;
	const std::filesystem::path root = Paths::fromUtf8(projectDir);
	std::filesystem::create_directories(root / "assets", ec);
	std::filesystem::create_directories(root / "scenes", ec);
	std::filesystem::create_directories(root / "prefabs", ec);
	std::filesystem::create_directories(root / "scripts", ec);

	projectDir_ = Paths::toUtf8(std::filesystem::absolute(root, ec));
	projectName_ = projectName.empty() ? "VeryaProject" : projectName;
	currentScenePath_ = "scenes/main.vscene";

	nlohmann::json projJson;
	projJson["formatVersion"] = PROJECT_FORMAT_VERSION;
	projJson["name"] = projectName_;
	projJson["startScene"] = currentScenePath_;
	std::ofstream out(root / "project.vproj", std::ios::out | std::ios::binary);
	const std::string dump = projJson.dump(2) + "\n";
	out.write(dump.data(), static_cast<std::streamsize>(dump.size()));
	out.close();

	vfs_.clearMounts();
	vfs_.mount(std::make_unique<DirectoryMount>(projectDir_));
	Localization::instance().loadFromVFS(vfs_);
	hotReload_.initialize(projectDir_);
	newScene("MainScene");

	const Entity cam = createEntity("MainCamera");
	setComponent(cam, "Camera2D", nlohmann::json{
	                                  { "primary", true },
                                      { "zoom",    1.0f }
    });
	saveScene(currentScenePath_);
	commandBus_.clear();
	markSaved();
	scanAssets();

	ActionHistory::instance().record("Project", "Created project " + projectName_);
	return true;
}

bool EditorSession::openProject(const std::string &projectDir)
{
	std::error_code ec;
	const std::filesystem::path root = Paths::fromUtf8(projectDir);
	if (!std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec))
		return false;

	stop();
	projectDir_ = Paths::toUtf8(std::filesystem::absolute(root, ec));
	projectName_ = Paths::toUtf8(root.filename());
	currentScenePath_ = "scenes/main.vscene";
	const std::filesystem::path projFile = root / "project.vproj";
	if (std::filesystem::exists(projFile, ec))
	{
		try
		{
			std::ifstream in(projFile, std::ios::in | std::ios::binary);
			nlohmann::json pj;
			in >> pj;
			projectName_ = pj.value("name", projectName_);
			currentScenePath_ = pj.value("startScene", "scenes/main.vscene");
		}
		catch (...)
		{
		}
	}

	vfs_.clearMounts();
	vfs_.mount(std::make_unique<DirectoryMount>(projectDir_));
	Localization::instance().loadFromVFS(vfs_);
	hotReload_.initialize(projectDir_);
	scanAssets();
	commandBus_.clear();

	const std::string fullScene = resolveProjectPath(currentScenePath_);
	if (std::filesystem::exists(Paths::fromUtf8(fullScene), ec))
		loadScene(currentScenePath_);
	else
		newScene("MainScene");

	markSaved();
	ActionHistory::instance().record("Project", "Opened project " + projectDir_);
	return true;
}

void EditorSession::closeProject()
{
	stop();
	videos_.clear();
	tweens_.clear();
	audio_.stopAll();
	scene_.clear();
	commandBus_.clear();
	vfs_.clearMounts();
	assetDb_.clear();
	projectDir_.clear();
	projectName_ = "UntitledProject";
	currentScenePath_ = "scenes/main.vscene";
	selectedEntity_ = INVALID_ENTITY;
	savedRevision_ = commandBus_.revision();
	manualDirty_ = false;
}

ProjectDeleteResult EditorSession::deleteProject(const std::string &projectDir, EditorSettings *settings)
{
	ProjectDeleteResult res;
	if (!EditorSettings::isProjectValid(projectDir))
	{
		res.errorMessage = "Target is not a valid Verya project directory (missing project.vproj)";
		return res;
	}

	const std::string targetNorm = normalizeCompareProjPath(projectDir);
	const std::string activeNorm = normalizeCompareProjPath(projectDir_);
	if (!activeNorm.empty() && activeNorm == targetNorm)
		closeProject();

	std::error_code ec;
	const std::filesystem::path root = Paths::fromUtf8(projectDir);
	std::filesystem::remove_all(root, ec);
	if (ec || std::filesystem::exists(root, ec))
	{
		res.errorMessage = ec ? ec.message() : "Failed to remove all project files";
		return res;
	}

	if (settings)
	{
		settings->removeRecentProject(projectDir);
		settings->save();
	}

	ActionHistory::instance().record("Project", "Deleted project " + projectDir);
	VERYA_LOG_INFO("Project", "Deleted project directory cleanly: ", projectDir);
	res.success = true;
	return res;
}

bool EditorSession::hasUnsavedChanges() const
{
	if (projectDir_.empty())
		return false;
	return manualDirty_ || (commandBus_.revision() != savedRevision_);
}

void EditorSession::markSaved()
{
	savedRevision_ = commandBus_.revision();
	manualDirty_ = false;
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
	videos_.clear();
	tweens_.clear();
	scene_.clear();
	scene_.setName(sceneName);
	commandBus_.clear();
	selectedEntity_ = INVALID_ENTITY;
	savedRevision_ = commandBus_.revision();
	manualDirty_ = !projectDir_.empty();
}

bool EditorSession::loadScene(const std::string &relativeOrFullPath)
{
	stop();
	videos_.clear();
	tweens_.clear();
	const std::string fullPath = resolveProjectPath(relativeOrFullPath);
	if (!SceneSerializer::loadFromFile(scene_, fullPath))
		return false;
	currentScenePath_ = VFS::normalizePath(relativeOrFullPath);
	commandBus_.clear();
	selectedEntity_ = INVALID_ENTITY;
	markSaved();
	return true;
}

bool EditorSession::saveScene(const std::string &relativeOrFullPath)
{
	const std::string rel = relativeOrFullPath.empty() ? currentScenePath_ : relativeOrFullPath;
	const std::string fullPath = resolveProjectPath(rel);
	if (!SceneSerializer::saveToFile(scene_, fullPath))
		return false;
	currentScenePath_ = VFS::normalizePath(rel);
	markSaved();
	scanAssets();
	ActionHistory::instance().record("Scene", "Saved " + currentScenePath_);
	return true;
}

bool EditorSession::createSceneFile(const std::string &sceneName, const std::string &relativePath)
{
	if (projectDir_.empty())
		return false;
	std::string cleanName = sceneName.empty() ? "NewScene" : sceneName;
	std::string rel = VFS::normalizePath(relativePath);
	if (rel.empty())
	{
		std::string fileStem = cleanName;
		std::replace(fileStem.begin(), fileStem.end(), ' ', '_');
		rel = "scenes/" + fileStem + ".vscene";
		std::error_code ec;
		int idx = 1;
		while (std::filesystem::exists(Paths::fromUtf8(resolveProjectPath(rel)), ec))
			rel = "scenes/" + fileStem + "_" + std::to_string(idx++) + ".vscene";
	}
	if (!rel.ends_with(".vscene"))
		rel += ".vscene";

	newScene(cleanName);
	const Entity cam = createEntity("MainCamera");
	setComponent(cam, "Camera2D", nlohmann::json{
	                                  { "primary", true },
                                      { "zoom",    1.0f }
    });
	const bool ok = saveScene(rel);
	if (ok)
	{
		commandBus_.clear();
		markSaved();
	}
	return ok;
}

bool EditorSession::renameScene(const std::string &newSceneName)
{
	if (newSceneName.empty())
		return false;
	return commandBus_.execute(std::make_unique<RenameSceneCmd>(scene_, newSceneName));
}

AssetImportResult EditorSession::importAsset(const std::string &sourceFilePath, const std::string &targetSubdir)
{
	AssetImportResult res;
	if (projectDir_.empty())
	{
		res.errorMessage = Localization::instance().get("asset.no_project");
		VERYA_LOG_WARN("AssetImport", res.errorMessage);
		return res;
	}

	std::error_code ec;
	const std::filesystem::path srcPath = Paths::fromUtf8(sourceFilePath);
	if (sourceFilePath.empty() || !std::filesystem::is_regular_file(srcPath, ec))
	{
		res.errorMessage = "Source file does not exist: " + sourceFilePath;
		VERYA_LOG_WARN("AssetImport", res.errorMessage);
		return res;
	}

	std::vector<uint8> payload;
	{
		std::ifstream in(srcPath, std::ios::in | std::ios::binary | std::ios::ate);
		if (!in.is_open())
		{
			res.errorMessage = "Failed to open source file: " + sourceFilePath;
			return res;
		}
		const std::streamsize sz = in.tellg();
		in.seekg(0, std::ios::beg);
		if (sz > 0)
		{
			payload.resize(static_cast<size_t>(sz));
			in.read(reinterpret_cast<char *>(payload.data()), sz);
		}
	}

	std::string subdir = VFS::normalizePath(targetSubdir);
	if (subdir.empty())
		subdir = defaultSubdirForAsset(sourceFilePath);
	if (!isSafeRelativeAssetPath(subdir))
	{
		res.errorMessage = "Invalid target subdirectory: " + targetSubdir;
		return res;
	}

	const std::string stem = Paths::toUtf8(srcPath.stem());
	const std::string ext = Paths::toUtf8(srcPath.extension());
	std::string candidateRel = subdir + "/" + stem + ext;
	std::filesystem::path candidateFull = Paths::fromUtf8(resolveProjectPath(candidateRel));
	int suffix = 1;
	while (std::filesystem::exists(candidateFull, ec))
	{
		candidateRel = subdir + "/" + stem + "_" + std::to_string(suffix++) + ext;
		candidateFull = Paths::fromUtf8(resolveProjectPath(candidateRel));
	}

	const std::string fullDstStr = Paths::toUtf8(candidateFull);
	if (!commandBus_.execute(std::make_unique<ImportAssetCmd>(*this, candidateRel, fullDstStr, std::move(payload))))
	{
		res.errorMessage = "Failed to copy imported asset: " + candidateRel;
		return res;
	}

	res.success = true;
	res.virtualPath = VFS::normalizePath(candidateRel);
	VERYA_LOG_INFO("AssetImport", "Imported asset: ", sourceFilePath, " -> ", res.virtualPath);
	return res;
}

AssetRenameResult EditorSession::renameAsset(const std::string &oldVirtualPath, const std::string &newNameOrPath)
{
	AssetRenameResult res;
	if (projectDir_.empty())
	{
		res.errorMessage = Localization::instance().get("asset.no_project");
		return res;
	}

	const std::string oldNorm = VFS::normalizePath(oldVirtualPath);
	if (!isSafeRelativeAssetPath(oldNorm))
	{
		res.errorMessage = "Invalid source asset path";
		return res;
	}

	std::string requested = newNameOrPath;
	while (!requested.empty() && (requested.front() == ' ' || requested.back() == ' '))
	{
		if (requested.front() == ' ')
			requested.erase(requested.begin());
		if (!requested.empty() && requested.back() == ' ')
			requested.pop_back();
	}
	if (requested.empty())
	{
		res.errorMessage = "New name cannot be empty";
		return res;
	}

	std::string targetRel;
	const bool isDir = vfs_.directoryExists(oldNorm);
	if (requested.find('/') != std::string::npos || requested.find('\\') != std::string::npos)
	{
		targetRel = VFS::normalizePath(requested);
	}
	else
	{
		if (hasIllegalFilenameChars(requested))
		{
			res.errorMessage = "Filename contains illegal characters";
			return res;
		}
		const std::filesystem::path oldFs = Paths::fromUtf8(oldNorm);
		std::string fileName = requested;
		if (!isDir && Paths::fromUtf8(fileName).extension().empty() && !oldFs.extension().empty())
			fileName += Paths::toUtf8(oldFs.extension());
		const std::string parentStr = Paths::toUtf8(oldFs.parent_path());
		targetRel = parentStr.empty() ? fileName : VFS::normalizePath(parentStr + "/" + fileName);
	}

	if (!isSafeRelativeAssetPath(targetRel))
	{
		res.errorMessage = "Target path is unsafe";
		return res;
	}
	if (targetRel == oldNorm)
	{
		res.errorMessage = "Target name matches source";
		return res;
	}

	if (isDir)
	{
		if (targetRel.rfind(oldNorm + "/", 0) == 0)
		{
			res.errorMessage = "Cannot move folder into itself";
			return res;
		}
		if (vfs_.exists(targetRel) || vfs_.directoryExists(targetRel))
		{
			res.errorMessage = "Target already exists: " + targetRel;
			return res;
		}
		if (!commandBus_.execute(std::make_unique<MovePathCmd>(*this, oldNorm, targetRel)))
		{
			res.errorMessage = "Failed to rename folder";
			return res;
		}
		res.success = true;
		res.newVirtualPath = targetRel;
		VERYA_LOG_INFO("Asset", "Renamed folder: ", oldNorm, " -> ", targetRel);
		return res;
	}

	const std::string oldFull = resolveProjectPath(oldNorm);
	const std::string newFull = resolveProjectPath(targetRel);
	std::error_code ec;
	if (!std::filesystem::exists(Paths::fromUtf8(oldFull), ec))
	{
		res.errorMessage = "Source asset not found: " + oldNorm;
		return res;
	}
	if (std::filesystem::exists(Paths::fromUtf8(newFull), ec))
	{
		res.errorMessage = "Target already exists: " + targetRel;
		return res;
	}

	if (!commandBus_.execute(std::make_unique<RenameAssetCmd>(*this, oldNorm, targetRel, oldFull, newFull)))
	{
		res.errorMessage = "Failed to rename asset";
		return res;
	}

	res.success = true;
	res.newVirtualPath = targetRel;
	VERYA_LOG_INFO("Asset", "Renamed asset: ", oldNorm, " -> ", targetRel);
	return res;
}

FileOpResult EditorSession::createFolder(const std::string &virtualPath)
{
	FileOpResult res;
	if (projectDir_.empty())
	{
		res.errorMessage = Localization::instance().get("asset.no_project");
		return res;
	}
	const std::string norm = VFS::normalizePath(virtualPath);
	if (!isSafeRelativeAssetPath(norm))
	{
		res.errorMessage = "Invalid folder virtual path: " + virtualPath;
		return res;
	}
	const std::string fname = Paths::toUtf8(Paths::fromUtf8(norm).filename());
	if (fname.empty() || hasIllegalFilenameChars(fname))
	{
		res.errorMessage = "Illegal folder name: " + fname;
		return res;
	}
	if (vfs_.directoryExists(norm) || vfs_.exists(norm))
	{
		res.errorMessage = "Target already exists: " + norm;
		return res;
	}
	if (!commandBus_.execute(std::make_unique<CreateFolderCmd>(*this, norm)))
	{
		res.errorMessage = "Failed to create folder: " + norm;
		return res;
	}
	res.success = true;
	res.resultPath = norm;
	return res;
}

FileOpResult EditorSession::createFile(const std::string &virtualPath, const std::string &initialContent)
{
	FileOpResult res;
	if (projectDir_.empty())
	{
		res.errorMessage = Localization::instance().get("asset.no_project");
		return res;
	}
	const std::string norm = VFS::normalizePath(virtualPath);
	if (!isSafeRelativeAssetPath(norm))
	{
		res.errorMessage = "Invalid file virtual path: " + virtualPath;
		return res;
	}
	const std::string fname = Paths::toUtf8(Paths::fromUtf8(norm).filename());
	if (fname.empty() || hasIllegalFilenameChars(fname))
	{
		res.errorMessage = "Illegal filename: " + fname;
		return res;
	}
	if (vfs_.exists(norm) || vfs_.directoryExists(norm))
	{
		res.errorMessage = "Target already exists: " + norm;
		return res;
	}
	std::string content = initialContent;
	if (content.empty())
	{
		if (norm.ends_with(".lua"))
			content = "function onStart()\nend\n\nfunction onUpdate(dt)\nend\n";
		else if (norm.ends_with(".json"))
			content = "{\n}\n";
	}
	std::vector<uint8> bytes(content.begin(), content.end());
	if (!commandBus_.execute(std::make_unique<CreateFileCmd>(*this, norm, std::move(bytes))))
	{
		res.errorMessage = "Failed to create file: " + norm;
		return res;
	}
	res.success = true;
	res.resultPath = norm;
	return res;
}

FileOpResult EditorSession::deletePath(const std::string &virtualPath)
{
	FileOpResult res;
	if (projectDir_.empty())
	{
		res.errorMessage = Localization::instance().get("asset.no_project");
		return res;
	}
	const std::string norm = VFS::normalizePath(virtualPath);
	if (!isSafeRelativeAssetPath(norm))
	{
		res.errorMessage = "Invalid path: " + virtualPath;
		return res;
	}
	if (!vfs_.exists(norm) && !vfs_.directoryExists(norm))
	{
		res.errorMessage = "Path does not exist: " + norm;
		return res;
	}
	auto cmd = std::make_unique<DeletePathCmd>(*this, norm);
	if (!cmd->isValidCapture())
	{
		res.errorMessage = "Failed to snapshot target for deletion: " + norm;
		return res;
	}
	if (!commandBus_.execute(std::move(cmd)))
	{
		res.errorMessage = "Failed to delete: " + norm;
		return res;
	}
	res.success = true;
	res.resultPath = norm;
	return res;
}

FileOpResult EditorSession::movePath(const std::string &srcVirtualPath, const std::string &dstVirtualPath)
{
	FileOpResult res;
	if (projectDir_.empty())
	{
		res.errorMessage = Localization::instance().get("asset.no_project");
		return res;
	}
	const std::string srcNorm = VFS::normalizePath(srcVirtualPath);
	std::string dstNorm = VFS::normalizePath(dstVirtualPath);
	if (!isSafeRelativeAssetPath(srcNorm) || !VFS::isSafeRelativePath(dstNorm, true))
	{
		res.errorMessage = "Invalid source or destination path";
		return res;
	}
	if (!vfs_.exists(srcNorm) && !vfs_.directoryExists(srcNorm))
	{
		res.errorMessage = "Source does not exist: " + srcNorm;
		return res;
	}
	if (vfs_.directoryExists(srcNorm) && !dstNorm.empty() && dstNorm.rfind(srcNorm + "/", 0) == 0)
	{
		res.errorMessage = "Cannot move folder into itself";
		return res;
	}
	// If dstNorm is Project Root ("") or an existing folder, move inside that folder keeping filename
	if (dstNorm.empty() || vfs_.directoryExists(dstNorm))
	{
		const std::string base = Paths::toUtf8(Paths::fromUtf8(srcNorm).filename());
		dstNorm = dstNorm.empty() ? base : VFS::normalizePath(dstNorm + "/" + base);
	}
	if (!isSafeRelativeAssetPath(dstNorm))
	{
		res.errorMessage = "Invalid destination path";
		return res;
	}
	if (srcNorm == dstNorm)
	{
		res.errorMessage = "Source and destination paths match";
		return res;
	}
	if (vfs_.exists(dstNorm) || vfs_.directoryExists(dstNorm))
	{
		res.errorMessage = "Destination already exists: " + dstNorm;
		return res;
	}
	if (!commandBus_.execute(std::make_unique<MovePathCmd>(*this, srcNorm, dstNorm)))
	{
		res.errorMessage = "Failed to move path";
		return res;
	}
	res.success = true;
	res.resultPath = dstNorm;
	return res;
}

FileOpResult EditorSession::copyPath(const std::string &srcVirtualPath, const std::string &dstVirtualPath)
{
	FileOpResult res;
	if (projectDir_.empty())
	{
		res.errorMessage = Localization::instance().get("asset.no_project");
		return res;
	}
	const std::string srcNorm = VFS::normalizePath(srcVirtualPath);
	std::string dstNorm = VFS::normalizePath(dstVirtualPath);
	if (!isSafeRelativeAssetPath(srcNorm) || !VFS::isSafeRelativePath(dstNorm, true))
	{
		res.errorMessage = "Invalid source or destination path";
		return res;
	}
	if (!vfs_.exists(srcNorm) && !vfs_.directoryExists(srcNorm))
	{
		res.errorMessage = "Source does not exist: " + srcNorm;
		return res;
	}
	// Auto-resolve target folder or duplicate collision suffix (_copy)
	const std::filesystem::path srcFs = Paths::fromUtf8(srcNorm);
	const bool isDir = vfs_.directoryExists(srcNorm);
	if (dstNorm.empty() || vfs_.directoryExists(dstNorm))
	{
		const std::string base = Paths::toUtf8(srcFs.filename());
		dstNorm = dstNorm.empty() ? base : VFS::normalizePath(dstNorm + "/" + base);
	}
	if (vfs_.exists(dstNorm) || vfs_.directoryExists(dstNorm))
	{
		const std::filesystem::path dstFs = Paths::fromUtf8(dstNorm);
		const std::string parent = Paths::toUtf8(dstFs.parent_path());
		const std::string stem = isDir ? Paths::toUtf8(dstFs.filename()) : Paths::toUtf8(dstFs.stem());
		const std::string ext = isDir ? std::string() : Paths::toUtf8(dstFs.extension());
		int idx = 1;
		std::string cand;
		do
		{
			const std::string suffix = (idx == 1) ? "_copy" : ("_copy_" + std::to_string(idx));
			++idx;
			cand = parent.empty() ? (stem + suffix + ext) : VFS::normalizePath(parent + "/" + stem + suffix + ext);
		} while (vfs_.exists(cand) || vfs_.directoryExists(cand));
		dstNorm = cand;
	}
	if (!isSafeRelativeAssetPath(dstNorm))
	{
		res.errorMessage = "Invalid resolved destination path";
		return res;
	}
	if (!commandBus_.execute(std::make_unique<CopyPathCmd>(*this, srcNorm, dstNorm)))
	{
		res.errorMessage = "Failed to copy path";
		return res;
	}
	res.success = true;
	res.resultPath = dstNorm;
	return res;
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

bool EditorSession::setEntityActive(Entity entity, bool active)
{
	if (!scene_.registry().isAlive(entity))
		return false;
	return commandBus_.execute(std::make_unique<SetEntityActiveCmd>(scene_, entity, active));
}

bool EditorSession::changeEntityType(Entity entity, const std::string &presetType)
{
	if (!scene_.registry().isAlive(entity) || presetType.empty())
		return false;
	return commandBus_.execute(std::make_unique<ChangeEntityTypeCmd>(scene_, entity, presetType));
}

std::string EditorSession::serializeEntityClipboard(Entity entity) const
{
	if (!scene_.registry().isAlive(entity))
		return {};
	return SceneSerializer::serializeEntity(scene_.registry(), entity).dump();
}

Entity EditorSession::pasteEntityClipboard(const std::string &jsonSnapshot, Entity parent, Vec2 positionOffset)
{
	if (jsonSnapshot.empty())
		return INVALID_ENTITY;
	try
	{
		const nlohmann::json snap = nlohmann::json::parse(jsonSnapshot);
		auto cmd = std::make_unique<PasteEntityCmd>(scene_, snap, parent, positionOffset);
		PasteEntityCmd *raw = cmd.get();
		if (!commandBus_.execute(std::move(cmd)))
			return INVALID_ENTITY;
		selectedEntity_ = raw->created();
		return selectedEntity_;
	}
	catch (...)
	{
		return INVALID_ENTITY;
	}
}

bool EditorSession::setEntityParent(Entity child, Entity newParent)
{
	if (!scene_.registry().isAlive(child))
		return false;
	return commandBus_.execute(std::make_unique<SetParentCmd>(scene_, child, newParent));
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
	auto cmd = std::make_unique<InstantiatePrefabCmd>(scene_, fullPath, parent);
	InstantiatePrefabCmd *raw = cmd.get();
	if (!commandBus_.execute(std::move(cmd)))
		return INVALID_ENTITY;
	return raw->created();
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
		tweens_.clear();
		videos_.clear();
		animLib_.clear();
		animLib_.loadFromVFS(vfs_, assetDb_, &scene_);
		clock_ = Time();
		lua_.shutdown();
		lua_.initialize();
		lua_.bindSubsystems(&scene_, &vfs_, &assetDb_, &input_, &physics_, &audio_, &particles_, &clock_, &tweens_, &videos_);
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
	tweens_.clear();
	videos_.clear();
	audio_.stopMusic(0.0f);
	lua_.shutdown();
	lua_.initialize();
	lua_.bindSubsystems(&scene_, &vfs_, &assetDb_, &input_, &physics_, &audio_, &particles_, &clock_, &tweens_, &videos_);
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
	scene_.updateWorldTransforms();
	physics_.step(scene_, dt);
	scene_.updateWorldTransforms();
	lua_.fixedUpdate(dt);
	PseudoHeightSystem::update(scene_, dt);
	ParallaxSystem::update(scene_, dt);
	AnimationSystem::update(scene_, animLib_, dt, [this](Entity ent, const AnimationEvent &ev) {
		lua_.dispatchAnimationEvent(ent, ev.eventName, ev.payload);
	});
	tweens_.update(scene_, dt);
	KeyframeTimelineSystem::update(scene_, &vfs_, &assetDb_, dt);
	videos_.update(scene_, vfs_, assetDb_, &audio_, dt);
	particles_.update(scene_, dt);
	lua_.update(dt);
	scene_.updateWorldTransforms();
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
	const std::filesystem::path p = Paths::fromUtf8(relativeOrFullPath);
	if (p.is_absolute() || projectDir_.empty())
		return relativeOrFullPath;
	return Paths::toUtf8((Paths::fromUtf8(projectDir_) / p).lexically_normal());
}

}
