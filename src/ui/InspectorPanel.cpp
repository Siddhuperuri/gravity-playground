#include "ui/InspectorPanel.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <cmath>
#include <cstdio>

#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/OrbitalMechanics.hpp"
#include "core/AssetPaths.hpp"
#include "physics/Constants.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

constexpr const char* kTypeNames[] = {
    "Asteroid", "Comet", "Meteoroid", "Moon", "Terrestrial planet", "Gas giant", "Ice giant", "Dwarf planet", "Star",
    "Red giant", "Supergiant", "White dwarf", "Neutron star", "Pulsar", "Magnetar", "Black hole", "Nebula", "Custom"};

const NumberEditor::Range kPositive{1.0e-300, 1.0e60, "Enter a number above 0."};

double sphereDensity(double mass, double radius) { return 3.0 * mass / (4.0 * PI * radius * radius * radius); }

std::string massText(double kg) {
    const struct { double size; const char* name; } units[] = {
        {SOLAR_MASS, "Sun"}, {EARTH_MASS, "Earth"}, {LUNAR_MASS, "Moon"}};
    char text[64];
    for (const auto& u : units) {
        if (kg < 0.05 * u.size) continue;
        std::snprintf(text, sizeof(text), "%.4g x %s", kg / u.size, u.name);
        return text;
    }
    std::snprintf(text, sizeof(text), "%.3g tonnes", kg / 1000.0);
    return text;
}

void readout(const char* label, const std::string& value) {
    ImGui::TextDisabled("%s", label);
    ImGui::SameLine(9.0f * ImGui::GetFontSize());
    ImGui::TextUnformatted(value.c_str());
}

std::string speedText(double ms) {
    char text[48];
    std::snprintf(text, sizeof(text), "%.5g km/s", ms / 1000.0);
    return text;
}

}

const char* CelestialTypeName(CelestialType type) { return kTypeNames[static_cast<int>(type)]; }

void SetCelestialType(Body& body, CelestialVisuals& visuals, CelestialType type) {
    visuals.type = type;
    if (visuals.modelingKind == ModelingKind::Physical) visuals.modelingKind = ModelingKind::Approximate;
    body.isBlackHole = type == CelestialType::BlackHole;
    body.collides = type != CelestialType::Nebula;
    if (body.isBlackHole) SetMass(body, body.mass);
}

void InspectorPanel::drawActions(UiContext& c, const CelestialVisuals& visuals) {
    const ImVec2 half((ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f, 0.0f);
    const Body* body = c.world.FindBody(c.controller.selectedId);
    ImGui::BeginDisabled(FindDominantAttractor(*body, c.world) == nullptr);
    if (Button("Circularize orbit", half)) c.controller.CircularizeSelected(c.world);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Sets the speed of a circular orbit around the body it orbits (O)");
    ImGui::SameLine();
    if (c.controller.followedId == c.controller.selectedId) {
        if (Button("Stop following", half)) c.controller.followedId = 0;
    } else {
        if (Button("Focus camera", half)) c.controller.FocusSelected(c.world, c.camera);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Zooms in and follows it. F follows without zooming.");
    }
    if (Button("Duplicate", half)) c.controller.DuplicateSelected(c.world, c.visuals, c.camera);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ctrl+D");
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::kError);
    if (Button("Delete", half)) c.actions.deleteSelected = true;
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("X or the Delete key. Ctrl+Z goes back.");
    if (IsCompactObject(visuals.type) && Button("Add accretion disk", {-FLT_MIN, 0.0f})) c.actions.addDisk = true;
}

