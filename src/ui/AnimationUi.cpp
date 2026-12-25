#include "ui/AnimationUi.hpp"

#include <algorithm>
#include <cmath>

#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {

bool AnimationUi::isSelected(const KeyRef& ref) const { return std::find(selection.begin(), selection.end(), ref) != selection.end(); }

void AnimationUi::select(const KeyRef& ref, bool add) {
    const auto it = std::find(selection.begin(), selection.end(), ref);
    if (!add) selection = {ref};
    else if (it == selection.end()) selection.push_back(ref);
    else selection.erase(it);
}

void AnimationUi::prune(const AnimationClip& clip) {
    selection.erase(std::remove_if(selection.begin(), selection.end(), [&](const KeyRef& r) {
        const AnimationTrack* t = clip.Find(r.target, r.channel);
        return !t || std::none_of(t->keys.begin(), t->keys.end(), [&](const Keyframe& k) { return k.frame == r.frame; });
    }), selection.end());
}

std::string TargetName(const UiContext& c, uint64_t target, bool camera) {
    if (camera) {
        const SceneCamera* found = c.clip.FindCamera(target);
        return found ? found->name : "Deleted camera";
    }
    if (target == 0) return "Whole scene";
    const auto v = c.visuals.find(target);
    return v != c.visuals.end() ? v->second.name : "Deleted body";
}

ImVec4 ChannelColor(Channel channel) {
    const ImU32 colors[] = {Palette::kError, Palette::kGood, Palette::kAccentBright, Palette::kWarning, Palette::kViolet};
    if (channel == Channel::Red) return ImGui::ColorConvertU32ToFloat4(Palette::kError);
    return ImGui::ColorConvertU32ToFloat4(colors[static_cast<std::size_t>(channel) % 5]);
}

void KeyCamera(UiContext& c, uint64_t id) {
    // What it shows now includes its tracks, but must not include the body it follows.
    PhysicsWorld nothing;
    const auto camera = c.clip.EvaluateCamera(id, c.timeline.frame, nothing);
    if (!camera) return;
    for (int i = static_cast<int>(Channel::CameraX); i <= static_cast<int>(Channel::CameraTarget); ++i) {
        // Without a followed body such a key would only be in the way.
        if (static_cast<Channel>(i) == Channel::CameraTarget && camera->trackedBody == 0 && !c.clip.Find(id, Channel::CameraTarget)) continue;
        c.clip.SetKey(id, static_cast<Channel>(i), std::round(c.timeline.frame), ValueOf(static_cast<Channel>(i), *camera));
    }
}

