// Drives the panels with simulated mouse and keyboard events. Skipped where OpenGL 3.3 is unavailable.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/glew.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <memory>

#include "core/Input.hpp"
#include "core/Window.hpp"
#include "physics/Constants.hpp"
#include "ui/Theme.hpp"
#include "ui/ImGuiLayer.hpp"
#include "ui/Motion.hpp"
#include "ui/MainWorkstationUI.hpp"
#include "ui/Widgets.hpp"

using namespace gravity;

namespace {

class Workstation : public testing::Test {
protected:
    void SetUp() override {
        settings_.welcomeSeen = true;  // its dialog would cover the panels
        if (!glfwInit()) GTEST_SKIP() << "GLFW is unavailable";
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        try {
            window_ = std::make_unique<Window>(1400, 800, "test");
        } catch (const std::exception& e) {
            GTEST_SKIP() << e.what();
        }
        input_ = std::make_unique<Input>(window_->handle());
        layer_ = std::make_unique<ImGuiLayer>(window_->handle());
        ImGui::GetCurrentContext()->ErrorCallback = [](ImGuiContext*, void*, const char* message) { ADD_FAILURE() << message; };
        trails_ = std::make_unique<TrailRenderer>();
        ui_ = std::make_unique<MainWorkstationUI>();
        const ObjectPreset& earth = *ObjectCatalog::Find("Earth");
        id_ = world_.AddBody(ObjectCatalog::MakeBody(earth));
        visuals_[id_] = ObjectCatalog::MakeVisuals(earth, id_);
        for (int i = 0; i < 3; ++i) frame();
    }
    void TearDown() override {
        if (window_) EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    }

    void frame() {
        layer_->BeginFrame();
        UiContext c{world_, visuals_, time_, camera_, controller_, *trails_, view_, physics_, *viewport_, quit_, problem_, 1.0, none_, settings_, history_, edits_, stats_, none_, clip_, timeline_, bake_, queue_, exporting_};
        ui_->Draw(c);
        if (c.actions.load) load_ = c.actions.load;
        deleted_ |= c.actions.deleteSelected;
        maximized_ |= c.actions.maximize;
        closed_ |= c.actions.closeWindow;
        ui_->DrawViewportOverlay(c);
        layer_->EndFrame();
    }
    void moveTo(ImVec2 p) {
        ImGui::GetIO().AddMousePosEvent(p.x, p.y);
        frame();
        frame();
    }
    void click(int times = 1) {
        for (int i = 0; i < times; ++i) {
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            frame();
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            frame();
        }
        frame();
    }
    // Moves the pointer over a window until the item with this ID is under it.
    bool hover(const char* window, ImGuiID id) {
        const ImGuiWindow* w = ImGui::FindWindowByName(window);
        for (float y = w->Pos.y + 4.0f; y < w->Pos.y + w->Size.y; y += 9.0f) {
            for (const float x : {0.6f, 0.2f, 0.8f}) {
                moveTo({w->Pos.x + x * w->Size.x, y});
                if (ImGui::GetCurrentContext()->HoveredIdPreviousFrame == id || ImGui::GetHoveredID() == id) return true;
            }
        }
        return false;
    }
    ImGuiID inspectorItem(const char* label) {
        const int id = static_cast<int>(id_);
        return ImHashStr(label, 0, ImHashData(&id, sizeof(id), ImGui::FindWindowByName("Inspector")->ID));
    }
    void type(const char* text, ImGuiKey finish) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(ImGuiKey_A, true);
        frame();
        io.AddKeyEvent(ImGuiKey_A, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frame();
        for (const char* c = text; *c; ++c) {
            io.AddInputCharacter(static_cast<unsigned>(*c));
            frame();
        }
        whileTyping_ = world_.bodies[0].mass;
        io.AddKeyEvent(finish, true);
        frame();
        io.AddKeyEvent(finish, false);
        frame();
        frame();
    }

