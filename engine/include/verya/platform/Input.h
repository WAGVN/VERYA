#ifndef CLASS_VERYA_INPUT
#define CLASS_VERYA_INPUT

#include <verya/core/Types.h>
#include <verya/math/Math2D.h>
#include <array>
#include <string>
#include <unordered_map>
#include <vector>

struct GLFWwindow;

namespace verya {

/// Key codes matching GLFW key values so no platform header leaks into public API
enum class KeyCode : int32
{
	UNKNOWN = -1,
	SPACE = 32,
	APOSTROPHE = 39,
	COMMA = 44,
	MINUS = 45,
	PERIOD = 46,
	SLASH = 47,
	NUM_0 = 48,
	NUM_1 = 49,
	NUM_2 = 50,
	NUM_3 = 51,
	NUM_4 = 52,
	NUM_5 = 53,
	NUM_6 = 54,
	NUM_7 = 55,
	NUM_8 = 56,
	NUM_9 = 57,
	A = 65,
	B = 66,
	C = 67,
	D = 68,
	E = 69,
	F = 70,
	G = 71,
	H = 72,
	I = 73,
	J = 74,
	K = 75,
	L = 76,
	M = 77,
	N = 78,
	O = 79,
	P = 80,
	Q = 81,
	R = 82,
	S = 83,
	T = 84,
	U = 85,
	V = 86,
	W = 87,
	X = 88,
	Y = 89,
	Z = 90,
	ESCAPE = 256,
	ENTER = 257,
	TAB = 258,
	BACKSPACE = 259,
	INSERT = 260,
	DEL = 261,
	RIGHT = 262,
	LEFT = 263,
	DOWN = 264,
	UP = 265,
	F1 = 290,
	F2 = 291,
	F3 = 292,
	F4 = 293,
	F5 = 294,
	F6 = 295,
	F7 = 296,
	F8 = 297,
	F9 = 298,
	F10 = 299,
	F11 = 300,
	F12 = 301,
	LEFT_SHIFT = 340,
	LEFT_CONTROL = 341,
	LEFT_ALT = 342,
	RIGHT_SHIFT = 344,
	RIGHT_CONTROL = 345
};

enum class MouseButton : int32
{
	LEFT = 0,
	RIGHT = 1,
	MIDDLE = 2
};

/// Frame-synchronized keyboard, mouse, and named action input state
class Input
{
  public:
	static constexpr int32 MAX_KEYS = 512;
	static constexpr int32 MAX_MOUSE_BUTTONS = 8;

	Input();

	/// Hooks GLFW callbacks on the target window
	void attachToWindow(GLFWwindow *window);

	/// Advances frame input state (snapshots previous frame, resets per-frame deltas)
	void beginFrame();

	/// Programmatic state injection (for headless gameplay simulation & tests)
	void setKeyState(KeyCode key, bool down);
	void setMouseButtonState(MouseButton button, bool down);
	void setMousePosition(const Vec2 &pos);
	void addScrollDelta(const Vec2 &delta);

	bool isKeyDown(KeyCode key) const;
	bool isKeyPressed(KeyCode key) const;
	bool isKeyReleased(KeyCode key) const;

	bool isMouseDown(MouseButton button) const;
	bool isMousePressed(MouseButton button) const;
	bool isMouseReleased(MouseButton button) const;

	Vec2 mousePosition() const { return mousePos_; }
	Vec2 mouseDelta() const { return mouseDelta_; }
	Vec2 scrollDelta() const { return scrollDelta_; }

	/// Named input action bindings
	void bindAction(const std::string &actionName, KeyCode key);
	bool isActionDown(const std::string &actionName) const;
	bool isActionPressed(const std::string &actionName) const;

	/// Converts string key name ("W", "Space", "Left", etc.) to KeyCode
	static KeyCode keyFromName(const std::string &name);

  private:
	static void onKey(GLFWwindow *win, int key, int scancode, int action, int mods);
	static void onMouseButton(GLFWwindow *win, int button, int action, int mods);
	static void onCursorPos(GLFWwindow *win, double xpos, double ypos);
	static void onScroll(GLFWwindow *win, double xoffset, double yoffset);

	std::array<bool, MAX_KEYS> currentKeys_{};
	std::array<bool, MAX_KEYS> prevKeys_{};
	std::array<bool, MAX_MOUSE_BUTTONS> currentMouse_{};
	std::array<bool, MAX_MOUSE_BUTTONS> prevMouse_{};
	Vec2 mousePos_{ 0.0f, 0.0f };
	Vec2 prevMousePos_{ 0.0f, 0.0f };
	Vec2 mouseDelta_{ 0.0f, 0.0f };
	Vec2 scrollDelta_{ 0.0f, 0.0f };
	Vec2 pendingScroll_{ 0.0f, 0.0f };
	std::unordered_map<std::string, std::vector<KeyCode>> actionBindings_;
};

}

#endif
