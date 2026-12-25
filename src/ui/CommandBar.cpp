#include "ui/CommandBar.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

#include "ui/Emblem.hpp"
#include "ui/Motion.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {

float WindowButtons::Width() { return std::round(2.75f * ImGui::GetFontSize()) * 3.0f; }

WindowButtons::Press WindowButtons::Draw(float height, bool maximized) {
    ImDrawList& list = *ImGui::GetForegroundDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const float em = ImGui::GetFontSize(), width = Width() / 3.0f, right = ImGui::GetMainViewport()->Pos.x + ImGui::GetMainViewport()->Size.x;
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), alarm = IM_COL32(0xD9, 0x1F, 0x3C, 255);
    Press result = Press::None;
    for (int i = 0; i < 3; ++i) {
        const ImVec2 at(right - width * static_cast<float>(3 - i), 0.0f), end(at.x + width, height);
        places_[i] = {at.x, at.y, end.x, end.y};
        const bool over = io.MousePos.x >= at.x && io.MousePos.x < end.x && io.MousePos.y >= at.y && io.MousePos.y < end.y;
        if (over && ImGui::IsMouseClicked(0)) held_ = i;
        const bool down = held_ == i && over;
        if (down && ImGui::IsMouseReleased(0)) result = static_cast<Press>(i + 1);
        hover_[i] = Motion::Approach(hover_[i], over && (held_ < 0 || held_ == i) ? 1.0f : 0.0f, over ? 26.0f : 12.0f);
        press_[i] = Motion::Approach(press_[i], down ? 1.0f : 0.0f, down ? 60.0f : 24.0f);

        const float h = hover_[i], pulse = i == 2 ? 0.25f * Motion::Heartbeat(ImGui::GetTime()) : 0.0f;
        const ImU32 light = i == 2 ? IM_COL32(0xFF, 0x7B, 0x8E, 255) : Palette::kAccentBright;
        if (h > 0.0f) {
            list.AddRectFilled(at, end, i == 2 ? Fade(alarm, h * (0.75f + pulse)) : Fade(light, 0.13f * h));
            list.PushClipRect(at, end, true);
            DrawGlow(list, {ImClamp(io.MousePos.x, at.x, end.x), ImClamp(io.MousePos.y, at.y, end.y)}, 0.9f * width, Fade(light, 0.3f * h));
            list.PopClipRect();
        }
        // The sign leans towards the pointer, by two pixels at most.
        ImVec2 c(0.5f * (at.x + end.x), 0.5f * height + press_[i]);
        c.x += h * std::clamp(0.12f * (io.MousePos.x - c.x), -2.0f, 2.0f);
        c.y += h * std::clamp(0.12f * (io.MousePos.y - c.y), -2.0f, 2.0f);
        const float r = 0.29f * em * (1.0f - 0.08f * press_[i]), line = std::max(em / 13.0f, 1.2f);
        const ImU32 color = Blend(Fade(text, 0.78f), i == 2 ? IM_COL32_WHITE : text, h);
        if (i == 0) {
            list.AddLine({c.x - r, c.y + 0.35f * r}, {c.x + r, c.y + 0.35f * r}, color, line);
        } else if (i == 1 && !maximized) {
            for (const float x : {-1.0f, 1.0f}) {  // opens like a reticle
                const float gap = 0.35f * r * h;
                const ImVec2 bracket[] = {{c.x + x * gap, c.y - r}, {c.x + x * r, c.y - r}, {c.x + x * r, c.y + r}, {c.x + x * gap, c.y + r}};
                list.AddPolyline(bracket, 4, color, 0, line);
            }
        } else if (i == 1) {
            const float s = 0.8f * r;
            list.AddRect({c.x - r, c.y - r + 2.0f * (r - s)}, {c.x - r + 2.0f * s, c.y + r}, color, 0.0f, 0, line);
            const ImVec2 back[] = {{c.x - r + 2.0f * (r - s), c.y - r + 2.0f * (r - s)}, {c.x - r + 2.0f * (r - s), c.y - r}, {c.x + r, c.y - r}, {c.x + r, c.y + r - 2.0f * (r - s)}, {c.x - r + 2.0f * s, c.y + r - 2.0f * (r - s)}};
            list.AddPolyline(back, 5, color, 0, line);
        } else {
            list.AddLine({c.x - r, c.y - r}, {c.x + r, c.y + r}, color, line);
            list.AddLine({c.x + r, c.y - r}, {c.x - r, c.y + r}, color, line);
        }
    }
    if (!io.MouseDown[0]) held_ = -1;
    return result;
}

