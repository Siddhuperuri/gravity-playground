#pragma once

#include <imgui.h>

#include <cstddef>
#include <string>
#include <utility>

struct ImGuiTabBar;

namespace gravity {

std::string DurationText(double seconds);  // "5 days", "2.4 million years"
std::string DistanceText(double metres);   // km, AU or light-years

enum class Icon { None, Play, Pause, StepBack, StepForward, Reverse, Restart, Slower, Faster, Search, Chevron, Cinema };
void DrawIcon(ImDrawList& list, Icon icon, ImVec2 centre, float size, ImU32 color);

// Buttons that feel like switches: they light up under the pointer, give way when pressed and spring back.
// They act exactly like the ones of ImGui, whose colours and spacing they follow.
bool Button(const char* label, ImVec2 size = {0.0f, 0.0f});
bool SmallButton(const char* label);
bool ArrowButton(const char* id, ImGuiDir direction);
// name is what it does, shown on hover. text may be nullptr. on: it is the active one of several.
bool IconButton(const char* id, Icon icon, const char* text, ImVec2 size, const char* name, bool on = false);

// Gives the item before it the same light. Returns result, so it can wrap the call. square: only the box at its left.
bool Feel(bool result, bool square = false);
template <class... A> bool Checkbox(A&&... a) { return Feel(ImGui::Checkbox(std::forward<A>(a)...), true); }
template <class... A> bool SliderFloat(A&&... a) { return Feel(ImGui::SliderFloat(std::forward<A>(a)...)); }
template <class... A> bool SliderInt(A&&... a) { return Feel(ImGui::SliderInt(std::forward<A>(a)...)); }
template <class... A> bool SliderScalar(A&&... a) { return Feel(ImGui::SliderScalar(std::forward<A>(a)...)); }
template <class... A> bool Combo(A&&... a) { return Feel(ImGui::Combo(std::forward<A>(a)...)); }

// The line under the selected tab, which slides to the next one. For the tab bar that is open now.
void SlidingUnderline();
void SlidingUnderline(ImGuiTabBar& bar, ImGuiStorage& storage, ImDrawList& list);

// Puts a label on the left and leaves the cursor where a full-width field should go.
void FieldLabel(const char* label);
void WarningText(const char* text);

// Number fields that change the value only when the user finishes, so typing "5e24" never passes through 5.
// Invalid input is refused with a message under the field, and the old value stays.
class NumberEditor {
public:
    struct Range {
        double min, max;       // in the displayed unit
        const char* message;   // shown when the input is outside
    };
    // value is in SI units and shown divided by unit. True if it changed.
    bool Edit(const char* id, double& value, const Range& range, double unit = 1.0, const char* format = "%.6g");

private:
    ImGuiID editing_ = 0, rejected_ = 0;
    double pending_ = 0.0;
    const char* message_ = "";
};

// A combo for an enum whose values count up from 0.
template <class Enum, std::size_t N>
bool EnumCombo(const char* id, Enum& value, const char* const (&names)[N]) {
    int index = static_cast<int>(value);
    if (!Combo(id, &index, names, static_cast<int>(N))) return false;
    value = static_cast<Enum>(index);
    return true;
}

template <class Enum, std::size_t N>
bool EnumMenu(const char* label, Enum& value, const char* const (&names)[N]) {
    if (!ImGui::BeginMenu(label)) return false;
    bool changed = false;
    for (std::size_t i = 0; i < N; ++i) {
        if (!ImGui::MenuItem(names[i], nullptr, static_cast<std::size_t>(value) == i)) continue;
        value = static_cast<Enum>(i);
        changed = true;
    }
    ImGui::EndMenu();
    return changed;
}

}
