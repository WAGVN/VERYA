#ifndef CLASS_VERYA_SCENE_SERIALIZER
#define CLASS_VERYA_SCENE_SERIALIZER

#include "Scene.h"
#include <nlohmann/json.hpp>
#include <string>

namespace verya {

/// Deterministic versioned JSON serializer for .vscene files (formatVersion = 1)
class SceneSerializer
{
  public:
	/// Serializes the entire scene into a pretty-printed JSON string
	static std::string serializeToString(const Scene &scene);

	/// Deserializes a scene from a JSON string (replaces current scene contents)
	static bool deserializeFromString(Scene &scene, const std::string &jsonText);

	/// Saves a scene to disk (.vscene)
	static bool saveToFile(const Scene &scene, const std::string &filePath);

	/// Loads a scene from disk (.vscene)
	static bool loadFromFile(Scene &scene, const std::string &filePath);

	/// Serializes a single entity and all its components into JSON
	static nlohmann::json serializeEntity(const Registry &registry, Entity entity);

	/// Deserializes an entity and its components into a registry
	static Entity deserializeEntity(Registry &registry, const nlohmann::json &jsonObj, bool generateNewUuid = false);

	/// Serializes a named component on an entity to JSON (used by editor_core)
	static bool serializeComponentByName(const Registry &registry, Entity entity, const std::string &typeName, nlohmann::json &outJson);

	/// Adds or updates a named component on an entity from JSON (used by editor_core)
	static bool deserializeComponentByName(Registry &registry, Entity entity, const std::string &typeName, const nlohmann::json &jsonObj);

	/// Removes a named component from an entity
	static bool removeComponentByName(Registry &registry, Entity entity, const std::string &typeName);
};

}

#endif