    std::unique_ptr<Window> window_;
    std::unique_ptr<Input> input_;
    std::unique_ptr<ImGuiLayer> layer_;
    std::unique_ptr<TrailRenderer> trails_;
    std::unique_ptr<Framebuffer> viewport_ = std::make_unique<Framebuffer>(false);
    std::unique_ptr<MainWorkstationUI> ui_;
    PhysicsWorld world_;
    VisualsMap visuals_;
    TimeStep time_;
    Camera3D camera_;
    ViewportController controller_;
    ViewOptions view_;
    PhysicsOptions physics_;
    bool quit_ = false, deleted_ = false, maximized_ = false, closed_ = false;
    const std::string none_;
    AppSettings settings_;
    CommandHistory history_;
    BodyEditRecorder edits_;
    FrameStats stats_;
    AnimationClip clip_;
    Timeline timeline_;
    BakeStatus bake_;
    RenderQueue queue_{nullptr};
    ExportStatus exporting_;
    std::string problem_;
    std::optional<LoadRequest> load_;
    uint64_t id_ = 0;
    double whileTyping_ = 0.0;
};

}

TEST_F(Workstation, DocksEveryPanelAroundTheViewport) {
    const auto rect = [](const char* name) { return ImGui::FindWindowByName(name)->Rect(); };
    for (const char* name : {"Library", "Viewport", "Inspector", "Time", "Diagnostics", "Physics and solver"}) {
        ASSERT_NE(ImGui::FindWindowByName(name), nullptr) << name;
        EXPECT_TRUE(ImGui::FindWindowByName(name)->DockIsActive) << name;
    }
    EXPECT_LE(rect("Library").Max.x, rect("Viewport").Min.x);
    EXPECT_LE(rect("Viewport").Max.x, rect("Inspector").Min.x);
    EXPECT_LE(rect("Viewport").Max.y, rect("Time").Min.y);
    EXPECT_GT(rect("Viewport").GetWidth(), 500.0f);
    EXPECT_EQ(viewport_->width(), camera_.viewportWidth);
    EXPECT_EQ(viewport_->height(), camera_.viewportHeight);
    EXPECT_LT(camera_.viewportWidth, rect("Viewport").GetWidth() - 50.0f);  // the tools are beside the picture
    settings_.toolShelf = false;
    frame();
    EXPECT_LT(camera_.viewportWidth, rect("Viewport").GetWidth() - 4.0f);  // it slides away
    for (int i = 0; i < 4000 && camera_.viewportWidth < rect("Viewport").GetWidth() - 4.0f; ++i) frame();
    EXPECT_NEAR(camera_.viewportWidth, rect("Viewport").GetWidth(), 4.0);
}

TEST_F(Workstation, EveryWorkspaceLeavesRoomForThePicture) {
    const char* front[] = {"Diagnostics", "Outliner", "Diagnostics", "Diagnostics", "Dope sheet", "Render studio", "Time"};
    static_assert(std::size(front) == std::size(kLayoutNames), "one per workspace");
    for (std::size_t i = 0; i < std::size(kLayoutNames); ++i) {
        settings_.layout = static_cast<LayoutPreset>(i);
        for (int k = 0; k < 6; ++k) frame();  // tabs come forward two frames later
        const ImVec2 all = ImGui::GetMainViewport()->WorkSize;
        EXPECT_GT(camera_.viewportWidth, 0.35 * all.x) << kLayoutNames[i];
        EXPECT_GT(camera_.viewportHeight, 0.35 * all.y) << kLayoutNames[i];
        const ImGuiWindow* window = ImGui::FindWindowByName(front[i]);
        ASSERT_NE(window, nullptr) << front[i];
        EXPECT_TRUE(window->Active && window->DockTabIsVisible) << kLayoutNames[i];
    }
}

TEST_F(Workstation, ResizingKeepsTheSameAreaInView) {
    const double extent = std::min(camera_.viewportWidth, camera_.viewportHeight) / camera_.zoom;
    const int before = camera_.viewportHeight;
    glfwSetWindowSize(window_->handle(), 1100, 640);
    glfwPollEvents();
    for (int i = 0; i < 3; ++i) frame();
    EXPECT_LT(camera_.viewportHeight, before);
    EXPECT_NEAR(std::min(camera_.viewportWidth, camera_.viewportHeight) / camera_.zoom / extent, 1.0, 1e-9);
}

