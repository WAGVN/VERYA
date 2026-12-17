#ifndef CLASS_VERYA_WINDOW
#define CLASS_VERYA_WINDOW

#include <verya/core/Types.h>
#include <functional>
#include <string>

struct GLFWwindow;

namespace verya {

/// Display mode for an OS window
enum class WindowMode : uint8
{
	WINDOWED = 0,
	BORDERLESS = 1,
	FULLSCREEN = 2
};

/// Configuration for creating a GLFW window with Vulkan surface support
struct WindowDesc
{
	std::string title = "Verya 2D Engine";
	int32 width = 1280;
	int32 height = 720;
	bool resizable = true;
	bool vsync = true;
	bool visible = true;
	WindowMode mode = WindowMode::WINDOWED;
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
	void setShouldClose(bool value);
	void requestClose();

	void setTitle(const std::string &title);
	int32 width() const { return width_; }
	int32 height() const { return height_; }
	int32 framebufferWidth() const { return fbWidth_; }
	int32 framebufferHeight() const { return fbHeight_; }
	bool isMinimized() const { return fbWidth_ == 0 || fbHeight_ == 0; }

	/// Returns the window content scale (DPI scale) reported by the OS
	void contentScale(float &x, float &y) const;
	bool isIconified() const;

	/// Switches between windowed, borderless fullscreen, and exclusive fullscreen modes
	void setWindowMode(WindowMode mode);
	WindowMode windowMode() const { return windowMode_; }
	void cycleWindowMode();
	static std::string modeToString(WindowMode mode);
	static WindowMode modeFromString(const std::string &str);

	/// Switches between fullscreen and windowed placement
	void setFullscreen(bool enabled);
	void toggleFullscreen();
	bool isFullscreen() const { return windowMode_ != WindowMode::WINDOWED; }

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
	int32 windowedX_ = 0;
	int32 windowedY_ = 0;
	int32 windowedW_ = 1440;
	int32 windowedH_ = 900;
	mutable float cachedScaleX_ = 1.0f;
	mutable float cachedScaleY_ = 1.0f;
	WindowMode windowMode_ = WindowMode::WINDOWED;
	bool wasMaximized_ = false;
	bool resized_ = false;
	std::function<void(int32, int32)> resizeCallback_;
};

}

#endif
