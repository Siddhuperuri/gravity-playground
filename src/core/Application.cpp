#include "core/Application.hpp"

#include <GL/glew.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iterator>
#include <system_error>
#include <utility>

#include "astronomy/Calendar.hpp"
#include "astronomy/RelativisticEffects.hpp"
#include "core/AssetPaths.hpp"
#include "core/FileDialog.hpp"
#include "physics/Constants.hpp"
#include "ui/Theme.hpp"
#include "export/ImageWriter.hpp"
#include "rendering/GlCheck.hpp"

namespace gravity {
namespace {

double milliseconds(std::chrono::steady_clock::time_point since) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
}

}

Application::Application(const std::filesystem::path& file, const std::filesystem::path& dataDir, bool showLaunch)
    : dataDir_(dataDir), session_(dataDir), settings_(LoadSettings(dataDir / "config.json")), writtenSettings_(SettingsText(settings_)),
      window_(1600, 900, "GRAVITY PLAYGROUND"), input_(window_.handle()), ui_(window_.handle()),
      launch_(window_, ui_, settings_, showLaunch) {
    if (launch_.declined()) return;
    load({SceneCatalog::Find("Solar System")});
    if (!file.empty()) openFile(file);
    history_.Clear();
    savedState_ = history_.state();
    backedUpRevision_ = history_.revision();
    std::error_code error;
    const auto written = std::filesystem::last_write_time(session_.autosaveFile(), error);
    if (session_.previousCrashed() && !error) {
        // C++17 cannot convert file times to calendar times, but it can say how long ago.
        const auto age = std::chrono::duration_cast<std::chrono::minutes>(std::filesystem::file_time_type::clock::now() - written).count();
        recovery_ = age < 2 ? "a moment ago" : age < 120 ? std::to_string(age) + " minutes ago"
                    : age < 2880 ? std::to_string(age / 60) + " hours ago" : std::to_string(age / 1440) + " days ago";
    }
    applySettings();
}

Application::~Application() {
    std::string ignored;  // there is nobody left to tell
    if (!dataDir_.empty()) SaveSettings(dataDir_ / "config.json", settings_, ignored);
    if (bakeJob_) {
        bakeJob_->cancel = true;
        bakeJob_->done.wait();
    }
    if (backup_.valid()) backup_.wait();  // the session guard deletes the file next
}

void Application::applySettings() {
    if (settings_.theme != shownTheme_ || settings_.uiScale != shownUiScale_) {
        shownTheme_ = settings_.theme;
        shownUiScale_ = settings_.uiScale;
        ui_.SetLook(shownTheme_, shownUiScale_);
    }
    ui_.SetMotion(settings_.animations);
    if (settings_.vsync != shownVsync_) window_.setVSync(shownVsync_ = settings_.vsync);
}

UiContext Application::context() {
    UiContext c{world_, visuals_, time_, camera_, controller_, trails_, view_, physics_, viewport_, askToQuit_, problem_, timeRate_, status_,
                settings_, history_, edits_, stats_, recovery_, clip_, timeline_, bakeStatus_, queue_, exportStatus_, unsaved()};
    c.sceneName = sceneTitle();
    c.maximized = window_.maximized();
    return c;
}

Application::Snapshot Application::snapshot() const {
    return {capture(), controller_.overviewZoom, {camera_.viewportWidth, camera_.viewportHeight}, origin_};
}

void Application::showSnapshot(const Snapshot& s) {
    const bool paused = time_.paused;
    restore(s.state);
    time_.paused = paused;
    controller_.overviewZoom = s.overviewZoom;
    camera_.viewportWidth = s.viewport.x;  // if the view was resized since, the UI adjusts the zoom
    camera_.viewportHeight = s.viewport.y;
    origin_ = s.origin;
}

// Call before anything that replaces the scene. Undoing swaps the two scenes, so redoing returns to where you were.
void Application::remember(std::string label) {
    const auto other = std::make_shared<Snapshot>(snapshot());
    const auto swap = [this, other] {
        Snapshot now = snapshot();
        showSnapshot(*other);
        *other = std::move(now);
    };
    const std::size_t bytes = world_.bodies.size() * (sizeof(Body) + sizeof(CelestialVisuals) + 32);
    history_.Push(std::make_unique<FunctionCommand>(std::move(label), swap, swap, bytes));
    history_.Seal();
}

void Application::undo(bool forward) {
    controller_.CancelDrag();
    const std::string label = forward ? history_.redoLabel() : history_.undoLabel();
    if (forward ? !history_.canRedo() : !history_.canUndo()) return;
    const bool baked = bakeShown_;
    const double frame = timeline_.frame;
    if (baked) leaveBake();  // commands are about the live scene
    forward ? history_.Redo() : history_.Undo();
    clipBefore_ = clip_;  // this is not a new edit
    shownFrame_ = -1.0;
    checkBake();
    if (baked && bakeShown_) timeline_.frame = frame;
    if (!world_.FindBody(controller_.selectedId)) controller_.selectedId = 0;
    edits_.Cancel(world_);
    say((forward ? "Redone: " : "Undone: ") + label);
}

namespace {

class ClipCommand : public Command {
public:
    ClipCommand(AnimationClip& clip, AnimationClip before) : Command("edit animation"), clip_(clip), before_(std::move(before)), after_(clip) {}
    void Undo() override { clip_ = before_; }
    void Redo() override { clip_ = after_; }
    bool Absorb(const Command& next) override {
        const auto* other = dynamic_cast<const ClipCommand*>(&next);
        if (other) after_ = other->after_;
        return other != nullptr;
    }
    std::size_t Bytes() const override {
        std::size_t keys = 0;
        for (const AnimationClip* c : {&before_, &after_}) for (const AnimationTrack& t : c->tracks) keys += t.keys.size();
        return keys * sizeof(Keyframe);
    }

private:
    AnimationClip& clip_;
    AnimationClip before_, after_;
};

}

