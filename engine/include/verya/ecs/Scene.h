#ifndef CLASS_VERYA_SCENE
#define CLASS_VERYA_SCENE

#include "Components.h"
#include "Registry.h"
#include <string>
#include <unordered_map>

namespace verya {

/// Tone mapping operators for lightweight 2D post-processing
enum class ToneMapMode : uint8
{
	NONE = 0,
	REINHARD,
	ACES
};

/// Fullscreen post-processing filter presets
enum class FullscreenFilter : uint8
{
	NONE = 0,
	GLITCH,
	UNDERWATER
};

/// Scene-wide 2D lighting environment (no 3D shadow maps)
struct LightingEnvironment
{
	Color ambientColor{ 0.85f, 0.88f, 0.95f, 1.0f };
	float ambientIntensity = 0.85f;
	AssetRef lightmap;
	bool caveMode = false;
	Vec2 dominantLightDirection{ 0.5f, -0.8f };
};

/// Scene-wide lightweight 2D post-processing settings
struct PostProcessSettings
{
	ToneMapMode toneMap = ToneMapMode::ACES;
	float exposure = 1.0f;
	float contrast = 1.0f;
	float saturation = 1.0f;
	Color colorTint = Color::white();
	float temperature = 0.0f;
	float vignetteIntensity = 0.15f;
	float vignetteSmoothness = 0.45f;
	Color vignetteColor{ 0.0f, 0.0f, 0.0f, 1.0f };
	float shakeTrauma = 0.0f;
	float shakeMaxOffset = 18.0f;
	float shakeMaxAngleDeg = 2.5f;
	FullscreenFilter filter = FullscreenFilter::NONE;
	float filterIntensity = 0.0f;
};

/// Container owning an ECS Registry and scene-wide 2D environment settings
class Scene
{
  public:
	explicit Scene(const std::string &name = "UntitledScene");
	~Scene() = default;

	/// Creates an entity pre-populated with TagComponent and Transform2DComponent
	Entity createEntity(const std::string &name = "Entity", Entity parent = INVALID_ENTITY);

	/// Destroys an entity and recursively destroys its children
	void destroyEntity(Entity entity);

	/// Finds the first alive entity matching a given name
	Entity findByName(const std::string &name) const;
	/// Finds an alive entity matching a persistent UUID
	Entity findByUUID(const UUID &uuid) const;
	/// Finds all alive entities matching a tag
	std::vector<Entity> findByTag(const std::string &tag) const;
	/// Finds the primary active Camera2D entity
	Entity findPrimaryCamera() const;

	/// Sets parent-child relationship cleanly (returns false and rejects cycles)
	bool setParent(Entity child, Entity newParent);

	/// Rebuilds the O(1) UUID -> Entity lookup index from all alive TagComponents
	void rebuildUuidIndex();

	/// Registers or updates an entity UUID entry in the fast lookup index
	void indexEntityUuid(Entity entity, const UUID &uuid);

	/// Propagates HierarchyComponent & TagComponent.active into WorldTransform2DComponent for all entities
	void updateWorldTransforms();

	/// Computes world transform on demand for a single entity
	WorldTransform2DComponent computeWorldTransform(Entity entity) const;

	/// Clears all entities and resets environment defaults
	void clear();

	Registry &registry() { return registry_; }
	const Registry &registry() const { return registry_; }

	void setName(const std::string &name) { name_ = name; }
	const std::string &name() const { return name_; }

	LightingEnvironment &lighting() { return lighting_; }
	const LightingEnvironment &lighting() const { return lighting_; }

	PostProcessSettings &postProcess() { return postProcess_; }
	const PostProcessSettings &postProcess() const { return postProcess_; }

  private:
	std::string name_;
	Registry registry_;
	LightingEnvironment lighting_;
	PostProcessSettings postProcess_;
	std::unordered_map<UUID, Entity> uuidIndex_;
	std::vector<uint8> transformVisitState_;
};

}

#endif
