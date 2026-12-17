#ifndef CLASS_VERYA_COMPONENTS
#define CLASS_VERYA_COMPONENTS

#include <verya/core/Types.h>
#include <verya/core/UUID.h>
#include <verya/ecs/Entity.h>
#include <verya/math/CoordConvert.h>
#include <verya/math/Math2D.h>
#include <string>
#include <vector>

namespace verya {

/// Portable asset reference storing both UUID and human-readable path hint
struct AssetRef
{
	UUID uuid;
	std::string pathHint;

	bool isValid() const { return uuid.isValid() || !pathHint.empty(); }
	bool operator==(const AssetRef &other) const { return uuid == other.uuid && pathHint == other.pathHint; }
};

/// Identity, name, tag, and active flag present on every scene entity
struct TagComponent
{
	UUID uuid = UUID::generate();
	std::string name = "Entity";
	std::string tag = "Default";
	bool active = true;
};

/// Pure 2D spatial transform in local/world XY plane
struct Transform2DComponent
{
	Vec2 position{ 0.0f, 0.0f };
	float rotationDeg = 0.0f;
	Vec2 scale{ 1.0f, 1.0f };
};

/// Runtime-derived world-space 2D transform propagated down HierarchyComponent (not serialized)
struct WorldTransform2DComponent
{
	Vec2 position{ 0.0f, 0.0f };
	float rotationDeg = 0.0f;
	Vec2 scale{ 1.0f, 1.0f };
	bool activeInHierarchy = true;
};

/// Pseudo-height (2.5D) visual elevation while keeping physics in XY plane
struct PseudoHeightComponent
{
	float zOffset = 0.0f;
	float zVelocity = 0.0f;
	float gravityZ = -600.0f;
	float heightScaleFactor = 0.0005f;
	float bounceRestitution = 0.35f;
	bool grounded = true;
};

/// Parent-child scene graph links (persisted via parent UUID)
struct HierarchyComponent
{
	UUID parentUuid;
	Entity parent = INVALID_ENTITY;
	std::vector<Entity> children;
};

/// Nine-slice border margins in texture pixels (left, right, top, bottom)
struct NineSliceBorders
{
	float left = 0.0f;
	float right = 0.0f;
	float top = 0.0f;
	float bottom = 0.0f;
};

/// 2D sprite renderer component supporting tint, flip, 9-slice, normal map, and sorting
struct SpriteComponent
{
	AssetRef texture;
	AssetRef normalMap;
	Color tint = Color::white();
	Rectf uvRect{ 0.0f, 0.0f, 1.0f, 1.0f };
	Vec2 size{ 64.0f, 64.0f };
	Vec2 pivot{ 0.5f, 0.5f };
	bool flipX = false;
	bool flipY = false;
	int16 layer = 0;
	int16 depth = 0;
	float ySortOffset = 0.0f;
	bool additive = false;
	bool useNineSlice = false;
	NineSliceBorders nineSlice;
	bool visible = true;
};

/// Sprite frame animation controller supporting event frames
struct AnimatorComponent
{
	AssetRef atlas;
	std::string currentClip = "idle";
	uint32 frameIndex = 0;
	float elapsed = 0.0f;
	float speed = 1.0f;
	bool playing = true;
	bool loop = true;
};

/// Pure 2D orthographic camera component
struct Camera2DComponent
{
	float zoom = 1.0f;
	float rotationDeg = 0.0f;
	uint32 viewportWidth = 1280;
	uint32 viewportHeight = 720;
	float pixelsPerUnit = 1.0f;
	bool pixelPerfect = false;
	GridOrientation orientation = GridOrientation::ORTHOGONAL;
	bool primary = true;
};

/// Tiled TMX/JSON tilemap component with chunk streaming
struct TilemapComponent
{
	AssetRef tilemap;
	int32 chunkSize = 16;
	int32 activeRadiusChunks = 2;
	int16 sortLayer = -10;
	bool generateCollisions = true;
	bool visible = true;
};

/// Parallax background layer with independent X/Y scroll factors and infinite tiling
struct ParallaxComponent
{
	AssetRef texture;
	Vec2 scrollFactor{ 0.5f, 0.5f };
	bool repeatX = true;
	bool repeatY = false;
	Vec2 offset{ 0.0f, 0.0f };
	Vec2 autoVelocity{ 0.0f, 0.0f };
	Vec2 size{ 1280.0f, 720.0f };
	Color tint = Color::white();
	int16 layer = -100;
	int16 depth = 0;
	bool visible = true;
};

/// 2D light type (NO 3D shadow maps)
enum class Light2DType : uint8
{
	POINT = 0,
	DIRECTIONAL,
	SPOT
};

/// Per-pixel normal-mapped 2D light source
struct Light2DComponent
{
	Light2DType type = Light2DType::POINT;
	Color color = Color::white();
	float intensity = 1.0f;
	float radius = 256.0f;
	float lightZ = 48.0f;
	Vec2 direction{ 0.5f, -0.8f };
	float innerConeDeg = 20.0f;
	float outerConeDeg = 45.0f;
	bool castShadows = true;
	bool enabled = true;
};

/// Type of 2D ground shadow
enum class ShadowCaster2DType : uint8
{
	ELLIPSE = 0,
	SPRITE_SILHOUETTE
};

/// Ground projection shadow responding to directional light and PseudoHeight zOffset
struct ShadowCaster2DComponent
{
	ShadowCaster2DType type = ShadowCaster2DType::ELLIPSE;
	Vec2 baseSize{ 40.0f, 16.0f };
	Vec2 offset{ 0.0f, -4.0f };
	Color color{ 0.0f, 0.0f, 0.0f, 0.45f };
	bool enabled = true;
};

/// Simple 2D light occluder polygon projecting onto the 2D shadow mask
struct ShadowOccluder2DComponent
{
	std::vector<Vec2> vertices;
	bool enabled = true;
};

/// Bitmap or SDF CJK text renderer component
struct Text2DComponent
{
	std::string text;
	std::string i18nKey;
	AssetRef font;
	bool isSDF = true;
	float fontSize = 24.0f;
	Color color = Color::white();
	Color outlineColor = Color::black();
	float outlineWidth = 0.0f;
	float maxWidth = 0.0f;
	int16 layer = 10;
	int16 depth = 0;
	bool visible = true;
};

/// Deterministic CPU 2D particle emitter integrated into Renderer2D sorting and lighting
struct ParticleEmitterComponent
{
	uint64 seed = 1337;
	float rate = 20.0f;
	uint32 burstCount = 0;
	uint32 maxParticles = 256;
	float lifetimeMin = 0.5f;
	float lifetimeMax = 1.2f;
	float speedMin = 30.0f;
	float speedMax = 80.0f;
	float angleMinDeg = 60.0f;
	float angleMaxDeg = 120.0f;
	Vec2 gravity{ 0.0f, 20.0f };
	float drag = 0.2f;
	float sizeStart = 10.0f;
	float sizeEnd = 2.0f;
	Color colorStart{ 1.0f, 0.7f, 0.2f, 1.0f };
	Color colorEnd{ 0.8f, 0.1f, 0.0f, 0.0f };
	AssetRef texture;
	int16 layer = 5;
	int16 depth = 0;
	bool lit = true;
	bool playing = true;
	bool loop = true;
};

enum class BodyType2D : uint8
{
	STATIC = 0,
	KINEMATIC,
	DYNAMIC
};

/// Box2D rigid body in XY plane
struct RigidBody2DComponent
{
	BodyType2D bodyType = BodyType2D::DYNAMIC;
	bool fixedRotation = true;
	float linearDamping = 4.0f;
	float angularDamping = 0.5f;
	float gravityScale = 0.0f;
	bool bullet = false;
};

enum class ColliderShape2D : uint8
{
	BOX = 0,
	CIRCLE,
	POLYGON
};

/// Box2D 2D collider shape attached to an entity
struct Collider2DComponent
{
	ColliderShape2D shape = ColliderShape2D::BOX;
	Vec2 halfExtents{ 24.0f, 24.0f };
	float radius = 24.0f;
	Vec2 offset{ 0.0f, 0.0f };
	std::vector<Vec2> vertices;
	float density = 1.0f;
	float friction = 0.3f;
	float restitution = 0.0f;
	bool isSensor = false;
	uint16 categoryBits = 0x0001;
	uint16 maskBits = 0xFFFF;
};

/// Lua 5.4 script behavior component
struct ScriptComponent
{
	AssetRef script;
	bool enabled = true;
	std::string propertiesJson = "{}";
};

/// 2D spatialized or non-spatial audio emitter (miniaudio)
struct AudioSource2DComponent
{
	AssetRef audio;
	std::string bus = "SFX";
	float volume = 1.0f;
	float pitch = 1.0f;
	bool loop = false;
	bool playOnStart = false;
	bool spatial2D = true;
	float minDistance = 80.0f;
	float maxDistance = 800.0f;
};

/// 2D audio listener (normally attached to primary camera or player)
struct AudioListener2DComponent
{
	bool active = true;
	float masterVolume = 1.0f;
};

/// Screen-space 2D UI canvas
struct UICanvasComponent
{
	uint32 referenceWidth = 1280;
	uint32 referenceHeight = 720;
	int32 sortOrder = 0;
	bool visible = true;
};

enum class UIWidgetType : uint8
{
	PANEL = 0,
	LABEL,
	BUTTON,
	PROGRESS_BAR,
	SLOT
};

/// Screen-space UI element component
struct UIElementComponent
{
	UIWidgetType widgetType = UIWidgetType::PANEL;
	Vec2 anchorMin{ 0.0f, 0.0f };
	Vec2 anchorMax{ 0.0f, 0.0f };
	Vec2 position{ 0.0f, 0.0f };
	Vec2 size{ 160.0f, 40.0f };
	std::string text;
	std::string i18nKey;
	AssetRef font;
	AssetRef texture;
	Color tint = Color::white();
	Color hoverTint{ 0.9f, 0.95f, 1.0f, 1.0f };
	Color pressedTint{ 0.7f, 0.8f, 0.9f, 1.0f };
	Color fillColor{ 0.2f, 0.8f, 0.3f, 1.0f };
	float progress = 1.0f;
	float fontSize = 20.0f;
	NineSliceBorders nineSlice{ 8.0f, 8.0f, 8.0f, 8.0f };
	std::string onClickAction;
	bool visible = true;
	bool interactive = true;
};

/// Keyframe timeline animation player component (tracks/curves editable in Timeline panel)
struct TimelinePlayerComponent
{
	AssetRef clip;
	std::string inlineClipJson = "{}";
	float elapsed = 0.0f;
	float speed = 1.0f;
	bool playing = true;
	bool loop = true;
};

/// 2D/Cutscene video player component backed by FFmpeg and VFS
struct VideoPlayerComponent
{
	AssetRef video;
	bool playOnStart = true;
	bool loop = false;
	float volume = 1.0f;
	bool muted = false;
	float playbackRate = 1.0f;
	bool fullscreen = false;
	Vec2 size{ 640.0f, 360.0f };
	Color tint = Color::white();
	int16 layer = 20;
	int16 depth = 0;
	bool visible = true;
};

}

#endif