TEST_F(Workstation, OnlyThePictureCountsAsViewport) {
    const ImVec2 middle = ImGui::FindWindowByName("Viewport")->Rect().GetCenter();
    moveTo(middle);
    EXPECT_TRUE(ui_->isViewportHovered());
    EXPECT_TRUE(ImGui::GetIO().WantCaptureMouse);  // true even here, so it cannot be the test by itself
    click();
    EXPECT_TRUE(ui_->isViewportFocused());
    moveTo(ImGui::FindWindowByName("Library")->Rect().GetCenter());
    EXPECT_FALSE(ui_->isViewportHovered());
    moveTo({middle.x, 5.0f});  // the menu bar
    EXPECT_FALSE(ui_->isViewportHovered());
    moveTo({static_cast<float>(ui_->viewportOrigin().x) + 5.0f, static_cast<float>(ui_->viewportOrigin().y) - 5.0f});  // the toolbar
    EXPECT_FALSE(ui_->isViewportHovered());
}

TEST_F(Workstation, PickingAnObjectStartsLaunchMode) {
    const ImRect library = ImGui::FindWindowByName("Library")->Rect();
    controller_.preset = nullptr;
    for (float y = library.GetCenter().y; !controller_.preset && y < library.Max.y; y += 12.0f) {
        moveTo({library.Min.x + 40.0f, y});
        click();
        controller_.preset = controller_.mode == ToolMode::Spawn ? controller_.preset : nullptr;
    }
    ASSERT_NE(controller_.preset, nullptr);
    EXPECT_EQ(controller_.mode, ToolMode::Spawn);
    frame();
    EXPECT_TRUE(ui_->isViewportFocused());  // its keys work at once
    EXPECT_FALSE(load_.has_value());
}

TEST_F(Workstation, DraggingAnObjectIntoThePictureAddsItThere) {
    const ImRect library = ImGui::FindWindowByName("Library")->Rect();
    const glm::vec2 target(0.7f * camera_.viewportWidth, 0.4f * camera_.viewportHeight);
    moveTo({library.Min.x + 40.0f, library.GetCenter().y});
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    frame();
    moveTo(library.GetCenter());
    for (int i = 0; i < 2; ++i) moveTo({static_cast<float>(ui_->viewportOrigin().x) + target.x, static_cast<float>(ui_->viewportOrigin().y) + target.y});
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    frame();
    frame();
    ASSERT_EQ(world_.bodies.size(), 2u);
    EXPECT_EQ(controller_.mode, ToolMode::Select);  // dropped, not picked for launching
    EXPECT_LT(glm::length(camera_.WorldToScreen(world_.bodies[1].position) - target), 2.0f);
    EXPECT_EQ(controller_.selectedId, world_.bodies[1].id);
    ASSERT_EQ(settings_.used.size(), 1u);
    EXPECT_EQ(settings_.used[0], visuals_[world_.bodies[1].id].name);
}

TEST_F(Workstation, EditingMassUpdatesTheRadiusOnceFinished) {
    controller_.selectedId = id_;
    frame();
    const double mass = world_.bodies[0].mass, density = world_.bodies[0].density;
    ASSERT_TRUE(hover("Inspector", inspectorItem("##mass")));
    click();
    type("4.8e25", ImGuiKey_Enter);
    EXPECT_EQ(whileTyping_, mass);
    EXPECT_DOUBLE_EQ(world_.bodies[0].mass, 4.8e25);
    EXPECT_DOUBLE_EQ(world_.bodies[0].density, density);
    EXPECT_DOUBLE_EQ(world_.bodies[0].radius, ComputeRadiusFromMassDensity(4.8e25, density));
    EXPECT_TRUE(world_.accelerationsStale);
    EXPECT_EQ(visuals_[id_].modelingKind, ModelingKind::Approximate);

    ASSERT_TRUE(hover("Inspector", inspectorItem("##density")));
    click();
    type("1000", ImGuiKey_Tab);  // leaving the field also finishes
    EXPECT_DOUBLE_EQ(world_.bodies[0].density, 1000.0);
    EXPECT_DOUBLE_EQ(world_.bodies[0].radius, ComputeRadiusFromMassDensity(4.8e25, 1000.0));

    for (const char* bad : {"-5", "0"}) {
        ASSERT_TRUE(hover("Inspector", inspectorItem("##mass")));
        click();
        type(bad, ImGuiKey_Enter);
        EXPECT_DOUBLE_EQ(world_.bodies[0].mass, 4.8e25) << bad;
    }
    ASSERT_TRUE(hover("Inspector", inspectorItem("##mass")));
    click();
    type("7", ImGuiKey_Escape);
    EXPECT_DOUBLE_EQ(world_.bodies[0].mass, 4.8e25);
}

