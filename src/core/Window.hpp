#pragma once

#include <functional>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <vector>

struct GLFWwindow;

namespace gravity {

// The part of the window that acts as its title bar, in pixels from the top left corner.
struct Caption {
    float height = 0.0f;
    std::vector<glm::vec4> controls;     // left, top, right, bottom: places in it that take clicks themselves
    glm::vec4 maximize{0.0f};            // the button over which Windows 11 offers its snap layouts
};

bool SystemShowsAnimations();  // the setting in Windows, under Accessibility

// Owns GLFW and one OpenGL 3.3 Core window. Create at most one at a time.
// The window has no frame of its own: the program draws the title bar and says with setCaption where it is.
// Windows still moves, resizes, snaps and animates it like any other.
class Window {
public:
    Window(int width, int height, const char* title);  // throws std::runtime_error
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool shouldClose() const;
    void requestClose();
    void cancelClose();
    void pollEvents();
    void swapBuffers();
    void setVSync(bool enabled);
    void setCaption(Caption caption) { caption_ = std::move(caption); }
    void minimize();
    void toggleMaximized();
    bool maximized() const;
    bool captionPressed();       // since the last call; menus close then
    void setFullscreen(bool on);  // borderless, on the monitor that shows most of the window
    glm::ivec2 framebufferSize() const;  // pixels; (0, 0) while minimized
    GLFWwindow* handle() const { return window_; }

    // Windows keeps pollEvents to itself while the window is moved or resized, and calls this instead.
    std::function<void()> whileDragged;

private:
    struct Native;  // the Windows side

    GLFWwindow* window_ = nullptr;
    Native* native_ = nullptr;
    Caption caption_;
};

}
