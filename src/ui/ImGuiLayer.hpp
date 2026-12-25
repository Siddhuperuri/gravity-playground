#pragma once

#include <functional>
#include <unordered_map>

#include "core/AppSettings.hpp"

struct GLFWwindow;

namespace gravity {

void CloseMenus();  // ImGui does not see clicks on the title bar, which should close them too. Dialogs stay

// Starts and stops Dear ImGui. Create it after Input, whose GLFW callbacks it calls in turn.
class ImGuiLayer {
public:
    explicit ImGuiLayer(GLFWwindow* window);
    ~ImGuiLayer();
    ImGuiLayer(const ImGuiLayer&) = delete;
    ImGuiLayer& operator=(const ImGuiLayer&) = delete;

    void SetLook(Theme theme, float uiScale);
    void SetMotion(bool on);  // off as well if Windows is set to show no animations
    void BeginFrame();
    // Draws into the default framebuffer. behind draws first and shows wherever the panels are see-through.
    void EndFrame(const std::function<void()>& behind = {});

private:
    void settleWindows();  // lets menus, dialogs and panels fade in and grow into place

    float displayScale_ = 1.0f;
    std::unordered_map<unsigned, float> ages_;  // s since each window appeared
};

}
