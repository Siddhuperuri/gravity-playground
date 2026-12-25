#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include "animation/Animation.hpp"
#include "astronomy/PhenomenaManager.hpp"
#include "astronomy/SceneCatalog.hpp"
#include "astronomy/WhatIf.hpp"
#include "core/AppSettings.hpp"
#include "core/CommandHistory.hpp"
#include "core/SystemStats.hpp"
#include "core/TimeStep.hpp"
#include "export/ExportManager.hpp"
#include "physics/PhysicsOptions.hpp"
#include "rendering/Framebuffer.hpp"
#include "rendering/RenderQueue.hpp"
#include "rendering/ScienceOverlay.hpp"
#include "rendering/TrailRenderer.hpp"
#include "ui/ViewportController.hpp"

namespace gravity {

struct ViewOptions {
    bool grid = true, warpGrid = false, names = true, orbits = true, trails = true, stars = true, velocities = false, lensing = true, bloom = true;
    bool cinema = false;   // nothing but the picture, on the whole screen
    ScienceOptions science;
    bool siUnits = false;  // the Inspector edits in m and m/s instead of AU and km/s
};

// Where the animation is.
struct Timeline {
    double frame = 1.0;
    double dilation = 1.0;  // playback speed on top of everything else: below 1 is slow motion
    bool loop = true;
    bool throughCamera = false;  // the viewport shows what the scene's camera sees
};

struct BakeStatus {
    enum class State { None, Running, Current, OutOfDate } state = State::None;
    float progress = 0.0f;
    uint64_t bytes = 0;
    int sampleInterval = 1;  // for the next bake
};

struct ExportStatus {
    bool running = false, finished = false;
    ExportStage stage = ExportStage::Simulating;
    float part = 0.0f;
    ExportResult result;  // once finished
};

struct LoadRequest {
    const Scene* scene = nullptr;
    bool add = false;  // keep what is there
    uint32_t seed = 42;
    int particles = 3000;
    std::optional<CustomSystemParams> custom;  // instead of scene
    std::optional<double> day;                 // of the Solar System, since J2000; today without it
};

// What the panels ask for. The application carries it out after all panels are drawn.
struct UiActions {
    std::optional<LoadRequest> load;
    std::optional<WhatIf> tryOut;
    bool photo = false;
    bool minimize = false, maximize = false, closeWindow = false;
    bool newScene = false, clearAll = false, restart = false, undo = false, redo = false, exit = false;
    bool open = false, save = false, saveAs = false, exportCsv = false;
    const Scene* newFrom = nullptr;    // a new project that starts with this scene
    std::filesystem::path openFile;    // a recent project
    bool recover = false, discardRecovery = false;
    std::string openSample;    // the name of an embedded preset
    bool exitWithoutSaving = false;
    std::optional<RenderKind> render;
    bool replaceRender = false, chooseRenderFolder = false, locateFfmpeg = false, locateBlender = false, cancelExport = false;
    std::optional<ExportSettings> exportScene;
    std::string openPath;      // a file, folder or web page to show with Windows
    bool saveAndExit = false;  // stays if saving fails or is cancelled
    bool deleteSelected = false, addDisk = false, step = false, stepBack = false, stop = false, bake = false, cancelBake = false, clearBake = false, resetCamera = false, toggleTrailReference = false;
};

struct UiContext {
    PhysicsWorld& world;
    VisualsMap& visuals;
    TimeStep& time;
    Camera3D& camera;
    ViewportController& controller;
    TrailRenderer& trails;
    ViewOptions& view;
    PhysicsOptions& physics;
    Framebuffer& viewport;     // shown in the centre; the UI sets its size
    bool& askToQuit;
    std::string& problem;      // shown until the user dismisses it; empty if there is none
    double timeRate;           // simulated seconds per real second actually reached
    const std::string& status;     // news for the menu bar
    AppSettings& settings;
    const CommandHistory& history;
    BodyEditRecorder& edits;       // Touch a body before changing it, unless it is the selected one
    const FrameStats& stats;
    const std::string& recovery;   // when the backup of a crashed session was made; empty if there is none
    AnimationClip& clip;
    Timeline& timeline;
    BakeStatus& bake;
    RenderQueue& queue;
    ExportStatus& exporting;
    bool unsaved = true;       // quitting would lose changes
    UiActions actions = {};
    std::string sceneName = {};  // empty if it has none
    bool maximized = false;
};

}