void Application::commitEdits() {
    if (controller_.IsTransforming()) return;
    std::vector<BodyChange> changes = edits_.End(world_, visuals_);
    const bool busy = ImGui::IsAnyItemActive() || input_.IsMouseDown(0);
    if (clip_ != clipBefore_) history_.Push(std::make_unique<ClipCommand>(clip_, std::move(clipBefore_)));
    if (bakeShown_ && std::any_of(changes.begin(), changes.end(), IsPhysical)) {
        const bool atStart = timeline_.frame <= clip_.startFrame;
        leaveBake();
        if (!atStart) controller_.CancelDrag();
        for (BodyChange& change : changes) {
            if (!atStart && change.before && change.after) {  // a later place means nothing at the first frame
                change.after->body.position = change.before->body.position;
                change.after->body.velocity = change.before->body.velocity;
            }
            ApplyBodyChange(world_, visuals_, change, true);
        }
        say(atStart ? "The bake is out of date." : "Back at the first frame, where physical changes apply. The bake is out of date.");
    }
    if (changes.empty()) {
        if (!busy) history_.Seal();
        return;
    }
    const BodyChange& first = changes[0];
    const BodyRecord& record = first.after ? *first.after : *first.before;
    const std::string what = changes.size() > 1 ? std::to_string(changes.size()) + " bodies" : record.visuals ? record.visuals->name : "debris";
    static constexpr const char* kVerbs[] = {"move ", "rotate ", "resize "};
    const auto done = controller_.finishedTransform();
    const char* verb = !first.before ? "add " : !first.after ? "delete " : done ? kVerbs[static_cast<int>(*done)] : "edit ";
    if (!first.after) say("Deleted " + what + ". " + settings_.keys.Text(Action::Undo) + " brings it back.");
    history_.Push(std::make_unique<BodyEditCommand>(verb + what, world_, visuals_, std::move(changes)));
    if (!busy) history_.Seal();
}

// Saves a copy of the open scene from time to time, on another thread, for the next start after a crash.
void Application::backUp(double realDt) {
    sinceBackup_ += realDt;
    if (backup_.valid() && backup_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const std::string error = backup_.get();
        if (!error.empty()) say("The backup failed. " + error);
    }
    const bool changed = history_.revision() != backedUpRevision_ || time_.elapsedSimTime != backedUpTime_;
    if (!settings_.autosave || !session_.owns() || !recovery_.empty() || backup_.valid() || !changed || sinceBackup_ < settings_.autosaveSeconds) return;
    sinceBackup_ = 0.0;
    backedUpRevision_ = history_.revision();
    backedUpTime_ = time_.elapsedSimTime;
    backup_ = std::async(std::launch::async, [state = capture(), file = session_.autosaveFile()] {
        std::string error;
        SceneSerializer::SaveToFile(file, state, error);
        return error;
    });
}

void Application::recover(bool restoreIt) {
    recovery_.clear();
    if (!restoreIt) return;
    std::optional<SceneState> state = SceneSerializer::LoadFromFile(session_.autosaveFile(), problem_);
    if (!state) {  // the next backup would replace it, and with it the last chance to repair it
        const std::filesystem::path kept = dataDir_ / "unreadable-backup.gplay.json";
        std::error_code failed;
        std::filesystem::rename(session_.autosaveFile(), kept, failed);
        if (!failed) problem_ += "\n\nThe file was kept as " + kept.u8string() + ".";
    }
    const bool opened = state.has_value();
    showOpened(std::move(state), "the backup", {});
    if (!opened) return;
    savedState_ = static_cast<std::size_t>(-1);  // it is not saved anywhere yet
}

void Application::load(const LoadRequest& request) {
    const Scene scene = request.custom ? SceneCatalog::CustomSystem(*request.custom) : *request.scene;
    const uint64_t firstNew = request.add ? world_.nextId : 0;
    const bool add = request.add && !world_.bodies.empty();
    if (!add) clear();
    const double softening = world_.softeningLength;
    const bool hasDate = !scene.isStructure && scene.type == static_cast<int>(SystemPresetType::SolarSystem);
    if (scene.isStructure) {
        StructureGenParams params;
        params.seed = request.seed;
        params.bodyCount = request.particles;
        GenerateStructure(static_cast<StructurePresetType>(scene.type), params, world_, visuals_);
    } else {
        SystemGenParams params;
        params.seed = request.seed;
        if (request.custom) params.custom = *request.custom;
        if (hasDate) params.daysSinceJ2000 = request.day.value_or(DaysNow());
        GenerateSystem(static_cast<SystemPresetType>(scene.type), params, world_, visuals_);
    }
    for (auto& entry : visuals_) {
        if (entry.first >= firstNew) entry.second.group = scene.name;
        models_->Preload(entry.second);
    }
    workstation_.diagnostics().ResetBaseline();
    if (add) {
        world_.softeningLength = std::min(world_.softeningLength, softening);  // keep what was there accurate
        return;
    }
    time_.timeScale = scene.timeScale;
    camera_.zoom = controller_.overviewZoom = 0.5 * std::max(std::min(camera_.viewportWidth, camera_.viewportHeight), 1) / scene.viewRadius;
    view_.stars = !scene.isStructure;  // they would be mistaken for the scene's own stars and galaxies
    origin_.scene = request;
    if (!hasDate) return;
    if (!request.day) origin_.scene->day = DaysNow();  // Reset goes back to the same day
    time_.startDay = origin_.scene->day;
}

// Keeps the solver settings the user chose, but not softening, which belongs to the scene.
void Application::clear() {
    controller_.CancelDrag();
    controller_.tour.Stop();
    controller_.selectedId = controller_.followedId = 0;
    bake_.reset();  // the file stays, in case this scene comes back
    bakeShown_ = false;
    clip_ = clipBefore_ = {};
    timeline_.frame = clip_.startFrame;
    timeline_.throughCamera = false;
    shownFrame_ = -1.0;
    turnToTop();
    PhysicsWorld empty;
    empty.solver = world_.solver;
    empty.barnesHutTheta = world_.barnesHutTheta;
    empty.gravityScale = world_.gravityScale;
    world_ = std::move(empty);
    visuals_.clear();
    trails_.SetReferenceBody(0);
    trails_.Clear();
    phenomena_.Clear();
    workstation_.diagnostics().ResetBaseline();
    time_.elapsedSimTime = time_.accumulator = 0.0;
    time_.startDay.reset();
    camera_.position = glm::dvec3(0.0);
    origin_ = {};
}

