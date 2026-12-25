#include "ui/Widgets.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "physics/Constants.hpp"
#include "ui/Emblem.hpp"
#include "ui/Motion.hpp"
#include "ui/Theme.hpp"

namespace gravity {
namespace {

// Light where the pointer is, only inside the item.
void pointerLight(ImDrawList& list, const ImRect& box, float hover, ImU32 color) {
    if (hover <= 0.01f) return;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float reach = std::clamp(1.6f * box.GetHeight(), 24.0f, 120.0f);
    list.PushClipRect({box.Min.x + 1.0f, box.Min.y + 1.0f}, {box.Max.x - 1.0f, box.Max.y - 1.0f}, true);
    DrawGlow(list, {ImClamp(mouse.x, box.Min.x, box.Max.x), ImClamp(mouse.y, box.Min.y, box.Max.y)}, reach, Fade(color, 0.26f * hover));
    list.PopClipRect();
}

// The body of a button. Returns how far its content has moved down.
float plate(ImRect box, ImGuiID id, bool hovered, bool held, bool on) {
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImGuiStyle& style = ImGui::GetStyle();
    const float hover = Motion::Of(id, 0, hovered || held ? 1.0f : 0.0f, hovered ? 26.0f : 14.0f);
    ImGuiStorage& storage = *ImGui::GetStateStorage();
    const ImGuiID kValue = id ^ 0x51ED270Bu, kSpeed = id ^ 0x2F6E2B1u;  // not by reference: a new entry moves the others
    Motion::Spring press{storage.GetFloat(kValue), storage.GetFloat(kSpeed)};
    const float value = press.Step(held ? 1.0f : 0.0f, held ? 70.0f : 38.0f);  // down at once, back a little slower
    storage.SetFloat(kValue, press.value);
    storage.SetFloat(kSpeed, press.speed);
    const float in = std::min(0.015f * box.GetWidth(), 1.5f) * value, down = value;
    box.Min.x += in, box.Max.x -= in, box.Min.y += down, box.Max.y -= 0.35f * down;

    const ImU32 rest = ImGui::GetColorU32(on ? ImGuiCol_ButtonActive : ImGuiCol_Button), over = ImGui::GetColorU32(ImGuiCol_ButtonHovered);
    const bool strong = on || rest == ImGui::GetColorU32(ImGuiCol_ButtonActive);  // it keeps its own colour
    ImU32 fill = Blend(rest, strong ? Blend(rest, Palette::kAccentBright, 0.18f) : over, hover);
    if (!strong) fill = Blend(fill, ImGui::GetColorU32(ImGuiCol_ButtonActive), 0.8f * value);
    const float round = std::min(style.FrameRounding, 0.5f * box.GetHeight());
    list.AddRectFilled(box.Min, box.Max, fill, round);
    pointerLight(list, box, hover, ImGui::GetColorU32(ImGui::ColorConvertU32ToFloat4(Palette::kAccentBright)));
    if (style.FrameBorderSize > 0.0f) {
        const ImU32 border = on ? ImGui::GetColorU32(ImGui::ColorConvertU32ToFloat4(Palette::kAccentBright)) : ImGui::GetColorU32(ImGuiCol_Border);
        list.AddRect(box.Min, box.Max, Blend(border, ImGui::GetColorU32(ImGui::ColorConvertU32ToFloat4(Palette::kAccentBright)), 0.75f * hover), round, 0, style.FrameBorderSize);
        // A glint runs along the upper edge once, as the pointer arrives.
        if (hover > 0.02f && hover < 0.98f && hovered && box.GetWidth() > 2.0f * round) {
            const float at = ImLerp(box.Min.x + round, box.Max.x - round, hover), half = 0.22f * box.GetWidth();
            const ImU32 light = Fade(IM_COL32_WHITE, 0.55f * (1.0f - hover) * style.Alpha);
            const float left = std::max(at - half, box.Min.x + round), right = std::min(at + half, box.Max.x - round);
            list.AddRectFilledMultiColor({left, box.Min.y}, {at, box.Min.y + 1.0f}, light & ~IM_COL32_A_MASK, light, light, light & ~IM_COL32_A_MASK);
            list.AddRectFilledMultiColor({at, box.Min.y}, {right, box.Min.y + 1.0f}, light, light & ~IM_COL32_A_MASK, light & ~IM_COL32_A_MASK, light);
        }
    }
    return down;
}

// The part of ImGui::Button that is not drawing. False if it is out of sight.
bool behave(ImGuiID id, ImVec2 size, float baseline, ImRect& box, bool& hovered, bool& held, bool& pressed) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    pressed = hovered = held = false;
    if (window->SkipItems) return false;
    ImVec2 at = window->DC.CursorPos;
    if (baseline < window->DC.CurrLineTextBaseOffset) at.y += window->DC.CurrLineTextBaseOffset - baseline;
    box = ImRect(at, {at.x + size.x, at.y + size.y});
    ImGui::ItemSize(size, baseline);
    if (!ImGui::ItemAdd(box, id)) return false;
    pressed = ImGui::ButtonBehavior(box, id, &hovered, &held);
    ImGui::RenderNavCursor(box, id);
    return true;
}

}

