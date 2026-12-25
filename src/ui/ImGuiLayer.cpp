#include "ui/ImGuiLayer.hpp"

#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <implot.h>

#include <algorithm>
#include <filesystem>
#include <string_view>
#include <system_error>

#include "core/Window.hpp"
#include "ui/Motion.hpp"
#include "ui/Theme.hpp"

namespace gravity {

void CloseMenus() {
    if (ImGui::GetCurrentContext()->OpenPopupStack.Size > 0 && !ImGui::GetTopMostPopupModal()) ImGui::ClosePopupToLevel(0, true);
}

ImGuiLayer::ImGuiLayer(GLFWwindow* window) {
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // no layout file in the working directory
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;  // a drag in the viewport aims, it does not move the panel
    // Both are part of Windows; elsewhere ImGui's own font is used. The first is for reading. The second, the lettering
    // of instruments and road signs, is for the name and the command bar: see DisplayFont.
    for (const char* font : {"C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/bahnschrift.ttf"}) {
        std::error_code ignored;
        if (std::filesystem::exists(font, ignored)) io.Fonts->AddFontFromFileTTF(font, 17.0f);
    }
    glfwGetWindowContentScale(window, &displayScale_, nullptr);
    SetLook(Theme::ObsidianDark, 1.0f);
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330 core");
}

void ImGuiLayer::SetLook(Theme theme, float uiScale) {
    ApplyTheme(theme);
    ImVec4 legend = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    legend.w = 0.6f;  // the lines stay visible behind it
    ImPlot::GetStyle().Colors[ImPlotCol_LegendBg] = legend;
    ImPlot::GetStyle().PlotPadding = {6.0f, 4.0f};
    ImGui::GetStyle().ScaleAllSizes(displayScale_ * uiScale);
    ImGui::GetStyle().FontScaleDpi = displayScale_ * uiScale;
}

ImGuiLayer::~ImGuiLayer() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
}

void ImGuiLayer::BeginFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void ImGuiLayer::SetMotion(bool on) { Motion::reduced = !on || !SystemShowsAnimations(); }

// Works on the finished shapes, so every menu, dialog and tooltip gets it without knowing.
void ImGuiLayer::settleWindows() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImVec2 screen = g.IO.DisplaySize;
    for (ImGuiWindow* window : g.Windows) {
        if (window->Flags & ImGuiWindowFlags_ChildWindow && !window->DockIsActive) continue;  // goes with its parent, below
        if (!window->Active || window->Hidden) {
            ages_.erase(window->ID);
            continue;
        }
        const bool tooltip = window->Flags & ImGuiWindowFlags_Tooltip, popup = window->Flags & ImGuiWindowFlags_Popup;
        const bool dialog = !window->DockIsActive && (window->Flags & ImGuiWindowFlags_NoDocking) && !(window->Flags & ImGuiWindowFlags_NoTitleBar);
        const bool panel = window->DockIsActive && std::string_view(window->Name) != "Viewport";
        if (!tooltip && !popup && !dialog && !panel) continue;
        const float length = tooltip ? 0.09f : 0.16f;
        float& age = ages_[window->ID];
        age += Motion::Delta();
        if (Motion::reduced || age >= length) continue;
        const float shown = Motion::EaseOut(age / length), scale = tooltip || panel ? 1.0f : 0.965f + 0.035f * shown;
        const ImVec2 middle(window->Pos.x + 0.5f * window->Size.x, window->Pos.y + 0.5f * window->Size.y);
        for (ImGuiWindow* part : g.Windows) {
            if (!part->Active || part->Hidden || (part != window && (part->RootWindow != window || !(part->Flags & ImGuiWindowFlags_ChildWindow)))) continue;
            ImDrawList& list = *part->DrawList;
            std::vector<bool> still(static_cast<std::size_t>(list.VtxBuffer.Size), false);  // what dims the rest of the window stays in place
            for (ImDrawCmd& cmd : list.CmdBuffer) {
                if (cmd.ClipRect.x <= 0.0f && cmd.ClipRect.z >= screen.x) {
                    for (unsigned i = 0; i < cmd.ElemCount; ++i) still[cmd.VtxOffset + list.IdxBuffer[static_cast<int>(cmd.IdxOffset + i)]] = true;
                    continue;
                }
                cmd.ClipRect = {middle.x + (cmd.ClipRect.x - middle.x) * scale, middle.y + (cmd.ClipRect.y - middle.y) * scale,
                                middle.x + (cmd.ClipRect.z - middle.x) * scale, middle.y + (cmd.ClipRect.w - middle.y) * scale};
            }
            for (int i = 0; i < list.VtxBuffer.Size; ++i) {
                ImDrawVert& v = list.VtxBuffer[i];
                v.col = (v.col & ~IM_COL32_A_MASK) | (static_cast<ImU32>(static_cast<float>(v.col >> IM_COL32_A_SHIFT) * shown) << IM_COL32_A_SHIFT);
                if (!still[static_cast<std::size_t>(i)]) v.pos = {middle.x + (v.pos.x - middle.x) * scale, middle.y + (v.pos.y - middle.y) * scale};
            }
        }
    }
}

void ImGuiLayer::EndFrame(const std::function<void()>& behind) {
    ImGui::Render();
    settleWindows();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (behind) behind();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

}
