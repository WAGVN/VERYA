#include <verya/graphics/Camera2D.h>
#include <cmath>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Camera2D::Camera2D(uint32 viewportWidth, uint32 viewportHeight)
    : viewportWidth_(viewportWidth > 0 ? viewportWidth : 1), viewportHeight_(viewportHeight > 0 ? viewportHeight : 1)
{
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void Camera2D::setViewportSize(uint32 width, uint32 height)
{
	viewportWidth_ = (width > 0) ? width : 1;
	viewportHeight_ = (height > 0) ? height : 1;
}

Mat4 Camera2D::viewMatrix() const
{
	const Vec2 eff = effectivePosition();
	Mat4 view(1.0f);
	view = glm::rotate(view, -rotationDeg_ * DEG_TO_RAD, Vec3(0.0f, 0.0f, 1.0f));
	view = glm::translate(view, Vec3(-eff.x, -eff.y, 0.0f));
	return view;
}

Mat4 Camera2D::projectionMatrix() const
{
	const float halfW = (static_cast<float>(viewportWidth_) * 0.5f) / zoom_;
	const float halfH = (static_cast<float>(viewportHeight_) * 0.5f) / zoom_;
	return glm::ortho(-halfW, halfW, -halfH, halfH, -1.0f, 1.0f);
}

Mat4 Camera2D::viewProjectionMatrix() const
{
	return projectionMatrix() * viewMatrix();
}

Vec2 Camera2D::screenToWorld(const Vec2 &screenPos) const
{
	const float w = static_cast<float>(viewportWidth_);
	const float h = static_cast<float>(viewportHeight_);

	// Convert top-left screen pixels to NDC [-1, 1] with Y-up
	const float ndcX = (screenPos.x / w) * 2.0f - 1.0f;
	const float ndcY = 1.0f - (screenPos.y / h) * 2.0f;

	const Mat4 invVP = glm::inverse(viewProjectionMatrix());
	const Vec4 world = invVP * Vec4(ndcX, ndcY, 0.0f, 1.0f);
	return Vec2(world.x, world.y);
}

Vec2 Camera2D::worldToScreen(const Vec2 &worldPos) const
{
	const float w = static_cast<float>(viewportWidth_);
	const float h = static_cast<float>(viewportHeight_);

	const Vec4 clip = viewProjectionMatrix() * Vec4(worldPos.x, worldPos.y, 0.0f, 1.0f);
	const float sx = (clip.x + 1.0f) * 0.5f * w;
	const float sy = (1.0f - clip.y) * 0.5f * h;
	return Vec2(sx, sy);
}

Rectf Camera2D::worldBounds() const
{
	const float halfW = (static_cast<float>(viewportWidth_) * 0.5f) / zoom_;
	const float halfH = (static_cast<float>(viewportHeight_) * 0.5f) / zoom_;
	const Vec2 eff = effectivePosition();

	if (std::abs(rotationDeg_) < 0.001f)
		return Rectf(eff.x - halfW, eff.y - halfH, halfW * 2.0f, halfH * 2.0f);

	const float rad = std::abs(rotationDeg_) * DEG_TO_RAD;
	const float c = std::abs(std::cos(rad));
	const float s = std::abs(std::sin(rad));
	const float extX = halfW * c + halfH * s;
	const float extY = halfW * s + halfH * c;
	return Rectf(eff.x - extX, eff.y - extY, extX * 2.0f, extY * 2.0f);
}

Camera2D Camera2D::fromComponents(const Transform2DComponent &transform, const Camera2DComponent &cam)
{
	Camera2D out(cam.viewportWidth, cam.viewportHeight);
	out.setPosition(transform.position);
	out.setZoom(cam.zoom);
	out.setRotationDeg(cam.rotationDeg + transform.rotationDeg);
	out.setPixelsPerUnit(cam.pixelsPerUnit);
	out.setPixelPerfect(cam.pixelPerfect);
	out.setOrientation(cam.orientation);
	return out;
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

Vec2 Camera2D::effectivePosition() const
{
	if (pixelPerfect_)
		return CoordConvert::snapToPixelGrid(position_, pixelsPerUnit_);
	return position_;
}

}
