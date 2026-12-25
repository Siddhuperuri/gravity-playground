#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/AppSettings.hpp"
#include "core/Window.hpp"
#include "rendering/SceneRenderer.hpp"
#include "rendering/Shader.hpp"
#include "ui/CommandBar.hpp"
#include "ui/ImGuiLayer.hpp"

namespace gravity {

// What happens between the double click and the workspace: the logo, then the real loading with its progress,
// then, the first time, the privacy policy and terms. Runs in the constructor and leaves everything ready:
// declare it before whatever uses shaders or models, and after the window.
class LaunchScreen {
public:
    // Without show, nothing is drawn or asked, and shaders and models load when they are first used.
    LaunchScreen(Window& window, ImGuiLayer& ui, AppSettings& settings, bool show);
    ~LaunchScreen();
    LaunchScreen(const LaunchScreen&) = delete;
    LaunchScreen& operator=(const LaunchScreen&) = delete;

    bool declined() const { return declined_; }  // or closed the window: the program should end

    std::shared_ptr<ModelRenderer> models;
    std::unique_ptr<SceneRenderer> renderer;

    // Afterwards, in every frame: the faint sky behind the panels, and the curtain that opens on the workspace.
    void DrawSky(float brightness) const;
    void DrawCurtain();  // before ImGui's frame ends

private:
    enum class Stage { Intro, Loading, Consent, Leaving, Done };
    struct Step {
        std::string name;
        std::function<bool()> ready;  // empty if it always is
        std::function<void()> work;
    };

    void plan();
    void load(double budgetMs);
    void frame();
    void draw();
    void drawMark(float form, float reveal);
    void drawProgress(float opacity);
    void drawConsent();
    void enter(Stage stage);

    Window& window_;
    ImGuiLayer& ui_;
    AppSettings& settings_;
    Shader sky_;
    GlHandle<GlObject::VertexArray> emptyVao_;
    WindowButtons buttons_;
    std::vector<Step> steps_;
    std::vector<std::string> modelFiles_;
    std::size_t done_ = 0, reading_ = 0;
    std::string quality_;
    Stage stage_ = Stage::Intro;
    float since_ = 0.0f;    // s in this stage
    float time_ = 0.0f, form_ = 0.0f, pulse_ = 0.0f, dark_ = 1.0f, shown_ = 0.0f, curtain_ = 0.0f, consent_ = 0.0f;
    bool hurry_ = false, declined_ = false, terms_ = false;
};

}