TEST_F(Workstation, ManualRadiusKeepsDensityConsistent) {
    controller_.selectedId = id_;
    frame();
    ui_->inspector().autoRadius = false;
    const double mass = world_.bodies[0].mass, radius = world_.bodies[0].radius, density = world_.bodies[0].density;
    ASSERT_TRUE(hover("Inspector", inspectorItem("##mass")));
    click();
    type("1.194438e25", ImGuiKey_Enter);
    EXPECT_DOUBLE_EQ(world_.bodies[0].radius, radius);
    EXPECT_NEAR(world_.bodies[0].density / density, 1.194438e25 / mass, 1e-9);
}

TEST_F(Workstation, EscapeAnswersTheQuitQuestion) {
    quit_ = true;
    frame();
    frame();
    ASSERT_TRUE(ui_->popupWasOpen());
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    EXPECT_TRUE(ui_->popupWasOpen());  // still, so that this press does not ask again
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
    frame();
    EXPECT_FALSE(ui_->popupWasOpen());
}

TEST_F(Workstation, EscapeClosesHelpBeforeAnythingElse) {
    UiContext c{world_, visuals_, time_, camera_, controller_, *trails_, view_, physics_, *viewport_, quit_, problem_, 1.0, none_, settings_, history_, edits_, stats_, none_, clip_, timeline_, bake_, queue_, exporting_};
    EXPECT_FALSE(ui_->CloseWindow());
    ui_->Run(Action::Settings, c);
    ui_->Run(Action::Controls, c);
    frame();
    EXPECT_TRUE(ui_->CloseWindow());
    EXPECT_TRUE(ui_->CloseWindow());
    EXPECT_FALSE(ui_->CloseWindow());
}

TEST_F(Workstation, CinemaShowsOnlyThePictureAndPutsThePanelsBack) {
    ui_->ApplyLayout(LayoutPreset::General);
    for (int i = 0; i < 6; ++i) frame();
    const ImVec2 inspector = ImGui::FindWindowByName("Inspector")->Size;
    const ImGuiID home = ImGui::FindWindowByName("Inspector")->DockId;
    const int width = camera_.viewportWidth;
    const double seen = camera_.viewportHeight / camera_.zoom;
    view_.cinema = true;
    for (int i = 0; i < 4; ++i) frame();
    EXPECT_FLOAT_EQ(static_cast<float>(camera_.viewportWidth), ImGui::GetMainViewport()->Size.x);
    EXPECT_FALSE(ImGui::FindWindowByName("Inspector")->Active);
    char behind[32];
    std::snprintf(behind, sizeof behind, "WindowOverViewport_%08X", ImGui::GetMainViewport()->ID);
    EXPECT_TRUE(ImGui::FindWindowByName(behind)->Flags & ImGuiWindowFlags_NoBackground);  // it lies over the picture
    EXPECT_TRUE(ui_->isViewportFocused());  // or its keys would be dead
    view_.cinema = false;
    for (int i = 0; i < 4; ++i) frame();
    EXPECT_EQ(camera_.viewportWidth, width);
    EXPECT_NEAR(camera_.viewportHeight / camera_.zoom, seen, 1e-6 * seen);
    EXPECT_EQ(ImGui::FindWindowByName("Inspector")->DockId, home);
    EXPECT_EQ(ImGui::FindWindowByName("Inspector")->Size.x, inspector.x);
    EXPECT_TRUE(ui_->isViewportFocused());
}

