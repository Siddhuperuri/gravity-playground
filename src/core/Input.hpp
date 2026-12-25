#pragma once

#include <GLFW/glfw3.h>

#include <array>
#include <glm/vec2.hpp>

#include "core/KeyMap.hpp"

namespace gravity {

// Collects GLFW events for one window. Call BeginFrame() before polling events.
class Input {
public:
    explicit Input(GLFWwindow* window);  // takes the window's user pointer and input callbacks
    Input(const Input&) = delete;        // GLFW holds `this`
    Input& operator=(const Input&) = delete;

    void BeginFrame();
    bool IsKeyDown(int key) const;
    bool WasKeyPressed(int key) const;
    bool WasPressed(KeyChord chord) const;  // with exactly these modifiers held
    bool IsMouseDown(int button) const;
    bool WasMousePressed(int button) const;
    glm::dvec2 GetMousePos() const { return mousePos_; }  // screen coordinates, not framebuffer pixels
    glm::dvec2 GetScrollDelta() const { return scroll_; }

    void CaptureCursor(bool capture);  // hides it and lets it move without end

private:
    GLFWwindow* window_;
    bool captured_ = false;
    std::array<bool, GLFW_KEY_LAST + 1> keyDown_{}, keyPressed_{};
    std::array<bool, GLFW_MOUSE_BUTTON_LAST + 1> mouseDown_{}, mousePressed_{};
    glm::dvec2 mousePos_{0.0, 0.0};
    glm::dvec2 scroll_{0.0, 0.0};
};

}
