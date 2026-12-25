#include "ui/MainWorkstationUI.hpp"

#include <imgui.h>
#include <imgui_internal.h>  // DockBuilder

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <glm/geometric.hpp>
#include <iterator>
#include <random>
#include <string_view>

#include "astronomy/OrbitalMechanics.hpp"
#include "core/AssetPaths.hpp"
#include "core/version.hpp"
#include "physics/Constants.hpp"
#include "rendering/MapOverlay.hpp"
#include "ui/Emblem.hpp"
#include "ui/LegalText.hpp"
#include "ui/Motion.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

std::string elapsedText(double seconds) {
    static constexpr double kDay = 86400.0, kYear = 365.25 * kDay;
    char text[64];
    if (seconds < kDay) std::snprintf(text, sizeof(text), "%.1f s", seconds);
    else if (seconds < 2.0 * kYear) std::snprintf(text, sizeof(text), "%.1f days", seconds / kDay);
    else if (seconds < 1.0e5 * kYear) std::snprintf(text, sizeof(text), "%.2f years", seconds / kYear);
    else std::snprintf(text, sizeof(text), "%.3f million years", seconds / (1.0e6 * kYear));
    return text;
}

void drawVelocities(ImDrawList& list, const UiContext& c, ImVec2 origin) {
    double fastest = 0.0;
    const auto shown = [&c](const Body& b) {
        const auto it = c.visuals.find(b.id);
        return !b.isStatic && (it == c.visuals.end() || !it->second.isParticle);
    };
    for (const Body& b : c.world.bodies) {
        if (shown(b)) fastest = std::max(fastest, glm::length(b.velocity));
    }
    if (!(fastest > 0.0)) return;
    const ImU32 color = IM_COL32(0x4A, 0xDE, 0x80, 255);  // on dark space, whatever the theme
    for (const Body& b : c.world.bodies) {
        const double speed = glm::length(b.velocity);
        if (!shown(b) || !(speed > 0.0)) continue;
        const Camera3D::Point p = c.camera.Project(b.position);
        const glm::dvec3 seen = b.velocity * c.camera.axes();  // shorter if it points at the viewer or away
        const double across = std::hypot(seen.x, seen.y);
        if (!p.inFront || !(across > 0.02 * speed)) continue;
        const glm::vec2 start = c.camera.ToScreen(p), along(seen.x / across, -seen.y / across);
        if (start.x < 0.0f || start.y < 0.0f || start.x > c.camera.viewportWidth || start.y > c.camera.viewportHeight) continue;
        const float length = static_cast<float>(12.0 + 48.0 * across / fastest);
        const glm::vec2 from = start + glm::vec2(origin.x, origin.y), tip = from + length * along, side(-along.y, along.x);
        const glm::vec2 left = tip - 8.0f * along + 4.0f * side, right = tip - 8.0f * along - 4.0f * side;
        list.AddLine({from.x, from.y}, {tip.x, tip.y}, color, 1.5f);
        list.AddTriangleFilled({tip.x, tip.y}, {left.x, left.y}, {right.x, right.y}, color);
    }
}

Science scienceOf(Action action) { return static_cast<Science>(static_cast<int>(action) - static_cast<int>(Action::ShowAcceleration)); }
static_assert(static_cast<int>(Action::ShowLagrange) - static_cast<int>(Action::ShowAcceleration) + 1 == static_cast<int>(Science::Count), "one action each");

void drawScience(ImDrawList& list, const UiContext& c, ImVec2 origin) {
    if (!c.view.science.any()) return;
    const ScienceOverlay o = BuildScienceOverlay(c.world, c.visuals, c.camera, c.view.science, c.controller.selectedId);
    const auto at = [origin](glm::vec2 p) { return ImVec2(origin.x + p.x, origin.y + p.y); };
    const auto paint = [](const glm::vec4& v) { return ImGui::ColorConvertFloat4ToU32({v.r, v.g, v.b, v.a}); };
    for (const ScienceOverlay::Line& l : o.lines) {
        const ImU32 color = paint(l.color);
        if (!l.arrow) {
            list.AddLine(at(l.from), at(l.to), color, l.width);
            continue;
        }
        const glm::vec2 along = glm::normalize(l.to - l.from), side(-along.y, along.x);
        const float head = 5.0f + 2.0f * l.width;
        list.AddLine(at(l.from), at(l.to - 0.8f * head * along), color, l.width);
        list.AddTriangleFilled(at(l.to), at(l.to - head * along + 0.5f * head * side), at(l.to - head * along - 0.5f * head * side), color);
    }
    for (const ScienceOverlay::Ring& r : o.rings) {
        if (!r.dashed) {
            list.AddCircle(at(r.centre), r.radius, paint(r.color), 0, 1.5f);
            continue;
        }
        const int dashes = std::clamp(static_cast<int>(r.radius / 2.5f), 8, 200);
        for (int i = 0; i < dashes; ++i) {
            const float start = 2.0f * static_cast<float>(PI) * static_cast<float>(i) / static_cast<float>(dashes);
            list.PathArcTo(at(r.centre), r.radius, start, start + static_cast<float>(PI) / static_cast<float>(dashes));
            list.PathStroke(paint(r.color), 0, 1.5f);
        }
    }
    for (const ScienceOverlay::Label& l : o.labels) {
        list.AddText(at(l.at + glm::vec2(1.0f)), IM_COL32(0, 0, 0, 230), l.text.c_str());
        list.AddText(at(l.at), paint(l.color), l.text.c_str());
    }
}

void drawMap(ImDrawList& list, const UiContext& c, ImVec2 origin) {
    const MapOverlay o = BuildMapOverlay(c.world, c.visuals, c.camera, c.view.names && !c.controller.tour.active(), c.view.orbits, c.controller.selectedId, ImGui::GetFontSize());
    std::vector<ImVec2> points;
    for (const MapOverlay::Path& p : o.paths) {
        points.clear();
        for (const glm::vec2& at : p.points) points.push_back({origin.x + at.x, origin.y + at.y});
        list.AddPolyline(points.data(), static_cast<int>(points.size()), ImGui::ColorConvertFloat4ToU32({p.color.r, p.color.g, p.color.b, p.color.a}), 0, p.width);
    }
    for (const MapOverlay::Label& l : o.labels) {  // on dark space, whatever the theme
        list.AddText({origin.x + l.at.x + 1.0f, origin.y + l.at.y + 1.0f}, IM_COL32(0, 0, 0, 220), l.text.c_str());
        list.AddText({origin.x + l.at.x, origin.y + l.at.y}, IM_COL32(200, 210, 230, 255), l.text.c_str());
    }
}

// Continues the line if a button with this label still fits.
void wrapBefore(const char* label) {
    const ImGuiStyle& style = ImGui::GetStyle();
    const float end = ImGui::GetItemRectMax().x + style.ItemSpacing.x + ImGui::CalcTextSize(label).x + 2.0f * style.FramePadding.x;
    if (end <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x) ImGui::SameLine();
}

// Which way the axes point, and the name of the view, in the top right corner.
void drawAxes(ImDrawList& list, const Camera3D& camera, float right, float top) {
    if (camera.viewportWidth < 260 || camera.viewportHeight < 180) return;
    const float em = ImGui::GetFontSize(), length = 1.8f * em;
    const auto near = [](double a, double b) { return std::abs(std::remainder(a - b, 2.0 * PI)) < 1.0e-3; };
    std::string name = "View";
    if (near(camera.elevation, 0.5 * PI)) name = "Top";
    else if (near(camera.elevation, -0.5 * PI)) name = "Bottom";
    else if (near(camera.elevation, 0.0)) {
        const char* sides[] = {"Front", "Right side", "Back", "Left side"};
        for (int i = 0; i < 4; ++i) if (near(camera.rotation, 0.5 * PI * i)) name = sides[i];
    }
    name += camera.perspective ? ", perspective" : ", orthographic";
    const ImVec2 size = ImGui::CalcTextSize(name.c_str()), at(right - size.x - 10.0f, top + 8.0f);
    list.AddText({at.x + 1.0f, at.y + 1.0f}, IM_COL32(0, 0, 0, 220), name.c_str());
    list.AddText(at, IM_COL32(200, 210, 230, 255), name.c_str());

    const ImVec2 centre(right - 2.8f * em, top + 4.6f * em);
    struct Axis { glm::dvec3 way; const char* label; ImU32 color; };
    const glm::dmat3 seen = glm::transpose(camera.axes());
    Axis axes[] = {{seen[0], "X", IM_COL32(255, 110, 110, 255)}, {seen[1], "Y", IM_COL32(120, 220, 120, 255)}, {seen[2], "Z", IM_COL32(120, 170, 255, 255)}};
    std::sort(std::begin(axes), std::end(axes), [](const Axis& a, const Axis& b) { return a.way.z < b.way.z; });  // nearest last
    for (const Axis& axis : axes) {
        const ImVec2 tip(centre.x + length * static_cast<float>(axis.way.x), centre.y - length * static_cast<float>(axis.way.y));
        list.AddLine(centre, tip, axis.color, 2.0f);
        const ImVec2 letter = ImGui::CalcTextSize(axis.label);
        list.AddCircleFilled(tip, 0.55f * em, axis.color);
        list.AddText({tip.x - 0.5f * letter.x, tip.y - 0.5f * letter.y}, IM_COL32(10, 12, 18, 255), axis.label);
    }
}

void table(const char* id, std::initializer_list<std::pair<const char*, const char*>> rows) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) return;
    ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthFixed, 13.0f * ImGui::GetFontSize());
    ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthStretch);
    for (const auto& row : rows) {
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(row.first);
        ImGui::TableNextColumn();
        ImGui::TextWrapped("%s", row.second);
    }
    ImGui::EndTable();
}