void DrawIcon(ImDrawList& list, Icon icon, ImVec2 c, float size, ImU32 color) {
    const float r = 0.5f * size, line = std::max(size / 9.0f, 1.4f);
    const auto right = [&](float x, float w) { list.AddTriangleFilled({c.x + x, c.y - r}, {c.x + x + w, c.y}, {c.x + x, c.y + r}, color); };
    const auto left = [&](float x, float w) { list.AddTriangleFilled({c.x + x, c.y - r}, {c.x + x, c.y + r}, {c.x + x - w, c.y}, color); };
    switch (icon) {
        case Icon::None: break;
        case Icon::Play: right(-0.62f * r, 1.6f * r); break;
        case Icon::Pause:
            list.AddRectFilled({c.x - 0.75f * r, c.y - r}, {c.x - 0.2f * r, c.y + r}, color, 0.12f * r);
            list.AddRectFilled({c.x + 0.2f * r, c.y - r}, {c.x + 0.75f * r, c.y + r}, color, 0.12f * r);
            break;
        case Icon::StepForward: right(-0.85f * r, 1.25f * r); list.AddRectFilled({c.x + 0.5f * r, c.y - r}, {c.x + 0.85f * r, c.y + r}, color); break;
        case Icon::StepBack: left(0.85f * r, 1.25f * r); list.AddRectFilled({c.x - 0.85f * r, c.y - r}, {c.x - 0.5f * r, c.y + r}, color); break;
        case Icon::Faster: right(-r, r); right(0.0f, r); break;
        case Icon::Slower: left(r, r); left(0.0f, r); break;
        case Icon::Reverse: left(0.62f * r, 1.6f * r); break;
        case Icon::Restart: {
            list.PathArcTo(c, 0.85f * r, -0.9f, 3.9f, 20);
            list.PathStroke(color, 0, line);
            const ImVec2 tip(c.x + 0.85f * r * std::cos(-0.9f), c.y + 0.85f * r * std::sin(-0.9f));
            list.AddTriangleFilled({tip.x - 0.75f * r, tip.y - 0.05f * r}, {tip.x + 0.2f * r, tip.y - 0.6f * r}, {tip.x + 0.25f * r, tip.y + 0.4f * r}, color);
            break;
        }
        case Icon::Search:
            list.AddCircle({c.x - 0.2f * r, c.y - 0.2f * r}, 0.65f * r, color, 0, line);
            list.AddLine({c.x + 0.28f * r, c.y + 0.28f * r}, {c.x + 0.9f * r, c.y + 0.9f * r}, color, line);
            break;
        case Icon::Chevron: {
            const ImVec2 points[] = {{c.x - 0.6f * r, c.y - 0.3f * r}, {c.x, c.y + 0.3f * r}, {c.x + 0.6f * r, c.y - 0.3f * r}};
            list.AddPolyline(points, 3, color, 0, line);
            break;
        }
        case Icon::Cinema:
            for (const float x : {-1.0f, 1.0f}) for (const float y : {-1.0f, 1.0f}) {
                const ImVec2 corner(c.x + x * r, c.y + 0.75f * y * r), points[] = {{corner.x - 0.6f * x * r, corner.y}, corner, {corner.x, corner.y - 0.5f * y * r}};
                list.AddPolyline(points, 3, color, 0, line);
            }
            break;
    }
}

