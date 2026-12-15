#include <verya/platform/Window.h>
#include <verya/core/Log.h>
#include <GLFW/glfw3.h>

namespace verya {

namespace {

int gGlfwRefCount = 0;

void glfwErrorCallback(int error, const char *description)
{
	VERYA_LOG_ERROR("Platform", "GLFW error ", error, ": ", (description ? description : ""));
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

	glfwGetWindowSize(window_, &width_, &height_);
	glfwGetFramebufferSize(window_, &fbWidth_, &fbHeight_);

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