TEST(Tour, VisitsEveryBodyAndComesHome) {
    PhysicsWorld world;
    VisualsMap visuals;
    GenerateSystem(SystemPresetType::SolarSystem, {}, world, visuals);
    Camera3D camera;
    camera.position = {1.0e10, 2.0e10, 0.0};
    camera.rotation = 0.4;
    const Camera3D before = camera;
    Tour tour;
    EXPECT_FALSE(tour.active());
    tour.Start(world, visuals, camera, 0);
    ASSERT_TRUE(tour.active());
    EXPECT_DOUBLE_EQ(tour.SpeedFactor(432000.0) * 432000.0, 3600.0);
    std::vector<std::string> seen;
    bool home = false;
    double seconds = 0.0;
    for (; !home && seconds < 600.0; seconds += 1.0 / 30.0) {
        const Camera3D last = camera;
        home = tour.Update(world, visuals, camera, 1.0 / 30.0);
        ASSERT_TRUE(std::isfinite(camera.zoom) && camera.zoom > 0.0 && std::isfinite(glm::length(camera.position)));
        // Smooth: never more than about a third of the view from one frame to the next.
        ASSERT_LT(glm::length(camera.position - last.position) * std::min(camera.zoom, last.zoom), 0.35 * camera.viewportHeight) << seconds;
        ASSERT_LT(std::abs(std::log(camera.zoom / last.zoom)), 0.7) << seconds;
        if (tour.caption().opacity == 1.0f && (seen.empty() || seen.back() != tour.caption().title)) seen.push_back(tour.caption().title);
        if (seen.size() == 3 && world.bodies.size() > 100) {  // one vanishes on the way
            const uint64_t mars = world.bodies[5].id;
            ASSERT_EQ(visuals.at(mars).name, "Mars");
            world.bodies.resize(40);
            world.RemoveBody(mars);
            visuals.erase(mars);
        }
    }
    EXPECT_TRUE(home);
    EXPECT_FALSE(tour.active());
    EXPECT_EQ(seen, (std::vector<std::string>{"Sun", "Mercury", "Venus", "Earth", "Moon", "Jupiter", "Saturn", "Uranus", "Neptune", "Vesta", "Bennu", "Comet 67P"}));
    EXPECT_NEAR(glm::length(camera.position - before.position), 0.0, 1.0);
    EXPECT_NEAR(camera.zoom / before.zoom, 1.0, 1e-12);
    EXPECT_EQ(camera.rotation, before.rotation);
    EXPECT_EQ(camera.elevation, before.elevation);
    EXPECT_FALSE(camera.perspective);
}

TEST_F(Workstation, NarrowWindowsShareOneSidebarAndGetItBack) {
    const float em = ImGui::GetStyle().FontSizeBase * ImGui::GetStyle().FontScaleDpi;  // depends on the display
    const auto resize = [&](float widthEm) {
        glfwSetWindowSize(window_->handle(), static_cast<int>(widthEm * em), static_cast<int>(40.0f * em));
        glfwPollEvents();
        for (int i = 0; i < 6; ++i) frame();
    };
    const auto shared = [] { return ImGui::FindWindowByName("Library")->DockId == ImGui::FindWindowByName("Inspector")->DockId; };
    resize(66.0f);
    EXPECT_FALSE(shared());
    const float before = ImGui::FindWindowByName("Inspector")->Size.x;
    resize(45.0f);
    EXPECT_TRUE(shared());
    EXPECT_GT(camera_.viewportWidth, 15.0f * em);
    resize(66.0f);
    EXPECT_FALSE(shared());
    EXPECT_NEAR(ImGui::FindWindowByName("Inspector")->Size.x, before, 2.0f);
    layer_->SetLook(Theme::ObsidianDark, 1.5f);  // larger text needs the room too
    for (int i = 0; i < 6; ++i) frame();
    EXPECT_TRUE(shared());
}

TEST_F(Workstation, WelcomeOffersScenes) {
    settings_.welcomeSeen = false;
    for (int i = 0; i < 3; ++i) frame();
    const char* title = "Welcome to Gravity Playground";
    ASSERT_NE(ImGui::FindWindowByName(title), nullptr);
    ASSERT_TRUE(hover(title, ImHashStr("##Merging black holes", 0, ImGui::FindWindowByName(title)->ID)));
    click();
    ASSERT_TRUE(load_.has_value());
    EXPECT_STREQ(load_->scene->name, "Merging black holes");
    EXPECT_TRUE(settings_.welcomeSeen);
}

TEST_F(Workstation, ProblemsStayUntilDismissed) {
    problem_ = "The file is damaged.";
    for (int i = 0; i < 3; ++i) frame();
    ASSERT_TRUE(ui_->popupWasOpen());
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
    frame();
    EXPECT_TRUE(problem_.empty());
    EXPECT_FALSE(ui_->popupWasOpen());
}