void Application::turnToTop() {
    const Camera3D standard;
    camera_.rotation = standard.rotation;
    camera_.elevation = standard.elevation;
    camera_.roll = standard.roll;
    camera_.perspective = standard.perspective;
    camera_.focalLengthMm = standard.focalLengthMm;
}

SceneState Application::capture() const {
    SceneState s{world_, visuals_, phenomena_.active(), time_, physics_, camera_.position, camera_.zoom,
                 {camera_.rotation * 180.0 / PI, camera_.elevation * 180.0 / PI, camera_.perspective}, view_.stars, clip_};
    if (!bakeShown_) return s;
    // The scene is what the recording began with; the frame on show is only a view of it.
    s.world.bodies = bakeStart_.world.bodies;
    s.time.elapsedSimTime = bakeStart_.time.elapsedSimTime;
    s.phenomena = bakeStart_.phenomena;
    for (auto it = s.visuals.begin(); it != s.visuals.end();) it = bakeStart_.visuals.count(it->first) ? std::next(it) : s.visuals.erase(it);
    for (auto& v : s.visuals) v.second.spinAngleRad = bakeStart_.visuals.at(v.first).spinAngleRad;
    return s;
}

void Application::restore(const SceneState& state) {
    clear();
    world_ = state.world;
    world_.accelerationsStale = true;
    visuals_ = state.visuals;
    for (const PhenomenonInstance& event : state.phenomena) phenomena_.Restore(event);
    time_ = state.time;
    physics_ = state.physics;
    camera_.position = state.cameraPosition;
    camera_.zoom = controller_.overviewZoom = state.cameraZoom;
    camera_.rotation = state.cameraAngles.rotationDeg * PI / 180.0;
    camera_.elevation = state.cameraAngles.elevationDeg * PI / 180.0;
    camera_.perspective = state.cameraAngles.perspective;
    view_.stars = state.backgroundStars;
    clip_ = clipBefore_ = state.animation;
    timeline_.frame = clip_.startFrame;
    for (const auto& entry : visuals_) models_->Preload(entry.second);
}

void Application::open() {
    if (const auto path = ShowOpenSceneDialog(window_.handle(), problem_)) openFile(*path);
}

void Application::openFile(const std::filesystem::path& file) {
    showOpened(SceneSerializer::LoadFromFile(file, problem_), file.filename().u8string(), file);
    if (problem_.empty()) settings_.AddRecent(std::filesystem::absolute(file));
}

void Application::openSample(const std::string& preset) {
    const std::string text(FindEmbeddedAsset(preset).value_or(""));
    showOpened(SceneSerializer::DeserializeFromJsonString(text, problem_), SampleTitle(preset), {});  // no file: Save asks where
}

void Application::showOpened(std::optional<SceneState> state, const std::string& name, const std::filesystem::path& file) {
    if (!state) {
        problem_ = "Could not open " + name + ".\n\n" + problem_ + "\n\nYour present scene is unchanged.";
        return;
    }
    remember("open " + name);
    restore(*state);
    origin_.opened = std::make_shared<const SceneState>(std::move(*state));
    origin_.file = file;
    savedState_ = history_.state();
    say("Opened " + name + ".");
}

std::filesystem::path Application::suggestedFile(const char* extension) const {
    std::filesystem::path file = origin_.file;
    if (file.empty()) return std::filesystem::path(origin_.scene ? origin_.scene->scene->name : "My universe") += extension;
    while (file.has_extension()) file.replace_extension();  // .gplay.json is two
    return file += extension;
}

bool Application::save(bool askForName) {
    std::filesystem::path file = origin_.file;
    if (askForName || file.empty()) {
        const auto chosen = ShowSaveDialog(window_.handle(), "Gravity Playground Scene", ".gplay.json", suggestedFile(".gplay.json"), problem_);
        if (!chosen) return false;
        file = *chosen;
    }
    const SceneState state = capture();
    if (!SceneSerializer::SaveToFile(file, state, problem_)) return false;
    origin_.file = file;
    savedState_ = history_.state();
    settings_.AddRecent(std::filesystem::absolute(file));
    // A scene built from nothing has no beginning to go back to until now.
    if (!origin_.scene && !origin_.opened) origin_.opened = std::make_shared<const SceneState>(state);
    say("Saved " + file.filename().u8string());
    return true;
}

void Application::exportCsv() {
    const auto file = ShowSaveDialog(window_.handle(), "CSV Table", ".csv", suggestedFile(".csv"), problem_);
    if (file && SceneSerializer::ExportToCSV(*file, world_, visuals_, problem_)) say("Exported " + file->filename().u8string());
}

// The picture as it is on screen, without names and lines.
void Application::takePhoto() {
    std::filesystem::path folder = settings_.render.folder;
    if (folder.empty()) folder = PicturesFolder().empty() ? OutputFolder(settings_.render) : PicturesFolder() / "Gravity Playground";
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    const std::time_t now = std::time(nullptr);
    char when[32] = "";
    std::strftime(when, sizeof(when), " %Y-%m-%d %H.%M.%S", std::localtime(&now));
    const std::string title = suggestedFile("").filename().u8string() + when;
    std::filesystem::path file = folder / std::filesystem::u8path(title + ".png");
    for (int i = 2; std::filesystem::exists(file, error); ++i) file = folder / std::filesystem::u8path(title + " " + std::to_string(i) + ".png");

    Picture p;
    p.width = viewport_.width();
    p.height = viewport_.height();
    const std::size_t row = static_cast<std::size_t>(p.width) * 3;
    p.bytes.resize(row * static_cast<std::size_t>(p.height));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, viewport_.id());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, p.width, p.height, GL_RGB, GL_UNSIGNED_BYTE, p.bytes.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    for (std::size_t y = 0; y < static_cast<std::size_t>(p.height) / 2; ++y) {  // OpenGL begins at the bottom
        std::swap_ranges(p.bytes.begin() + y * row, p.bytes.begin() + (y + 1) * row, p.bytes.end() - (y + 1) * row);
    }
    if (WritePicture(file, p, FrameFormat::Png, 90, problem_)) say("Photo saved: " + file.u8string());
}

