#include "ui/SettingsWindow.hpp"

#include <imgui.h>

#include <algorithm>
#include <string_view>

#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

// The key that was pressed in this frame, in GLFW's numbering. 0 for none.
int pressedKey() {
    static const struct { ImGuiKey key; int code; } kSpecial[] = {
        {ImGuiKey_Space, 32}, {ImGuiKey_Enter, 257}, {ImGuiKey_Tab, 258}, {ImGuiKey_Backspace, 259}, {ImGuiKey_Insert, 260},
        {ImGuiKey_Delete, 261}, {ImGuiKey_RightArrow, 262}, {ImGuiKey_LeftArrow, 263}, {ImGuiKey_DownArrow, 264},
        {ImGuiKey_UpArrow, 265}, {ImGuiKey_PageUp, 266}, {ImGuiKey_PageDown, 267}, {ImGuiKey_Home, 268}, {ImGuiKey_End, 269},
        {ImGuiKey_LeftBracket, '['}, {ImGuiKey_RightBracket, ']'}, {ImGuiKey_Comma, ','}, {ImGuiKey_Period, '.'},
        {ImGuiKey_Slash, '/'}, {ImGuiKey_Semicolon, ';'}, {ImGuiKey_Apostrophe, '\''}, {ImGuiKey_Minus, '-'},
        {ImGuiKey_Equal, '='}, {ImGuiKey_Backslash, '\\'}, {ImGuiKey_GraveAccent, '`'}};
    for (const auto& s : kSpecial) if (ImGui::IsKeyPressed(s.key, false)) return s.code;
    for (int i = 0; i < 26; ++i) if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_A + i), false)) return 'A' + i;
    for (int i = 0; i < 10; ++i) if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_0 + i), false)) return '0' + i;
    for (int i = 0; i < 12; ++i) if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_F1 + i), false)) return 290 + i;
    return 0;
}

}

void SettingsWindow::drawShortcuts(UiContext& c) {
    KeyMap& keys = c.settings.keys;
    if (Button("Restore standard keys")) {
        keys.Reset();
        recording_.reset();
        conflict_.clear();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Press a key's button, then the new key. Esc cancels, Backspace removes it.");
    if (!conflict_.empty()) WarningText(conflict_.c_str());
    if (recording_) {
        const ImGuiIO& io = ImGui::GetIO();
        const int key = pressedKey();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) recording_.reset(), tookEscape_ = true;
        else if (key != 0) {
            const KeyChord chord = key == 259 ? KeyChord{} : KeyChord{key, io.KeyCtrl, io.KeyShift};
            if (const auto taken = keys.Assign(*recording_, chord)) {
                conflict_ = ChordText(chord) + " already belongs to \"" + InfoOf(*taken).name + "\". Change that one first.";
            } else {
                conflict_.clear();
            }
            recording_.reset();
        }
    }
    if (!ImGui::BeginTable("keys", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) return;
    ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthFixed, 10.0f * ImGui::GetFontSize());
    for (std::size_t i = 0; i < kActionCount; ++i) {
        const Action action = static_cast<Action>(i);
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s: %s", InfoOf(action).category, InfoOf(action).name);
        ImGui::TableNextColumn();
        const std::string text = keys.Text(action);
        const std::string label = (recording_ == action ? "Press a key..." : text.empty() ? "None" : text) + "###key";
        if (Button(label.c_str(), {-FLT_MIN, 0.0f})) {
            recording_ = action;
            conflict_.clear();
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void SettingsWindow::Draw(UiContext& c) {
    tookEscape_ = false;
    if (!open) return;
    const ImGuiViewport& main = *ImGui::GetMainViewport();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(main.GetWorkCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({std::min(42.0f * em, main.WorkSize.x), std::min(30.0f * em, main.WorkSize.y)}, ImGuiCond_Appearing);
    ImGui::SetNextWindowBgAlpha(1.0f);
    if (ImGui::Begin("Settings", &open, ImGuiWindowFlags_NoDocking) && ImGui::BeginTabBar("settings")) {
        AppSettings& s = c.settings;
        if (ImGui::BeginTabItem("Appearance")) {
            FieldLabel("Theme");
            EnumCombo("##theme", s.theme, kThemeNames);
            FieldLabel("Text size");
            int percent = static_cast<int>(s.uiScale * 100.0f + 0.5f);
            SliderInt("##scale", &percent, 75, 200, "%d %%", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemDeactivatedAfterEdit()) s.uiScale = static_cast<float>(percent) / 100.0f;  // not while the slider would move away
            Checkbox("Animate buttons, menus and panels", &s.animations);
            Checkbox("Play the opening animation", &s.intro);
            ImGui::TextDisabled("Both stay off if animations are switched off in Windows.");
            FieldLabel("Units");
            int si = c.view.siUnits;
            if (Combo("##units", &si, "Astronomical (AU, km/s)\0SI (m, m/s)\0")) c.view.siUnits = si != 0;
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Performance")) {
            FieldLabel("Quality");
            EnumCombo("##quality", s.quality, kQualityNames);
            const QualityProfile& q = ProfileOf(s.quality);
            ImGui::TextDisabled("%s, %.0f%% resolution, glow %s, %d trail points,\nlensing %s, shadows %s, 3D models from %.0f px",
                                q.msaaSamples ? (std::to_string(q.msaaSamples) + "x antialiasing").c_str() : "No antialiasing",
                                100.0f * q.renderScale, q.bloomPasses ? "on" : "off", q.maxTrailPoints, q.lensing ? "on" : "off",
                                q.shadows ? "on" : "off", q.minModelRadiusPx);
            Checkbox("Lower the resolution when the graphics card is too slow", &s.adaptiveResolution);
            FieldLabel("Target");
            ImGui::BeginDisabled(!s.adaptiveResolution);
            SliderInt("##fps", &s.targetFps, 20, 240, "%d frames per second", ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            Checkbox("Match the display's refresh rate (VSync)", &s.vsync);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Files")) {
            Checkbox("Back up the open scene automatically", &s.autosave);
            ImGui::BeginDisabled(!s.autosave);
            FieldLabel("Every");
            SliderInt("##every", &s.autosaveSeconds, 10, 600, "%d s", ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            ImGui::TextWrapped("If the program or Windows crashes, the next start offers the backup.");
            ImGui::Spacing();
            if (Button("Clear the list of recent projects")) s.recent.clear();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Shortcuts")) {
            drawShortcuts(c);
            ImGui::EndTabItem();
        } else {
            recording_.reset();
        }
        SlidingUnderline();
        ImGui::EndTabBar();
    }
    ImGui::End();
    if (!open) recording_.reset();
}

}
