#pragma once

#include <imgui.h>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <array>
#include <unordered_map>
#include <string>
#include <vector>

#include "astronomy/Calendar.hpp"
#include "rendering/Thumbnails.hpp"
#include "ui/DiagnosticsPanel.hpp"
#include "ui/InspectorPanel.hpp"
#include "ui/LibraryPanel.hpp"
#include "ui/CameraEditorPanel.hpp"
#include "ui/CommandBar.hpp"
#include "ui/CommandPalette.hpp"
#include "ui/DopeSheetPanel.hpp"
#include "ui/ExportModal.hpp"
#include "ui/GraphEditorPanel.hpp"
#include "ui/OutlinerPanel.hpp"
#include "ui/PerformancePanel.hpp"
#include "ui/RenderStudioPanel.hpp"
#include "ui/SettingsWindow.hpp"
#include "ui/UiContext.hpp"

namespace gravity {

enum class Panel { Library, Outliner, Viewport, Inspector, Time, Diagnostics, Solver, Performance,
                   DopeSheet, GraphEditor, Cameras, RenderStudio, Count };
inline constexpr const char* kPanelNames[] = {"Library", "Outliner", "Viewport", "Inspector", "Time", "Diagnostics",
                                              "Physics and solver", "Performance", "Dope sheet", "Graph editor", "Cameras", "Render studio"};

// The whole window: menu bar, docked panels and the viewport between them.
class MainWorkstationUI {
public:
    // Call first in the frame. Fills in c.actions and gives c.viewport and c.camera the size of the centre panel.
    void Draw(UiContext& c);
    // Call once c.viewport has its picture and the bodies have moved: draws labels on top.
    void DrawViewportOverlay(const UiContext& c);

    void Run(Action action, UiContext& c);  // what a menu entry or its key does
    bool isAvailable(Action action, const UiContext& c) const;
    bool CloseWindow();  // for Escape: closes one open help or settings window; false if there is none
    void ApplyLayout(LayoutPreset preset);  // from the next Draw on

    bool isViewportHovered() const { return hovered_; }  // over the picture itself, with nothing in front
    bool isViewportFocused() const { return focused_; }
    glm::dvec2 viewportOrigin() const { return origin_; }
    bool popupWasOpen() const { return popupWasOpen_; }  // so Escape belonged to it

    const Caption& caption() const { return bar_.caption(); }  // where the window can be dragged

    DiagnosticsPanel& diagnostics() { return diagnostics_; }
    InspectorPanel& inspector() { return inspector_; }
    PerformancePanel& performance() { return performance_; }

private:
    void drawMenuBar(UiContext& c);
    void buildLayout(unsigned dockspace);
    bool isNarrow() const;  // too narrow for a sidebar on each side
    void drawViewport(UiContext& c);
    void drawDialogs(UiContext& c);
    void drawCinema(ImDrawList& list, const UiContext& c, ImVec2 at, ImVec2 end);
    void drawShelf(UiContext& c, float width);
    void drawTransport(UiContext& c, ImVec2 at, ImVec2 size);
    void drawContextMenu(UiContext& c);
    void drawBursts(ImDrawList& list, const UiContext& c, ImVec2 at);
    void finishPanels();  // rims and underlines
    void drawAddMenu(UiContext& c);
    void drawTime(UiContext& c);
    void item(Action action, UiContext& c, bool* on = nullptr);
    void drawHelp(UiContext& c);
    void drawWelcome(UiContext& c);
    void drawWhatIf(UiContext& c);
    void drawSkyDate(UiContext& c);
    void drawLogo(float size);
    void drawRecovery(UiContext& c);
    std::vector<CommandPalette::Entry> commands(const UiContext& c);
    bool& shown(Panel panel) { return shown_[static_cast<std::size_t>(panel)]; }
    void drawQuit(UiContext& c);
    void drawProblem(UiContext& c);

    // A short light where a body appeared, vanished or was picked.
    struct Burst { enum Kind { Born, Gone, Picked } kind; glm::dvec3 at; uint64_t body; double since; };

    CommandBar bar_;
    std::vector<Burst> bursts_;
    std::unordered_map<uint64_t, glm::dvec3> known_;  // the bodies of the last frame, except particles
    uint64_t picked_ = 0;
    float shelf_ = -1.0f, transport_ = 0.0f;  // how much of the tools is out; how visible the transport is
    double mouseMoved_ = 0.0;
    float hintLift_ = 0.0f;
    LibraryPanel library_;
    InspectorPanel inspector_;
    DiagnosticsPanel diagnostics_;
    OutlinerPanel outliner_;
    PerformancePanel performance_;
    AnimationUi animation_;
    DopeSheetPanel dopeSheet_;
    GraphEditorPanel graphEditor_;
    CameraEditorPanel cameras_;
    RenderStudioPanel studio_;
    ExportModal export_;
    SettingsWindow settings_;
    CommandPalette palette_;
    std::array<bool, static_cast<std::size_t>(Panel::Count)> shown_{};
    std::vector<Panel> front_;  // to bring to the front of their tabs
    int frontWait_ = 0;
    LayoutPreset layout_ = LayoutPreset::General;
    glm::dvec2 origin_{0.0, 0.0};
    glm::dvec3 addAt_{0.0, 0.0, 0.0};  // where Add object puts it
    ImGuiTextFilter addFilter_;
    Thumbnails pictures_;
    CalendarDate sky_;
    bool openSkyDate_ = false, inCinema_ = false;
    double cinemaSince_ = 0.0;
    const char* viewportName() const { return inCinema_ ? "Cinema" : "Viewport"; }
    bool openAddMenu_ = false;
    uint64_t menuFor_ = 0;  // the body under the context menu
    float builtFor_ = 0.0f;  // the text size of the present layout
    bool narrow_ = false;
    uint64_t lastSelected_ = 0;
    glm::vec2 windowSize_{0.0f, 0.0f};
    bool hovered_ = false, focused_ = false, popupOpen_ = false, popupWasOpen_ = false, resetLayout_ = true;
    bool showControls_ = false, showReference_ = false, showAbout_ = false, showPrivacy_ = false, showTerms_ = false;
};

}
