#include <verya/ecs/Prefab.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/core/Log.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace verya {

namespace {

void collectSubtree(const Registry &registry, Entity entity, std::vector<Entity> &outList)
{
	if (!registry.isAlive(entity))
		return;
	outList.push_back(entity);
	if (const auto *h = registry.tryGet<HierarchyComponent>(entity))
	{
		for (Entity child : h->children)
			collectSubtree(registry, child, outList);
	}
}

}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

std::string Prefab::serializeSubtreeToString(const Scene &scene, Entity rootEntity)
{
	std::vector<Entity> subtree;
	collectSubtree(scene.registry(), rootEntity, subtree);

	nlohmann::json doc;
	doc["formatVersion"] = PREFAB_FORMAT_VERSION;
	nlohmann::json arr = nlohmann::json::array();
	for (Entity e : subtree)
		arr.push_back(SceneSerializer::serializeEntity(scene.registry(), e));
	doc["entities"] = arr;
	return doc.dump(2) + "\n";
}

bool Prefab::saveSubtreeToFile(const Scene &scene, Entity rootEntity, const std::string &filePath)
{
	std::error_code ec;
	const std::filesystem::path parent = std::filesystem::path(filePath).parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, ec);

	const std::string data = serializeSubtreeToString(scene, rootEntity);
	std::ofstream out(filePath, std::ios::out | std::ios::binary);
	if (!out.is_open())
		return false;
	out.write(data.data(), static_cast<std::streamsize>(data.size()));
	return out.good();
}

Entity Prefab::instantiateFromString(Scene &scene, const std::string &jsonText, Entity parent)
{
	try
	{
		const nlohmann::json doc = nlohmann::json::parse(jsonText);
		const uint32 ver = doc.value("formatVersion", 0u);
		if (ver == 0 || ver > PREFAB_FORMAT_VERSION)
		{
			VERYA_LOG_ERROR("Prefab", "Unsupported prefab formatVersion: ", ver);
			return INVALID_ENTITY;
		}
		if (!doc.contains("entities") || !doc["entities"].is_array() || doc["entities"].empty())
			return INVALID_ENTITY;

		std::unordered_map<UUID, Entity> oldUuidToNewEntity;
		std::vector<std::pair<Entity, UUID>> childLinks;
		Entity rootEntity = INVALID_ENTITY;

		for (size_t i = 0; i < doc["entities"].size(); ++i)
		{
			const auto &ej = doc["entities"][i];
			UUID oldUuid;
			UUID oldParentUuid;
			if (ej.contains("components"))
			{
				const auto &comps = ej["components"];
				if (comps.contains("Tag") && comps["Tag"].contains("uuid") && comps["Tag"]["uuid"].is_string())
					oldUuid = UUID::fromString(comps["Tag"]["uuid"].get<std::string>());
				if (comps.contains("Hierarchy") && comps["Hierarchy"].contains("parentUuid") && comps["Hierarchy"]["parentUuid"].is_string())
					oldParentUuid = UUID::fromString(comps["Hierarchy"]["parentUuid"].get<std::string>());
			}

			const Entity created = SceneSerializer::deserializeEntity(scene.registry(), ej, true);
			if (!created.isValid())
				continue;

			if (const auto *tag = scene.registry().tryGet<TagComponent>(created))
				scene.indexEntityUuid(created, tag->uuid);

			if (!rootEntity.isValid())
				rootEntity = created;

			if (oldUuid.isValid())
				oldUuidToNewEntity[oldUuid] = created;

			if (oldParentUuid.isValid())
				childLinks.emplace_back(created, oldParentUuid);
		}

		for (const auto &link : childLinks)
		{
			auto it = oldUuidToNewEntity.find(link.second);
			if (it != oldUuidToNewEntity.end())
				scene.setParent(link.first, it->second);
		}

		if (rootEntity.isValid() && parent.isValid())
			scene.setParent(rootEntity, parent);

		return rootEntity;
	}
	catch (const std::exception &e)
	{
		VERYA_LOG_ERROR("Prefab", "Failed to instantiate prefab: ", e.what());
		return INVALID_ENTITY;
	}
}

Entity Prefab::instantiateFromFile(Scene &scene, const std::string &filePath, Entity parent)
{
	std::ifstream in(filePath, std::ios::in | std::ios::binary);
	if (!in.is_open())
	{
		VERYA_LOG_ERROR("Prefab", "Failed to open prefab file: ", filePath);
		return INVALID_ENTITY;
	}
	std::ostringstream oss;
	oss << in.rdbuf();
	return instantiateFromString(scene, oss.str(), parent);
}

}