void Application::say(std::string text) {
    status_ = std::move(text);
    statusLeft_ = 6.0;
}

void Application::carryOut(const UiActions& a) {
    if (a.minimize) window_.minimize();
    if (a.maximize) window_.toggleMaximized();
    if (a.closeWindow) window_.requestClose();
    const bool replaces = a.load || a.newFrom || a.restart || a.clearAll || a.newScene;
    if (a.load || a.newFrom) {
        const LoadRequest request = a.load ? *a.load : LoadRequest{a.newFrom};
        const std::string name = request.custom ? "a custom system" : request.scene->name;
        remember((request.add ? "add " : "load ") + name);
        load(request);
        if (!request.add) savedState_ = history_.state();
        say(request.add ? "Added " + name + " at the origin." : "Loaded " + name + ".");
    }
    if (a.restart) {
        remember("reset");
        const Origin origin = origin_;  // a copy, because clearing forgets it
        if (origin.opened) restore(*origin.opened);
        else if (origin.scene) load(*origin.scene);
        else clear();
        origin_ = origin;
        say("Back at the beginning.");
    }
    if (a.clearAll || a.newScene) {
        remember(a.newScene ? "new project" : "clear all");
        const Camera3D camera = camera_;
        clear();
        if (a.newScene) {
            time_.timeScale = 5.0 * 86400.0;
            camera_.zoom = controller_.overviewZoom = 1.0e-9;
            view_.stars = true;
            savedState_ = history_.state();
        } else {
            camera_ = camera;
        }
        say(a.newScene ? "Started an empty project." : "Cleared.");
    }
    const std::string experiment = a.tryOut ? WhatIfText(*a.tryOut, world_, visuals_) : "";
    if (!experiment.empty()) {
        // Undoing brings back the whole scene, because bodies may have been swallowed by then.
        controller_.CancelDrag();
        if (bakeShown_) leaveBake();
        remember("what if " + experiment);
        RunWhatIf(*a.tryOut, world_, visuals_, 0.5 * std::min(camera_.viewportWidth, camera_.viewportHeight) / camera_.zoom);
        if (*a.tryOut == WhatIf::Backwards) time_.startDay.reset();  // the calendar only runs forwards
        time_.paused = false;
        say("What if " + experiment + "? " + settings_.keys.Text(Action::Undo) + " puts it back.");
    }
    if (replaces || !experiment.empty()) edits_.Cancel(world_);
    if (a.deleteSelected) {
        for (const uint64_t id : controller_.Selection()) edits_.Touch(world_, visuals_, id);
        controller_.DeleteSelected(world_, visuals_);
    }
    if (a.addDisk) spawnDisk();
    if (a.undo || a.redo) undo(a.redo);
    if (a.recover || a.discardRecovery) recover(a.recover);
    if (a.open) open();
    if (!a.openFile.empty()) openFile(a.openFile);
    if (!a.openSample.empty()) openSample(a.openSample);
    if (a.open || a.recover || !a.openFile.empty() || !a.openSample.empty()) edits_.Cancel(world_);
    if (a.save || a.saveAs) save(a.saveAs);
    if (a.saveAndExit && save(false)) {
        quitNow_ = true;
        window_.requestClose();
    }
    if (a.exportCsv) exportCsv();
    if (a.photo) takePhoto();
    if (a.toggleTrailReference) toggleTrailReference();
    if (a.resetCamera) {
        controller_.followedId = 0;
        camera_.position = glm::dvec3(0.0);
        turnToTop();
        camera_.zoom = controller_.overviewZoom;
    }
    if (a.stop) {
        time_.paused = true;
        timeline_.frame = clip_.startFrame;
    }
    if (a.stepBack) {
        time_.paused = true;
        if (bakeShown_ || !clip_.tracks.empty()) timeline_.frame = std::max(std::ceil(timeline_.frame) - 1.0, static_cast<double>(clip_.startFrame));
        else say("Bake the simulation first: gravity cannot be run backwards exactly.");
    }
    if (a.bake) startBake();
    if (a.cancelBake && bakeJob_) bakeJob_->cancel = true;
    if (a.clearBake) clearBake();
    if (a.render) startRender(*a.render, a.replaceRender);
    if (a.chooseRenderFolder) {
        const auto folder = ShowFolderDialog(window_.handle(), OutputFolder(settings_.render), problem_);
        if (folder) settings_.render.folder = *folder;
    }
    if (a.locateFfmpeg) {
        const auto file = ShowOpenProgramDialog(window_.handle(), problem_);
        if (file) settings_.ffmpeg = *file;
    }
    if (a.locateBlender) {
        const auto file = ShowOpenProgramDialog(window_.handle(), problem_);
        if (file) settings_.blender = *file;
    }
    if (a.exportScene) startExport(*a.exportScene);
    if (a.cancelExport && exportJob_) exportJob_->progress.cancel = true;
    if (!a.openPath.empty()) OpenWithWindows(a.openPath, problem_);
    if (a.exit) {
        if (unsaved() || working()) askToQuit_ = true;
        else window_.requestClose();
    }
    if (a.exitWithoutSaving) {
        quitNow_ = true;
        window_.requestClose();
    }
}

// Picks the solver, the step length and how many steps a frame can afford.
void Application::prepareStep() {
    const double n = static_cast<double>(world_.bodies.size());
    Simulation::ChooseSolver(world_, physics_);
    const double pulling = Simulation::CountPulling(world_);
    if (world_.solver == SolverType::BarnesHut) {
        time_.maxSubstepsPerFrame = static_cast<int>(std::clamp(15000.0 / std::max(n, 1.0), 1.0, 8.0));
    } else {
        // This holds the work per frame steady. If it is not enough for a very tight orbit, TimeStep drops the
        // backlog: time slows down and the orbit stays right.
        time_.maxSubstepsPerFrame = static_cast<int>(std::clamp(8.0e5 / std::max(n * (pulling + 10.0), 1.0), 1.0, 1000.0));
    }
    time_.fixedDt = Simulation::NextStep(world_, physics_, speed(timeline_.frame) * time_.timeScale);
}