TEST_F(Workstation, TypeChangesCarryTheirPhysics) {
    Body& body = world_.bodies[0];
    SetCelestialType(body, visuals_[id_], CelestialType::BlackHole);
    EXPECT_TRUE(body.isBlackHole);
    EXPECT_DOUBLE_EQ(body.radius, SchwarzschildRadius(body.mass));
    SetCelestialType(body, visuals_[id_], CelestialType::Nebula);
    EXPECT_FALSE(body.isBlackHole);
    EXPECT_FALSE(body.collides);
}

TEST(Diagnostics, RingKeepsTheNewestAndMeasuresDrift) {
    DiagnosticsPanel panel;
    DiagnosticSample sample;
    for (int i = 0; i < 5000; ++i) {
        sample.elapsedTimeYears = i;
        sample.totalEnergyJ = -100.0 - i;
        panel.Push(sample);
    }
    ASSERT_EQ(panel.size(), DiagnosticsPanel::kCapacity);
    EXPECT_EQ(panel.at(0).elapsedTimeYears, 3000.0);
    EXPECT_EQ(panel.at(1999).elapsedTimeYears, 4999.0);
    EXPECT_DOUBLE_EQ(panel.at(1999).relativeEnergyDrift, -49.99);
    panel.ResetBaseline();
    EXPECT_EQ(panel.size(), 0u);
    panel.Push(sample);
    EXPECT_EQ(panel.at(0).relativeEnergyDrift, 0.0);
}

TEST(Diagnostics, ZeroEnergyGivesNoDrift) {
    DiagnosticsPanel panel;
    panel.Push({});
    DiagnosticSample later;
    later.totalEnergyJ = 5.0;
    panel.Push(later);
    EXPECT_EQ(panel.at(1).relativeEnergyDrift, 0.0);
}

TEST(Diagnostics, SamplesOnlyWhileTimeMoves) {
    PhysicsWorld world;
    world.AddBody(Body{});
    DiagnosticsPanel panel;
    panel.Record(world, 1.0, 1.0, 0.0, 0.0);
    panel.Record(world, 2.0, 0.001, 0.0, 0.0);  // too soon
    EXPECT_EQ(panel.size(), 1u);
    panel.Record(world, 1.0, 1.0, 0.0, 0.0);  // time stands still
    EXPECT_EQ(panel.size(), 1u);
    panel.Record(world, 3.0, 1.0, 0.0, 0.0);
    EXPECT_EQ(panel.size(), 2u);
}

TEST(Themes, EveryTextIsReadable) {
    ImGuiContext* previous = ImGui::GetCurrentContext();
    ImGuiContext* context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);
    const auto light = [](const ImVec4& c) {  // relative luminance of WCAG 2
        const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * linear(c.x) + 0.7152f * linear(c.y) + 0.0722f * linear(c.z);
    };
    const auto contrast = [&](const ImVec4& a, const ImVec4& b) {
        const float x = light(a), y = light(b);
        return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
    };
    for (int theme = 0; theme < 4; ++theme) {
        ApplyTheme(static_cast<Theme>(theme));
        const ImVec4* c = ImGui::GetStyle().Colors;
        for (const ImGuiCol under : {ImGuiCol_WindowBg, ImGuiCol_MenuBarBg, ImGuiCol_Button, ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive, ImGuiCol_FrameBgHovered}) {
            EXPECT_GE(contrast(c[ImGuiCol_Text], c[under]), 4.5f) << "theme " << theme << " on " << ImGui::GetStyleColorName(under);
        }
        for (const ImGuiCol under : {ImGuiCol_WindowBg, ImGuiCol_MenuBarBg}) {
            EXPECT_GE(contrast(c[ImGuiCol_TextDisabled], c[under]), 4.5f) << "theme " << theme;
            EXPECT_GE(contrast(c[ImGuiCol_TextLink], c[under]), 4.5f) << "theme " << theme;
        }
        for (const ImU32 meaning : {Palette::kGood, Palette::kWarning, Palette::kError, Palette::kViolet}) {
            EXPECT_GE(contrast(ImGui::ColorConvertU32ToFloat4(meaning), c[ImGuiCol_WindowBg]), 4.5f) << "theme " << theme;
        }
    }
    ApplyTheme(Theme::ObsidianDark);
    ImGui::DestroyContext(context);
    ImGui::SetCurrentContext(previous);
}