void InspectorPanel::drawPhysical(UiContext& c, Body& body, CelestialVisuals& visuals) {
    bool edited = false;
    const auto setMass = [&](double kg) {
        if (body.isBlackHole || autoRadius) SetMass(body, kg);
        else {
            body.mass = kg;
            body.density = sphereDensity(kg, body.radius);
        }
        edited = true;
    };
    FieldLabel("Mass (kg)");
    double mass = body.mass;
    if (numbers_.Edit("##mass", mass, kPositive, 1.0, "%.6e")) setMass(mass);
    FieldLabel("");
    if (ImGui::BeginCombo("##massPresets", massText(body.mass).c_str())) {
        const struct { const char* name; double kg; } presets[] = {
            {"Moon", LUNAR_MASS}, {"Earth", EARTH_MASS}, {"Jupiter", 1.89813e27}, {"Sun", SOLAR_MASS},
            {"10 Suns", 10.0 * SOLAR_MASS}, {"1 million Suns", 1.0e6 * SOLAR_MASS}};
        for (const auto& p : presets) {
            if (ImGui::Selectable(p.name)) setMass(p.kg);
        }
        ImGui::EndCombo();
    }

    ImGui::BeginDisabled(body.isBlackHole || !autoRadius);
    FieldLabel("Density (kg/m\u00b3)");
    if (numbers_.Edit("##density", body.density, kPositive)) {
        SetMass(body, body.mass);
        edited = true;
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(body.isBlackHole || autoRadius);
    FieldLabel("Radius (m)");
    if (numbers_.Edit("##radius", body.radius, kPositive)) {
        body.density = sphereDensity(body.mass, body.radius);
        edited = true;
    }
    ImGui::EndDisabled();
    if (body.isBlackHole) {
        ImGui::TextDisabled("A black hole's size follows from its mass.");
    } else {
        if (Checkbox("Auto-calculate radius", &autoRadius) && autoRadius) {
            SetMass(body, body.mass);
            edited = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("On: radius follows mass and density.\nOff: set the radius yourself; density follows.");
    }
    if (Checkbox("Pinned in place", &body.isStatic)) c.world.accelerationsStale = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Never moves, but still pulls on others.");
    if (Checkbox("Pulls on other bodies", &body.affectsGravity)) c.world.accelerationsStale = true;
    if (body.haloMass > 0.0) readout("Dark matter", massText(body.haloMass));
    if (!edited) return;
    c.world.accelerationsStale = true;
    if (visuals.modelingKind == ModelingKind::Physical) visuals.modelingKind = ModelingKind::Approximate;  // no longer the measured body
}

void InspectorPanel::drawMotion(UiContext& c, Body& body) {
    const double length = c.view.siUnits ? 1.0 : AU, speed = c.view.siUnits ? 1.0 : 1000.0;
    const NumberEditor::Range anywhere{-1.0e30 / length, 1.0e30 / length, "That is outside the observable universe."};
    const NumberEditor::Range belowLight{-gravity::c / speed, gravity::c / speed, "Nothing moves faster than light."};
    bool moved = false;
    FieldLabel(c.view.siUnits ? "Position X (m)" : "Position X (AU)");
    moved |= numbers_.Edit("##x", body.position.x, anywhere, length, "%.8g");
    FieldLabel(c.view.siUnits ? "Position Y (m)" : "Position Y (AU)");
    moved |= numbers_.Edit("##y", body.position.y, anywhere, length, "%.8g");
    FieldLabel(c.view.siUnits ? "Position Z (m)" : "Position Z (AU)");
    moved |= numbers_.Edit("##z", body.position.z, anywhere, length, "%.8g");
    const double otherLength = c.view.siUnits ? AU : 1.0;
    ImGui::TextDisabled("= %.4g, %.4g, %.4g %s", body.position.x / otherLength, body.position.y / otherLength, body.position.z / otherLength, c.view.siUnits ? "AU" : "m");
    if (moved) {
        c.world.accelerationsStale = true;
        c.trails.Remove(body.id);  // it did not fly there
    }
    FieldLabel(c.view.siUnits ? "Velocity X (m/s)" : "Velocity X (km/s)");
    numbers_.Edit("##vx", body.velocity.x, belowLight, speed);
    FieldLabel(c.view.siUnits ? "Velocity Y (m/s)" : "Velocity Y (km/s)");
    numbers_.Edit("##vy", body.velocity.y, belowLight, speed);
    FieldLabel(c.view.siUnits ? "Velocity Z (m/s)" : "Velocity Z (km/s)");
    numbers_.Edit("##vz", body.velocity.z, belowLight, speed);
    const double otherSpeed = c.view.siUnits ? 1000.0 : 1.0;
    ImGui::TextDisabled("= %.4g, %.4g, %.4g %s", body.velocity.x / otherSpeed, body.velocity.y / otherSpeed, body.velocity.z / otherSpeed, c.view.siUnits ? "km/s" : "m/s");
}

void InspectorPanel::drawAppearance(CelestialVisuals& visuals) {
    FieldLabel("Color");
    ImGui::ColorEdit3("##color", &visuals.color.x, ImGuiColorEditFlags_DisplayHex);
    FieldLabel("Glow");
    SliderFloat("##glow", &visuals.glowIntensity, 0.0f, 5.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);

    FieldLabel("Drawn size");
    SliderFloat("##visualScale", &visuals.visualScale, 0.1f, 1000.0f, "%.3g x real", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Only how large it looks. Physics keeps the real radius.");

    static constexpr const char* kNoModel = "None (2D Procedural)";
    FieldLabel("3D Model");
    if (ImGui::BeginCombo("##model", visuals.modelPath.empty() ? kNoModel : visuals.modelPath.c_str())) {
        if (ImGui::IsWindowAppearing()) models_ = DiscoverAvailableModels();
        if (ImGui::Selectable(kNoModel, visuals.modelPath.empty())) ObjectCatalog::AssignModel(visuals, "");
        for (const std::string& name : models_) {
            const bool selected = name == visuals.modelPath;
            if (ImGui::Selectable(name.c_str(), selected)) ObjectCatalog::AssignModel(visuals, name);
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nSeen when you zoom in. Files in assets/models.", visuals.modelPath.empty() ? kNoModel : visuals.modelPath.c_str());
    if (!visuals.modelPath.empty()) {
        FieldLabel("Model stretch");
        ImGui::DragFloat3("##stretch", &visuals.stretch.x, 0.01f, 0.01f, 100.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Across, across and along the poles. Only how the model looks.");
        FieldLabel("Model tint");
        SliderFloat("##tint", &visuals.tint, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("How far the colour above replaces the model's own colours.");
        FieldLabel("Model emission");
        SliderFloat("##emission", &visuals.emission, 0.0f, 5.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Light of its own, also seen on the night side.");
    }
    if (IsLuminousStar(visuals.type)) {
        FieldLabel("Starlight");
        SliderFloat("##light", &visuals.lightIntensity, 0.0f, 5.0f, "%.2f x", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("How brightly it lights the models around it.");
    }
    double tilt = visuals.axialTiltDeg, spin = visuals.spinRateRadPerSec;
    FieldLabel("Axial tilt (deg)");
    if (numbers_.Edit("##tilt", tilt, {-180.0, 180.0, "Enter an angle from -180 to 180."})) visuals.axialTiltDeg = static_cast<float>(tilt);
    double azimuth = visuals.poleAzimuthDeg;
    FieldLabel("Pole direction (deg)");
    if (numbers_.Edit("##azimuth", azimuth, {-180.0, 180.0, "Enter an angle from -180 to 180."})) visuals.poleAzimuthDeg = static_cast<float>(azimuth);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Which way the tilted axis leans, counted around Z.");
    FieldLabel("Spin (rad/s)");
    if (numbers_.Edit("##spin", spin, {-1.0e4, 1.0e4, "Enter a rate from -10000 to 10000."}, 1.0, "%.4g")) visuals.spinRateRadPerSec = static_cast<float>(spin);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Fast spins are drawn slower, or they would only flicker.");
}

void InspectorPanel::drawOrbit(UiContext& c, const Body& body) {
    if (const Body* primary = FindDominantAttractor(body, c.world)) {
        const OrbitalElements e = ComputeOrbitalElements(body, *primary, c.world.gravityScale);
        const auto it = c.visuals.find(primary->id);
        char text[32];
        std::snprintf(text, sizeof(text), "%.4f", e.eccentricity);
        readout(e.isBound ? "Orbits" : "Escaping from", it != c.visuals.end() ? it->second.name : "Debris");
        readout("Distance", DistanceText(e.distanceM));
        readout("Relative speed", speedText(e.speedMs));
        if (e.isBound) readout("Semi-major axis", DistanceText(e.semiMajorAxisM));
        readout("Eccentricity", text);
        std::snprintf(text, sizeof(text), "%.2f deg", e.inclinationDeg);
        readout("Inclination", text);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Between the orbit and the XY plane. Above 90 it goes round clockwise as seen from above.");
        if (e.isBound) readout("Period", DurationText(e.orbitalPeriodS));
        readout("Circular speed", speedText(e.circularVelocityMs));
        readout("Escape speed", speedText(e.escapeVelocityMs));
    } else {
        ImGui::TextWrapped("Orbits nothing: there is no heavier body.");
    }
    char horizon[48];
    std::snprintf(horizon, sizeof(horizon), "%.4g m", SchwarzschildRadius(body.mass));
    readout("Schwarzschild r.", horizon);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Squeezed below this radius, it would be a black hole.");
}

void InspectorPanel::Draw(UiContext& c) {
    if (ImGui::Begin("Inspector", nullptr, ImGuiWindowFlags_NoFocusOnAppearing)) {  // N toggles it from the viewport
        Body* body = c.world.FindBody(c.controller.selectedId);
        if (!body) {
            ImGui::TextWrapped("Nothing is selected.");
            ImGui::TextDisabled("Click a body in the viewport,\nor press Tab there to go through them.");
        } else {
            CelestialVisuals& visuals = c.visuals.try_emplace(body->id, CelestialVisuals{body->id, "Debris"}).first->second;
            if (shownId_ != body->id) {
                shownId_ = body->id;
                autoRadius = true;  // nothing is recalculated until mass or density is edited
            }
            const std::size_t others = c.controller.Selection().size() - 1;
            if (others > 0) ImGui::TextWrapped("%d bodies are selected. The fields here belong to the last one, %s.", static_cast<int>(others) + 1, visuals.name.c_str());
            ImGui::PushID(static_cast<int>(body->id));
            bool shown = false;
            ImGui::SetNextItemWidth(-ModelingBadgeSize(visuals.modelingKind).x - ImGui::GetStyle().ItemSpacing.x);
            ImGui::InputText("##name", &visuals.name);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            DrawModelingBadge(visuals.modelingKind);
            FieldLabel("Type");
            CelestialType type = visuals.type;
            if (EnumCombo("##type", type, kTypeNames)) {
                SetCelestialType(*body, visuals, type);
                c.world.accelerationsStale = true;
            }
            if (Checkbox("Shown", &(shown = !visuals.hidden))) visuals.hidden = !shown;
            ImGui::SameLine();
            Checkbox("Locked", &visuals.locked);
            if (visuals.locked) ImGui::TextDisabled("Unlock it to make changes.");
            ImGui::BeginDisabled(visuals.locked);
            drawActions(c, visuals);
            body = c.world.FindBody(shownId_);  // duplicating may have moved it
            if (ImGui::CollapsingHeader("Physical", ImGuiTreeNodeFlags_DefaultOpen)) drawPhysical(c, *body, visuals);
            if (ImGui::CollapsingHeader("Motion", ImGuiTreeNodeFlags_DefaultOpen)) drawMotion(c, *body);
            if (ImGui::CollapsingHeader("Orbit", ImGuiTreeNodeFlags_DefaultOpen)) drawOrbit(c, *body);
            if (ImGui::CollapsingHeader("Appearance", ImGuiTreeNodeFlags_DefaultOpen)) drawAppearance(visuals);
            ImGui::EndDisabled();
            ImGui::PopID();
        }
    }
    ImGui::End();
}

}
