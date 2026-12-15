#include <verya/platform/Input.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cctype>
#include <unordered_map>

namespace verya {

namespace {

std::unordered_map<GLFWwindow *, Input *> &windowInputMap()
{
	static std::unordered_map<GLFWwindow *, Input *> sMap;
	return sMap;
}

}

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Input::Input() = default;

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

void Input::attachToWindow(GLFWwindow *window)
{
	if (!window)
		return;

	windowInputMap()[window] = this;
	glfwSetKeyCallback(window, onKey);
	glfwSetMouseButtonCallback(window, onMouseButton);
	glfwSetCursorPosCallback(window, onCursorPos);
	glfwSetScrollCallback(window, onScroll);
}

void Input::beginFrame()
{
	prevKeys_ = currentKeys_;
	prevMouse_ = currentMouse_;
	mouseDelta_ = mousePos_ - prevMousePos_;
	prevMousePos_ = mousePos_;
	scrollDelta_ = pendingScroll_;
	pendingScroll_ = Vec2(0.0f, 0.0f);
}

void Input::setKeyState(KeyCode key, bool down)
{
	const int32 idx = static_cast<int32>(key);
	if (idx >= 0 && idx < MAX_KEYS)
		currentKeys_[idx] = down;
}

void Input::setMouseButtonState(MouseButton button, bool down)
{
	const int32 idx = static_cast<int32>(button);
	if (idx >= 0 && idx < MAX_MOUSE_BUTTONS)
		currentMouse_[idx] = down;
}

void Input::setMousePosition(const Vec2 &pos)
{
	mousePos_ = pos;
}

void Input::addScrollDelta(const Vec2 &delta)
{
	pendingScroll_ += delta;
}

bool Input::isKeyDown(KeyCode key) const
{
	const int32 idx = static_cast<int32>(key);
	return (idx >= 0 && idx < MAX_KEYS) ? currentKeys_[idx] : false;
}

bool Input::isKeyPressed(KeyCode key) const
{
	const int32 idx = static_cast<int32>(key);
	return (idx >= 0 && idx < MAX_KEYS) ? (currentKeys_[idx] && !prevKeys_[idx]) : false;
}

bool Input::isKeyReleased(KeyCode key) const
{
	const int32 idx = static_cast<int32>(key);
	return (idx >= 0 && idx < MAX_KEYS) ? (!currentKeys_[idx] && prevKeys_[idx]) : false;
}

bool Input::isMouseDown(MouseButton button) const
{
	const int32 idx = static_cast<int32>(button);
	return (idx >= 0 && idx < MAX_MOUSE_BUTTONS) ? currentMouse_[idx] : false;
}

bool Input::isMousePressed(MouseButton button) const
{
	const int32 idx = static_cast<int32>(button);
	return (idx >= 0 && idx < MAX_MOUSE_BUTTONS) ? (currentMouse_[idx] && !prevMouse_[idx]) : false;
}

bool Input::isMouseReleased(MouseButton button) const
{
	const int32 idx = static_cast<int32>(button);
	return (idx >= 0 && idx < MAX_MOUSE_BUTTONS) ? (!currentMouse_[idx] && prevMouse_[idx]) : false;
}

void Input::bindAction(const std::string &actionName, KeyCode key)
{
	actionBindings_[actionName].push_back(key);
}

bool Input::isActionDown(const std::string &actionName) const
{
	auto it = actionBindings_.find(actionName);
	if (it == actionBindings_.end())
		return false;
	for (KeyCode k : it->second)
	{
		if (isKeyDown(k))
			return true;
	}
	return false;
}

bool Input::isActionPressed(const std::string &actionName) const
{
	auto it = actionBindings_.find(actionName);
	if (it == actionBindings_.end())
		return false;
	for (KeyCode k : it->second)
	{
		if (isKeyPressed(k))
			return true;
	}
	return false;
}

KeyCode Input::keyFromName(const std::string &name)
{
	std::string upper = name;
	std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

	if (upper.size() == 1 && upper[0] >= 'A' && upper[0] <= 'Z')
		return static_cast<KeyCode>(upper[0]);
	if (upper.size() == 1 && upper[0] >= '0' && upper[0] <= '9')
		return static_cast<KeyCode>(upper[0]);
	if (upper == "SPACE")
		return KeyCode::SPACE;
	if (upper == "ENTER" || upper == "RETURN")
		return KeyCode::ENTER;
	if (upper == "ESCAPE" || upper == "ESC")
		return KeyCode::ESCAPE;
	if (upper == "TAB")
		return KeyCode::TAB;
	if (upper == "LEFT")
		return KeyCode::LEFT;
	if (upper == "RIGHT")
		return KeyCode::RIGHT;
	if (upper == "UP")
		return KeyCode::UP;
	if (upper == "DOWN")
		return KeyCode::DOWN;
	if (upper == "SHIFT" || upper == "LEFT_SHIFT")
		return KeyCode::LEFT_SHIFT;
	if (upper == "CTRL" || upper == "LEFT_CONTROL")
		return KeyCode::LEFT_CONTROL;
	if (upper == "E")
		return KeyCode::E;
	return KeyCode::UNKNOWN;
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

void Input::onKey(GLFWwindow *win, int key, int /*scancode*/, int action, int /*mods*/)
{
	auto it = windowInputMap().find(win);
	if (it == windowInputMap().end())
		return;
	if (key >= 0 && key < MAX_KEYS)
		it->second->currentKeys_[key] = (action != GLFW_RELEASE);
}

void Input::onMouseButton(GLFWwindow *win, int button, int action, int /*mods*/)
{
	auto it = windowInputMap().find(win);
	if (it == windowInputMap().end())
		return;
	if (button >= 0 && button < MAX_MOUSE_BUTTONS)
		it->second->currentMouse_[button] = (action != GLFW_RELEASE);
}

void Input::onCursorPos(GLFWwindow *win, double xpos, double ypos)
{
	auto it = windowInputMap().find(win);
	if (it == windowInputMap().end())
		return;
	it->second->mousePos_ = Vec2(static_cast<float>(xpos), static_cast<float>(ypos));
}

void Input::onScroll(GLFWwindow *win, double xoffset, double yoffset)
{
	auto it = windowInputMap().find(win);
	if (it == windowInputMap().end())
		return;
	it->second->pendingScroll_ += Vec2(static_cast<float>(xoffset), static_cast<float>(yoffset));
}

}