bool beginHelp(const char* title, bool* open) {
    const ImGuiViewport& main = *ImGui::GetMainViewport();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(main.GetWorkCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({std::min(40.0f * em, main.WorkSize.x), std::min(32.0f * em, main.WorkSize.y)}, ImGuiCond_Appearing);
    ImGui::SetNextWindowBgAlpha(1.0f);
    return ImGui::Begin(title, open, ImGuiWindowFlags_NoDocking);
}

}

void MainWorkstationUI::ApplyLayout(LayoutPreset preset) {
    layout_ = preset;
    resetLayout_ = true;
}

void MainWorkstationUI::Draw(UiContext& c) {
    if (layout_ != c.settings.layout) ApplyLayout(c.settings.layout);
    if (inCinema_ != c.view.cinema) {
        inCinema_ = c.view.cinema;
        cinemaSince_ = ImGui::GetTime();
        ImGui::SetWindowFocus(viewportName());
    }
    const ImGuiID dockspace = ImGui::GetID("workstation");
    if (inCinema_) {
        bar_.Hide();
        // The panels find their places again. Passthru, or its background would cover the picture.
        ImGui::DockSpaceOverViewport(dockspace, nullptr, ImGuiDockNodeFlags_KeepAliveOnly | ImGuiDockNodeFlags_PassthruCentralNode);
        drawViewport(c);
        drawDialogs(c);
        return;
    }
    bar_.Draw(c, [&](Action action) { Run(action, c); });
    drawMenuBar(c);
    // Panels sized for other text, or for a window that had room for two sidebars, would cut their labels off.
    if (resetLayout_ || !ImGui::DockBuilderGetNode(dockspace) || builtFor_ != ImGui::GetFontSize() || narrow_ != isNarrow()) buildLayout(dockspace);
    resetLayout_ = false;
    // Panels keep their size when the window shrinks, until nothing is left for the viewport: start over then.
    const ImVec2 now = ImGui::GetMainViewport()->WorkSize;
    if ((now.x < windowSize_.x || now.y < windowSize_.y) && (c.camera.viewportWidth < 0.35f * now.x || c.camera.viewportHeight < 0.35f * now.y)) buildLayout(dockspace);
    windowSize_ = {now.x, now.y};
    ImGui::DockSpaceOverViewport(dockspace, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);  // the sky is behind it

    // A tab can only be brought forward once its window exists, so this waits for a second frame.
    // Only one window gets the focus, because each change of it closes popups. The others only show their tab.
    if (!front_.empty() && frontWait_++ > 1) {
        for (const Panel panel : front_) {
            const ImGuiWindow* window = ImGui::FindWindowByName(kPanelNames[static_cast<int>(panel)]);
            if (window && window->DockNode && window->DockNode->TabBar) window->DockNode->TabBar->NextSelectedTabId = window->TabId;
        }
        ImGui::SetWindowFocus(kPanelNames[static_cast<int>(front_.back())]);
        front_.clear();
        frontWait_ = 0;
    }
    // With one sidebar the Inspector waits behind another tab: show it for what was picked in the picture.
    if (narrow_ && focused_ && c.controller.selectedId != 0 && c.controller.selectedId != lastSelected_ && shown(Panel::Inspector)) front_ = {Panel::Inspector, Panel::Viewport};
    lastSelected_ = c.controller.selectedId;
    if (shown(Panel::Library)) library_.Draw(c);
    if (shown(Panel::Outliner)) outliner_.Draw(c);
    if (shown(Panel::Inspector)) inspector_.Draw(c);
    if (shown(Panel::Time)) drawTime(c);
    if (shown(Panel::Diagnostics)) {
        if (ImGui::Begin("Diagnostics")) diagnostics_.DrawGraphs(c);
        ImGui::End();
    }
    if (shown(Panel::Solver)) {
        if (ImGui::Begin("Physics and solver")) diagnostics_.DrawSolverSettings(c);
        ImGui::End();
    }
    if (shown(Panel::Performance)) performance_.Draw(c);
    animation_.prune(c.clip);
    if (shown(Panel::DopeSheet)) dopeSheet_.Draw(c, animation_);
    if (shown(Panel::GraphEditor)) graphEditor_.Draw(c, animation_);
    if (shown(Panel::Cameras)) cameras_.Draw(c, animation_);
    if (shown(Panel::RenderStudio)) studio_.Draw(c);
    if (animation_.openKeyMenu) ImGui::OpenPopup("Insert keyframe");
    animation_.openKeyMenu = false;
    if (ImGui::BeginPopup("Insert keyframe")) {
        KeyMenuItems(c);
        ImGui::EndPopup();
    }
    drawViewport(c);
    finishPanels();
    drawDialogs(c);
}

// What can appear in front of the panels.
void MainWorkstationUI::drawDialogs(UiContext& c) {
    drawAddMenu(c);
    drawSkyDate(c);
    drawHelp(c);
    settings_.Draw(c);
    library_.DrawGenerator(c);
    export_.Draw(c);
    drawWelcome(c);
    drawRecovery(c);
    drawQuit(c);
    drawProblem(c);
    palette_.Draw(c, [&] { return commands(c); });
    const bool open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    popupWasOpen_ = open || popupOpen_;  // the key that closed it is not for anyone else
    popupOpen_ = open;
}

bool MainWorkstationUI::isNarrow() const { return ImGui::GetMainViewport()->WorkSize.x < 62.0f * ImGui::GetFontSize(); }

bool MainWorkstationUI::CloseWindow() {
    if (settings_.tookEscape()) return true;
    for (bool* open : {&showControls_, &showReference_, &showAbout_, &showPrivacy_, &showTerms_, &settings_.open}) {
        if (!*open) continue;
        *open = false;
        return true;
    }
    return false;
}

void MainWorkstationUI::buildLayout(unsigned dockspace) {
    const ImVec2 size = ImGui::GetMainViewport()->WorkSize;
    const float em = ImGui::GetFontSize();
    using P = Panel;
    // The first panel of each list is in front.
    struct Side { std::vector<Panel> left, right, bottom, wide; };
    Side side{{P::Library, P::Outliner}, {P::Inspector}, {P::Time}, {P::Diagnostics, P::Solver, P::Performance}};
    float height = 13.0f, most = 0.4f;
    if (layout_ == LayoutPreset::SolarSystem) {
        side = {{P::Outliner, P::Library}, {P::Inspector}, {P::Time}, {}};
        height = 9.0f;
    } else if (layout_ == LayoutPreset::PhysicsLab) {
        side = {{P::Solver, P::Outliner}, {P::Inspector}, {P::Time}, {P::Diagnostics, P::Performance}};
        height = 17.0f;
    } else if (layout_ == LayoutPreset::DataAnalysis) {
        side = {{P::Outliner}, {}, {P::Time}, {P::Diagnostics, P::Performance}};
        height = 26.0f;
        most = 0.5f;
    } else if (layout_ == LayoutPreset::Animation) {
        side = {{P::Outliner, P::Library}, {P::Inspector, P::Cameras}, {P::Time}, {P::DopeSheet, P::GraphEditor}};
        height = 19.0f;
    } else if (layout_ == LayoutPreset::Rendering) {
        side = {{P::Outliner}, {P::Inspector, P::Cameras}, {P::Time}, {P::RenderStudio, P::DopeSheet, P::Performance}};
        height = 20.0f;
    } else if (layout_ == LayoutPreset::Minimal) {
        side = {{}, {}, {P::Time}, {}};
        height = 9.0f;
    }
    builtFor_ = em;
    narrow_ = isNarrow();
    if (narrow_) {  // no room for two sidebars: they share one
        side.left.insert(side.left.end(), side.right.begin(), side.right.end());
        side.right.clear();
    }
    shown_.fill(false);
    shown(P::Viewport) = true;

    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, size);
    // Sidebars keep a readable width but never take most of a small window.
    const float left = std::min((narrow_ ? 18.0f : 17.0f) * em, (narrow_ ? 0.36f : 0.26f) * size.x), right = std::min(18.0f * em, 0.27f * size.x);
    const float bottom = std::min(height * em, most * size.y), time = std::min(24.0f * em, 0.4f * size.x);
    ImGuiID centre = dockspace, bottomId = 0, leftId = 0, rightId = 0, timeId = 0, wideId = 0;
    ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, bottom / size.y, &bottomId, &centre);
    ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, left / size.x, &leftId, &centre);
    if (narrow_) rightId = leftId;
    else ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, right / (size.x - left), &rightId, &centre);
    ImGui::DockBuilderSplitNode(bottomId, ImGuiDir_Left, time / size.x, &timeId, &wideId);
    // Panels this layout hides still get a place, for when they are opened from the View menu.
    const ImGuiID homes[] = {leftId, leftId, centre, rightId, timeId, wideId, wideId, wideId, wideId, wideId, rightId, wideId};
    static_assert(sizeof(homes) / sizeof(homes[0]) == static_cast<std::size_t>(Panel::Count), "one per panel");
    for (std::size_t i = 0; i < static_cast<std::size_t>(Panel::Count); ++i) ImGui::DockBuilderDockWindow(kPanelNames[i], homes[i]);
    const auto put = [this](const std::vector<Panel>& panels, ImGuiID node) {
        for (const Panel panel : panels) {
            ImGui::DockBuilderDockWindow(kPanelNames[static_cast<int>(panel)], node);
            shown(panel) = true;
        }
        if (!panels.empty()) front_.push_back(panels[0]);
    };
    front_.clear();
    put(side.left, leftId);
    put(side.right, rightId);
    put(side.bottom, timeId);
    put(side.wide, wideId);
    front_.push_back(P::Viewport);  // last, so that it has the keyboard
    ImGui::DockBuilderFinish(dockspace);
    ImGui::SetWindowFocus("Viewport");
}

