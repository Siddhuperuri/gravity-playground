#include "ui/SystemGeneratorModal.hpp"

#include <imgui.h>

#include <algorithm>

#include "ui/Widgets.hpp"

namespace gravity {
namespace {

bool range(const char* label, const char* id, double& low, double& high, float least, float most, const char* format, bool logarithmic) {
    FieldLabel(label);
    float from = static_cast<float>(low), to = static_cast<float>(high);
    const bool changed = ImGui::DragFloatRange2(id, &from, &to, 0.005f * (logarithmic ? to : most), least, most, format, format,
                                                ImGuiSliderFlags_AlwaysClamp | (logarithmic ? ImGuiSliderFlags_Logarithmic : 0));
    if (changed) low = from, high = to;
    return changed;
}
bool slider(const char* label, const char* id, double& value, float least, float most, const char* format, const char* tip) {
    FieldLabel(label);
    float v = static_cast<float>(value);
    const bool changed = SliderFloat(id, &v, least, most, format, ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    if (changed) value = v;
    return changed;
}
bool count(const char* label, const char* id, int& value, int least, int most) {
    FieldLabel(label);
    return SliderInt(id, &value, least, most, "%d", ImGuiSliderFlags_AlwaysClamp);
}

}

void SystemGeneratorModal::Draw(UiContext& c) {
    const char* title = "Create a system";
    bool changed = false;
    if (opening_) {
        opening_ = false;
        changed = true;
        ImGui::OpenPopup(title);
    }
    const ImGuiViewport& main = *ImGui::GetMainViewport();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(main.GetWorkCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::SetNextWindowSizeConstraints({std::min(34.0f * em, main.WorkSize.x), 0.0f}, {std::min(34.0f * em, main.WorkSize.x), main.WorkSize.y});
    bool open = true;
    if (!ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_AlwaysAutoResize)) return;
    CustomSystemParams& p = params_;
    ImGui::SeparatorText("Bodies");
    changed |= count("Stars", "##stars", p.stars, 1, 3);
    changed |= count("Planets", "##planets", p.planets, 0, 20);
    changed |= count("Moons per planet", "##moons", p.moonsPerPlanet, 0, 5);
    ImGui::SeparatorText("Planets");
    ImGui::BeginDisabled(p.planets == 0);
    changed |= range("Distance", "##distance", p.minDistanceAu, p.maxDistanceAu, 0.05f, 200.0f, "%.2f AU", true);
    changed |= range("Mass", "##mass", p.minMassEarths, p.maxMassEarths, 0.01f, 4000.0f, "%.2f Earths", true);
    changed |= range("Eccentricity", "##eccentricity", p.minEccentricity, p.maxEccentricity, 0.0f, 0.8f, "%.2f", false);
    changed |= slider("Tilt up to", "##tilt", p.maxInclinationDeg, 0.0f, 90.0f, "%.0f deg", "Of the orbits. Motion stays flat; it shows on 3D models and in 3D exports.");
    changed |= slider("Speed", "##speed", p.speedScale, 0.3f, 1.6f, "%.2f x", "1 keeps the orbits above. From about 1.41 on planets escape.");
    changed |= slider("Variation", "##variation", p.speedVariation, 0.0f, 0.5f, "%.2f", "Changes each planet's speed at random by up to this share.");
    ImGui::EndDisabled();
    ImGui::SeparatorText("Scene");
    FieldLabel("Arrangement");
    if (ImGui::InputInt("##seed", &seed_)) {
        seed_ = std::max(seed_, 0);
        changed = true;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Another number gives another random arrangement.");
    if (ImGui::RadioButton("Replace the scene", !add_)) add_ = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Add at the origin", add_)) add_ = true;

    if (changed) warnings_ = CustomSystemWarnings(p, static_cast<uint32_t>(seed_));
    if (warnings_.empty()) ImGui::TextDisabled("These orbits should stay stable.");
    for (const std::string& warning : warnings_) WarningText(warning.c_str());
    ImGui::Spacing();
    if (Button("Create")) {
        c.actions.load = LoadRequest{nullptr, add_, static_cast<uint32_t>(seed_), 0, Sanitized(p)};
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (Button("Standard values")) {
        p = {};
        warnings_ = CustomSystemWarnings(p, static_cast<uint32_t>(seed_));
    }
    ImGui::SameLine();
    if (Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

}