bool Button(const char* label, ImVec2 wanted) {
    const ImGuiID id = ImGui::GetID(label);
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 text = ImGui::CalcTextSize(label, nullptr, true);
    const ImVec2 size = ImGui::CalcItemSize(wanted, text.x + 2.0f * style.FramePadding.x, text.y + 2.0f * style.FramePadding.y);
    ImRect box;
    bool hovered, held, pressed;
    if (!behave(id, size, style.FramePadding.y, box, hovered, held, pressed)) return pressed;
    const float down = plate(box, id, hovered, held, false);
    box.Translate({0.0f, 0.5f * down});
    ImGui::RenderTextClipped({box.Min.x + style.FramePadding.x, box.Min.y + style.FramePadding.y}, {box.Max.x - style.FramePadding.x, box.Max.y - style.FramePadding.y}, label, nullptr, &text, style.ButtonTextAlign, &box);
    return pressed;
}

bool SmallButton(const char* label) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {ImGui::GetStyle().FramePadding.x, 0.0f});
    const bool pressed = Button(label);
    ImGui::PopStyleVar();
    return pressed;
}

bool ArrowButton(const char* name, ImGuiDir direction) {
    const float side = ImGui::GetFrameHeight();
    ImRect box;
    bool hovered, held, pressed;
    const ImGuiID id = ImGui::GetID(name);
    if (!behave(id, {side, side}, ImGui::GetStyle().FramePadding.y, box, hovered, held, pressed)) return pressed;
    const float down = plate(box, id, hovered, held, false), half = 0.5f * ImGui::GetFontSize();
    ImGui::RenderArrow(ImGui::GetWindowDrawList(), {box.GetCenter().x - half, box.GetCenter().y - half + 0.5f * down}, ImGui::GetColorU32(ImGuiCol_Text), direction);
    return pressed;
}

bool IconButton(const char* name, Icon icon, const char* text, ImVec2 size, const char* help, bool on) {
    ImRect box;
    bool hovered, held, pressed;
    const ImGuiID id = ImGui::GetID(name);
    const float em = ImGui::GetFontSize(), wide = text ? ImGui::CalcTextSize(text, nullptr, true).x : 0.0f, mark = 0.62f * em, gap = icon != Icon::None && text ? 0.45f * em : 0.0f;
    if (size.x <= 0.0f) size.x = wide + gap + (icon != Icon::None ? mark : 0.0f) + 1.4f * em;
    if (size.y <= 0.0f) size.y = ImGui::GetFrameHeight();
    const bool visible = behave(id, size, 0.5f * (size.y - em), box, hovered, held, pressed);
    if (visible) {
        const float down = plate(box, id, hovered, held, on);
        ImDrawList& list = *ImGui::GetWindowDrawList();
        const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
        const float all = wide + gap + (icon != Icon::None ? mark : 0.0f);
        float x = box.GetCenter().x - 0.5f * all;
        const float y = box.GetCenter().y + 0.5f * down;
        if (icon != Icon::None) DrawIcon(list, icon, {x + 0.5f * mark, y}, text ? mark : std::min(0.36f * size.y, 0.8f * em), color), x += mark + gap;
        if (text) list.AddText({x, y - 0.5f * em}, color, text, ImGui::FindRenderedTextEnd(text));
    }
    if (help && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", help);
    return pressed;
}

bool Feel(bool result, bool square) {
    const ImGuiLastItemData& item = ImGui::GetCurrentContext()->LastItemData;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems || item.ID == 0 || !(item.StatusFlags & ImGuiItemStatusFlags_Visible)) return result;
    const bool active = ImGui::IsItemActive();
    const float hover = Motion::Of(item.ID, 0, ImGui::IsItemHovered() || active ? 1.0f : 0.0f, 20.0f);
    if (hover <= 0.0f) return result;
    ImRect box = item.Rect;
    if (square) box.Max = {box.Min.x + ImGui::GetFrameHeight(), box.Min.y + ImGui::GetFrameHeight()};
    const ImU32 light = ImGui::GetColorU32(ImGui::ColorConvertU32ToFloat4(Palette::kAccentBright));
    pointerLight(*window->DrawList, box, hover * (active ? 1.0f : 0.7f), light);
    window->DrawList->AddRect(box.Min, box.Max, Fade(light, 0.7f * hover), ImGui::GetStyle().FrameRounding);
    return result;
}

