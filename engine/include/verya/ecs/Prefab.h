#ifndef CLASS_VERYA_PREFAB
#define CLASS_VERYA_PREFAB

#include "Scene.h"
#include <string>

namespace verya {

/// Reusable entity subtree template stored in versioned .vprefab JSON format
class Prefab
{
  public:
	/// Serializes an entity and its descendant subtree to a .vprefab JSON string
	static std::string serializeSubtreeToString(const Scene &scene, Entity rootEntity);

	/// Saves an entity subtree to a .vprefab file on disk
	static bool saveSubtreeToFile(const Scene &scene, Entity rootEntity, const std::string &filePath);

	/// Instantiates a prefab from a JSON string into the target scene with fresh UUIDs
	static Entity instantiateFromString(Scene &scene, const std::string &jsonText, Entity parent = INVALID_ENTITY);

	/// Instantiates a prefab from a .vprefab file on disk into the target scene
	static Entity instantiateFromFile(Scene &scene, const std::string &filePath, Entity parent = INVALID_ENTITY);
};

}

#endif