void WindowButtons::Reserve(Caption& caption) const {
    for (const int i : {0, 2}) caption.controls.push_back({places_[i].x, places_[i].y, places_[i].z, places_[i].w});
    caption.maximize = {places_[1].x, places_[1].y, places_[1].z, places_[1].w};
}

// The usual workspaces side by side, the others behind the last one. Without room there is only that one.
bool CommandBar::workspaces(UiContext& c, bool room) {
    static constexpr LayoutPreset kUsual[] = {LayoutPreset::General, LayoutPreset::PhysicsLab, LayoutPreset::Animation};
    const float height = ImGui::GetFrameHeight(), em = ImGui::GetFontSize();
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const auto reserve = [this] {
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        caption_.controls.push_back({a.x, a.y, b.x, b.y});
    };
    ImVec2 chosen0 = start, chosen1 = start;
    bool usual = false;
    list.ChannelsSplit(2);
    list.ChannelsSetCurrent(1);
    ImGui::PushStyleColor(ImGuiCol_Button, 0);
    ImGui::PushStyleColor(ImGuiCol_Border, 0);
    const auto option = [&](const char* id, const char* text, Icon icon, const char* help) {
        const bool pressed = IconButton(id, icon, text, {0.0f, height}, help);
        reserve();
        return pressed;
    };
    if (room) {
        for (const LayoutPreset layout : kUsual) {
            const char* name = kLayoutNames[static_cast<int>(layout)];
            if (option(name, name, Icon::None, "Arranges the panels for this kind of work")) c.settings.layout = layout;
            if (c.settings.layout == layout) usual = true, chosen0 = ImGui::GetItemRectMin(), chosen1 = ImGui::GetItemRectMax();
            ImGui::SameLine(0.0f, 0.0f);
        }
    }
    const char* other = usual ? "More" : kLayoutNames[static_cast<int>(c.settings.layout)];
    if (option("more", other, Icon::Chevron, "All workspaces")) ImGui::OpenPopup("workspaces");
    if (!usual) chosen0 = ImGui::GetItemRectMin(), chosen1 = ImGui::GetItemRectMax();
    ImGui::PopStyleColor(2);
    const ImVec2 end = ImGui::GetItemRectMax();
    list.ChannelsSetCurrent(0);
    const float round = ImGui::GetStyle().FrameRounding;
    list.AddRectFilled(start, end, Fade(ImGui::GetColorU32(ImGuiCol_Button), 0.55f), round);
    list.AddRect(start, end, ImGui::GetColorU32(ImGuiCol_Border), round);
    if (markRight_ == 0.0f || end.x < markLeft_ + start.x) markLeft_ = chosen0.x - start.x, markRight_ = chosen1.x - start.x;
    markLeft_ = Motion::Approach(markLeft_, chosen0.x - start.x, chosen0.x - start.x < markLeft_ ? 28.0f : 16.0f);
    markRight_ = Motion::Approach(markRight_, chosen1.x - start.x, chosen1.x - start.x > markRight_ ? 28.0f : 16.0f);
    const ImVec2 a(start.x + markLeft_ + 2.0f, start.y + 2.0f), b(std::min(start.x + markRight_, end.x) - 2.0f, end.y - 2.0f);
    list.AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_ButtonActive), round - 1.0f);
    list.AddRect(a, b, Fade(Palette::kAccentBright, 0.6f), round - 1.0f);
    list.ChannelsMerge();
    ImGui::SetNextWindowPos({end.x - 8.0f * em, end.y + 4.0f}, ImGuiCond_Appearing);
    if (ImGui::BeginPopup("workspaces")) {
        for (std::size_t i = 0; i < std::size(kLayoutNames); ++i) {
            if (ImGui::MenuItem(kLayoutNames[i], nullptr, static_cast<std::size_t>(c.settings.layout) == i)) c.settings.layout = static_cast<LayoutPreset>(i);
        }
        ImGui::EndPopup();
    }
    return true;
}