void SlidingUnderline(ImGuiTabBar& bar, ImGuiStorage& storage, ImDrawList& list) {
    const ImGuiTabItem* tab = ImGui::TabBarFindTabByID(&bar, bar.SelectedTabId);
    if (!tab || tab->Width <= 0.0f) return;
    const float left = tab->Offset - bar.ScrollingAnim, right = left + tab->Width;
    // The bars of docked panels have small consecutive numbers as IDs, so those need mixing. Two seeds would not do: this hash gives 5 with 1 the same as 6 with 2.
    const ImGuiID start = ImHashData(&bar.ID, sizeof(bar.ID)), end = start ^ 0x5BD1E995u;
    float x0 = storage.GetFloat(start, left), x1 = storage.GetFloat(end, right);
    // The edge ahead is quicker, so the line stretches on its way.
    x0 = Motion::Approach(x0, left, left < x0 ? 30.0f : 16.0f);
    x1 = Motion::Approach(x1, right, right > x1 ? 30.0f : 16.0f);
    storage.SetFloat(start, x0);
    storage.SetFloat(end, x1);
    const float y = bar.BarRect.Max.y - std::max(0.12f * ImGui::GetFontSize(), 2.0f), round = 0.35f * ImGui::GetFontSize();
    list.PushClipRect(bar.BarRect.Min, bar.BarRect.Max, false);
    list.AddRectFilled({bar.BarRect.Min.x + x0 + round, y}, {bar.BarRect.Min.x + x1 - round, bar.BarRect.Max.y}, Palette::kAccentBright, 1.0f);
    list.PopClipRect();
}

void SlidingUnderline() {
    if (ImGuiTabBar* bar = ImGui::GetCurrentTabBar()) SlidingUnderline(*bar, *ImGui::GetStateStorage(), *ImGui::GetWindowDrawList());
}

std::string DurationText(double seconds) {
    static constexpr double kDay = 86400.0, kYear = 365.25 * kDay;
    const struct { double size; const char* unit; } units[] = {
        {1.0e9 * kYear, "billion years"}, {1.0e6 * kYear, "million years"}, {kYear, "years"}, {kDay, "days"},
        {3600.0, "hours"}, {60.0, "minutes"}, {1.0, "s"}};
    char text[64] = "";
    for (const auto& u : units) {
        if (std::abs(seconds) < 1.5 * u.size && u.size > 1.0) continue;
        std::snprintf(text, sizeof(text), "%.4g %s", seconds / u.size, u.unit);
        break;
    }
    return text;
}

std::string DistanceText(double metres) {
    static constexpr double kLightYear = 9.4607e15;
    char text[64];
    const double size = std::abs(metres);
    if (size >= 0.1 * kLightYear) std::snprintf(text, sizeof(text), "%.4g light-years", metres / kLightYear);
    else if (size >= 0.01 * AU) std::snprintf(text, sizeof(text), "%.5g AU", metres / AU);
    else std::snprintf(text, sizeof(text), "%.6g km", metres / 1000.0);
    return text;
}

void FieldLabel(const char* label) {
    const float em = ImGui::GetFontSize();
    if (ImGui::GetContentRegionAvail().x < 13.0f * em) {  // too narrow for both: the field goes below
        if (*label) ImGui::TextUnformatted(label);
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(7.5f * em);
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
}

void WarningText(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::kWarning);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

bool NumberEditor::Edit(const char* id, double& value, const Range& range, double unit, const char* format) {
    const ImGuiID self = ImGui::GetID(id);
    double shown = editing_ == self ? pending_ : value / unit;
    if (ImGui::InputDouble(id, &shown, 0.0, 0.0, format)) {
        editing_ = self;
        pending_ = shown;
        rejected_ = 0;
    }
    bool changed = false;
    if (editing_ == self && !ImGui::IsItemActive()) {
        editing_ = 0;
        if (!ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            if (std::isfinite(pending_) && pending_ >= range.min && pending_ <= range.max) {
                value = pending_ * unit;
                changed = true;
            } else {
                rejected_ = self;
                message_ = range.message;
            }
        }
    }
    if (rejected_ == self) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kError);
        ImGui::TextWrapped("%s", message_);
        ImGui::PopStyleColor();
    }
    return changed;
}

}