namespace {
LRESULT hitAt(HWND window, int x, int y) {  // from the window's corner
    RECT r;
    GetWindowRect(window, &r);
    return SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM(r.left + x, r.top + y));
}
}

TEST_F(Workstation, WindowsKnowsWhereTheFrameIs) {
    const HWND window = glfwGetWin32Window(window_->handle());
    RECT outside, inside;
    GetWindowRect(window, &outside);
    GetClientRect(window, &inside);
    EXPECT_EQ(outside.right - outside.left, inside.right);  // no frame of its own
    EXPECT_EQ(outside.bottom - outside.top, inside.bottom);
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    for (const LONG_PTR needed : {WS_THICKFRAME, WS_MAXIMIZEBOX, WS_MINIMIZEBOX, WS_CAPTION, WS_SYSMENU}) EXPECT_EQ(style & needed, needed);  // for snapping and animations
    const Caption& caption = ui_->caption();
    window_->setCaption(caption);
    const int w = inside.right, h = inside.bottom;
    EXPECT_EQ(hitAt(window, 1, 1), HTTOPLEFT);
    EXPECT_EQ(hitAt(window, w - 2, h - 2), HTBOTTOMRIGHT);
    EXPECT_EQ(hitAt(window, 1, h / 2), HTLEFT);
    EXPECT_EQ(hitAt(window, w / 2, h - 2), HTBOTTOM);
    EXPECT_EQ(hitAt(window, w / 2, h / 2), HTCLIENT);
    const auto middle = [](const glm::vec4& r) { return glm::ivec2((r.x + r.z) / 2, (r.y + r.w) / 2); };
    EXPECT_EQ(hitAt(window, middle(caption.maximize).x, middle(caption.maximize).y), HTMAXBUTTON);
    ASSERT_GE(caption.controls.size(), 5u);
    for (const glm::vec4& r : caption.controls) {
        EXPECT_EQ(hitAt(window, middle(r).x, middle(r).y), HTCLIENT);
        EXPECT_GE(r.w - r.y, 24.0f);  // large enough to hit
        EXPECT_GE(r.z - r.x, 24.0f);
    }
    int free = 0;
    for (int x = 20; x < w - 20; x += 4) free += hitAt(window, x, static_cast<int>(caption.height) / 2) == HTCAPTION;
    EXPECT_GT(4 * free, w / 4);  // there is always something to drag it by
    view_.cinema = true;
    frame();
    window_->setCaption(ui_->caption());
    EXPECT_EQ(hitAt(window, w / 2, 12), HTCLIENT);
}

TEST_F(Workstation, ThePictureGoesOnWhileTheWindowIsDragged) {
    const HWND window = glfwGetWin32Window(window_->handle());
    int drawn = 0;
    window_->whileDragged = [&] { ++drawn; };
    PostMessageW(window, WM_TIMER, 0x6771, 0);
    window_->pollEvents();
    EXPECT_EQ(drawn, 0);  // nobody drags it
    PostMessageW(window, WM_ENTERSIZEMOVE, 0, 0);
    PostMessageW(window, WM_TIMER, 0x6771, 0);
    window_->pollEvents();
    EXPECT_GE(drawn, 1);
    const int before = drawn;
    SendMessageW(window, WM_TIMER, 0x6771, 0);  // not while the program is busy with a frame
    EXPECT_EQ(drawn, before);
    SendMessageW(window, WM_EXITSIZEMOVE, 0, 0);
    window_->whileDragged = nullptr;
}

TEST_F(Workstation, FullScreenGivesTheSamePlaceBack) {
    const HWND window = glfwGetWin32Window(window_->handle());
    RECT before, full, after;
    GetWindowRect(window, &before);
    window_->setFullscreen(true);
    GetWindowRect(window, &full);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
    EXPECT_TRUE(EqualRect(&full, &monitor.rcMonitor));
    window_->setFullscreen(false);
    GetWindowRect(window, &after);
    EXPECT_TRUE(EqualRect(&before, &after));
    EXPECT_FALSE(IsWindowVisible(window));  // it was hidden
}