bool MainWorkstationUI::isAvailable(Action action, const UiContext& c) const {
    const bool any = !c.world.bodies.empty();
    const uint64_t id = c.controller.selectedId;
    const auto it = c.visuals.find(id);
    const bool locked = it != c.visuals.end() && it->second.locked;
    switch (action) {
        case Action::Undo: return c.history.canUndo();
        case Action::Redo: return c.history.canRedo();
        case Action::Delete:
        case Action::Circularize: return id != 0 && (!locked || (action == Action::Delete && c.controller.Selection().size() > 1));
        case Action::Duplicate:
        case Action::Follow:
        case Action::Focus: return id != 0;
        case Action::TrailReference: return id != 0 || c.trails.referenceBodyId() != 0;
        case Action::WarpGrid: return c.view.grid;
        case Action::TakeTour: return c.controller.tour.active() || Tour::Possible(c.world, c.visuals);
        case Action::ClearBake: return c.bake.state != BakeStatus::State::None;
        case Action::InsertKeyframe: return id != 0 || c.clip.CameraAt(c.timeline.frame) != 0;
        case Action::FrameAll:
        case Action::SelectAll:
        case Action::ExportCsv:
        case Action::Export3D:
        case Action::ZeroMomentum:
        case Action::Bake:
        case Action::NextBody:
        case Action::ClearAll: return any;
        default: return true;
    }
}

void MainWorkstationUI::Run(Action action, UiContext& c) {
    if (!isAvailable(action, c)) return;
    ViewportController& tool = c.controller;
    const auto free = [&c] { c.timeline.throughCamera = false; };  // or the scene's camera would undo it
    const auto look = [&](double rotation, double elevation) {
        free();
        c.camera.rotation = rotation;
        c.camera.elevation = elevation;
        c.camera.roll = 0.0;
    };
    switch (action) {
        case Action::New: c.actions.newScene = true; break;
        case Action::Open: c.actions.open = true; break;
        case Action::Save: c.actions.save = true; break;
        case Action::SaveAs: c.actions.saveAs = true; break;
        case Action::ExportCsv: c.actions.exportCsv = true; break;
        case Action::Exit: c.actions.exit = true; break;
        case Action::Undo: c.actions.undo = true; break;
        case Action::Redo: c.actions.redo = true; break;
        case Action::Duplicate: tool.DuplicateSelected(c.world, c.visuals, c.camera); break;
        case Action::Delete: c.actions.deleteSelected = true; break;
        case Action::ZeroMomentum:
            for (const Body& body : c.world.bodies) c.edits.Touch(c.world, c.visuals, body.id);
            ZeroSystemMomentum(c.world);
            break;
        case Action::ClearAll: c.actions.clearAll = true; break;
        case Action::Settings: settings_.open = true; break;
        case Action::CommandSearch: palette_.Open(); break;
        case Action::Grid: c.view.grid = !c.view.grid; break;
        case Action::WarpGrid: c.view.warpGrid = !c.view.warpGrid; break;
        case Action::Stars: c.view.stars = !c.view.stars; break;
        case Action::Names: c.view.names = !c.view.names; break;
        case Action::Orbits: c.view.orbits = !c.view.orbits; break;
        case Action::Trails: c.view.trails = !c.view.trails; break;
        case Action::TrailReference: c.actions.toggleTrailReference = true; break;
        case Action::Velocities: c.view.velocities = !c.view.velocities; break;
        case Action::Lensing: c.view.lensing = !c.view.lensing; break;
        case Action::Bloom: c.view.bloom = !c.view.bloom; break;
        case Action::ShowAcceleration: case Action::ShowForce: case Action::ShowField: case Action::ShowPotential:
        case Action::ShowEscape: case Action::ShowHill: case Action::ShowRoche: case Action::ShowLagrange: {
            bool& on = c.view.science[scienceOf(action)];
            on = !on;
            break;
        }
        case Action::ResetCamera: c.actions.resetCamera = true; break;
        case Action::FrameAll: free(); tool.FrameAll(c.world, c.visuals, c.camera); break;
        case Action::ViewFront: look(0.0, 0.0); break;
        case Action::ViewSide: look(0.5 * PI, 0.0); break;
        case Action::ViewTop: look(0.0, 0.5 * PI); break;
        case Action::Perspective: free(); c.camera.perspective = !c.camera.perspective; break;
        case Action::Fly: free(); tool.ToggleFly(c.camera); break;
        case Action::ResetLayout: resetLayout_ = true; break;
        case Action::Cinema:
            c.view.cinema = !c.view.cinema;
            if (!c.view.cinema) tool.tour.Stop();
            break;
        case Action::TakeTour:
            if (tool.tour.active()) {
                tool.tour.Stop();
                c.view.cinema = false;
                break;
            }
            free();
            tool.CancelDrag();
            tool.mode = ToolMode::Select;
            tool.gizmo.reset();
            tool.selectedId = 0;
            tool.tour.Start(c.world, c.visuals, c.camera, tool.followedId);
            tool.followedId = 0;
            c.view.cinema = true;
            c.time.paused = false;
            break;
        case Action::Photo: c.actions.photo = true; break;
        case Action::SkyDate:
            sky_ = DateOf(c.time.startDay ? *c.time.startDay + c.time.elapsedSimTime / 86400.0 : DaysNow());
            openSkyDate_ = true;
            break;
        case Action::Surprise: {
            std::random_device random;
            LoadRequest request;
            CustomSystemParams p;
            for (int tries = 0; tries < 30; ++tries) {  // until one should last
                const auto pick = [&random](double low, double high) { return low + (high - low) * (random() / 4294967295.0); };
                p.stars = std::max(1, static_cast<int>(pick(-1.0, 3.0)));  // mostly one
                p.planets = static_cast<int>(pick(4.0, 11.0));
                p.moonsPerPlanet = static_cast<int>(pick(0.0, 3.0));
                p.minDistanceAu = pick(0.3, 1.5);
                p.maxDistanceAu = p.minDistanceAu * pick(10.0, 30.0);
                p.maxMassEarths = pick(20.0, 400.0);
                p.maxEccentricity = pick(0.0, 0.1);
                p.maxInclinationDeg = pick(1.0, 15.0);
                request.seed = random();
                if (CustomSystemWarnings(p, request.seed).empty()) break;
            }
            request.custom = p;
            c.actions.load = request;
            break;
        }
        case Action::PlayPause: c.time.paused = !c.time.paused; break;
        case Action::StepForward: c.actions.step = true; break;
        case Action::StepBack: c.actions.stepBack = true; break;
        case Action::Restart: c.actions.restart = true; break;
        case Action::GenerateSystem: library_.OpenGenerator(); break;
        case Action::Bake: c.actions.bake = true; break;
        case Action::ClearBake: c.actions.clearBake = true; break;
        case Action::InsertKeyframe: animation_.openKeyMenu = true; break;
        case Action::Export3D: export_.Open(); break;
        case Action::Render:
            shown(Panel::RenderStudio) = true;
            front_.push_back(Panel::RenderStudio);
            break;
        case Action::NewCamera:
            cameras_.NewCamera(c);
            shown(Panel::Cameras) = true;
            front_.push_back(Panel::Cameras);
            break;
        case Action::SelectTool:
            tool.CancelDrag();
            tool.mode = ToolMode::Select;
            tool.gizmo.reset();
            break;
        case Action::Move:  // from a menu, where the pointer is elsewhere: show handles to drag
        case Action::Rotate:
        case Action::Scale:
            tool.CancelDrag();
            tool.mode = ToolMode::Select;
            tool.gizmo = action == Action::Move ? TransformKind::Move : action == Action::Rotate ? TransformKind::Rotate : TransformKind::Scale;
            break;
        case Action::SelectAll: tool.SelectAll(c.world, c.visuals); break;
        case Action::AddObject: {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            addAt_ = hovered_ ? c.camera.ScreenToPlane(glm::vec2(glm::dvec2(mouse.x, mouse.y) - origin_), c.camera.position.z) : c.camera.position;
            openAddMenu_ = true;
            break;
        }
        case Action::ToolShelf: c.settings.toolShelf = !c.settings.toolShelf; break;
        case Action::Sidebar: shown(Panel::Inspector) = !shown(Panel::Inspector); break;
        case Action::LaunchTool:
            tool.CancelDrag();
            tool.mode = ToolMode::Spawn;
            break;
        case Action::PreviousObject: tool.CyclePreset(-1); break;
        case Action::NextObject: tool.CyclePreset(1); break;
        case Action::NextBody: tool.SelectNext(c.world, c.visuals, c.camera); break;
        case Action::Follow: tool.followedId = tool.selectedId; break;
        case Action::Focus: free(); tool.FocusSelected(c.world, c.camera); break;
        case Action::Circularize: tool.CircularizeSelected(c.world); break;
        case Action::Controls: showControls_ = true; break;
        case Action::PhysicsReference: showReference_ = true; break;
        case Action::Privacy: showPrivacy_ = true; break;
        case Action::Terms: showTerms_ = true; break;
        case Action::About: showAbout_ = true; break;
        default: break;
    }
}

void MainWorkstationUI::item(Action action, UiContext& c, bool* on) {
    std::string name = InfoOf(action).name;
    if (action == Action::Undo && c.history.canUndo()) name += " " + c.history.undoLabel();
    if (action == Action::Redo && c.history.canRedo()) name += " " + c.history.redoLabel();
    if (action == Action::PlayPause) name = c.time.paused ? "Play" : "Pause";
    if (ImGui::MenuItem(name.c_str(), c.settings.keys.Text(action).c_str(), on && *on, isAvailable(action, c))) Run(action, c);
}

