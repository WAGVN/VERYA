#ifndef CLASS_VERYA_MATH2D
#define CLASS_VERYA_MATH2D

#include <verya/core/Types.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace verya {

using Vec2 = glm::vec2;
using Vec2i = glm::ivec2;
using Vec3 = glm::vec3;
using Vec4 = glm::vec4;
using Mat4 = glm::mat4;

inline constexpr float PI = 3.14159265358979323846f;
inline constexpr float TWO_PI = 6.28318530717958647692f;
inline constexpr float DEG_TO_RAD = PI / 180.0f;
inline constexpr float RAD_TO_DEG = 180.0f / PI;

/// RGBA floating-point color in [0, 1]
struct Color
{
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
	float a = 1.0f;

	constexpr Color() = default;
	constexpr Color(float red, float green, float blue, float alpha = 1.0f)
	    : r(red), g(green), b(blue), a(alpha)
	{
	}

	static constexpr Color white() { return Color(1.0f, 1.0f, 1.0f, 1.0f); }
	static constexpr Color black() { return Color(0.0f, 0.0f, 0.0f, 1.0f); }
	static constexpr Color transparent() { return Color(0.0f, 0.0f, 0.0f, 0.0f); }
	static constexpr Color red() { return Color(1.0f, 0.0f, 0.0f, 1.0f); }
	static constexpr Color green() { return Color(0.0f, 1.0f, 0.0f, 1.0f); }
	static constexpr Color blue() { return Color(0.0f, 0.0f, 1.0f, 1.0f); }
	static constexpr Color yellow() { return Color(1.0f, 1.0f, 0.0f, 1.0f); }

	static Color fromRGBA8(uint8 r8, uint8 g8, uint8 b8, uint8 a8 = 255)
	{
		return Color(r8 / 255.0f, g8 / 255.0f, b8 / 255.0f, a8 / 255.0f);
	}

	uint32 toABGR8() const
	{
		const auto clampByte = [](float v) -> uint32 {
			const float c = std::clamp(v, 0.0f, 1.0f);
			return static_cast<uint32>(std::round(c * 255.0f));
		};
		return (clampByte(a) << 24) | (clampByte(b) << 16) | (clampByte(g) << 8) | clampByte(r);
	}

	Vec4 toVec4() const { return Vec4(r, g, b, a); }

	static float srgbToLinearChannel(float c)
	{
		return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
	}

	static float linearToSrgbChannel(float c)
	{
		return (c <= 0.0031308f) ? (c * 12.92f) : (1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f);
	}

	Color toLinear() const
	{
		return Color(srgbToLinearChannel(r), srgbToLinearChannel(g), srgbToLinearChannel(b), a);
	}

	Color toSrgb() const
	{
		return Color(linearToSrgbChannel(r), linearToSrgbChannel(g), linearToSrgbChannel(b), a);
	}

	static Color lerp(const Color &aColor, const Color &bColor, float t)
	{
		const float ct = std::clamp(t, 0.0f, 1.0f);
		return Color(
		    aColor.r + (bColor.r - aColor.r) * ct,
		    aColor.g + (bColor.g - aColor.g) * ct,
		    aColor.b + (bColor.b - aColor.b) * ct,
		    aColor.a + (bColor.a - aColor.a) * ct);
	}

	bool operator==(const Color &other) const
	{
		return r == other.r && g == other.g && b == other.b && a == other.a;
	}
};

/// Axis-aligned 2D rectangle (floating point)
struct Rectf
{
	float x = 0.0f;
	float y = 0.0f;
	float w = 0.0f;
	float h = 0.0f;

	constexpr Rectf() = default;
	constexpr Rectf(float xx, float yy, float ww, float hh)
	    : x(xx), y(yy), w(ww), h(hh)
	{
	}

	bool contains(const Vec2 &p) const
	{
		return p.x >= x && p.x <= (x + w) && p.y >= y && p.y <= (y + h);
	}

	bool intersects(const Rectf &other) const
	{
		return x < (other.x + other.w) && (x + w) > other.x && y < (other.y + other.h) && (y + h) > other.y;
	}

	Vec2 center() const { return Vec2(x + w * 0.5f, y + h * 0.5f); }
	Vec2 size() const { return Vec2(w, h); }
};

/// Axis-aligned 2D rectangle (integer)
struct Recti
{
	int32 x = 0;
	int32 y = 0;
	int32 w = 0;
	int32 h = 0;

	constexpr Recti() = default;
	constexpr Recti(int32 xx, int32 yy, int32 ww, int32 hh)
	    : x(xx), y(yy), w(ww), h(hh)
	{
	}
};

}

#endif
