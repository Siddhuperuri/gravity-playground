#pragma once

#include <atomic>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "astronomy/PhenomenaManager.hpp"
#include "astronomy/Simulation.hpp"
#include "core/AppSettings.hpp"
#include "core/CommandHistory.hpp"
#include "core/FileIO.hpp"
#include "core/Input.hpp"
#include "core/SystemStats.hpp"
#include "core/TimeStep.hpp"
#include "core/Window.hpp"
#include "physics/CollisionSystem.hpp"
#include "physics/Integrator.hpp"
#include "physics/PhysicsWorld.hpp"
#include "physics/SimulationBake.hpp"
#include "rendering/Camera3D.hpp"
#include "rendering/RenderQueue.hpp"
#include "rendering/SceneRenderer.hpp"
#include "rendering/TrailRenderer.hpp"
#include "serialization/SceneSerializer.hpp"
#include "ui/ImGuiLayer.hpp"
#include "ui/LaunchScreen.hpp"
#include "ui/MainWorkstationUI.hpp"
#include "ui/UiContext.hpp"
#include "ui/ViewportController.hpp"

namespace gravity {

class Application {
public:
    // dataDir holds the settings and backups; if it is empty nothing is remembered.
    explicit Application(const std::filesystem::path& file = {}, const std::filesystem::path& dataDir = UserDataDir(), bool showLaunch = false);
    ~Application();
    void run();

private:
    // Where the scene came from. All empty after New or Clear all.
    struct Origin {
        std::optional<LoadRequest> scene;          // Reset starts this again...
        std::shared_ptr<const SceneState> opened;  // ...or this
        std::filesystem::path file;                // what Save writes
    };
    // A whole scene, for undoing what replaces it.
    struct Snapshot {
        SceneState state;
        double overviewZoom;
        glm::ivec2 viewport;  // the size that the zoom belongs to
        Origin origin;
    };

    void turn();                // of the main loop
    void frame(double realDt);  // everything between ImGui's new frame and its rendering
    void carryOut(const UiActions& actions);
    void load(const LoadRequest& request);
    void clear();
    void turnToTop();
    SceneState capture() const;
    void restore(const SceneState& state);
    Snapshot snapshot() const;
    void showSnapshot(const Snapshot& snapshot);
    UiContext context();
    void applySettings();  // outside of a frame
    void commitEdits();    // turns what the user did to bodies into a command
    void undo(bool forward);
    void backUp(double realDt);
    void recover(bool restoreIt);
    bool working() const { return queue_.busy() || exportJob_ != nullptr; }  // on files that quitting would cut short
    bool unsaved() const { return history_.state() != savedState_; }
    void open();
    void applyTimeline(double realDt);  // shows the frame the timeline is at
    void showBakedFrame();
    void startRender(RenderKind kind, bool replace);
    void startExport(const ExportSettings& settings);
    void finishExport();
    std::string sceneTitle() const;
    double keyedSpeed(double frame) const;  // 1 without keys
    SceneCamera freeView();
    SceneState sceneFor(bool animation) const;
    void startBake();
    void finishBake();
    void clearBake();
    void leaveBake();   // back to the live scene as it was when the bake began
    void checkBake();   // whether it still belongs to the scene
    uint64_t bakeOptionsHash() const;
    BakeSettings bakeSettings() const { return {bakeStatus_.sampleInterval, bakedRadius_}; }
    std::filesystem::path bakeFolder() const;
    void lookThroughCamera(RenderOptions* options);
    void openFile(const std::filesystem::path& file);
    void openSample(const std::string& preset);
    void showOpened(std::optional<SceneState> state, const std::string& name, const std::filesystem::path& file);
    bool save(bool askForName);  // false if it failed or was cancelled
    void exportCsv();
    std::filesystem::path suggestedFile(const char* extension) const;
    void remember(std::string label);  // call before anything that throws bodies away
    void takePhoto();
    double speed(double frame) const { return keyedSpeed(frame) * controller_.tour.SpeedFactor(time_.timeScale); }
    void say(std::string text);        // in the menu bar, for a few seconds
    void prepareStep();
    double nextStep() const;
    void simulate(double realDt);
    void minimized(double realDt);
    bool handleInput(double realDt);
    void spawnDisk();
    double eventDuration() const { return 5.0 * time_.timeScale; }  // about five real seconds
    double eventRadius() const { return 0.45 * camera_.viewportHeight / camera_.zoom; }  // fills the view
    void toggleTrailReference();
    void FixedUpdate(double dt);
    RenderOptions renderOptions() const;
    void render();

    std::filesystem::path dataDir_;
    SessionGuard session_;
    AppSettings settings_;
    std::string writtenSettings_;
    Window window_;  // declared first: Input and every GL object need it
    Input input_;
    ImGuiLayer ui_;
    LaunchScreen launch_;  // prepares what is declared below it
    MainWorkstationUI workstation_;
    TimeStep time_;
    PhysicsWorld world_;
    PhysicsOptions physics_;
    ViewOptions view_;
    PhenomenaManager phenomena_;
    Origin origin_;
    std::filesystem::path titledFile_;  // the one named in the window title
    CommandHistory history_;
    BodyEditRecorder edits_;
    std::size_t savedState_ = 0;
    std::string status_, problem_, recovery_;
    std::future<std::string> backup_;  // of the scene, being written; gives the error, if any
    double sinceBackup_ = 0.0, sinceSettings_ = 0.0;  // s
    std::size_t backedUpRevision_ = 0;
    double backedUpTime_ = 0.0;
    FrameStats stats_;
    AnimationClip clip_, clipBefore_;
    Timeline timeline_;
    double shownFrame_ = -1.0;  // the one the tracks were last applied at
    std::optional<SimulationBake> bake_;
    bool bakeShown_ = false;    // the bodies come from the bake instead of from physics
    SceneState bakeStart_;      // what it was made from
    BakeStatus bakeStatus_;
    double bakedRadius_ = 1.0e12;
    uint64_t checkedOptions_ = 0;
    std::size_t checkedRevision_ = 0;
    struct BakeJob {
        SceneState start;
        std::atomic<float> progress{0.0f};
        std::atomic<bool> cancel{false};
        std::string error;
        std::future<std::filesystem::path> done;
    };
    std::unique_ptr<BakeJob> bakeJob_;
    struct ExportJob {
        ExportRequest request;
        ExportProgress progress;
        std::future<ExportResult> done;
        ~ExportJob() { progress.cancel = true; }  // done then waits for the thread
    };
    std::unique_ptr<ExportJob> exportJob_;
    ExportStatus exportStatus_;
    float adaptiveScale_ = 1.0f;
    Theme shownTheme_ = Theme::ObsidianDark;
    float shownUiScale_ = 1.0f;
    bool shownVsync_ = true, fullscreen_ = false;
    double statusLeft_ = 0.0;  // s
    double previousTurn_ = 0.0;
    bool askToQuit_ = false, quitNow_ = false;
    double timeRate_ = 0.0, ratedScale_ = 0.0;  // simulated seconds per real second reached, smoothed, and at which setting

    Camera3D camera_;
    ViewportController controller_;
    const ObjectPreset* preloaded_ = nullptr;
    VisualsMap visuals_;  // appearance lives outside Body, so physics stays free of it
    Framebuffer viewport_{false};
    TrailRenderer trails_;
    std::shared_ptr<ModelRenderer> models_ = launch_.models;
    std::unique_ptr<SceneRenderer> renderer_ = std::move(launch_.renderer);
    RenderQueue queue_{models_};
};

}
