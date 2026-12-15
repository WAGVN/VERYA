#ifndef CLASS_VERYA_WINDOW
#define CLASS_VERYA_WINDOW

#include <verya/core/Types.h>
#include <functional>
#include <string>

struct GLFWwindow;

namespace verya {

/// Configuration for creating a GLFW window with Vulkan surface support
struct WindowDesc
{
	std::string title = "Verya 2D Engine";
	int32 width = 1280;
	int32 height = 720;
	bool resizable = true;
	bool vsync = true;
	bool visible = true;
};

/// GLFW window wrapper owning the OS window and event callbacks
class Window
{
  public:
	Window();
	~Window();

	Window(const Window &) = delete;
	Window &operator=(const Window &) = delete;

	/// Initializes GLFW and creates the OS window
	bool create(const WindowDesc &desc);
	/// Destroys the window
	void destroy();

	/// Pumps OS/GLFW events
	void pollEvents();

	bool isOpen() const;
	bool shouldClose() const;
	void requestClose();

	void setTitle(const std::string &title);
	int32 width() const { return width_; }
	int32 height() const { return height_; }
	int32 framebufferWidth() const { return fbWidth_; }
	int32 framebufferHeight() const { return fbHeight_; }
	bool isMinimized() const { return fbWidth_ == 0 || fbHeight_ == 0; }

	bool consumeResizedFlag();
	GLFWwindow *nativeHandle() const { return window_; }

	void setResizeCallback(std::function<void(int32, int32)> cb) { resizeCallback_ = std::move(cb); }

  private:
	static void onFramebufferResize(GLFWwindow *win, int width, int height);
	static void onWindowSize(GLFWwindow *win, int width, int height);

	GLFWwindow *window_ = nullptr;
	int32 width_ = 0;
	int32 height_ = 0;
	int32 fbWidth_ = 0;
	int32 fbHeight_ = 0;
	bool resized_ = false;
	std::function<void(int32, int32)> resizeCallback_;
};

}

#endif