void Application::run() {
    if (launch_.declined()) return;
    previousTurn_ = glfwGetTime();
    window_.whileDragged = [this] { turn(); };
    while (true) {
        if (window_.shouldClose()) {
            if (quitNow_ || (!unsaved() && !working())) break;
            window_.cancelClose();  // the title bar's X, with changes or a render that would be lost
            glfwRestoreWindow(window_.handle());
            askToQuit_ = true;
        }
        input_.BeginFrame();
        window_.pollEvents();
        turn();
    }
    window_.whileDragged = nullptr;
    if (!recovery_.empty()) session_.KeepForNextStart();
}

void Application::turn() {
    const double now = glfwGetTime(), realDt = std::min(now - previousTurn_, 0.25);  // file dialogs stop the loop
    previousTurn_ = now;
    if (glfwGetWindowAttrib(window_.handle(), GLFW_ICONIFIED)) {  // a size of zero would ruin the panel layout
        minimized(realDt);
        if (!queue_.busy()) glfwWaitEventsTimeout(0.015);
        return;
    }
    applySettings();
    ui_.BeginFrame();
    if (window_.captionPressed()) CloseMenus();
    frame(realDt);
    launch_.DrawCurtain();
    const bool sky = HasSky(settings_.theme) && !view_.cinema && settings_.quality != Quality::Low;
    ui_.EndFrame([&] { if (sky) launch_.DrawSky(0.55f); });
    window_.swapBuffers();
}

// What has to go on while there is nothing to see.
void Application::minimized(double realDt) {
    simulate(realDt);
    queue_.Update(30.0);
    backUp(realDt);
}

void Application::frame(double realDt) {
    if (origin_.file != titledFile_) {
        titledFile_ = origin_.file;
        const std::string name = titledFile_.filename().u8string();
        glfwSetWindowTitle(window_.handle(), name.empty() ? "GRAVITY PLAYGROUND" : (name + " - GRAVITY PLAYGROUND").c_str());
    }
    if (view_.cinema != fullscreen_) window_.setFullscreen(fullscreen_ = view_.cinema);
    statusLeft_ -= realDt;
    if (statusLeft_ <= 0.0) status_.clear();
    queue_.Update(30.0);  // the window stays usable meanwhile; before the panels, which show its preview
    clipBefore_ = clip_;
    if (!controller_.IsTransforming()) edits_.Begin(world_);  // a transform is one edit, from start to finish
    edits_.Touch(world_, visuals_, controller_.selectedId);
    UiContext context = this->context();
    workstation_.Draw(context);
    window_.setCaption(workstation_.caption());
    carryOut(context.actions);
    const bool step = handleInput(realDt) || context.actions.step;
    commitEdits();
    backUp(realDt);
    sinceSettings_ += realDt;
    if (sinceSettings_ > 1.0 && !dataDir_.empty()) {
        sinceSettings_ = 0.0;
        const std::string text = SettingsText(settings_);
        std::string error;
        if (text != writtenSettings_ && !SaveSettings(dataDir_ / "config.json", settings_, error)) say("Settings were not saved. " + error);
        writtenSettings_ = text;
    }

    const auto physicsStart = std::chrono::steady_clock::now();
    const double before = time_.elapsedSimTime;
    finishBake();
    finishExport();
    checkBake();
    if (step && bakeShown_) {
        time_.paused = true;
        timeline_.frame = std::min(std::floor(timeline_.frame) + 1.0, static_cast<double>(clip_.endFrame));
    } else if (step) {
        time_.paused = true;
        prepareStep();
        const double dt = time_.fixedDt;
        FixedUpdate(dt);
        time_.elapsedSimTime += dt;
        phenomena_.Update(time_.elapsedSimTime - before);
    }
    simulate(realDt);
    applyTimeline(realDt);
    const double physicsMs = milliseconds(physicsStart);

    const Body* followed = world_.FindBody(controller_.followedId);
    if (followed && !timeline_.throughCamera) camera_.FollowBody(followed->position);
    if (controller_.tour.Update(world_, visuals_, camera_, realDt)) {
        controller_.followedId = controller_.tour.homeId();
        view_.cinema = false;
    }
    const auto renderStart = std::chrono::steady_clock::now();
    const int drawn = DrawCallCount();
    render();
    stats_.drawCalls = DrawCallCount() - drawn;
    stats_.physicsMs = physicsMs;
    stats_.renderMs = milliseconds(renderStart);
    stats_.gpuMs = renderer_->gpuMs();
    workstation_.performance().Record(1000.0 * realDt);
    workstation_.diagnostics().Record(world_, time_.elapsedSimTime, realDt, physicsMs, stats_.renderMs);
    workstation_.DrawViewportOverlay(context);
}

void Application::simulate(double realDt) {
    if (bakeShown_) return;
    if (ratedScale_ != time_.timeScale) timeRate_ = ratedScale_ = time_.timeScale;
    const double before = time_.elapsedSimTime;
    if (!controller_.HoldsTime()) {
        prepareStep();
        const double playback = timeline_.dilation * speed(timeline_.frame);
        time_.advance(realDt * playback, [this](double dt) { FixedUpdate(dt); });
        if (!time_.paused && realDt > 0.0) {
            const double rate = (time_.elapsedSimTime - before) / (realDt * playback);
            timeRate_ += (rate - timeRate_) * std::min(2.0 * realDt, 1.0);
        }
    }
    phenomena_.Update(time_.elapsedSimTime - before);
    for (auto& entry : visuals_) AdvanceSpin(entry.second, time_.elapsedSimTime - before, realDt);
}