std::vector<CommandPalette::Entry> MainWorkstationUI::commands(const UiContext& context) {
    std::vector<CommandPalette::Entry> list;
    for (std::size_t i = 0; i < kActionCount; ++i) {
        const Action action = static_cast<Action>(i);
        if (action == Action::CommandSearch || !isAvailable(action, context)) continue;
        const std::string key = context.settings.keys.Text(action);
        list.push_back({InfoOf(action).name, key.empty() ? InfoOf(action).category : key, [this, action](UiContext& c) { Run(action, c); }});
    }
    for (int i = 0; i < static_cast<int>(WhatIf::Count); ++i) {
        const WhatIf what = static_cast<WhatIf>(i);
        const std::string text = WhatIfText(what, context.world, context.visuals);
        if (!text.empty()) list.push_back({"What if " + text + "?", "Experiment", [what](UiContext& c) { c.actions.tryOut = what; }});
    }
    for (const Scene& scene : SceneCatalog::All()) {
        list.push_back({scene.name, "Load scene", [&scene](UiContext& c) { c.actions.load = LoadRequest{&scene}; }});
    }
    for (const ObjectPreset& preset : ObjectCatalog::All()) {
        list.push_back({"Launch " + preset.name, "Object", [&preset](UiContext& c) {
            c.controller.CancelDrag();
            c.controller.preset = &preset;
            c.controller.mode = ToolMode::Spawn;
        }});
    }
    for (int i = 0; i < static_cast<int>(Panel::Count); ++i) {
        if (static_cast<Panel>(i) == Panel::Viewport) continue;
        list.push_back({std::string(kPanelNames[i]) + " panel", "Show", [this, i](UiContext&) {
            shown_[static_cast<std::size_t>(i)] = true;
            front_.push_back(static_cast<Panel>(i));
        }});
    }
    for (int i = 0; i < static_cast<int>(std::size(kLayoutNames)); ++i) {
        list.push_back({std::string(kLayoutNames[i]) + " workspace", "Workspace", [this, i](UiContext& c) { ApplyLayout(c.settings.layout = static_cast<LayoutPreset>(i)); }});
    }
    for (int i = 0; i < 4; ++i) {
        list.push_back({std::string(kThemeNames[i]) + " theme", "Theme", [i](UiContext& c) { c.settings.theme = static_cast<Theme>(i); }});
        list.push_back({std::string(kQualityNames[i]) + " quality", "Quality", [i](UiContext& c) { c.settings.quality = static_cast<Quality>(i); }});
    }
    for (const std::string_view name : EmbeddedPresetNames()) {
        list.push_back({SampleTitle(name) + " sample", "Open sample", [name](UiContext& c) { c.actions.openSample = name; }});
    }
    return list;
}