void KeyMenuItems(UiContext& c) {
    const double frame = std::round(c.timeline.frame);
    const Body* body = c.world.FindBody(c.controller.selectedId);
    const auto v = c.visuals.find(c.controller.selectedId);
    if (body && v != c.visuals.end()) {
        const auto key = [&](std::initializer_list<Channel> channels) {
            for (const Channel channel : channels) c.clip.SetKey(body->id, channel, frame, ValueOf(channel, *body, v->second));
        };
        ImGui::TextDisabled("%s, frame %.0f", v->second.name.c_str(), frame);
        if (ImGui::MenuItem("Position")) key({Channel::PositionX, Channel::PositionY, Channel::PositionZ});
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The body then follows its keys instead of gravity. It still pulls on others.");
        if (ImGui::MenuItem("Rotation")) key({Channel::AxialTilt, Channel::PoleDirection, Channel::Spin});
        if (ImGui::MenuItem("Size")) key({Channel::Size});
        if (!v->second.modelPath.empty() && ImGui::MenuItem("Model stretch")) key({Channel::StretchX, Channel::StretchY, Channel::StretchZ});
        if (ImGui::MenuItem("Color and glow")) key({Channel::Red, Channel::Green, Channel::Blue, Channel::Glow});
        if (!v->second.modelPath.empty() && ImGui::MenuItem("Model tint and emission")) key({Channel::Tint, Channel::Emission});
        if (IsLuminousStar(v->second.type) && ImGui::MenuItem("Starlight")) key({Channel::LightIntensity});
    } else {
        ImGui::TextDisabled("Select a body to animate it.");
    }
    const uint64_t camera = c.clip.CameraAt(c.timeline.frame);
    if (camera != 0 && ImGui::MenuItem(("Camera: " + TargetName(c, camera, true)).c_str())) KeyCamera(c, camera);
    ImGui::SeparatorText("Whole scene");
    const auto scene = [&](Channel channel, float least, float most, const char* tip) {
        float value = static_cast<float>(SceneValue(c.clip, channel, frame));
        ImGui::SetNextItemWidth(8.0f * ImGui::GetFontSize());
        if (SliderFloat(InfoOf(channel).name, &value, least, most, "%.2f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) c.clip.SetKey(0, channel, frame, value);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nChanging it sets a key at frame %.0f.", tip, frame);
    };
    scene(Channel::PlaybackSpeed, 0.05f, 20.0f, "How fast the simulation runs: below 1 is slow motion. Bakes, renders and exports follow it.");
    scene(Channel::ParticleSize, 0.1f, 20.0f, "Of the dots in belts, clusters and galaxies.");
    scene(Channel::ParticleGlow, 0.1f, 20.0f, "Of the dots in belts, clusters and galaxies.");
}

bool SameLineIfFits(float width) {
    ImGui::SameLine();
    if (ImGui::GetContentRegionAvail().x >= width) return true;
    ImGui::NewLine();
    return false;
}

void TransportControls(UiContext& c) {
    const float em = ImGui::GetFontSize();
    if (Button("Stop")) c.actions.stop = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pauses and goes to the first frame.");
    ImGui::SameLine();
    if (ArrowButton("##back", ImGuiDir_Left)) c.actions.stepBack = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("One frame back");
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    if (Button(c.time.paused ? "Play" : "Pause", {4.5f * em, 0.0f})) c.time.paused = !c.time.paused;
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (ArrowButton("##forward", ImGuiDir_Right)) c.actions.step = true;
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", c.bake.state == BakeStatus::State::Current ? "One frame forward" : "One physics step forward");
    }
}

void KeyShortcuts(UiContext& c, AnimationUi& ui) {
    if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) || ImGui::GetIO().WantTextInput) return;
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) c.clip.DeleteKeys(ui.selection);
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) c.clip.DuplicateKeys(ui.selection, 10);
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) {
        ui.selection.clear();
        for (const AnimationTrack& t : c.clip.tracks) for (const Keyframe& k : t.keys) ui.selection.push_back({t.target, t.channel, k.frame});
    }
    if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_I, false)) ui.openKeyMenu = true;
    if (!io.KeyCtrl && !ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Space, false)) c.time.paused = !c.time.paused;
    // Alt keeps the plain arrows for moving between controls.
    const int move = ImGui::IsKeyPressed(ImGuiKey_RightArrow) - ImGui::IsKeyPressed(ImGuiKey_LeftArrow);
    if (io.KeyAlt && move != 0) c.clip.MoveKeys(ui.selection, move);
}

void InterpolationCombo(UiContext& c, AnimationUi& ui) {
    ImGui::BeginDisabled(ui.selection.empty());
    Interpolation shown = Interpolation::Bezier;
    if (!ui.selection.empty()) {
        const KeyRef& r = ui.selection.front();
        if (const AnimationTrack* t = c.clip.Find(r.target, r.channel)) for (const Keyframe& k : t->keys) if (k.frame == r.frame) shown = k.interpolation;
    }
    ImGui::SetNextItemWidth(9.0f * ImGui::GetFontSize());
    if (EnumCombo("##interpolation", shown, kInterpolationNames)) {
        for (AnimationTrack& t : c.clip.tracks) for (Keyframe& k : t.keys) if (ui.isSelected({t.target, t.channel, k.frame})) k.interpolation = shown;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("How the selected keys lead to the next one.");
    ImGui::EndDisabled();
}

}