TEST_F(Workstation, WindowButtonsWorkInFrontOfADialog) {
    problem_ = "Something";
    for (int i = 0; i < 3; ++i) frame();
    ASSERT_NE(ImGui::GetTopMostPopupModal(), nullptr);
    const glm::vec4 maximize = ui_->caption().maximize;
    moveTo({(maximize.x + maximize.z) / 2, (maximize.y + maximize.w) / 2});
    click();
    EXPECT_TRUE(maximized_);
    moveTo({(maximize.x + maximize.z) / 2 + maximize.z - maximize.x, (maximize.y + maximize.w) / 2});
    click();
    EXPECT_TRUE(closed_);
    EXPECT_FALSE(problem_.empty());  // the dialog is still there
}

TEST_F(Workstation, TransportKeepsTheKeysForThePicture) {
    ui_->ApplyLayout(LayoutPreset::Minimal);
    for (int i = 0; i < 60; ++i) frame();
    ImGuiWindow* bar = nullptr;
    for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) if (w->Active && std::string_view(w->Name).find("transport") != std::string_view::npos) bar = w;
    ASSERT_NE(bar, nullptr);
    time_.paused = false;
    const ImGuiID play = ImHashStr("play", 0, bar->ID);
    for (float x = bar->Pos.x; x < bar->Pos.x + bar->Size.x && ImGui::GetHoveredID() != play; x += 8.0f) moveTo({x, bar->Pos.y + 0.5f * bar->Size.y});
    ASSERT_EQ(ImGui::GetHoveredID(), play);
    EXPECT_FALSE(ui_->isViewportHovered());  // a click there must not reach the bodies behind
    click();
    EXPECT_TRUE(time_.paused);
    EXPECT_TRUE(ui_->isViewportFocused());
}

TEST_F(Workstation, EveryPanelHasItsOwnUnderline) {
    ImGuiStorage storage;
    ImDrawList list(ImGui::GetDrawListSharedData());
    for (ImGuiID id = 1; id < 40; ++id) {  // docked panels are numbered like this
        ImGuiTabBar bar;
        bar.ID = id;
        bar.SelectedTabId = 7;
        ImGuiTabItem tab;
        tab.ID = 7;
        tab.Width = 40.0f + static_cast<float>(id);
        bar.Tabs.push_back(tab);
        list._ResetForNewFrame();
        SlidingUnderline(bar, storage, list);
    }
    EXPECT_EQ(storage.Data.Size, 2 * 39);
}

TEST_F(Workstation, TitleBarClicksCloseMenusButNotDialogs) {
    CloseMenus();  // with nothing open
    layer_->BeginFrame();
    ImGui::OpenPopupEx(123);
    ASSERT_GT(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
    CloseMenus();
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
    layer_->EndFrame();
    problem_ = "Something";
    for (int i = 0; i < 3; ++i) frame();
    layer_->BeginFrame();
    CloseMenus();
    layer_->EndFrame();
    EXPECT_NE(ImGui::GetTopMostPopupModal(), nullptr);
}

TEST(Motion, DependsOnTimeNotOnFrames) {
    ImGuiContext* previous = ImGui::GetCurrentContext();
    ImGuiContext* context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);
    const bool reduced = Motion::reduced;
    Motion::reduced = false;
    const auto run = [](int fps) {
        ImGui::GetIO().DeltaTime = 1.0f / static_cast<float>(fps);
        float value = 0.0f, most = 0.0f;
        Motion::Spring spring;
        for (int i = 0; i < fps / 10; ++i) {
            value = Motion::Approach(value, 1.0f, 20.0f);
            most = std::max(most, spring.Step(1.0f, 40.0f));
        }
        EXPECT_LE(most, 1.0f + 1e-4f);  // no swinging
        return glm::vec2(value, spring.value);
    };
    const glm::vec2 slow = run(30), fast = run(240);
    EXPECT_NEAR(slow.x, fast.x, 0.01f);
    EXPECT_NEAR(slow.y, fast.y, 0.01f);
    Motion::reduced = true;
    EXPECT_EQ(Motion::Approach(0.0f, 1.0f, 1.0f), 1.0f);
    Motion::reduced = reduced;
    ImGui::DestroyContext(context);
    ImGui::SetCurrentContext(previous);
}