void MainWorkstationUI::drawMenuBar(UiContext& c) {
    if (!ImGui::BeginMainMenuBar()) return;
    const bool any = !c.world.bodies.empty();
    if (ImGui::BeginMenu("File")) {
        item(Action::New, c);
        if (ImGui::BeginMenu("New from template")) {
            if (ImGui::MenuItem("Empty")) c.actions.newScene = true;
            for (const SceneCatalog::Template& t : SceneCatalog::kTemplates) {
                if (ImGui::MenuItem(t.name)) c.actions.newFrom = SceneCatalog::Find(t.scene);
            }
            ImGui::EndMenu();
        }
        item(Action::Open, c);
        if (ImGui::BeginMenu("Recent projects", !c.settings.recent.empty())) {
            for (const std::filesystem::path& file : c.settings.recent) {
                ImGui::PushID(file.u8string().c_str());
                if (ImGui::MenuItem(file.filename().u8string().c_str())) c.actions.openFile = file;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", file.u8string().c_str());
                ImGui::PopID();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Open sample")) {
            for (const std::string_view name : EmbeddedPresetNames()) {
                if (ImGui::MenuItem(SampleTitle(name).c_str())) c.actions.openSample = name;
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        item(Action::Save, c);
        item(Action::SaveAs, c);
        ImGui::Separator();
        item(Action::ExportCsv, c);
        item(Action::Export3D, c);
        ImGui::Separator();
        item(Action::Exit, c);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        item(Action::Undo, c);
        item(Action::Redo, c);
        ImGui::Separator();
        item(Action::AddObject, c);
        item(Action::SelectAll, c);
        item(Action::Duplicate, c);
        item(Action::Delete, c);
        ImGui::Separator();
        item(Action::Move, c);
        item(Action::Rotate, c);
        item(Action::Scale, c);
        ImGui::Separator();
        item(Action::ZeroMomentum, c);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Stops the whole system from drifting. Does nothing if a body is pinned.");
        item(Action::ClearAll, c);
        ImGui::Separator();
        item(Action::Settings, c);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        item(Action::CommandSearch, c);
        ImGui::Separator();
        item(Action::Grid, c, &c.view.grid);
        item(Action::WarpGrid, c, &c.view.warpGrid);
        item(Action::Stars, c, &c.view.stars);
        ImGui::Separator();
        item(Action::Names, c, &c.view.names);
        item(Action::Orbits, c, &c.view.orbits);
        item(Action::Trails, c, &c.view.trails);
        bool relative = c.trails.referenceBodyId() != 0;
        item(Action::TrailReference, c, &relative);
        item(Action::Velocities, c, &c.view.velocities);
        ImGui::Separator();
        item(Action::Lensing, c, &c.view.lensing);
        item(Action::Bloom, c, &c.view.bloom);
        if (ImGui::BeginMenu("Scientific overlays")) {
            ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);  // to switch several at once
            for (int i = 0; i < static_cast<int>(Science::Count); ++i) {
                const Action action = static_cast<Action>(static_cast<int>(Action::ShowAcceleration) + i);
                item(action, c, &c.view.science[scienceOf(action)]);
            }
            ImGui::PopItemFlag();
            if (c.view.science.any() && ImGui::MenuItem("Hide all")) c.view.science = {};
            ImGui::EndMenu();
        }
        ImGui::Separator();
        item(Action::ViewTop, c);
        item(Action::ViewFront, c);
        item(Action::ViewSide, c);
        item(Action::Perspective, c, &c.camera.perspective);
        item(Action::FrameAll, c);
        item(Action::Focus, c);
        item(Action::Fly, c);
        ImGui::Separator();
        item(Action::ToolShelf, c, &c.settings.toolShelf);
        item(Action::Sidebar, c, &shown(Panel::Inspector));
        if (ImGui::BeginMenu("Panels")) {
            for (int i = 0; i < static_cast<int>(Panel::Count); ++i) {
                const Panel panel = static_cast<Panel>(i);
                if (panel != Panel::Viewport && ImGui::MenuItem(kPanelNames[i], nullptr, &shown(panel)) && shown(panel)) front_.push_back(panel);
            }
            ImGui::EndMenu();
        }
        if (EnumMenu("Workspace", c.settings.layout, kLayoutNames)) ApplyLayout(c.settings.layout);
        item(Action::ResetLayout, c);
        item(Action::ResetCamera, c);
        ImGui::Separator();
        item(Action::Cinema, c);
        item(Action::TakeTour, c);
        item(Action::Photo, c);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Simulation")) {
        item(Action::PlayPause, c);
        item(Action::StepForward, c);
        item(Action::StepBack, c);
        item(Action::Restart, c);
        ImGui::Separator();
        drawWhatIf(c);
        item(Action::SkyDate, c);
        item(Action::Surprise, c);
        item(Action::GenerateSystem, c);
        ImGui::Separator();
        item(Action::Bake, c);
        item(Action::ClearBake, c);
        ImGui::Separator();
        EnumMenu("Integrator", c.physics.integrator, kIntegratorNames);
        SolverChoice solver = CurrentSolver(c);
        if (EnumMenu("Solver", solver, kSolverNames)) ChooseSolver(c, solver);
        EnumMenu("Collisions", c.physics.collisions.mode, kCollisionNames);
        if (ImGui::BeginMenu("Timestep")) {
            diagnostics_.DrawStepSettings(c);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Softening", any)) {
            diagnostics_.DrawSoftening(c);
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Animation")) {
        item(Action::InsertKeyframe, c);
        item(Action::NewCamera, c);
        item(Action::Render, c);
        ImGui::MenuItem("Look through the camera", nullptr, &c.timeline.throughCamera, c.clip.CameraAt(c.timeline.frame) != 0);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("Welcome")) c.settings.welcomeSeen = false;
        item(Action::Controls, c);
        item(Action::PhysicsReference, c);
        ImGui::Separator();
        item(Action::Privacy, c);
        item(Action::Terms, c);
        item(Action::About, c);
        ImGui::EndMenu();
    }
    if (!c.status.empty()) {
        const float width = ImGui::CalcTextSize(c.status.c_str()).x + 2.0f * ImGui::GetStyle().ItemSpacing.x;
        ImGui::SameLine(std::max(ImGui::GetWindowWidth() - width, ImGui::GetCursorPosX() + ImGui::GetStyle().ItemSpacing.x));
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kAccentBright);
        ImGui::TextUnformatted(c.status.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::EndMainMenuBar();
}

void MainWorkstationUI::drawWhatIf(UiContext& c) {
    if (!ImGui::BeginMenu("What if...", c.world.bodies.size() > 1)) return;
    for (int i = 0; i < static_cast<int>(WhatIf::Count); ++i) {
        const WhatIf what = static_cast<WhatIf>(i);
        const std::string text = WhatIfText(what, c.world, c.visuals);
        if (text.empty()) continue;
        if (ImGui::MenuItem((text + "?").c_str())) c.actions.tryOut = what;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", WhatIfHint(what));
    }
    ImGui::EndMenu();
}

void MainWorkstationUI::drawLogo(float size) {
    if (const unsigned picture = pictures_.Get("thumbnails/logo.png")) ImGui::Image(static_cast<ImTextureID>(picture), {size, size});
}

void MainWorkstationUI::drawSkyDate(UiContext& c) {
    const char* title = "Solar System on a date";
    if (openSkyDate_) ImGui::OpenPopup(title);
    openSkyDate_ = false;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    bool open = true;
    if (!ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float em = ImGui::GetFontSize();
    ImGui::PushTextWrapPos(27.0f * em);
    ImGui::TextUnformatted("Puts the planets and the Moon where they were, or will be, at noon (UTC) on this day.");
    ImGui::PopTextWrapPos();
    static constexpr const char* kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    const auto field = [em](const char* label, float width) {
        ImGui::BeginGroup();
        ImGui::AlignTextToFramePadding();  // level with its neighbours
        ImGui::TextUnformatted(label);
        ImGui::SetNextItemWidth(width * em);
    };
    field("Day", 6.0f);
    ImGui::InputInt("##day", &sky_.day);
    ImGui::EndGroup();
    ImGui::SameLine();
    field("Month", 9.0f);
    int month = sky_.month - 1;
    if (Combo("##month", &month, kMonths, 12)) sky_.month = month + 1;
    ImGui::EndGroup();
    ImGui::SameLine();
    field("Year", 8.0f);
    ImGui::InputInt("##year", &sky_.year);
    const bool typing = ImGui::IsItemActive();  // 19 on the way to 1969
    ImGui::EndGroup();
    if (!typing) sky_.year = std::clamp(sky_.year, 1800, 2050);  // where the tables of the planets hold
    sky_.day = std::clamp(sky_.day, 1, DaysInMonth(sky_.year, sky_.month));
    ImGui::TextDisabled("From 1800 to 2050.");
    ImGui::SeparatorText("Days to remember");
    static constexpr struct { const char* name; CalendarDate date; } kDays[] = {
        {"Today", {}}, {"Apollo 11 lands on the Moon", {1969, 7, 20}}, {"Voyager 1 sets off", {1977, 9, 5}},
        {"Jupiter and Saturn meet in our sky", {2020, 12, 21}}, {"Total eclipse over North America", {2024, 4, 8}}};
    for (const auto& d : kDays) {
        const CalendarDate date = &d == &kDays[0] ? DateOf(DaysNow()) : d.date;
        if (ImGui::Selectable(d.name, sky_ == date, ImGuiSelectableFlags_NoAutoClosePopups)) sky_ = date;
        const std::string text = DateText(DaysAtNoon(date));
        ImGui::SameLine(27.0f * em - ImGui::CalcTextSize(text.c_str()).x);
        ImGui::TextDisabled("%s", text.c_str());
    }
    ImGui::Spacing();
    if (Button("Show this day")) {
        sky_.year = std::clamp(sky_.year, 1800, 2050);
        LoadRequest request{SceneCatalog::Find("Solar System")};
        request.day = DaysAtNoon(sky_);
        c.actions.load = request;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SetItemDefaultFocus();
    ImGui::SameLine();
    if (Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// The tools, down the left side of the viewport.
void MainWorkstationUI::drawShelf(UiContext& c, float shown) {
    const ViewportController& tool = c.controller;
    const bool select = tool.mode == ToolMode::Select;
    const struct { Action action; const char* name; bool on; } tools[] = {
        {Action::SelectTool, "Select", select && !tool.gizmo},
        {Action::Move, "Move", select && tool.gizmo == TransformKind::Move},
        {Action::Rotate, "Rotate", select && tool.gizmo == TransformKind::Rotate},
        {Action::Scale, "Scale", select && tool.gizmo == TransformKind::Scale},
        {Action::LaunchTool, "Launch", tool.mode == ToolMode::Spawn}};
    const float pad = 6.0f, width = ImGui::CalcTextSize("Launch (W)").x + 2.0f * ImGui::GetStyle().FramePadding.x + 2.0f * pad;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
    if (ImGui::BeginChild("tools", {std::max(std::round(width * shown), 1.0f), 0.0f}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, {0.0f, 0.5f});
        for (const auto& t : tools) {
            const std::string key = c.settings.keys.Text(t.action), label = t.name + (key.empty() || key.size() > 1 ? "" : " (" + key + ")") + "###" + t.name;
            ImGui::PushStyleColor(ImGuiCol_Button, t.on ? ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive) : ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, t.on ? ImGui::ColorConvertU32ToFloat4(Palette::kAccentBright) : ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            const bool pressed = Button(label.c_str(), {-FLT_MIN, 0.0f});
            ImGui::PopStyleColor(2);
            if (pressed) {
                Run(t.action, c);
                ImGui::SetWindowFocus("Viewport");  // so that its keys work at once
            }
            if (ImGui::IsItemHovered()) {
                if (t.action == Action::Move || t.action == Action::Rotate) ImGui::SetTooltip("Shows handles to drag. %s does it without them, under the pointer.", key.c_str());
                if (t.action == Action::Scale) ImGui::SetTooltip("Changes only how large a body looks. Mass and radius stay.");
                if (t.action == Action::LaunchTool) ImGui::SetTooltip("Launches %s. Pick something else in the Library.", tool.preset ? tool.preset->name.c_str() : "a body");
            }
        }
        ImGui::PopStyleVar();
        if (Button("Add...", {-FLT_MIN, 0.0f})) Run(Action::AddObject, c);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Adds an object in the middle of the view, on a circular orbit. %s adds it under the pointer.", c.settings.keys.Text(Action::AddObject).c_str());
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void MainWorkstationUI::drawAddMenu(UiContext& c) {
    if (openAddMenu_) {
        addFilter_.Clear();
        ImGui::OpenPopup("Add object");
    }
    openAddMenu_ = false;
    if (!ImGui::BeginPopup("Add object")) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(14.0f * ImGui::GetFontSize());
    if (ImGui::InputTextWithHint("##find", "Add object", addFilter_.InputBuf, IM_ARRAYSIZE(addFilter_.InputBuf), ImGuiInputTextFlags_None)) addFilter_.Build();
    const bool enter = ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Enter, false) && addFilter_.IsActive();  // takes the first match
    const ObjectPreset* chosen = nullptr;
    const std::vector<ObjectPreset>& all = ObjectCatalog::All();
    if (addFilter_.IsActive()) {
        bool any = false;
        for (const ObjectPreset& p : all) {
            if (!addFilter_.PassFilter(p.name.c_str()) && !addFilter_.PassFilter(p.category.c_str())) continue;
            if (ImGui::MenuItem(p.name.c_str()) || (enter && !any)) chosen = &p;
            any = true;
        }
        if (!any) ImGui::TextDisabled("Nothing matches.");
    } else {
        for (std::size_t i = 0; i < all.size();) {  // presets of one category follow each other
            const std::string& category = all[i].category;
            const bool open = ImGui::BeginMenu(category.c_str());
            for (; i < all.size() && all[i].category == category; ++i) {
                if (open && ImGui::MenuItem(all[i].name.c_str())) chosen = &all[i];
            }
            if (open) ImGui::EndMenu();
        }
    }
    if (chosen) {
        c.controller.Add(*chosen, addAt_, c.world, c.visuals);
        c.settings.AddUsed(chosen->name);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void MainWorkstationUI::drawViewport(UiContext& c) {
    hovered_ = focused_ = false;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    // Without NoNav, Tab and Space would move the panel focus instead of reaching the controller.
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
    if (inCinema_) {
        const ImGuiViewport& screen = *ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(screen.Pos);
        ImGui::SetNextWindowSize(screen.Size);
        flags |= ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, inCinema_ ? 0.0f : ImGui::GetStyle().WindowBorderSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, inCinema_ ? 0.0f : ImGui::GetStyle().WindowRounding);
    const bool open = ImGui::Begin(viewportName(), nullptr, flags);
    ImGui::PopStyleVar(3);
    if (open) {
        const float wanted = c.settings.toolShelf ? 1.0f : 0.0f;
        shelf_ = shelf_ < 0.0f ? wanted : Motion::Approach(shelf_, wanted, 18.0f);
        if (shelf_ > 0.02f && !inCinema_) {
            drawShelf(c, shelf_);
            ImGui::SameLine(0.0f, 0.0f);
        }
        const ImVec2 space = ImGui::GetContentRegionAvail();
        const int width = std::max(static_cast<int>(space.x), 1), height = std::max(static_cast<int>(space.y), 1);
        if (width != c.camera.viewportWidth || height != c.camera.viewportHeight) {
            // Keep showing the same area.
            const double ratio = static_cast<double>(std::min(width, height)) / std::max(std::min(c.camera.viewportWidth, c.camera.viewportHeight), 1);
            c.camera.zoom *= ratio;
            c.controller.overviewZoom *= ratio;
            c.camera.viewportWidth = width;
            c.camera.viewportHeight = height;
        }
        c.viewport.Resize(width, height);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        origin_ = {at.x, at.y};
        ImGui::Image(static_cast<ImTextureID>(c.viewport.colorTexture()), {static_cast<float>(width), static_cast<float>(height)}, {0.0f, 1.0f}, {1.0f, 0.0f});
        hovered_ = ImGui::IsItemHovered();
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* dropped = ImGui::AcceptDragDropPayload(LibraryPanel::kDragType)) {
                const ObjectPreset& object = **static_cast<const ObjectPreset* const*>(dropped->Data);
                const ImVec2 mouse = ImGui::GetMousePos();
                c.controller.Add(object, c.camera.ScreenToPlane({mouse.x - at.x, mouse.y - at.y}, c.camera.position.z), c.world, c.visuals);
                c.settings.AddUsed(object.name);
                ImGui::SetWindowFocus();
            }
            ImGui::EndDragDropTarget();
        }
        const bool busy = c.controller.IsTransforming() || c.controller.IsFlying() || c.controller.mode != ToolMode::Select;
        if (hovered_ && !busy && ImGui::IsMouseReleased(1) && ImGui::GetIO().MouseDragMaxDistanceSqr[1] < 16.0f) {  // a drag pans instead
            const ImVec2 mouse = ImGui::GetMousePos();
            const uint64_t under = PickBody(c.world, c.visuals, c.camera, {mouse.x - at.x, mouse.y - at.y});
            if (under != 0) c.controller.selectedId = under;
            menuFor_ = under;
            addAt_ = c.camera.ScreenToPlane({mouse.x - at.x, mouse.y - at.y}, c.camera.position.z);
            ImGui::OpenPopup("viewport menu");
        }
        // ImGui only focuses on left clicks, and only at the end of the frame.
        if (hovered_ && (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2))) ImGui::SetWindowFocus();
        drawTransport(c, at, {static_cast<float>(width), static_cast<float>(height)});
        drawContextMenu(c);
        focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
    }
    ImGui::End();
}

void MainWorkstationUI::DrawViewportOverlay(const UiContext& c) {
    if (ImGui::Begin(viewportName())) {
        ImDrawList& list = *ImGui::GetWindowDrawList();
        const ImVec2 at(static_cast<float>(origin_.x), static_cast<float>(origin_.y));
        const ImVec2 end(at.x + c.camera.viewportWidth, at.y + c.camera.viewportHeight);
        list.PushClipRect(at, end, true);
        drawMap(list, c, at);
        drawScience(list, c, at);
        if (c.view.velocities) drawVelocities(list, c, at);
        drawBursts(list, c, at);
        c.controller.Draw(list, c.camera, c.world, c.visuals, glm::vec2(origin_));
        if (inCinema_) {
            drawCinema(list, c, at, end);
            list.PopClipRect();
            ImGui::End();
            return;
        }
        drawAxes(list, c.camera, end.x, at.y);

        const char* hint = "Click to select, drag to move. Middle-drag (or Alt+drag) to turn the view, right-drag to pan, wheel to zoom. Right-click for more.";
        if (c.controller.mode == ToolMode::Select && c.controller.Selection().size() == 1 && c.world.bodies.size() > 1) hint = "Shift+click another body to measure the distance to it. Right-drag to pan, wheel to zoom, middle-drag to turn the view.";
        if (c.controller.mode == ToolMode::Spawn) hint = "Hold the left button and drag to aim, release to launch. Wheel or Shift changes the mass. Esc cancels.";
        if (c.controller.mode == ToolMode::Trigger) hint = c.time.paused ? "Click where it should happen. It runs once you press Play. Esc stops." : "Click where it should happen. Esc stops.";
        if (c.world.bodies.empty() && c.controller.mode == ToolMode::Select) hint = "Empty space. Pick something from the Library to begin.";
        if (c.controller.IsFlying()) hint = "Flying: W A S D to move, Q and E for down and up, mouse to look, wheel for speed, Shift for faster. Click or Esc to stop.";
        std::string text_;
        if (c.controller.mode == ToolMode::Select && c.controller.gizmo && !c.world.bodies.empty())
            hint = c.controller.selectedId != 0 ? "Drag a handle. Esc puts the handles away." : "Click a body to get its handles.";
        if (c.controller.mode == ToolMode::Spawn && c.controller.preset) hint = (text_ = c.controller.preset->name + ": " + hint).c_str();
        if (c.controller.mode == ToolMode::Trigger) hint = (text_ = std::string(PhenomenonName(c.controller.phenomenon)) + ": " + hint).c_str();
        if (c.controller.IsTransforming()) hint = (text_ = c.controller.TransformText() + "\nX, Y or Z picks an axis, numbers set the amount. Click or Enter keeps it, Esc puts it back.").c_str();
        const float wrap = c.camera.viewportWidth - 24.0f;
        const ImVec2 size = ImGui::CalcTextSize(hint, nullptr, false, wrap), text(at.x + 12.0f, end.y - size.y - 10.0f - hintLift_);
        if (size.y < (hintLift_ > 0.0f ? 0.13f : 0.25f) * c.camera.viewportHeight) {  // never at the cost of the picture
            list.AddRectFilled({text.x - 6.0f, text.y - 3.0f}, {text.x + size.x + 6.0f, text.y + size.y + 3.0f}, IM_COL32(13, 16, 23, 190), 4.0f);
            list.AddText(nullptr, 0.0f, text, IM_COL32(229, 234, 243, 255), hint, nullptr, wrap);
        }
        list.PopClipRect();
    }
    ImGui::End();
}

// Play, steps and speed, floating over the lower edge of the picture. In the cinema it comes with the pointer.
void MainWorkstationUI::drawTransport(UiContext& c, ImVec2 at, ImVec2 size) {
    const float em = ImGui::GetFontSize(), button = 2.0f * em, main = 2.618f * em, gap = 0.4f * em, pad = 0.6f * em;
    const ImGuiIO& io = ImGui::GetIO();
    if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) mouseMoved_ = ImGui::GetTime();
    float slider = 11.0f * em, width = 2.0f * pad + 6.0f * button + main + slider + 7.0f * gap;
    const float height = main + 2.0f * pad;
    if (width > size.x - 2.0f * em) width -= slider + gap, slider = 0.0f;
    const bool room = width <= size.x - em && size.y > 3.2f * height;
    const bool wanted = room && !c.controller.tour.active() && (!inCinema_ || ImGui::GetTime() - mouseMoved_ < 2.5);
    transport_ = Motion::Approach(transport_, wanted ? 1.0f : 0.0f, wanted ? 14.0f : 8.0f);
    hintLift_ = transport_ * (height + 0.6f * em);
    if (transport_ < 0.03f) return;

    ImGui::SetCursorScreenPos({std::round(at.x + 0.5f * (size.x - width)), std::round(at.y + size.y - transport_ * (height + 0.8f * em))});
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, transport_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.8f * em);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(11, 16, 27, 214));  // over space, so dark in every theme
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(232, 240, 250, 255));
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(24, 34, 54, 200));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(36, 54, 84, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(11, 95, 128, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(6, 9, 17, 220));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(17, 26, 43, 255));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(44, 62, 94, 255));
    if (ImGui::BeginChild("transport", {width, height}, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav)) {
        ImDrawList& list = *ImGui::GetWindowDrawList();
        const ImVec2 corner = ImGui::GetWindowPos();
        list.AddLine({corner.x + 0.8f * em, corner.y + 1.0f}, {corner.x + width - 0.8f * em, corner.y + 1.0f}, Fade(IM_COL32_WHITE, 0.1f * transport_));
        const float small = corner.y + 0.5f * (height - button);
        float x = corner.x + pad;
        const auto next = [&](const char* id, Icon icon, const char* help) {
            ImGui::SetCursorScreenPos({x, small});
            x += button + gap;
            return IconButton(id, icon, nullptr, {button, button}, help);
        };
        const bool canReverse = !WhatIfText(WhatIf::Backwards, c.world, c.visuals).empty();
        if (next("restart", Icon::Restart, "Start this scene again. Can be undone.")) c.actions.restart = true;
        ImGui::BeginDisabled(!canReverse);
        if (next("reverse", Icon::Reverse, "Reverse: every body flies back the way it came. Press again to go forwards.")) c.actions.tryOut = WhatIf::Backwards;
        ImGui::EndDisabled();
        if (next("back", Icon::StepBack, "One frame back, once the simulation is baked")) c.actions.stepBack = true;
        ImGui::SetCursorScreenPos({x, corner.y + pad});
        x += main + gap;
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.5f * main);
        if (IconButton("play", c.time.paused ? Icon::Play : Icon::Pause, nullptr, {main, main}, ((c.time.paused ? "Play  " : "Pause  ") + c.settings.keys.Text(Action::PlayPause)).c_str(), true)) Run(Action::PlayPause, c);
        ImGui::PopStyleVar();
        if (!c.time.paused) {
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            const float beat = Motion::Heartbeat(ImGui::GetTime());
            list.AddCircle({0.5f * (a.x + b.x), 0.5f * (a.y + b.y)}, 0.5f * main + 1.0f + 2.0f * beat, Fade(IM_COL32(0x5F, 0xE1, 0xFF, 255), (0.2f + 0.6f * beat) * transport_), 0, 1.5f);
        }
        if (next("step", Icon::StepForward, "Pause and go one step on")) c.actions.step = true;
        const double slowest = 1.0, fastest = 1.0e17;
        if (next("slower", Icon::Slower, "Half the speed")) c.time.timeScale = std::max(0.5 * c.time.timeScale, slowest);
        if (slider > 0.0f) {
            ImGui::SetCursorScreenPos({x, corner.y + 0.5f * (height - ImGui::GetFrameHeight())});
            ImGui::SetNextItemWidth(slider);
            SliderScalar("##speed", ImGuiDataType_Double, &c.time.timeScale, &slowest, &fastest, (DurationText(c.time.timeScale) + " / s").c_str(), ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("How much passes in each second of yours");
            x += slider + gap;
        }
        if (next("faster", Icon::Faster, "Twice the speed")) c.time.timeScale = std::min(2.0 * c.time.timeScale, fastest);
        // A click here must not take the keys away from the picture.
        if (ImGui::IsWindowFocused() && !ImGui::IsAnyItemActive()) ImGui::SetWindowFocus(viewportName());
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(8);
    ImGui::PopStyleVar(3);
}

void MainWorkstationUI::drawContextMenu(UiContext& c) {
    if (!ImGui::BeginPopup("viewport menu")) return;
    const auto body = c.visuals.find(menuFor_);
    if (menuFor_ != 0 && c.controller.selectedId == menuFor_) {
        ImGui::TextDisabled("%s", body != c.visuals.end() ? body->second.name.c_str() : "A body");
        ImGui::Separator();
        for (const Action action : {Action::Focus, Action::Follow, Action::TrailReference}) item(action, c);
        ImGui::Separator();
        for (const Action action : {Action::Circularize, Action::Duplicate, Action::Delete}) item(action, c);
        ImGui::Separator();
    }
    if (ImGui::MenuItem("Add an object here...")) openAddMenu_ = true;
    drawWhatIf(c);
    ImGui::Separator();
    for (const Action action : {Action::FrameAll, Action::Cinema, Action::Photo}) item(action, c);
    ImGui::EndPopup();
}

void MainWorkstationUI::drawBursts(ImDrawList& list, const UiContext& c, ImVec2 at) {
    const double now = ImGui::GetTime();
    std::unordered_map<uint64_t, glm::dvec3> present;
    std::vector<Burst> fresh;
    for (const Body& b : c.world.bodies) {
        const auto look = c.visuals.find(b.id);
        if (look == c.visuals.end() || look->second.isParticle || look->second.hidden || present.size() > 400) continue;
        present[b.id] = b.position;
        if (!known_.count(b.id)) fresh.push_back({Burst::Born, b.position, b.id, now});
    }
    for (const auto& k : known_) if (!present.count(k.first)) fresh.push_back({Burst::Gone, k.second, 0, now});
    if (!known_.empty() && fresh.size() <= 6) bursts_.insert(bursts_.end(), fresh.begin(), fresh.end());  // more is another scene
    if (picked_ != c.controller.selectedId && present.count(c.controller.selectedId)) bursts_.push_back({Burst::Picked, present[c.controller.selectedId], c.controller.selectedId, now});
    picked_ = c.controller.selectedId;
    known_ = std::move(present);
    bursts_.erase(std::remove_if(bursts_.begin(), bursts_.end(), [now](const Burst& b) { return now - b.since > (b.kind == Burst::Picked ? 0.28 : 0.6); }), bursts_.end());
    if (Motion::reduced) return;
    const float em = ImGui::GetFontSize();
    for (Burst& b : bursts_) {
        const auto body = known_.find(b.body);
        if (body != known_.end()) b.at = body->second;
        const Camera3D::Point p = c.camera.Project(b.at);
        if (!p.inFront) continue;
        const glm::vec2 seen = c.camera.ToScreen(p);
        const ImVec2 centre(at.x + seen.x, at.y + seen.y);
        const float t = static_cast<float>(now - b.since) / (b.kind == Burst::Picked ? 0.28f : 0.6f), out = Motion::EaseOut(t);
        if (b.kind == Burst::Picked) {  // closes in on it
            list.AddCircle(centre, em * (3.2f - 1.9f * out), Fade(IM_COL32(0x5F, 0xE1, 0xFF, 255), 0.8f * (1.0f - t)), 0, 1.5f);
            continue;
        }
        const ImU32 color = b.kind == Burst::Born ? IM_COL32(0x5F, 0xE1, 0xFF, 255) : IM_COL32(0xFF, 0xB5, 0x47, 255);
        DrawGlow(list, centre, 2.4f * em * (0.4f + 0.6f * out), Fade(color, 0.55f * (1.0f - t)));
        list.AddCircle(centre, 3.4f * em * out, Fade(color, 1.0f - t), 0, 2.0f);
        for (int i = 0; i < 8; ++i) {
            const float angle = 0.7854f * static_cast<float>(i) + 0.3f, near = em * (0.8f + 2.0f * out), far = near + 0.9f * em * (1.0f - t);
            list.AddLine({centre.x + near * std::cos(angle), centre.y + near * std::sin(angle)}, {centre.x + far * std::cos(angle), centre.y + far * std::sin(angle)}, Fade(color, 0.8f * (1.0f - t)), 1.5f);
        }
    }
}

// Details of the docked panels: the line that slides under their tabs, and light on their upper rim.
void MainWorkstationUI::finishPanels() {
    std::vector<const ImGuiDockNode*> seen;
    for (std::size_t i = 0; i < static_cast<std::size_t>(Panel::Count); ++i) {
        ImGuiWindow* window = ImGui::FindWindowByName(kPanelNames[i]);
        if (!window || !window->Active || !window->DockIsActive || !window->DockNode || !window->DockNode->HostWindow) continue;
        ImGuiDockNode* node = window->DockNode;
        if (std::find(seen.begin(), seen.end(), node) != seen.end()) continue;
        seen.push_back(node);
        ImDrawList& list = *node->HostWindow->DrawList;
        if (node->TabBar) SlidingUnderline(*node->TabBar, node->HostWindow->StateStorage, list);
        const float y = node->Pos.y, middle = node->Pos.x + 0.5f * node->Size.x;
        const ImU32 rim = Fade(ImGui::GetColorU32(ImGuiCol_Text), 0.13f);
        list.PushClipRect(node->Pos, {node->Pos.x + node->Size.x, node->Pos.y + node->Size.y}, false);
        list.AddRectFilledMultiColor({node->Pos.x, y}, {middle, y + 1.0f}, 0, rim, rim, 0);
        list.AddRectFilledMultiColor({middle, y}, {node->Pos.x + node->Size.x, y + 1.0f}, rim, 0, 0, rim);
        list.PopClipRect();
    }
}

// Captions of the tour, and at first how to get out again.
void MainWorkstationUI::drawCinema(ImDrawList& list, const UiContext& c, ImVec2 at, ImVec2 end) {
    const float em = ImGui::GetFontSize(), edge = 3.0f * em;
    ImFont* font = ImGui::GetFont();
    const Tour::Caption& caption = c.controller.tour.caption();
    if (c.controller.tour.active() && caption.opacity > 0.0f) {
        const float titleSize = 2.6f * em, textSize = 1.2f * em, wrap = std::max(end.x - at.x - 2.0f * edge, 8.0f * em);
        const ImVec2 title = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, caption.title.c_str());
        const ImVec2 text = font->CalcTextSizeA(textSize, FLT_MAX, wrap, caption.text.c_str());
        const ImVec2 corner(at.x + edge, end.y - edge - title.y - text.y);
        const auto alpha = [&caption](int most) { return static_cast<int>(caption.opacity * static_cast<float>(most)); };
        list.AddRectFilled({corner.x - em, corner.y - 0.6f * em}, {corner.x + std::max(title.x, text.x) + em, end.y - edge + 0.8f * em}, IM_COL32(8, 10, 16, alpha(170)), 0.5f * em);
        list.AddText(font, titleSize, corner, IM_COL32(255, 255, 255, alpha(255)), caption.title.c_str());
        list.AddText(font, textSize, {corner.x, corner.y + title.y}, IM_COL32(214, 222, 238, alpha(255)), caption.text.c_str(), nullptr, wrap);
    }
    const double shown = ImGui::GetTime() - cinemaSince_;
    const float opacity = static_cast<float>(std::clamp((6.0 - shown) / 0.8, 0.0, 1.0));
    const std::string hint = c.status.empty() ? "Esc brings the panels back" : c.status;
    if (opacity <= 0.0f && c.status.empty()) return;
    const int alpha = c.status.empty() ? static_cast<int>(255.0f * opacity) : 255;
    const ImVec2 size = ImGui::CalcTextSize(hint.c_str()), text(0.5f * (at.x + end.x - size.x), at.y + 1.5f * em);
    list.AddRectFilled({text.x - em, text.y - 0.4f * em}, {text.x + size.x + em, text.y + size.y + 0.4f * em}, IM_COL32(8, 10, 16, alpha * 2 / 3), 0.5f * em);
    list.AddText(text, IM_COL32(229, 234, 243, alpha), hint.c_str());
}

void MainWorkstationUI::drawTime(UiContext& c) {
    if (ImGui::Begin("Time")) {
        const float em = ImGui::GetFontSize();
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));  // the main action here
        if (Button(c.time.paused ? "Play" : "Pause", {6.0f * em, 0.0f})) c.time.paused = !c.time.paused;
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ArrowButton("##back", ImGuiDir_Left)) c.actions.stepBack = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("One frame back, once the simulation is baked");
        ImGui::SameLine();
        if (ArrowButton("##step", ImGuiDir_Right)) c.actions.step = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pauses and advances by one physics step (%s), or by one frame of a bake", DurationText(c.time.fixedDt).c_str());
        wrapBefore("Stop");
        if (Button("Stop")) c.actions.stop = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pauses, and goes to the first frame of the clip.");
        wrapBefore("Reset");
        if (Button("Reset")) c.actions.restart = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Starts the scene again from the beginning. Can be undone.");

        const double slowest = 1.0, fastest = 1.0e17;
        ImGui::SetNextItemWidth(-FLT_MIN);
        SliderScalar("##speed", ImGuiDataType_Double, &c.time.timeScale, &slowest, &fastest, (DurationText(c.time.timeScale) + " per second").c_str(),
                            ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("How much passes in each second of yours: %.3g x real time.", c.time.timeScale);
        const float gap = 0.35f * ImGui::GetStyle().ItemSpacing.x;
        const int columns = ImGui::GetContentRegionAvail().x < 8.0f * (2.2f * em + gap) ? 4 : 8;
        const float width = (ImGui::GetContentRegionAvail().x - static_cast<float>(columns - 1) * gap) / static_cast<float>(columns);
        const char* labels[] = {"1x", "10x", "100x", "1e3x", "1e4x", "1e5x", "1e6x", "1e7x"};
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, ImGui::GetStyle().FramePadding.y});
        for (int i = 0; i < 8; ++i) {
            if (i % columns != 0) ImGui::SameLine(0.0f, gap);
            const double speed = std::pow(10.0, i);
            if (Button(labels[i], {width, 0.0f})) c.time.timeScale = speed;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s per second", DurationText(speed).c_str());
        }
        ImGui::PopStyleVar();
        float dilation = static_cast<float>(c.timeline.dilation);
        FieldLabel("Playback");
        if (SliderFloat("##dilation", &dilation, 0.05f, 8.0f, "%.2f x", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) c.timeline.dilation = dilation;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Slow motion (below 1) or fast forward, on top of the speed above. It does not change the simulation or a bake.");
        ImGui::Text("Elapsed: %s", elapsedText(c.time.elapsedSimTime).c_str());
        const std::string date = c.time.startDay ? DateText(*c.time.startDay + c.time.elapsedSimTime / 86400.0) : "";
        if (!date.empty()) {
            wrapBefore(date.c_str());
            if (ImGui::TextLink((date + "###date").c_str())) Run(Action::SkyDate, c);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The date in this scene. Click to go to another day.");
        }
        if (!c.time.paused && c.timeRate < 0.8 * c.time.timeScale) {
            WarningText(("Only reaching " + DurationText(c.timeRate) + " per second: " +
                         (c.world.solver == SolverType::BarnesHut ? "too many bodies for full speed."
                          : c.physics.autoStep                    ? "a tight orbit needs small steps."
                                                                  : "the timestep is too small for this speed.")).c_str());
        }
        ImGui::TextDisabled("%d bodies    %.0f FPS", static_cast<int>(c.world.bodies.size()), ImGui::GetIO().Framerate);
    }
    ImGui::End();
}

