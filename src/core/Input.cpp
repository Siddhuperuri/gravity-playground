#include "core/Input.hpp"

#include <cstddef>

namespace gravity {
namespace {

// GLFW reports unknown keys as -1.
template <std::size_t N>
bool at(const std::array<bool, N>& states, int index) {
    return index >= 0 && static_cast<std::size_t>(index) < N && states[index];
}

}

Input::Input(GLFWwindow* window) : window_(window) {
    glfwSetWindowUserPointer(window, this);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    glfwGetCursorPos(window, &mousePos_.x, &mousePos_.y);

    glfwSetKeyCallback(window, [](GLFWwindow* w, int key, int, int action, int) {
        auto* self = static_cast<Input*>(glfwGetWindowUserPointer(w));
        if (key < 0 || key > GLFW_KEY_LAST) return;
        self->keyDown_[key] = action != GLFW_RELEASE;
        if (action == GLFW_PRESS) self->keyPressed_[key] = true;
    });
    glfwSetMouseButtonCallback(window, [](GLFWwindow* w, int button, int action, int) {
        auto* self = static_cast<Input*>(glfwGetWindowUserPointer(w));
        if (button < 0 || button > GLFW_MOUSE_BUTTON_LAST) return;
        self->mouseDown_[button] = action != GLFW_RELEASE;
        if (action == GLFW_PRESS) self->mousePressed_[button] = true;
    });
    glfwSetCursorPosCallback(window, [](GLFWwindow* w, double x, double y) {
        static_cast<Input*>(glfwGetWindowUserPointer(w))->mousePos_ = {x, y};
    });
    glfwSetScrollCallback(window, [](GLFWwindow* w, double x, double y) {
        static_cast<Input*>(glfwGetWindowUserPointer(w))->scroll_ += glm::dvec2{x, y};
    });
}

void Input::CaptureCursor(bool capture) {
    if (capture == captured_) return;
    captured_ = capture;
    glfwSetInputMode(window_, GLFW_CURSOR, capture ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    glfwGetCursorPos(window_, &mousePos_.x, &mousePos_.y);  // letting go puts it back where it was
}

void Input::BeginFrame() {
    keyPressed_.fill(false);
    mousePressed_.fill(false);
    scroll_ = {0.0, 0.0};
}

bool Input::IsKeyDown(int key) const { return at(keyDown_, key); }
bool Input::WasKeyPressed(int key) const { return at(keyPressed_, key); }
bool Input::WasPressed(KeyChord chord) const {
    const bool ctrl = IsKeyDown(GLFW_KEY_LEFT_CONTROL) || IsKeyDown(GLFW_KEY_RIGHT_CONTROL);
    const bool shift = IsKeyDown(GLFW_KEY_LEFT_SHIFT) || IsKeyDown(GLFW_KEY_RIGHT_SHIFT);
    return chord.key != 0 && WasKeyPressed(chord.key) && ctrl == chord.ctrl && shift == chord.shift;
}
bool Input::IsMouseDown(int button) const { return at(mouseDown_, button); }
bool Input::WasMousePressed(int button) const { return at(mousePressed_, button); }

}