uint64_t Application::bakeOptionsHash() const {
    SceneState options;
    options.world.softeningLength = world_.softeningLength;
    options.world.gravityScale = world_.gravityScale;
    options.world.barnesHutTheta = world_.barnesHutTheta;
    if (!physics_.autoSolver) options.world.solver = world_.solver;
    options.physics = physics_;
    options.time.timeScale = time_.timeScale;
    options.animation = clip_;
    return BakeHash(options, bakeSettings());
}

std::filesystem::path Application::bakeFolder() const {
    std::error_code error;
    const std::filesystem::path folder = dataDir_.empty() ? std::filesystem::temp_directory_path(error) / "GravityPlayground" : dataDir_ / "bakes";
    std::filesystem::create_directories(folder, error);
    return folder;
}

void Application::startBake() {
    if (bakeJob_) return;
    if (world_.bodies.empty()) return say("There is nothing to bake. Add some bodies first.");
    controller_.CancelDrag();
    if (bakeShown_) leaveBake();
    time_.paused = true;
    timeline_.frame = clip_.startFrame;
    bakedRadius_ = eventRadius();
    // Animated positions belong to the first frame before the recording starts, or it would seem out of date at once.
    ApplyAnimation(clip_, clip_.startFrame, world_, visuals_);
    DriveBodies(clip_, clip_.startFrame, keyedSpeed(clip_.startFrame) * time_.timeScale / clip_.fps, world_);
    bake_.reset();
    bakeJob_ = std::make_unique<BakeJob>();
    BakeJob& job = *bakeJob_;
    job.start = capture();
    job.done = std::async(std::launch::async, [&job, settings = bakeSettings(), folder = bakeFolder()] {
        return FindOrRecordBake(job.start, settings, folder, &job.progress, &job.cancel, job.error);
    });
}