void CommandBar::Draw(UiContext& c, const std::function<void(Action)>& run) {
    const float em = ImGui::GetFontSize(), height = std::round(2.618f * em);
    caption_ = {};
    caption_.height = height;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, {1.0f, 1.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
    const bool open = ImGui::BeginViewportSideBar("##command bar", ImGui::GetMainViewport(), ImGuiDir_Up, height,
                                                  ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
    if (!open) {
        ImGui::End();
        return;
    }
    ImGui::PushFont(DisplayFont(), 0.0f);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetWindowPos();
    const float width = ImGui::GetWindowWidth(), middle = at.y + 0.5f * height, wide = width / em;
    const double now = ImGui::GetTime();
    const bool running = !c.time.paused;
    const float beat = running ? Motion::Heartbeat(now) : 0.0f;
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), quiet = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const auto reserve = [this] {
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        caption_.controls.push_back({a.x, a.y, b.x, b.y});
    };

    // Left: the mark, whose star beats while the simulation runs, the name and the scene.
    float x = at.x + 0.7f * em;
    DrawEmblem(list, {x + 0.8f * em, middle}, 1.6f * em, 1.0f, 0.7f * beat);
    x += 2.2f * em;
    if (wide > 66.0f) {
        ImFont* font = ImGui::GetFont();
        const float size = 0.94f * em;
        x += SpacedText(&list, font, size, {x, middle - 0.5f * size}, text, "GRAVITY PLAYGROUND", 0.11f * em) + 1.1f * em;
        list.AddLine({x - 0.5f * em, middle - 0.55f * em}, {x - 0.5f * em, middle + 0.55f * em}, ImGui::GetColorU32(ImGuiCol_Border));
    }
    std::string scene = c.sceneName.empty() ? "Untitled scene" : c.sceneName;
    const float most = std::min(14.0f, 0.16f * wide) * em;
    if (ImGui::CalcTextSize(scene.c_str()).x > most) {
        while (scene.size() > 3 && ImGui::CalcTextSize((scene + "...").c_str()).x > most) {
            scene.pop_back();
            while (!scene.empty() && (static_cast<unsigned char>(scene.back()) & 0xC0) == 0xC0) scene.pop_back();  // not half a UTF-8 character
        }
        scene += "...";
    }
    if (c.unsaved) scene += " *";
    list.AddText({x, middle - 0.5f * em}, quiet, scene.c_str());
    const ImVec2 named = ImGui::CalcTextSize(scene.c_str());
    ImGui::SetCursorScreenPos({x, middle - 0.5f * named.y});
    ImGui::Dummy(named);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s", c.sceneName.empty() ? "This scene has no name yet." : c.sceneName.c_str(), c.unsaved ? "* It has changes that are not saved." : "Everything is saved.");
    x += named.x;
    if (c.unsaved) {
        x += 0.65f * em;
        DrawGlow(list, {x, middle}, (0.45f + 0.35f * Motion::Heartbeat(now)) * em, Fade(Palette::kWarning, 0.55f));
        list.AddCircleFilled({x, middle}, 0.2f * em, Palette::kWarning);
        x += 0.3f * em;
    }
    const float leftEnd = x + 1.0f * em;

    // Right: numbers, then the window's own buttons.
    float rightStart = at.x + width - WindowButtons::Width();
    if (now - numbersAt_ > 0.5) {  // often enough to follow, seldom enough to read
        numbersAt_ = now;
        fps_ = ImGui::GetIO().Framerate;
    }
    if (wide > 84.0f) {
        char numbers[96];
        std::snprintf(numbers, sizeof(numbers), "%.0f FPS   %.1f ms   %zu bodies", fps_, 1000.0f / std::max(fps_, 1.0f), c.world.bodies.size());
        const ImVec2 size = ImGui::CalcTextSize(numbers), from(rightStart - size.x - 2.2f * em, middle - 0.75f * em);
        list.AddRectFilled(from, {rightStart - 0.8f * em, middle + 0.75f * em}, Fade(ImGui::GetColorU32(ImGuiCol_Button), 0.5f), 0.75f * em);
        list.AddText({from.x + 0.7f * em, middle - 0.5f * em}, quiet, numbers);
        rightStart = from.x;
    }
    rightStart -= 0.8f * em;

    // Centre: workspaces, transport, search. What does not fit is left out, least important first.
    const float frame = ImGui::GetFrameHeight(), room = rightStart - leftEnd;
    const auto widthOf = [em](const char* s, bool icon) { return ImGui::CalcTextSize(s).x + 1.4f * em + (icon ? 1.07f * em : 0.0f); };
    const std::string searchKey = c.settings.keys.Text(Action::CommandSearch), search = "Search" + (searchKey.empty() ? "" : "  " + searchKey);
    bool all = true, find = true, state = true, words = true, keys = true;  // words: with the state in words; keys: search in full
    const float icon = 1.8f * em;
    const auto needed = [&] {
        float w = widthOf("Physics Lab", true);
        if (all) w += widthOf("General", false) + widthOf("Physics Lab", false) + widthOf("Animation", false) - widthOf("Physics Lab", true) + widthOf("Data Analysis", true);
        if (find) w += (keys ? widthOf(search.c_str(), true) : icon) + 0.6f * em;
        if (state) w += (words ? widthOf("Running", true) : icon) + 0.6f * em;
        return w + 2.4f * em;  // cinema
    };
    if (needed() > room) keys = false;
    if (needed() > room) words = false;
    if (needed() > room) all = false;
    if (needed() > room) state = false;
    if (needed() > room) find = false;
    if (needed() <= room) {
        const float w = needed();
        ImGui::SetCursorScreenPos({std::round(std::clamp(at.x + 0.5f * (width - w), leftEnd, rightStart - w)), std::round(middle - 0.5f * frame)});
        workspaces(c, all);
        ImGui::SameLine(0.0f, 0.6f * em);
        if (IconButton("cinema", Icon::Cinema, nullptr, {1.8f * em, frame}, ("Cinema: only the picture  " + c.settings.keys.Text(Action::Cinema)).c_str())) run(Action::Cinema);
        reserve();
        if (state) {
            ImGui::SameLine(0.0f, 0.6f * em);
            if (IconButton("state", running ? Icon::Pause : Icon::Play, !words ? nullptr : running ? "Running" : "Paused", {words ? widthOf("Running", true) : icon, frame}, running ? "Pause the simulation" : "Run the simulation")) run(Action::PlayPause);
            reserve();
            if (running) {
                const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                list.AddRect(a, b, Fade(Palette::kAccentBright, 0.15f + 0.45f * beat), ImGui::GetStyle().FrameRounding);
            }
        }
        if (find) {
            ImGui::SameLine(0.0f, 0.6f * em);
            if (IconButton("search", Icon::Search, keys ? search.c_str() : nullptr, {keys ? 0.0f : icon, frame}, ("Find any command, object, scene or panel  " + searchKey).c_str())) run(Action::CommandSearch);
            reserve();
        }
    }

    // A line of light under the bar, brighter with every beat.
    const float y = at.y + height - 1.0f, centre = at.x + 0.5f * width;
    const ImU32 line = ImGui::GetColorU32(ImGuiCol_Border), glow = Blend(line, Palette::kAccentBright, running ? 0.35f + 0.4f * beat : 0.12f);
    list.AddRectFilledMultiColor({at.x, y}, {centre, y + 1.0f}, line, glow, glow, line);
    list.AddRectFilledMultiColor({centre, y}, {at.x + width, y + 1.0f}, glow, line, line, glow);

    switch (buttons_.Draw(height, c.maximized)) {
        case WindowButtons::Press::Minimize: c.actions.minimize = true; break;
        case WindowButtons::Press::Maximize: c.actions.maximize = true; break;
        case WindowButtons::Press::Close: c.actions.closeWindow = true; break;
        case WindowButtons::Press::None: break;
    }
    buttons_.Reserve(caption_);
    ImGui::PopFont();
    ImGui::End();
}

}
