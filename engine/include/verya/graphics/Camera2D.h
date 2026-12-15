#ifndef CLASS_VERYA_CAMERA2D
#define CLASS_VERYA_CAMERA2D

#include <verya/core/Types.h>
#include <verya/ecs/Components.h>
#include <verya/math/CoordConvert.h>
#include <verya/math/Math2D.h>

namespace verya {

/// Pure 2D orthographic camera supporting pan, zoom, rotation, pixel-perfect snapping, and coordinate conversion
class Camera2D
{
  public:
	Camera2D() = default;
	Camera2D(uint32 viewportWidth, uint32 viewportHeight);

	void setPosition(const Vec2 &pos) { position_ = pos; }
	const Vec2 &position() const { return position_; }

	void setZoom(float zoom) { zoom_ = (zoom > 0.001f) ? zoom : 0.001f; }
	float zoom() const { return zoom_; }

	void setRotationDeg(float deg) { rotationDeg_ = deg; }
	float rotationDeg() const { return rotationDeg_; }

	void setViewportSize(uint32 width, uint32 height);
	uint32 viewportWidth() const { return viewportWidth_; }
	uint32 viewportHeight() const { return viewportHeight_; }

	void setPixelsPerUnit(float ppu) { pixelsPerUnit_ = (ppu > 0.0f) ? ppu : 1.0f; }
	float pixelsPerUnit() const { return pixelsPerUnit_; }

	void setPixelPerfect(bool enabled) { pixelPerfect_ = enabled; }
	bool isPixelPerfect() const { return pixelPerfect_; }

	void setOrientation(GridOrientation orientation) { orientation_ = orientation; }
	GridOrientation orientation() const { return orientation_; }

	/// Computes pure 2D view matrix (no Z perspective)
	Mat4 viewMatrix() const;
	/// Computes pure 2D orthographic projection matrix (top-down Y-up world space)
	Mat4 projectionMatrix() const;
	/// Computes combined view-projection matrix
	Mat4 viewProjectionMatrix() const;

	/// Converts screen pixel coordinates ((0,0) top-left) to 2D world coordinates
	Vec2 screenToWorld(const Vec2 &screenPos) const;
	/// Converts 2D world coordinates to screen pixel coordinates ((0,0) top-left)
	Vec2 worldToScreen(const Vec2 &worldPos) const;

	/// Returns visible world-space axis-aligned bounding box
	Rectf worldBounds() const;

	/// Builds a Camera2D instance from ECS Transform2DComponent and Camera2DComponent
	static Camera2D fromComponents(const Transform2DComponent &transform, const Camera2DComponent &cam);

  private:
	Vec2 effectivePosition() const;

	Vec2 position_{ 0.0f, 0.0f };
	float zoom_ = 1.0f;
	float rotationDeg_ = 0.0f;
	uint32 viewportWidth_ = 1280;
	uint32 viewportHeight_ = 720;
	float pixelsPerUnit_ = 1.0f;
	bool pixelPerfect_ = false;
	GridOrientation orientation_ = GridOrientation::ORTHOGONAL;
};

}

#endif