void MainWorkstationUI::drawHelp(UiContext& c) {
    if (showControls_) {
        if (beginHelp("Controls", &showControls_)) {
            ImGui::TextWrapped("Single keys work while the viewport is active: click it first. Change any key under Edit > Settings > Shortcuts.");
            ImGui::SeparatorText("Mouse");
            table("mouse", {{"Middle drag, Alt+drag", "Turn the view"}, {"Right drag, Shift+middle", "Pan"}, {"Right click", "Menu for the body or place under the pointer"}, {"Wheel", "Zoom at the pointer"},
                            {"Click, drag", "Select a body, move it"}, {"Shift+click", "Add a body to the selection, or take it out"}, {"Hold, drag, release", "Launch a body, with the Launch tool"},
                            {"Wheel or Shift while aiming", "Change the mass"}, {"Drag a panel's tab", "Dock it somewhere else"}});
            const char* category = "";
            for (std::size_t i = 0; i < kActionCount; ++i) {
                const ActionInfo& info = InfoOf(static_cast<Action>(i));
                const std::string key = c.settings.keys.Text(static_cast<Action>(i));
                if (key.empty()) continue;
                if (std::string_view(category) != info.category) ImGui::SeparatorText(category = info.category);
                table(info.id, {{key.c_str(), info.name}});
            }
            ImGui::SeparatorText("While moving, rotating or scaling");
            table("transform", {{"X, Y, Z", "Only along or around this axis; again for free"}, {"Shift+X, Y, Z", "Move, but not along this axis"},
                                {"Numbers", "An exact distance, angle or factor"}, {"Click or Enter", "Keep it"}, {"Right click or Esc", "Put it back"}});
            ImGui::SeparatorText("Fixed keys");
            table("fixed", {{"Delete", "Delete the selected bodies"}, {"Esc", "Cancel, then leave the tool, then quit"}, {"Ctrl+P", "Search commands"}, {"Ctrl+Shift+Z", "Redo"},
                            {"Ctrl+Tab", "Switch panels"}, {"Tab, arrows, Enter", "Move inside the active panel"}});
        }
        ImGui::End();
    }
    const auto text = [](const char* title, bool* open, const char* body) {
        if (!*open) return;
        if (beginHelp(title, open)) ImGui::TextWrapped("%s", body);
        ImGui::End();
    };
    text("Privacy policy", &showPrivacy_, kPrivacyPolicy);
    text("Terms of service", &showTerms_, kTermsOfService);
    if (showReference_) {
        if (beginHelp("Physics reference", &showReference_)) {
            table("physics", {
                {"Gravity", "a = G m d / (r\u00b2 + s\u00b2)^1.5 for every pair, with softening length s and G = 6.6743e-11."},
                {"Velocity Verlet", "Second order and symplectic: the energy error swings within bounds instead of growing. The default."},
                {"Symplectic Euler", "First order and symplectic: the error is also bounded, but much larger at the same step."},
                {"Leapfrog", "Second order and symplectic like Velocity Verlet, but it moves the bodies first and asks for gravity half way."},
                {"RK4", "Fourth order: very accurate over short times, but its small error adds up, so energy drifts."},
                {"Barnes-Hut", "Treats distant groups of bodies as one. A smaller opening angle is more accurate."},
                {"Circular speed", "sqrt(G M / r). Escape speed is sqrt(2) times as much."},
                {"Period", "2 pi sqrt(a\u00b3 / (G M)) for an orbit with semi-major axis a."},
                {"Hill sphere", "a (1 - e) (m / 3M)^(1/3): inside it a body can keep moons."},
                {"Roche limit", "2.44 R (density of the primary / of the satellite)^(1/3): closer in, tides pull a loose satellite apart. The simulation itself does not break bodies there."},
                {"Lagrange points", "Five places that go round together with two bodies on circular orbits. Things stay near L4 and L5 if the smaller has less than about 1/26 of the mass of both."},
                {"Potential", "-G M / r, summed over all bodies: the energy per kilogram needed to leave, drawn as lines of equal height."},
                {"Schwarzschild radius", "2 G M / c\u00b2: the size of a black hole of that mass."}});
            ImGui::SeparatorText("How far to trust it");
            DrawModelingBadge(ModelingKind::Physical); ImGui::SameLine();
            ImGui::TextWrapped("Measured values under Newtonian gravity.");
            DrawModelingBadge(ModelingKind::Approximate); ImGui::SameLine();
            ImGui::TextWrapped("Simplified, such as lensing, inspiral and galaxies. None of it is full general relativity.");
            DrawModelingBadge(ModelingKind::ProceduralVisual); ImGui::SameLine();
            ImGui::TextWrapped("Drawn to look right, such as supernovae and nebulae.");
        }
        ImGui::End();
    }
    if (showAbout_) {
        if (beginHelp("About", &showAbout_)) {
            drawLogo(6.0f * ImGui::GetFontSize());
            ImGui::Text("Gravity Playground %s", version());
            ImGui::TextWrapped("An N-body gravity laboratory in three dimensions. 3D models by NASA, ESA, INAF and NestaEric: see ATTRIBUTION.md, or right-click an object in the Library.");
            ImGui::TextWrapped("Runs entirely offline, without telemetry.");
            ImGui::TextWrapped("Built with Dear ImGui, ImPlot, GLFW, GLEW, GLM, tinygltf, Draco, stb and nlohmann/json.");
        }
        ImGui::End();
    }
}

