#include "ui/CameraEditorPanel.hpp"

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

#include "physics/Constants.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {

void CameraEditorPanel::NewCamera(UiContext& c) {
    SceneCamera camera;
    camera.position = c.camera.position;
    camera.heightM = c.camera.viewportHeight / c.camera.zoom;
    camera.rotationDeg = c.camera.rotation * 180.0 / PI;
    camera.elevationDeg = c.camera.elevation * 180.0 / PI;
    camera.perspective = c.camera.perspective;
    if (const Body* followed = c.world.FindBody(c.controller.followedId)) {
        camera.trackedBody = followed->id;
        camera.position -= followed->position;
    }
    selected_ = c.clip.AddCamera(camera);
    if (c.clip.activeCamera == 0) c.clip.activeCamera = selected_;
}

void CameraEditorPanel::drawCamera(UiContext& c, SceneCamera& camera) {
    const double frame = std::round(c.timeline.frame);
    // Shows the animated value. Editing it sets a key if there are keys, and the camera itself otherwise.
    PhysicsWorld nothing;
    const SceneCamera now = *c.clip.EvaluateCamera(camera.id, c.timeline.frame, nothing);
    const uint64_t id = camera.id;
    const auto put = [&](Channel channel, double value, double& plain) {
        if (c.clip.Find(id, channel)) c.clip.SetKey(id, channel, frame, value);
        else plain = channel == Channel::CameraHeight ? std::pow(10.0, value) : value;
    };
    ImGui::PushID(static_cast<int>(id));
    FieldLabel("Name");
    ImGui::InputText("##name", &camera.name);
    FieldLabel("Follows");
    if (ImGui::BeginCombo("##tracked", now.trackedBody ? TargetName(c, now.trackedBody, false).c_str() : "Nothing")) {
        const auto track = [&](uint64_t body) {
            if (c.clip.Find(id, Channel::CameraTarget)) return c.clip.SetKey(id, Channel::CameraTarget, frame, static_cast<double>(body), Interpolation::EaseInOut);
            // The view stays where it is; only what its position is measured from changes.
            const Body *before = c.world.FindBody(camera.trackedBody), *after = c.world.FindBody(body);
            const glm::dvec3 shift = (before ? before->position : glm::dvec3(0.0)) - (after ? after->position : glm::dvec3(0.0));
            if (after) camera.position = glm::dvec3(0.0);
            else camera.position += shift;
            camera.trackedBody = body;
        };
        if (ImGui::Selectable("Nothing", now.trackedBody == 0)) track(0);
        for (const Body& body : c.world.bodies) {
            const auto v = c.visuals.find(body.id);
            if (v == c.visuals.end() || v->second.isParticle) continue;
            ImGui::PushID(static_cast<int>(body.id));
            if (ImGui::Selectable(v->second.name.c_str(), body.id == now.trackedBody)) track(body.id);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Once it has a key, choosing another body here sets the next key, and the camera glides over.");
    double value = now.position.x;
    const NumberEditor::Range anywhere{-1.0e20, 1.0e20, "Enter a number."};
    FieldLabel(now.trackedBody ? "Offset X (AU)" : "Position X (AU)");
    if (numbers_.Edit("##x", value, anywhere, AU)) put(Channel::CameraX, value, camera.position.x);
    value = now.position.y;
    FieldLabel(now.trackedBody ? "Offset Y (AU)" : "Position Y (AU)");
    if (numbers_.Edit("##y", value, anywhere, AU)) put(Channel::CameraY, value, camera.position.y);
    value = now.position.z;
    FieldLabel(now.trackedBody ? "Offset Z (AU)" : "Position Z (AU)");
    if (numbers_.Edit("##z", value, anywhere, AU)) put(Channel::CameraZ, value, camera.position.z);
    value = now.heightM;
    FieldLabel("View height (AU)");
    if (numbers_.Edit("##height", value, {1.0e-10, 1.0e18, "Enter a height above 0."}, AU)) put(Channel::CameraHeight, std::log10(value), camera.heightM);
    const auto slider = [&](const char* label, const char* name, Channel channel, double shown, double& plain, float least, float most, const char* format, const char* tip) {
        FieldLabel(label);
        float f = static_cast<float>(shown);
        if (SliderFloat(name, &f, least, most, format, ImGuiSliderFlags_AlwaysClamp)) put(channel, f, plain);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    };
    slider("Rotation", "##rotation", Channel::CameraRotation, now.rotationDeg, camera.rotationDeg, -360.0f, 360.0f, "%.1f deg", "Ctrl+click to type.");
    slider("Elevation", "##elevation", Channel::CameraElevation, now.elevationDeg, camera.elevationDeg, -90.0f, 90.0f, "%.1f deg", "90 looks straight down, 0 along the plane of the orbits.");
    FieldLabel("Perspective");
    Checkbox("##perspective", &camera.perspective);
    slider("Focal length", "##focal", Channel::CameraFocalLength, now.focalLengthMm, camera.focalLengthMm, 10.0f, 400.0f, "%.0f mm", "A longer lens shows less, larger. 50 mm shows the view height.");
    slider("Aperture", "##aperture", Channel::CameraAperture, now.aperture, camera.aperture, 0.0f, 22.0f, now.aperture > 0.0 ? "f/%.1f" : "Everything sharp",
           "Blurs what is far from the middle of the picture. Smaller numbers above 0 blur more.");

    if (Button("Key all values")) KeyCamera(c, id);
    ImGui::SameLine();
    if (Button("Take the present view")) {
        const Body* tracked = c.world.FindBody(now.trackedBody);
        const glm::dvec3 position = c.camera.position - (tracked ? tracked->position : glm::dvec3(0.0));
        put(Channel::CameraX, position.x, camera.position.x);
        put(Channel::CameraY, position.y, camera.position.y);
        put(Channel::CameraZ, position.z, camera.position.z);
        put(Channel::CameraElevation, c.camera.elevation * 180.0 / PI, camera.elevationDeg);
        camera.perspective = c.camera.perspective;
        put(Channel::CameraHeight, std::log10(c.camera.viewportHeight / c.camera.zoom * now.focalLengthMm / 50.0), camera.heightM);
        put(Channel::CameraRotation, c.camera.rotation * 180.0 / PI, camera.rotationDeg);
    }
    ImGui::SeparatorText("Ready-made move");
    FieldLabel("Move");
    EnumCombo("##path", path_, kCameraPathNames);
    static constexpr const char* kAbout[] = {"Once around the selected or followed body.", "Comes closer.", "Moves away.", "Flies low and straight ahead through the scene.",
                                      "Follows the selected body and drifts past it.", "Stands still and looks from one side to the other.", "Stands still and looks up.",
                                      "Twice around, sinking and coming closer.", "Sweeps in from far above to just over the orbits."};
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kAbout[static_cast<int>(path_)]);
    FieldLabel("How far");
    SliderFloat("##amount", &amount_, 0.1f, 4.0f, "%.2f x", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    FieldLabel("Whole clip");
    Checkbox("##whole", &wholeClip_);
    if (!wholeClip_) {
        FieldLabel("Frames");
        ImGui::DragIntRange2("##frames", &range_[0], &range_[1], 0.5f, 0, AnimationClip::kMaxFrame, "From %d", "To %d", ImGuiSliderFlags_AlwaysClamp);
    }
    const int from = wholeClip_ ? c.clip.startFrame : range_[0], to = wholeClip_ ? c.clip.endFrame : range_[1];
    ImGui::BeginDisabled(to <= from);
    if (Button("Create the move")) {
        const bool around = path_ == CameraPath::TrackingShot || path_ == CameraPath::Orbit || path_ == CameraPath::SpiralOrbit || path_ == CameraPath::CinematicApproach;
        if (around && c.controller.selectedId != 0 && now.trackedBody == 0) camera.trackedBody = c.controller.selectedId, camera.position = glm::dvec3(0.0);
        MakeCameraPath(c.clip, id, path_, from, to, amount_);
        c.timeline.throughCamera = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Replaces this camera's keys in these frames. You can edit the new ones like any others.");
    ImGui::PopID();
}

void CameraEditorPanel::drawBookmarks(UiContext& c) {
    ImGui::SetNextItemWidth(9.0f * ImGui::GetFontSize());
    ImGui::InputTextWithHint("##bookmark", "Name of this view", &bookmark_);
    ImGui::SameLine();
    if (Button("Save view")) {
        c.clip.bookmarks.push_back({bookmark_.empty() ? "View " + std::to_string(c.clip.bookmarks.size() + 1) : bookmark_, c.camera.position,
                                    c.camera.viewportHeight / c.camera.zoom, c.camera.rotation * 180.0 / PI,
                                    c.camera.elevation * 180.0 / PI, c.camera.perspective});
        bookmark_.clear();
    }
    for (std::size_t i = 0; i < c.clip.bookmarks.size(); ++i) {
        const ViewBookmark b = c.clip.bookmarks[i];
        ImGui::PushID(static_cast<int>(i));
        if (Button("Delete")) c.clip.bookmarks.erase(c.clip.bookmarks.begin() + static_cast<std::ptrdiff_t>(i));
        ImGui::SameLine();
        if (Button(("Go to " + b.name).c_str())) {
            c.timeline.throughCamera = false;
            c.controller.followedId = 0;
            c.camera.position = b.position;
            c.camera.zoom = c.camera.viewportHeight / b.heightM;
            c.camera.rotation = b.rotationDeg * PI / 180.0;
            c.camera.elevation = b.elevationDeg * PI / 180.0;
            c.camera.perspective = b.perspective;
        }
        ImGui::PopID();
    }
}

void CameraEditorPanel::Draw(UiContext& c, AnimationUi&) {
    if (ImGui::Begin("Cameras")) {
        if (Button("New camera from view")) NewCamera(c);
        const uint64_t active = c.clip.CameraAt(c.timeline.frame);
        ImGui::BeginDisabled(active == 0);
        Checkbox("Look through the camera", &c.timeline.throughCamera);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Shows what will be rendered. Moving the view by hand leaves the camera.");
        if (c.clip.cameras.empty()) ImGui::TextWrapped("No cameras yet. Frame a view in the viewport, then make a camera from it.");
        uint64_t deleted = 0;
        for (const SceneCamera& camera : c.clip.cameras) {
            ImGui::PushID(static_cast<int>(camera.id));
            const std::string label = camera.name + (camera.id == active ? "  (in use)" : "");
            if (ImGui::Selectable(label.c_str(), camera.id == selected_)) selected_ = camera.id;
            ImGui::PopID();
        }
        if (SceneCamera* camera = c.clip.FindCamera(selected_)) {
            const uint64_t id = camera->id;
            if (Button("Cut to it here")) {
                if (c.timeline.frame <= c.clip.startFrame) c.clip.activeCamera = id;
                else c.clip.SetCut(static_cast<int>(std::floor(c.timeline.frame)), id);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Uses this camera from the present frame on.");
            ImGui::SameLine();
            if (Button("Delete camera")) deleted = id;
            drawCamera(c, *camera);
        }
        if (deleted) c.clip.RemoveTarget(deleted, true);
        if (!c.clip.cuts.empty()) ImGui::SeparatorText("Cuts");
        for (std::size_t i = 0; i < c.clip.cuts.size(); ++i) {
            const CameraCut cut = c.clip.cuts[i];
            ImGui::PushID(static_cast<int>(1000 + i));
            if (Button("Delete")) c.clip.cuts.erase(c.clip.cuts.begin() + static_cast<std::ptrdiff_t>(i));
            ImGui::SameLine();
            ImGui::Text("Frame %d: %s", cut.frame, TargetName(c, cut.camera, true).c_str());
            ImGui::PopID();
        }
        ImGui::SeparatorText("Saved views");
        drawBookmarks(c);
    }
    ImGui::End();
}

}
