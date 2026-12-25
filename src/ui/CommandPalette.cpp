#include "ui/CommandPalette.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>

#include "core/Fuzzy.hpp"

namespace gravity {

void CommandPalette::Draw(UiContext& c, const std::function<std::vector<Entry>()>& collect) {
    const char* title = "Search commands";
    bool search = false;
    if (opening_) {
        opening_ = false;
        query_.clear();
        entries_ = collect();
        search = true;
        ImGui::OpenPopup(title);
    }
    const ImGuiViewport& main = *ImGui::GetMainViewport();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos({main.GetWorkCenter().x, main.WorkPos.y + 0.15f * main.WorkSize.y}, ImGuiCond_Appearing, {0.5f, 0.0f});
    ImGui::SetNextWindowSize({std::min(36.0f * em, main.WorkSize.x), 24.0f * em});
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize)) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-FLT_MIN);
    // Enter runs the choice; Up and Down would otherwise belong to the text field.
    const bool enter = ImGui::InputTextWithHint("##query", "Type a command, object, scene or panel", &query_, ImGuiInputTextFlags_EnterReturnsTrue);
    search |= ImGui::IsItemEdited();
    if (search) {
        std::vector<std::pair<int, std::size_t>> scored;
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            if (const int score = FuzzyScore(query_, entries_[i].name)) scored.emplace_back(query_.empty() ? 1 : score, i);
        }
        std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        found_.clear();
        for (const auto& s : scored) found_.push_back(s.second);
        chosen_ = 0;
    }
    const int count = static_cast<int>(found_.size());
    const int move = ImGui::IsKeyPressed(ImGuiKey_DownArrow) - ImGui::IsKeyPressed(ImGuiKey_UpArrow);
    chosen_ = count > 0 ? std::clamp(chosen_ + move, 0, count - 1) : 0;
    int run = enter && count > 0 ? chosen_ : -1;
    if (count == 0) ImGui::TextWrapped("Nothing matches \"%s\".", query_.c_str());
    ImGui::BeginChild("list");
    for (int i = 0; i < count; ++i) {
        const Entry& entry = entries_[found_[static_cast<std::size_t>(i)]];
        ImGui::PushID(i);
        if (ImGui::Selectable(entry.name.c_str(), i == chosen_)) run = i;
        if (i == chosen_ && (move != 0 || search)) ImGui::SetScrollHereY();
        if (!entry.hint.empty()) {
            ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(entry.hint.c_str()).x);
            ImGui::TextDisabled("%s", entry.hint.c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (run >= 0 || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    if (run >= 0) entries_[found_[static_cast<std::size_t>(run)]].run(c);
}

}
