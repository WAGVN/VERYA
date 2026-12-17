#include <verya/platform/Window.h>
#include <verya/core/Log.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>

namespace verya {

namespace {

int gGlfwRefCount = 0;

void glfwErrorCallback(int error, const char *description)
{
	if (error == GLFW_PLATFORM_ERROR)
	{
		static std::mutex sRateMutex;
		static auto sLastWarn = std::chrono::steady_clock::time_point::min();
		static uint64 sSuppressed = 0;
		const auto now = std::chrono::steady_clock::now();
		std::lock_guard<std::mutex> lock(sRateMutex);
		if (sLastWarn == std::chrono::steady_clock::time_point::min() || (now - sLastWarn) >= std::chrono::seconds(10))
		{
			if (sSuppressed > 0)
			{
				VERYA_LOG_WARN("Platform", "GLFW display query warning (", error, "): ", (description ? description : ""),
				               " [suppressed ", sSuppressed, " repeats]");
				sSuppressed = 0;
			}
			else
			{
				VERYA_LOG_WARN("Platform", "GLFW display query warning (", error, "): ", (description ? description : ""));
			}
			sLastWarn = now;
		}
		else
		{
			++sSuppressed;
		}
		return;
	}
	VERYA_LOG_ERROR("Platform", "GLFW error ", error, ": ", (description ? description : ""));
}

const GLFWmonitor *pickSafeMonitor(const GLFWvidmode *&outMode)
{
	outMode = nullptr;
	GLFWmonitor *primary = glfwGetPrimaryMonitor();
	if (primary)
	{
		const GLFWvidmode *m = glfwGetVideoMode(primary);
		if (m && m->width > 0 && m->height > 0)
		{
			outMode = m;
			return primary;
		}
	}
	int count = 0;
	GLFWmonitor **monitors = glfwGetMonitors(&count);
	for (int i = 0; monitors && i < count; ++i)
	{
		if (!monitors[i])
			continue;
		const GLFWvidmode *m = glfwGetVideoMode(monitors[i]);
		if (m && m->width > 0 && m->height > 0)
		{
			outMode = m;
			return monitors[i];
		}
	}
	return nullptr;
}

GLFWmonitor *pickMonitorForWindow(GLFWwindow *win, const GLFWvidmode *&outMode)
{
	outMode = nullptr;
	if (!win)
		return const_cast<GLFWmonitor *>(pickSafeMonitor(outMode));

	if (GLFWmonitor *attached = glfwGetWindowMonitor(win))
	{
		const GLFWvidmode *m = glfwGetVideoMode(attached);
		if (m && m->width > 0 && m->height > 0)
		{
			outMode = m;
			return attached;
		}
	}

	int wx = 0, wy = 0, ww = 0, wh = 0;
	glfwGetWindowPos(win, &wx, &wy);
	glfwGetWindowSize(win, &ww, &wh);

	int count = 0;
	GLFWmonitor **monitors = glfwGetMonitors(&count);
	GLFWmonitor *bestMonitor = nullptr;
	const GLFWvidmode *bestMode = nullptr;
	int bestOverlap = -1;

	for (int i = 0; monitors && i < count; ++i)
	{
		GLFWmonitor *mon = monitors[i];
		if (!mon)
			continue;
		const GLFWvidmode *m = glfwGetVideoMode(mon);
		if (!m || m->width <= 0 || m->height <= 0)
			continue;
		int mx = 0, my = 0;
		glfwGetMonitorPos(mon, &mx, &my);
		const int mw = m->width;
		const int mh = m->height;
		const int overlapX = std::max(0, std::min(wx + ww, mx + mw) - std::max(wx, mx));
		const int overlapY = std::max(0, std::min(wy + wh, my + mh) - std::max(wy, my));
		const int overlap = overlapX * overlapY;
		if (overlap > bestOverlap)
		{
			bestOverlap = overlap;
			bestMonitor = mon;
			bestMode = m;
		}
	}

	if (bestMonitor && bestMode)
	{
		outMode = bestMode;
		return bestMonitor;
	}
	return const_cast<GLFWmonitor *>(pickSafeMonitor(outMode));
}

}

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

Window::Window() = default;

Window::~Window()
{
	destroy();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool Window::create(const WindowDesc &desc)
{
	if (window_)
		return true;

	if (gGlfwRefCount == 0)
	{
		glfwSetErrorCallback(glfwErrorCallback);
		if (!glfwInit())
		{
			VERYA_LOG_ERROR("Platform", "Failed to initialize GLFW");
			return false;
		}
	}
	++gGlfwRefCount;

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, desc.resizable ? GLFW_TRUE : GLFW_FALSE);
	glfwWindowHint(GLFW_VISIBLE, desc.visible ? GLFW_TRUE : GLFW_FALSE);

	window_ = glfwCreateWindow(desc.width, desc.height, desc.title.c_str(), nullptr, nullptr);
	if (!window_)
	{
		VERYA_LOG_ERROR("Platform", "Failed to create GLFW window");
		--gGlfwRefCount;
		if (gGlfwRefCount == 0)
			glfwTerminate();
		return false;
	}

	glfwSetWindowUserPointer(window_, this);
	glfwSetFramebufferSizeCallback(window_, onFramebufferResize);
	glfwSetWindowSizeCallback(window_, onWindowSize);

	glfwGetWindowPos(window_, &windowedX_, &windowedY_);
	glfwGetWindowSize(window_, &width_, &height_);
	windowedW_ = std::max(320, width_);
	windowedH_ = std::max(240, height_);
	glfwGetFramebufferSize(window_, &fbWidth_, &fbHeight_);

	if (desc.mode != WindowMode::WINDOWED)
		setWindowMode(desc.mode);

	VERYA_LOG_INFO("Platform", "Created window '", desc.title, "' (", fbWidth_, "x", fbHeight_, ")");
	return true;
}

void Window::destroy()
{
	if (!window_)
		return;

	glfwDestroyWindow(window_);
	window_ = nullptr;
	width_ = 0;
	height_ = 0;
	fbWidth_ = 0;
	fbHeight_ = 0;
	windowMode_ = WindowMode::WINDOWED;
	wasMaximized_ = false;

	--gGlfwRefCount;
	if (gGlfwRefCount <= 0)
	{
		gGlfwRefCount = 0;
		glfwTerminate();
	}
}

void Window::pollEvents()
{
	glfwPollEvents();
}

bool Window::isOpen() const
{
	return window_ != nullptr;
}

bool Window::shouldClose() const
{
	return !window_ || glfwWindowShouldClose(window_) != 0;
}

void Window::setShouldClose(bool value)
{
	if (window_)
		glfwSetWindowShouldClose(window_, value ? GLFW_TRUE : GLFW_FALSE);
}

void Window::requestClose()
{
	if (window_)
		glfwSetWindowShouldClose(window_, GLFW_TRUE);
}

void Window::setTitle(const std::string &title)
{
	if (window_)
		glfwSetWindowTitle(window_, title.c_str());
}

bool Window::consumeResizedFlag()
{
	const bool wasResized = resized_;
	resized_ = false;
	return wasResized;
}

bool Window::isIconified() const
{
	return !window_ || glfwGetWindowAttrib(window_, GLFW_ICONIFIED) != GLFW_FALSE || isMinimized();
}

void Window::contentScale(float &x, float &y) const
{
	x = cachedScaleX_;
	y = cachedScaleY_;
	if (!window_ || isIconified())
		return;

	float sx = cachedScaleX_;
	float sy = cachedScaleY_;
	glfwGetWindowContentScale(window_, &sx, &sy);
	if (std::isfinite(sx) && sx > 0.1f && std::isfinite(sy) && sy > 0.1f)
	{
		cachedScaleX_ = sx;
		cachedScaleY_ = sy;
		x = sx;
		y = sy;
	}
}

std::string Window::modeToString(WindowMode mode)
{
	switch (mode)
	{
		case WindowMode::WINDOWED: return "windowed";
		case WindowMode::BORDERLESS: return "borderless";
		case WindowMode::FULLSCREEN: return "fullscreen";
	}
	return "windowed";
}

WindowMode Window::modeFromString(const std::string &str)
{
	if (str == "borderless" || str == "borderless_window" || str == "borderless_fullscreen")
		return WindowMode::BORDERLESS;
	if (str == "fullscreen" || str == "exclusive_fullscreen")
		return WindowMode::FULLSCREEN;
	return WindowMode::WINDOWED;
}

void Window::setWindowMode(WindowMode mode)
{
	if (!window_ || windowMode_ == mode)
		return;

	// Save windowed bounds before entering borderless or fullscreen
	if (windowMode_ == WindowMode::WINDOWED)
	{
		wasMaximized_ = (glfwGetWindowAttrib(window_, GLFW_MAXIMIZED) == GLFW_TRUE);
		if (wasMaximized_)
			glfwRestoreWindow(window_);

		int wx = 80;
		int wy = 60;
		int ww = 1440;
		int wh = 900;
		glfwGetWindowPos(window_, &wx, &wy);
		glfwGetWindowSize(window_, &ww, &wh);
		if (ww >= 320 && wh >= 240 && wx > -30000 && wy > -30000)
		{
			windowedX_ = wx;
			windowedY_ = wy;
			windowedW_ = ww;
			windowedH_ = wh;
		}
	}

	if (mode == WindowMode::BORDERLESS)
	{
		const GLFWvidmode *vm = nullptr;
		GLFWmonitor *monitor = pickMonitorForWindow(window_, vm);
		if (!monitor || !vm)
		{
			VERYA_LOG_WARN("Platform", "Cannot switch to borderless mode: no active display mode available");
			return;
		}
		int mx = 0;
		int my = 0;
		glfwGetMonitorPos(monitor, &mx, &my);
		if (windowMode_ == WindowMode::FULLSCREEN)
			glfwSetWindowMonitor(window_, nullptr, mx, my, vm->width, vm->height, 0);
		if (glfwGetWindowAttrib(window_, GLFW_MAXIMIZED) == GLFW_TRUE)
			glfwRestoreWindow(window_);

		glfwSetWindowAttrib(window_, GLFW_DECORATED, GLFW_FALSE);
		glfwSetWindowAttrib(window_, GLFW_RESIZABLE, GLFW_FALSE);
		glfwSetWindowPos(window_, mx, my);
		glfwSetWindowSize(window_, vm->width, vm->height);
	}
	else if (mode == WindowMode::FULLSCREEN)
	{
		const GLFWvidmode *vm = nullptr;
		GLFWmonitor *monitor = pickMonitorForWindow(window_, vm);
		if (!monitor || !vm)
		{
			VERYA_LOG_WARN("Platform", "Cannot switch to fullscreen mode: no active display mode available");
			return;
		}
		glfwSetWindowAttrib(window_, GLFW_DECORATED, GLFW_TRUE);
		glfwSetWindowAttrib(window_, GLFW_RESIZABLE, GLFW_TRUE);
		glfwSetWindowMonitor(window_, monitor, 0, 0, vm->width, vm->height, vm->refreshRate);
	}
	else // WindowMode::WINDOWED
	{
		windowedW_ = std::max(320, windowedW_);
		windowedH_ = std::max(240, windowedH_);
		if (windowedX_ <= -30000 || windowedY_ <= -30000)
		{
			windowedX_ = 80;
			windowedY_ = 60;
		}

		const bool fromExclusiveFullscreen = (windowMode_ == WindowMode::FULLSCREEN);
		glfwSetWindowAttrib(window_, GLFW_DECORATED, GLFW_TRUE);
		glfwSetWindowAttrib(window_, GLFW_RESIZABLE, GLFW_TRUE);
		if (fromExclusiveFullscreen)
		{
			glfwSetWindowMonitor(window_, nullptr, windowedX_, windowedY_, windowedW_, windowedH_, 0);
		}
		else
		{
			glfwSetWindowPos(window_, windowedX_, windowedY_);
			glfwSetWindowSize(window_, windowedW_, windowedH_);
		}
		if (wasMaximized_)
		{
			glfwMaximizeWindow(window_);
			wasMaximized_ = false;
		}
	}

	windowMode_ = mode;
	glfwGetWindowSize(window_, &width_, &height_);
	glfwGetFramebufferSize(window_, &fbWidth_, &fbHeight_);
	resized_ = true;
	VERYA_LOG_INFO("Platform", "Window mode switched to '", modeToString(mode), "' (", fbWidth_, "x", fbHeight_, ")");
}

void Window::cycleWindowMode()
{
	switch (windowMode_)
	{
		case WindowMode::WINDOWED: setWindowMode(WindowMode::BORDERLESS); break;
		case WindowMode::BORDERLESS: setWindowMode(WindowMode::FULLSCREEN); break;
		case WindowMode::FULLSCREEN: setWindowMode(WindowMode::WINDOWED); break;
	}
}

void Window::setFullscreen(bool enabled)
{
	setWindowMode(enabled ? WindowMode::FULLSCREEN : WindowMode::WINDOWED);
}

void Window::toggleFullscreen()
{
	if (windowMode_ == WindowMode::WINDOWED)
		setWindowMode(WindowMode::BORDERLESS);
	else
		setWindowMode(WindowMode::WINDOWED);
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

void Window::onFramebufferResize(GLFWwindow *win, int width, int height)
{
	auto *self = static_cast<Window *>(glfwGetWindowUserPointer(win));
	if (!self)
		return;

	self->fbWidth_ = width;
	self->fbHeight_ = height;
	self->resized_ = true;
	if (self->resizeCallback_)
		self->resizeCallback_(width, height);
}

void Window::onWindowSize(GLFWwindow *win, int width, int height)
{
	auto *self = static_cast<Window *>(glfwGetWindowUserPointer(win));
	if (!self)
		return;

	self->width_ = width;
	self->height_ = height;
}

}