void MainWorkstationUI::drawWelcome(UiContext& c) {
    if (c.settings.welcomeSeen || !c.recovery.empty()) return;
    const char* title = "Welcome to Gravity Playground";
    if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    drawLogo(3.0f * ImGui::GetFontSize());
    ImGui::SameLine();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetFontSize());  // beside the middle of the logo
    ImGui::TextUnformatted("What would you like to see first?");
    const float card = 7.0f * ImGui::GetFontSize();
    for (const char* name : {"Solar System", "Saturn System", "Merging black holes", "Spiral galaxy"}) {
        if (name != std::string_view("Solar System")) ImGui::SameLine();
        if (!library_.Card(name, card)) continue;
        c.actions.load = LoadRequest{SceneCatalog::Find(name)};
        c.settings.welcomeSeen = true;
    }
    ImGui::Spacing();
    ImGui::PushTextWrapPos(30.0f * ImGui::GetFontSize());
    ImGui::TextUnformatted("There is more in the Library. Ctrl+K finds any command, and Ctrl+Z takes back any change.");
    ImGui::Spacing();
    ImGui::TextUnformatted("It runs entirely on this computer: no account, no internet connection, no telemetry.");
    ImGui::PopTextWrapPos();
    if (ImGui::TextLink("Privacy policy")) showPrivacy_ = c.settings.welcomeSeen = true;
    ImGui::SameLine();
    if (ImGui::TextLink("Terms of service")) showTerms_ = c.settings.welcomeSeen = true;
    if (Button("Take a guided tour")) {
        c.settings.welcomeSeen = true;
        Run(Action::TakeTour, c);
    }
    ImGui::SameLine();
    if (Button("Surprise me")) {
        c.settings.welcomeSeen = true;
        Run(Action::Surprise, c);
    }
    ImGui::SameLine();
    if (Button("Explore on my own") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) c.settings.welcomeSeen = true;
    ImGui::SetItemDefaultFocus();
    if (c.settings.welcomeSeen) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void MainWorkstationUI::drawRecovery(UiContext& c) {
    if (c.recovery.empty()) return;
    const char* title = "Recover your work?";
    if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::PushTextWrapPos(28.0f * ImGui::GetFontSize());
    ImGui::Text("Gravity Playground did not close properly last time. There is a backup of the open scene from %s.", c.recovery.c_str());
    ImGui::PopTextWrapPos();
    if (Button("Recover it")) c.actions.recover = true;
    ImGui::SetItemDefaultFocus();
    ImGui::SameLine();
    if (Button("Delete the backup")) c.actions.discardRecovery = true;
    if (c.actions.recover || c.actions.discardRecovery) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void MainWorkstationUI::drawQuit(UiContext& c) {
    if (c.askToQuit) ImGui::OpenPopup("Quit?");
    c.askToQuit = false;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal("Quit?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (c.unsaved) ImGui::TextUnformatted("Changes since the last save will be lost.");
    if (c.queue.busy() || c.exporting.running) ImGui::TextUnformatted("A render or an export is still running. Quitting stops it.");
    else if (!c.unsaved) ImGui::TextUnformatted("Everything is saved.");
    if (c.unsaved && Button("Save and quit")) {
        c.actions.saveAndExit = true;
        ImGui::CloseCurrentPopup();
    }
    if (c.unsaved) ImGui::SameLine();
    if (Button(c.unsaved ? "Quit without saving" : "Quit")) c.actions.exitWithoutSaving = true;
    ImGui::SameLine();
    if (Button("Keep going") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    ImGui::SetItemDefaultFocus();
    ImGui::EndPopup();
}

void MainWorkstationUI::drawProblem(UiContext& c) {
    if (c.problem.empty()) return;
    const char* title = "Something went wrong";
    if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::PushTextWrapPos(28.0f * ImGui::GetFontSize());
    ImGui::TextUnformatted(c.problem.c_str());
    ImGui::PopTextWrapPos();
    if (Button("OK", {6.0f * ImGui::GetFontSize(), 0.0f}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        c.problem.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SetItemDefaultFocus();
    ImGui::EndPopup();
}

}
