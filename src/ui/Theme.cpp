#include "ui/Theme.hpp"

namespace gravity {
namespace {

struct Badge {
    const char* text;
    const char* help;
    ImU32 color;
};

Badge badgeFor(ModelingKind kind) {
    switch (kind) {
        case ModelingKind::Physical:
            return {"Physical", "Measured values and Newtonian gravity.", Palette::kGood};
        case ModelingKind::Approximate:
            return {"Approx", "Simplified or estimated: good for understanding, not for exact numbers.", Palette::kWarning};
        case ModelingKind::ProceduralVisual: break;
    }
    return {"Visual", "Procedural visual approximation: made to look right, not simulated.", Palette::kViolet};
}

struct Shades {
    unsigned text, secondary, background, panel, control, hovered, active, fieldHovered, border, borderStrong;
    unsigned accent, accentBright, good, warning, error, violet;
};
// In the order of Theme. All text has a contrast of at least 4.5 to 1 against its panel and buttons; a test checks it.
constexpr Shades kShades[] = {
    {0xE8F0FA, 0x92A3BD, 0x05070D, 0x0B101B, 0x141D2E, 0x1D2C45, 0x0B5F80, 0x111A2B, 0x22304A, 0x4A6390,
     0x22B8DC, 0x5FE1FF, 0x4ADE9C, 0xFFB547, 0xFF7B8E, 0xB7A2FF},
    {0xE3EEFF, 0x9DB4D6, 0x060D1F, 0x0C1730, 0x17294D, 0x23407A, 0x0B5CAD, 0x12203F, 0x2C4778, 0x47659C,
     0x2F8FFF, 0x5CC8FF, 0x5BE3A0, 0xFFC857, 0xFF9494, 0xC9B8FF},
    {0xFFFFFF, 0xD6D6D6, 0x000000, 0x000000, 0x262626, 0x404040, 0x0050C8, 0x1C1C1C, 0xA8A8A8, 0xFFFFFF,
     0x4DA3FF, 0xFFE600, 0x5CFF7A, 0xFFD000, 0xFF9E9E, 0xE0C8FF},
    {0x141A24, 0x4A5568, 0xDFE4EC, 0xF5F7FA, 0xD3DAE5, 0xB9C5D6, 0x8DB4F5, 0xFFFFFF, 0x94A1B5, 0x6B7A90,
     0x1D5FD1, 0x0B4FB8, 0x12633A, 0x7A4700, 0xA81616, 0x5B2FB0}};

}

void ApplyTheme(Theme theme) {
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    s.WindowRounding = 0.0f;
    s.ChildRounding = 0.0f;
    s.TabRounding = 0.0f;
    // Distances are multiples of 4.
    s.PopupRounding = 8.0f;
    s.FrameRounding = 6.0f;
    s.GrabRounding = 4.0f;
    s.GrabMinSize = 8.0f;
    s.ScrollbarRounding = 4.0f;
    s.ScrollbarSize = 12.0f;
    s.WindowBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.WindowPadding = {12.0f, 8.0f};
    s.WindowMinSize = {120.0f, 72.0f};  // splitters stop here too, before a panel gets useless
    s.FramePadding = {8.0f, 4.0f};
    s.ItemSpacing = {8.0f, 6.0f};
    s.DockingSeparatorSize = 4.0f;
    s.TabBarOverlineSize = 0.0f;  // a line that slides under the tabs replaces it
    s.WindowMenuButtonPosition = ImGuiDir_None;

    const Shades& c = kShades[static_cast<int>(theme)];
    const auto set = [&s](std::initializer_list<ImGuiCol> targets, unsigned rgb, float alpha = 1.0f) {
        for (const ImGuiCol target : targets) {
            s.Colors[target] = {((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha};
        }
    };
    set({ImGuiCol_Text, ImGuiCol_InputTextCursor, ImGuiCol_CheckMark}, c.text);
    set({ImGuiCol_TextDisabled}, c.secondary);
    set({ImGuiCol_DockingEmptyBg, ImGuiCol_MenuBarBg, ImGuiCol_ScrollbarBg, ImGuiCol_TitleBg, ImGuiCol_TitleBgActive,
         ImGuiCol_TitleBgCollapsed, ImGuiCol_FrameBg, ImGuiCol_Tab, ImGuiCol_TabDimmed}, c.background);
    const float glass = HasSky(theme) ? 0.92f : 1.0f;  // the sky shines through a little
    set({ImGuiCol_WindowBg, ImGuiCol_TabSelected, ImGuiCol_TabDimmedSelected}, c.panel, glass);
    set({ImGuiCol_PopupBg}, c.panel, HasSky(theme) ? 0.97f : 1.0f);
    if (HasSky(theme)) for (const ImGuiCol bar : {ImGuiCol_MenuBarBg, ImGuiCol_Tab, ImGuiCol_TabDimmed}) s.Colors[bar].w = 0.72f;
    set({ImGuiCol_ChildBg, ImGuiCol_BorderShadow, ImGuiCol_TableRowBg}, 0x000000, 0.0f);
    set({ImGuiCol_TableRowBgAlt}, c.text, 0.05f);
    set({ImGuiCol_Header, ImGuiCol_Button, ImGuiCol_TableHeaderBg}, c.control);
    set({ImGuiCol_HeaderHovered, ImGuiCol_ButtonHovered, ImGuiCol_TabHovered}, c.hovered);
    set({ImGuiCol_HeaderActive, ImGuiCol_ButtonActive, ImGuiCol_TextSelectedBg, ImGuiCol_CheckboxSelectedBg}, c.active);
    set({ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive}, c.fieldHovered);
    set({ImGuiCol_Border, ImGuiCol_Separator, ImGuiCol_TableBorderStrong, ImGuiCol_TableBorderLight,
         ImGuiCol_ScrollbarGrab, ImGuiCol_TabDimmedSelectedOverline}, c.border);
    set({ImGuiCol_ScrollbarGrabHovered, ImGuiCol_ScrollbarGrabActive, ImGuiCol_ResizeGrip}, c.borderStrong);
    set({ImGuiCol_SliderGrab}, c.accent, 0.5f);  // the number stays readable on it
    set({ImGuiCol_TabSelectedOverline, ImGuiCol_SeparatorHovered, ImGuiCol_ResizeGripHovered,
         ImGuiCol_PlotLines, ImGuiCol_PlotHistogram}, c.accent);
    set({ImGuiCol_SliderGrabActive}, c.accent, 0.75f);
    set({ImGuiCol_SeparatorActive, ImGuiCol_ResizeGripActive,
         ImGuiCol_NavCursor, ImGuiCol_NavWindowingHighlight, ImGuiCol_TextLink}, c.accentBright);
    set({ImGuiCol_DockingPreview}, c.accent, 0.5f);
    set({ImGuiCol_ModalWindowDimBg, ImGuiCol_NavWindowingDimBg}, 0x05070B, 0.6f);

    const auto color = [](unsigned rgb) { return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255); };
    Palette::kAccent = color(c.accent);
    Palette::kAccentBright = color(c.accentBright);
    Palette::kGood = color(c.good);
    Palette::kWarning = color(c.warning);
    Palette::kError = color(c.error);
    Palette::kViolet = color(c.violet);
}

ImVec2 ModelingBadgeSize(ModelingKind kind) {
    const ImVec2 text = ImGui::CalcTextSize(badgeFor(kind).text);
    return {text.x + ImGui::GetFontSize(), text.y};
}

void DrawModelingBadge(ModelingKind kind) {
    const Badge badge = badgeFor(kind);
    const ImVec2 size = ModelingBadgeSize(kind), at = ImGui::GetCursorScreenPos(), end(at.x + size.x, at.y + size.y);
    ImGui::Dummy(size);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled(at, end, (badge.color & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 36), 0.5f * size.y);
    list.AddRect(at, end, (badge.color & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 150), 0.5f * size.y);
    list.AddText({at.x + 0.5f * ImGui::GetFontSize(), at.y}, badge.color, badge.text);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", badge.help);
}

}