void Application::finishBake() {
    bakeStatus_.state = bakeJob_ ? BakeStatus::State::Running : !bake_ ? BakeStatus::State::None : bakeShown_ ? BakeStatus::State::Current : BakeStatus::State::OutOfDate;
    if (!bakeJob_) return;
    bakeStatus_.progress = bakeJob_->progress;
    if (bakeJob_->done.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const std::unique_ptr<BakeJob> job = std::move(bakeJob_);
    const std::filesystem::path file = job->done.get();
    if (file.empty()) {
        if (job->error.empty()) say("Baking was cancelled.");
        else problem_ = job->error;
        return;
    }
    bake_ = SimulationBake::Open(file, problem_);
    if (!bake_) return;
    bakeStart_ = std::move(job->start);
    bakeStatus_.bytes = bake_->bytes();
    checkedOptions_ = 0;
    checkBake();
    say(bakeShown_ ? "Baked. Play it, or drag the playhead." : "Baked, but the scene has changed since. Bake again.");
}

void Application::checkBake() {
    if (!bake_) return;
    const uint64_t options = bakeOptionsHash();
    if (options == checkedOptions_ && (bakeShown_ || history_.revision() == checkedRevision_)) return;
    if (bakeShown_) {
        leaveBake();
        say("The bake no longer fits these settings. Bake again, or change them back.");
    }
    checkedOptions_ = options;
    checkedRevision_ = history_.revision();
    if (!controller_.HoldsTime()) bakeShown_ = BakeHash(capture(), bakeSettings()) == bake_->hash();
    if (bakeShown_) shownFrame_ = -1.0;
}

void Application::leaveBake() {
    if (!bakeShown_) return;
    SceneState start = capture();
    bakeShown_ = false;
    world_.bodies = std::move(start.world.bodies);
    world_.accelerationsStale = true;
    visuals_ = std::move(start.visuals);
    phenomena_.Clear();
    for (const PhenomenonInstance& event : start.phenomena) phenomena_.Restore(event);
    time_.elapsedSimTime = start.time.elapsedSimTime;
    time_.accumulator = 0.0;
    time_.paused = true;
    timeline_.frame = clip_.startFrame;
    trails_.Clear();
}

void Application::clearBake() {
    if (bakeJob_) bakeJob_->cancel = true;
    if (!bake_) return;
    leaveBake();
    bake_->Close();
    std::error_code error;
    std::filesystem::remove(bake_->file(), error);
    bake_.reset();
    say("The bake was cleared. The scene is live again.");
}

std::string Application::sceneTitle() const {
    if (!origin_.file.empty()) return std::filesystem::path(suggestedFile("")).filename().u8string();
    return origin_.scene && origin_.scene->scene ? origin_.scene->scene->name : "";
}

SceneCamera Application::freeView() {
    SceneCamera view;
    view.position = camera_.position;
    view.heightM = camera_.viewportHeight / camera_.zoom;
    view.rotationDeg = camera_.rotation * 180.0 / PI;
    view.elevationDeg = camera_.elevation * 180.0 / PI;
    view.perspective = camera_.perspective;
    view.focalLengthMm = 50.0;
    if (const Body* followed = world_.FindBody(controller_.followedId)) {
        view.trackedBody = followed->id;
        view.position -= followed->position;
    }
    return view;
}

SceneState Application::sceneFor(bool animation) const {
    SceneState scene = capture();
    if (animation) {
        ApplyAnimation(clip_, clip_.startFrame, scene.world, scene.visuals);
        DriveBodies(clip_, clip_.startFrame, keyedSpeed(clip_.startFrame) * time_.timeScale / clip_.fps, scene.world);
    } else {  // exactly what is on screen, wherever its frame came from
        scene.world.bodies = world_.bodies;
        scene.visuals = visuals_;
        scene.phenomena = phenomena_.active();
        scene.time.elapsedSimTime = time_.elapsedSimTime;
    }
    return scene;
}

void Application::startExport(const ExportSettings& settings) {
    if (exportJob_) return;
    const ExportFormatInfo& info = InfoOf(settings.format);
    const auto file = ShowSaveDialog(window_.handle(), info.name, info.extension, suggestedFile(info.extension), problem_);
    if (!file) return;
    exportJob_ = std::make_unique<ExportJob>();
    ExportJob& job = *exportJob_;
    ExportRequest& r = job.request;
    r.settings = settings;
    r.file = *file;
    r.title = sceneTitle();
    r.scene = sceneFor(settings.animation && info.animates);
    r.view = freeView();
    r.frame = timeline_.frame;
    r.bake = {bakeStatus_.sampleInterval, bakeShown_ ? bakedRadius_ : eventRadius()};
    r.bakeFolder = bakeFolder();
    r.modelFolder = ResolveAssetPath("models");
    if (info.needsBlender) r.blender = FindBlender(settings_.blender);
    job.done = std::async(std::launch::async, [&job] { return RunExport(job.request, job.progress); });
}

void Application::finishExport() {
    exportStatus_.running = exportJob_ != nullptr;
    if (!exportJob_) return;
    exportStatus_.stage = exportJob_->progress.stage;
    exportStatus_.part = exportJob_->progress.part;
    if (exportJob_->done.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    exportStatus_.result = exportJob_->done.get();
    exportStatus_.running = false;
    exportJob_.reset();
    const ExportResult& result = exportStatus_.result;
    exportStatus_.finished = result.ok || !result.error.empty();
    say(result.ok ? "Exported " + result.file.filename().u8string() : result.error.empty() ? "The export was cancelled." : "The export failed. Open Export 3D and data for the reason.");
}

void Application::startRender(RenderKind kind, bool replace) {
    RenderRequest r;
    r.kind = kind;
    r.title = sceneTitle();
    r.scene = sceneFor(kind == RenderKind::Animation);
    r.settings = settings_.render;
    r.bake = {bakeStatus_.sampleInterval, bakeShown_ ? bakedRadius_ : eventRadius()};
    r.bakeFolder = bakeFolder();
    r.view = freeView();
    if (kind == RenderKind::Animation) {
        if (r.settings.video != VideoFormat::None) r.ffmpeg = FindFfmpeg(settings_.ffmpeg);
    } else {
        r.useCameras = timeline_.throughCamera;
        r.frame = timeline_.frame;
        r.trails = std::make_unique<TrailRenderer>();
        r.trails->CopyFrom(trails_);
    }
    if (queue_.Add(std::move(r), replace, problem_) && kind != RenderKind::Preview) say("Added to the render queue.");
}

void Application::showBakedFrame() {
    const double before = time_.elapsedSimTime;
    const BakedFrame* f = bake_->At(timeline_.frame);
    if (!f) {
        problem_ = "The bake can no longer be read. Bake again.";
        leaveBake();
        bake_.reset();
        return;
    }
    world_.bodies = f->bodies;
    world_.accelerationsStale = true;
    time_.elapsedSimTime = f->elapsedSimTime;
    for (std::size_t i = 0; i < f->bodies.size(); ++i) {
        const uint64_t id = f->bodies[i].id;
        auto v = visuals_.find(id);
        if (v == visuals_.end()) {  // born in the recording
            const auto looks = bake_->visuals().find(id);
            if (looks == bake_->visuals().end()) continue;
            v = visuals_.emplace(id, looks->second).first;
            models_->Preload(v->second);
        }
        v->second.spinAngleRad = f->spin[i];
    }
    phenomena_.Clear();
    for (const PhenomenonInstance& event : f->phenomena) phenomena_.Restore(event);
    const double moved = time_.elapsedSimTime - before;
    if (moved < 0.0 || moved > 20.0 * std::max(keyedSpeed(timeline_.frame), 1.0) * time_.timeScale / clip_.fps) trails_.Clear();
    if (!Integrator::IsCrowded(world_)) trails_.Record(world_.bodies, 3.0 / camera_.zoom);
}

void Application::applyTimeline(double realDt) {
    if (bakeShown_ && !time_.paused) {
        timeline_.frame += realDt * clip_.fps * timeline_.dilation;
        if (timeline_.frame >= clip_.endFrame) {
            if (timeline_.loop) timeline_.frame = clip_.startFrame + std::fmod(timeline_.frame - clip_.startFrame, clip_.endFrame - clip_.startFrame);
            else timeline_.frame = clip_.endFrame, time_.paused = true;
        }
    }
    const bool changed = timeline_.frame != shownFrame_ || clip_ != clipBefore_;
    shownFrame_ = timeline_.frame;
    if (bakeShown_ && changed && !controller_.HoldsTime()) showBakedFrame();
    if (changed) ApplyAnimation(clip_, timeline_.frame, world_, visuals_);
    if (timeline_.throughCamera) lookThroughCamera(nullptr);
}

void Application::lookThroughCamera(RenderOptions* options) {
    const auto view = clip_.EvaluateCamera(clip_.CameraAt(timeline_.frame), timeline_.frame, world_);
    if (!view) {
        timeline_.throughCamera = false;
        return;
    }
    camera_ = ViewOf(*view, camera_.viewportWidth, camera_.viewportHeight);
    if (options) SetFocus(*view, camera_, *options);
}

// True if a key asked for one step.
bool Application::handleInput(double realDt) {
    const bool windowFocused = glfwGetWindowAttrib(window_.handle(), GLFW_FOCUSED);
    const bool hovered = workstation_.isViewportHovered();
    // A press on the viewport counts at once; ImGui reports the focus a frame later.
    const bool pressed = hovered && (input_.IsMouseDown(0) || input_.IsMouseDown(1) || input_.IsMouseDown(2));
    const bool focused = windowFocused && (workstation_.isViewportFocused() || pressed);

    UiContext context = this->context();
    if (windowFocused && !ImGui::GetIO().WantTextInput) {
        // The controller sees to these itself, because they act on what is under the pointer.
        static constexpr Action kControllers[] = {Action::PlayPause, Action::SelectTool, Action::LaunchTool, Action::PreviousObject, Action::NextObject,
                                           Action::NextBody, Action::Follow, Action::Move, Action::Rotate, Action::Scale, Action::SelectAll, Action::Circularize, Action::Duplicate, Action::Delete};
        for (std::size_t i = 0; i < kActionCount && !workstation_.popupWasOpen(); ++i) {
            const Action action = static_cast<Action>(i);
            const KeyChord chord = settings_.keys[action];
            const bool belongs = InfoOf(action).everywhere && (chord.ctrl || chord.key >= GLFW_KEY_F1);
            if ((!focused && !belongs) || !input_.WasPressed(chord)) continue;
            if (controller_.IsTransforming() || (controller_.IsFlying() && action != Action::Fly)) continue;  // letters mean something else then
            if (std::find(std::begin(kControllers), std::end(kControllers), action) == std::end(kControllers)) workstation_.Run(action, context);
        }
        if (!workstation_.popupWasOpen()) {
            if (input_.WasPressed({GLFW_KEY_P, true, false})) workstation_.Run(Action::CommandSearch, context);
            if (input_.WasPressed({GLFW_KEY_Z, true, true})) workstation_.Run(Action::Redo, context);
        }
        if (input_.WasKeyPressed(GLFW_KEY_ESCAPE) && !workstation_.popupWasOpen() && !controller_.CancelDrag()) {
            // One thing at a time: first a window in front, then the tool, then the application.
            if (workstation_.CloseWindow()) {
            } else if (view_.cinema || controller_.tour.active()) {
                view_.cinema = false;
                controller_.tour.Stop();
            } else if (controller_.mode != ToolMode::Select || controller_.gizmo) {
                controller_.mode = ToolMode::Select;
                controller_.gizmo.reset();
            }
            else askToQuit_ = true;
        }
    }
    carryOut(context.actions);

    const Camera3D before = camera_;
    controller_.Update({input_, camera_, world_, visuals_, time_, realDt, hovered, focused, workstation_.viewportOrigin(), &settings_.keys, &edits_, view_.siUnits ? 1.0 : AU});
    // Moving the view by hand leaves the camera.
    if (camera_.position != before.position || camera_.zoom != before.zoom || camera_.axes() != before.axes()) {
        timeline_.throughCamera = false;
        controller_.tour.Stop();
    }
    input_.CaptureCursor(controller_.IsFlying());
    for (const uint64_t id : controller_.movedIds()) trails_.Remove(id);  // it did not fly there
    if (const auto& at = controller_.triggeredAt()) {
        phenomena_.TriggerPhenomenon(controller_.phenomenon, *at, eventDuration(), eventRadius(), 0.35);
        if (physics_.blastPushes) ApplyBlast(world_, controller_.phenomenon, *at, eventRadius());
    }
    if (controller_.preset != preloaded_) {  // load the model now, not in the middle of the launch
        preloaded_ = controller_.preset;
        models_->Preload(ObjectCatalog::MakeVisuals(*preloaded_, 0));
    }
    return context.actions.step;
}

void Application::toggleTrailReference() {
    trails_.SetReferenceBody(trails_.referenceBodyId() != 0 ? 0 : controller_.selectedId);
}

// Sized so that its inner edge takes about a second to go round at the present time speed. At its true size
// it would be too small to see, and following it would slow time to a crawl.
void Application::spawnDisk() {
    const Body* host = world_.FindBody(controller_.selectedId);
    if (!host) return;
    const double mu = G * world_.gravityScale * host->mass, period = time_.timeScale / (2.0 * PI);
    const double inner = std::max({ComputeISCO(host->mass), 3.0 * host->radius, std::cbrt(mu * period * period)});
    SpawnAccretionDisk(host->id, 400, inner, 6.0 * inner, world_, visuals_);
}

void Application::FixedUpdate(double dt) {
    Simulation::Step(world_, visuals_, phenomena_, physics_, dt, eventDuration(), eventRadius());
    if (!clip_.tracks.empty()) {
        const double perFrame = keyedSpeed(timeline_.frame) * time_.timeScale / clip_.fps;
        timeline_.frame = std::min(timeline_.frame + dt / perFrame, std::max<double>(clip_.endFrame, timeline_.frame));
        DriveBodies(clip_, timeline_.frame, perFrame, world_);
    }
    if (Integrator::IsCrowded(world_)) return;  // thousands of trails, and one step length lasts the frame
    trails_.Record(world_.bodies, 3.0 / camera_.zoom);  // a point every 3 pixels at most
    time_.fixedDt = Simulation::NextStep(world_, physics_, speed(timeline_.frame) * time_.timeScale);
}

double Application::keyedSpeed(double frame) const { return SceneValue(clip_, Channel::PlaybackSpeed, frame); }

RenderOptions Application::renderOptions() const {
    const QualityProfile& q = ProfileOf(settings_.quality);
    RenderOptions o;
    SetParticles(clip_, timeline_.frame, o);
    o.grid = view_.grid && !controller_.tour.active();  // its lines would run through the planets
    o.warpGrid = view_.warpGrid;
    o.trails = view_.trails && !controller_.tour.active();
    o.stars = view_.stars;
    o.lensing = view_.lensing && q.lensing;
    o.shadows = q.shadows;
    o.msaaSamples = q.msaaSamples;
    o.bloomPasses = view_.bloom ? q.bloomPasses : 0;
    o.minModelRadiusPx = q.minModelRadiusPx;
    o.renderScale = q.renderScale;
    return o;
}

void Application::render() {
    RenderOptions options = renderOptions();
    adaptiveScale_ = settings_.adaptiveResolution ? AdaptRenderScale(adaptiveScale_, renderer_->gpuMs(), settings_.targetFps) : 1.0f;
    // In steps, because every new size means new buffers.
    options.renderScale *= std::round(adaptiveScale_ * 10.0f) / 10.0f;
    if (timeline_.throughCamera) lookThroughCamera(&options);
    trails_.SetLimit(static_cast<std::size_t>(ProfileOf(settings_.quality).maxTrailPoints));
    renderer_->Render(world_.bodies, visuals_, phenomena_.active(), camera_, options, &trails_, viewport_);
    stats_.renderScale = options.renderScale;
    stats_.renderWidth = static_cast<int>(viewport_.width() * options.renderScale);
    stats_.renderHeight = static_cast<int>(viewport_.height() * options.renderScale);
}

}
