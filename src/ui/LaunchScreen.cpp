#include "ui/LaunchScreen.hpp"

#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>

#include "astronomy/ObjectCatalog.hpp"
#include "physics/Constants.hpp"
#include "rendering/GlCheck.hpp"
#include "ui/Emblem.hpp"
#include "ui/LegalText.hpp"
#include "ui/Motion.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

constexpr float kIntro = 3.1f, kLeaving = 0.32f, kCurtain = 0.55f;  // s
constexpr ImU32 kVoid = IM_COL32(4, 6, 12, 255);

struct Program { const char *vertex, *fragment; };
constexpr Program kPrograms[] = {
    {"circle.vert", "circle.frag"}, {"trail.vert", "trail.frag"}, {"grid.vert", "grid.frag"}, {"overlay.vert", "overlay.frag"},
    {"phenomenon.vert", "phenomenon.frag"}, {"lensing.vert", "lensing.frag"}, {"fullscreen.vert", "starfield.frag"}, {"fullscreen.vert", "dof.frag"},
    {"fullscreen.vert", "bloom_bright.frag"}, {"fullscreen.vert", "bloom_blur.frag"}, {"fullscreen.vert", "bloom_composite.frag"}, {"fullscreen.vert", "accumulate.frag"}};

float part(float time, float from, float length) { return std::clamp((time - from) / length, 0.0f, 1.0f); }

}

LaunchScreen::LaunchScreen(Window& window, ImGuiLayer& ui, AppSettings& settings, bool show)
    : window_(window), ui_(ui), settings_(settings), sky_(Shader::LoadFromFiles("fullscreen.vert", "launch.frag")),
      emptyVao_(GlHandle<GlObject::VertexArray>::Create()) {
    glfwSetWindowSizeLimits(window.handle(), 1000, 640, GLFW_DONT_CARE, GLFW_DONT_CARE);
    ui.SetMotion(settings.animations);
    models = std::make_shared<ModelRenderer>();
    if (!show) {
        renderer = std::make_unique<SceneRenderer>(models);
        stage_ = Stage::Done;
        return;
    }
    curtain_ = 1.0f;
    ui.SetLook(settings.theme, settings.uiScale);
    window.setVSync(true);
    plan();
    enter(settings.intro && !Motion::reduced ? Stage::Intro : Stage::Loading);
    window.whileDragged = [this] { frame(); };
    while (stage_ != Stage::Done && !declined_) {
        window.pollEvents();
        if (window.shouldClose()) declined_ = true;
        if (glfwGetWindowAttrib(window.handle(), GLFW_ICONIFIED)) {
            glfwWaitEventsTimeout(0.015);
            load(8.0);
            continue;
        }
        frame();
        // The logo moves smoothly because only other threads work meanwhile.
        if (stage_ != Stage::Intro) load(6.0);
    }
    window.whileDragged = nullptr;
    if (declined_) glfwHideWindow(window.handle());
}

LaunchScreen::~LaunchScreen() { Shader::ForgetPrepared(); }

void LaunchScreen::enter(Stage stage) {
    stage_ = stage;
    since_ = 0.0f;
}

void LaunchScreen::plan() {
    for (const Program& p : kPrograms) steps_.push_back({std::string("Compiling ") + p.fragment, {}, [p] { Shader::Prepare(p.vertex, p.fragment); }});
    for (const ObjectPreset& preset : ObjectCatalog::All()) {
        const CelestialVisuals look = ObjectCatalog::MakeVisuals(preset, 0);
        if (look.modelPath.empty() || std::find(modelFiles_.begin(), modelFiles_.end(), look.modelPath) != modelFiles_.end()) continue;
        modelFiles_.push_back(look.modelPath);
        steps_.push_back({"Loading " + preset.name, [this, file = look.modelPath] { return models->ready(file); }, [this, look] { models->Preload(look); }});
    }
    steps_.push_back({"Setting up the renderer", {}, [this] { renderer = std::make_unique<SceneRenderer>(models); }});
    // One picture with everything in it, at the chosen quality. Graphics drivers finish their work only when
    // something is drawn, and this way it is not the first picture that the user waits for.
    steps_.push_back({"Checking the picture quality", {}, [this] {
        std::vector<Body> bodies;
        VisualsMap looks;
        double x = -1.0e10;
        for (const char* name : {"Sun", "Earth", "Comet 67P", "Stellar Black Hole"}) {
            const ObjectPreset* preset = ObjectCatalog::Find(name);
            if (!preset) continue;
            Body body = ObjectCatalog::MakeBody(*preset, {x += 4.0e9, 0.0, 0.0});
            body.id = bodies.size() + 1;
            looks[body.id] = ObjectCatalog::MakeVisuals(*preset, body.id);
            bodies.push_back(body);
        }
        const QualityProfile& q = ProfileOf(settings_.quality);
        RenderOptions options;
        options.msaaSamples = q.msaaSamples;
        options.bloomPasses = q.bloomPasses;
        options.lensing = q.lensing;
        options.shadows = q.shadows;
        options.renderScale = q.renderScale;
        options.measure = false;
        options.blurPx = 2.0f;
        Camera3D camera;
        const glm::ivec2 size = window_.framebufferSize();
        camera.viewportWidth = std::max(size.x, 64);
        camera.viewportHeight = std::max(size.y, 64);
        camera.zoom = camera.viewportHeight / 2.0e10;
        Framebuffer target(false);
        target.Resize(camera.viewportWidth, camera.viewportHeight);
        renderer->Render(bodies, looks, {}, camera, options, nullptr, target);
        glFinish();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        GLint most = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &most);
        const int samples = std::min(q.msaaSamples, static_cast<int>(most));
        quality_ = std::string(kQualityNames[static_cast<int>(settings_.quality)]) + " quality" + (samples ? ", " + std::to_string(samples) + "x antialiasing" : "") +
                   (q.bloomPasses ? ", HDR glow" : "") + (q.lensing ? ", lensing" : "") + (q.shadows ? ", shadows" : "");
        if (const GLenum error = glGetError(); error != GL_NO_ERROR) quality_ = "OpenGL reported error " + std::to_string(error) + ". The picture may have flaws.";
    }});
}

void LaunchScreen::load(double budgetMs) {
    const auto start = std::chrono::steady_clock::now();
    while (done_ < steps_.size() && (!steps_[done_].ready || steps_[done_].ready())) {
        steps_[done_].work();
        ++done_;
        if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() > budgetMs) return;
    }
}

void LaunchScreen::frame() {
    // Three at a time: each needs a lot of memory while it is being read.
    while (reading_ < modelFiles_.size()) {
        std::size_t busy = 0;
        for (std::size_t i = 0; i < reading_; ++i) busy += !models->ready(modelFiles_[i]);
        if (busy >= 3) break;
        models->Prepare(modelFiles_[reading_++]);
    }
    ui_.BeginFrame();
    draw();
    ui_.EndFrame([this] { DrawSky(1.0f); });
    window_.swapBuffers();
}

void LaunchScreen::draw() {
    const float dt = Motion::Delta();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 screen = io.DisplaySize;
    const float bar = std::round(2.618f * ImGui::GetFontSize());
    since_ += dt;
    time_ += dt;
    const bool anyKey = io.InputQueueCharacters.Size > 0 || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || (ImGui::IsMouseClicked(0) && io.MousePos.y > bar);
    if (stage_ == Stage::Intro) {
        if (anyKey) hurry_ = true;
        if (since_ > kIntro || hurry_) enter(Stage::Loading);
    } else if (stage_ == Stage::Loading) {
        if (anyKey) hurry_ = true;
        const float real = static_cast<float>(done_) / static_cast<float>(steps_.size());
        // Never ahead of the truth, and not faster than an eye can follow.
        shown_ = Motion::reduced || hurry_ ? real : std::min(real, shown_ + 1.5f * dt);
        if (shown_ >= 1.0f && (since_ > 0.5f || hurry_ || Motion::reduced)) enter(settings_.acceptedLegal < kLegalVersion ? Stage::Consent : Stage::Leaving);
    } else if (stage_ == Stage::Leaving && (since_ > kLeaving || Motion::reduced)) {
        enter(Stage::Done);
    }
    const bool intro = stage_ == Stage::Intro;
    form_ = intro ? Motion::EaseInOut(part(since_, 0.15f, 1.9f)) : Motion::Approach(form_, 1.0f, 5.0f);
    dark_ = intro ? 1.0f - Motion::EaseOut(part(since_, 0.0f, 0.7f)) : stage_ == Stage::Leaving ? Motion::EaseInOut(part(since_, 0.0f, kLeaving)) : Motion::Approach(dark_, 0.0f, 9.0f);
    const float reveal = intro ? part(since_, 1.35f, 1.15f) : 1.0f;
    pulse_ = intro ? std::exp(-std::pow((since_ - 2.62f) / 0.11f, 2.0f)) + 0.6f * std::exp(-std::pow((since_ - 2.88f) / 0.12f, 2.0f)) : 0.7f * Motion::Heartbeat(time_);
    consent_ = Motion::Approach(consent_, stage_ == Stage::Consent ? 1.0f : 0.0f, 9.0f);

    drawMark(form_, reveal);
    if (stage_ != Stage::Intro) drawProgress(stage_ == Stage::Loading ? Motion::EaseOut(part(since_, 0.0f, 0.35f)) : 1.0f - consent_);
    if (stage_ == Stage::Consent) drawConsent();
    if (dark_ > 0.0f) ImGui::GetForegroundDrawList()->AddRectFilled({0.0f, 0.0f}, screen, Fade(kVoid, dark_));

    const WindowButtons::Press press = buttons_.Draw(bar, window_.maximized());
    if (press == WindowButtons::Press::Minimize) window_.minimize();
    if (press == WindowButtons::Press::Maximize) window_.toggleMaximized();
    if (press == WindowButtons::Press::Close) declined_ = true;
    Caption caption;
    caption.height = bar;
    buttons_.Reserve(caption);
    window_.setCaption(std::move(caption));
}

// The rings that fall in, the mark in the middle of the singularity, and the name.
void LaunchScreen::drawMark(float form, float reveal) {
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float unit = 0.25f * std::min(screen.x, screen.y);
    const ImVec2 c(0.5f * screen.x, 0.44f * screen.y);
    const float veil = 1.0f - 0.75f * consent_;
    for (int i = 0; i < 6; ++i) {
        const float k = static_cast<float>(i), in = Motion::EaseInOut(part(form, 0.05f * k, 0.72f)), gone = part(form, 0.55f + 0.05f * k, 0.3f);
        const float opacity = std::min(3.0f * form, 1.0f) * (1.0f - gone) * 0.75f;
        if (opacity <= 0.01f) continue;
        const float a = unit * (3.4f - 0.25f * k - (2.35f - 0.12f * k) * in), b = a * (0.24f + 0.05f * k), tilt = -0.32f + 0.32f * k * (1.0f - in), turn = time_ * (1.1f + 0.35f * k) + 2.1f * k;
        const ImU32 color = i % 3 == 0 ? IM_COL32(0xFF, 0xB5, 0x47, 255) : i % 3 == 1 ? IM_COL32(0x5F, 0xE1, 0xFF, 255) : IM_COL32(0xB7, 0xA2, 0xFF, 255);
        list.AddEllipse(c, {a, b}, Fade(color, 0.28f * opacity), tilt, 96, 1.2f);
        // A body on it, with the light it leaves behind.
        const auto place = [&](float angle) {
            const float x = a * std::cos(angle), y = b * std::sin(angle);
            return ImVec2(c.x + x * std::cos(tilt) - y * std::sin(tilt), c.y + x * std::sin(tilt) + y * std::cos(tilt));
        };
        for (int s = 0; s < 22; ++s) {
            const float back = 0.045f * static_cast<float>(s);
            list.AddLine(place(turn - back), place(turn - back - 0.05f), Fade(color, opacity * std::pow(1.0f - static_cast<float>(s) / 22.0f, 2.0f)), 2.6f * (1.0f - 0.03f * static_cast<float>(s)));
        }
        DrawGlow(list, place(turn), 13.0f, Fade(color, 0.6f * opacity));
        list.AddCircleFilled(place(turn), 3.0f, Fade(IM_COL32_WHITE, opacity));
    }
    DrawEmblem(list, c, 0.58f * unit, Motion::EaseInOut(reveal), pulse_, veil);

    const float text = Motion::EaseOut(part(reveal, 0.35f, 0.65f));
    if (text <= 0.0f) return;
    ImFont* font = DisplayFont();
    const float size = std::max(0.27f * unit, 1.4f * ImGui::GetFontSize()), gap = size * (0.2f + 0.5f * (1.0f - text));
    const float width = SpacedText(nullptr, font, size, {}, 0, "GRAVITY PLAYGROUND", gap);
    SpacedText(&list, font, size, {c.x - 0.5f * width, c.y + 1.28f * unit}, Fade(Blend(IM_COL32(0xE8, 0xF0, 0xFA, 255), IM_COL32_WHITE, pulse_), text * (1.0f - consent_)), "GRAVITY PLAYGROUND", gap);
}

void LaunchScreen::drawProgress(float opacity) {
    if (opacity <= 0.01f) return;
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float em = ImGui::GetFontSize(), unit = 0.25f * std::min(screen.x, screen.y), half = 1.1f * unit, y = 0.44f * screen.y + 1.28f * unit + std::max(0.27f * unit, 1.4f * em) + 1.6f * em;
    const float x = 0.5f * screen.x, end = x - half + 2.0f * half * shown_;
    const ImU32 accent = IM_COL32(0x5F, 0xE1, 0xFF, 255), bright = IM_COL32(0xE8, 0xF0, 0xFA, 255), quiet = IM_COL32(0x9F, 0xB0, 0xC9, 255);
    list.AddRectFilled({x - half, y}, {x + half, y + 3.0f}, Fade(accent, 0.16f * opacity), 1.5f);
    if (shown_ > 0.0f) {
        list.AddRectFilled({x - half, y}, {end, y + 3.0f}, Fade(accent, opacity), 1.5f);
        DrawGlow(list, {end, y + 1.5f}, 1.1f * em, Fade(accent, (0.35f + 0.35f * pulse_) * opacity));
    }
    // Around the singularity the same, for the corner of the eye.
    const ImVec2 c(x, 0.44f * screen.y);
    list.PathArcTo(c, 0.44f * unit, -0.5f * 3.14159f, (2.0f * shown_ - 0.5f) * 3.14159f, 64);
    list.PathStroke(Fade(accent, 0.75f * opacity), 0, 1.6f);
    const std::size_t at = std::min(static_cast<std::size_t>(shown_ * static_cast<float>(steps_.size())), done_);
    const bool ready = at >= steps_.size();
    const std::string left = ready ? quality_ : steps_[at].name, right = std::to_string(at) + " / " + std::to_string(steps_.size());
    list.AddText({x - half, y + 0.7f * em}, Fade(bright, opacity), left.c_str());
    if (!ready) list.AddText({x + half - ImGui::CalcTextSize(right.c_str()).x, y + 0.7f * em}, Fade(quiet, opacity), right.c_str());
}

void LaunchScreen::drawConsent() {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float em = ImGui::GetFontSize(), width = std::min(42.0f * em, 0.92f * screen.x), height = std::min(width / 1.618f + 4.0f * em, 0.86f * screen.y);
    ImGui::SetNextWindowPos({0.5f * screen.x, 0.52f * screen.y}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({width, height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {1.6f * em, 1.2f * em});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.7f * em);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_PopupBg));
    ImGui::SetNextWindowBgAlpha(0.9f);
    ImGui::Begin("##consent", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetWindowPos();
    const ImU32 rim = Fade(IM_COL32_WHITE, 0.16f);
    list.AddRectFilledMultiColor({at.x + 0.12f * width, at.y + 1.0f}, {at.x + 0.5f * width, at.y + 2.0f}, 0, rim, rim, 0);
    list.AddRectFilledMultiColor({at.x + 0.5f * width, at.y + 1.0f}, {at.x + 0.88f * width, at.y + 2.0f}, rim, 0, 0, rim);

    ImGui::PushFont(DisplayFont(), 1.45f * ImGui::GetStyle().FontSizeBase);
    ImGui::TextUnformatted("Before you enter");
    ImGui::PopFont();
    ImGui::TextWrapped("%s", settings_.acceptedLegal > 0 ? "The privacy policy or the terms have changed. Please read them and agree to go on."
                                                         : "Please read the privacy policy and the terms of service. In short: everything stays on your computer.");
    ImGui::Spacing();
    if (ImGui::BeginTabBar("legal")) {
        if (ImGui::BeginTabItem("Privacy Policy")) terms_ = false, ImGui::EndTabItem();
        if (ImGui::BeginTabItem("Terms of Service")) terms_ = true, ImGui::EndTabItem();
        SlidingUnderline();
        ImGui::EndTabBar();
    }
    const float buttons = 2.4f * em;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.8f * em, 0.7f * em});
    ImGui::BeginChild(terms_ ? "terms" : "privacy", {0.0f, -buttons - 2.0f * ImGui::GetStyle().ItemSpacing.y}, ImGuiChildFlags_Borders);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(terms_ ? kTermsOfService : kPrivacyPolicy);
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::Dummy({0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const bool agree = Button("I Agree & Enter Observatory", {16.0f * em, buttons});
    ImGui::PopStyleColor();
    ImGui::SetItemDefaultFocus();
    ImGui::SameLine();
    if (Button("Decline & Exit", {0.0f, buttons})) declined_ = true;
    ImGui::End();
    if (!agree) return;
    settings_.acceptedLegal = kLegalVersion;
    enter(Stage::Leaving);
}

void LaunchScreen::DrawSky(float brightness) const {
    const glm::ivec2 size = window_.framebufferSize();
    const bool launching = stage_ != Stage::Done;
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, size.x, size.y);
    sky_.Use();
    sky_.SetVec2("uSize", size);
    sky_.SetVec2("uCentre", {0.5f * size.x, 0.56f * size.y});
    sky_.SetFloat("uUnit", 0.25f * std::min(size.x, size.y));
    sky_.SetFloat("uTime", Motion::reduced ? 0.0f : static_cast<float>(std::fmod(ImGui::GetTime(), 3600.0)));
    sky_.SetFloat("uForm", launching ? form_ * (1.0f - 0.6f * consent_) : 0.0f);
    sky_.SetFloat("uPulse", launching ? pulse_ : 0.0f);
    sky_.SetFloat("uSky", brightness);
    glBindVertexArray(emptyVao_.id());
    GL_DRAW(glDrawArrays(GL_TRIANGLES, 0, 3));
    glBindVertexArray(0);
    glEnable(GL_BLEND);
}

void LaunchScreen::DrawCurtain() {
    if (curtain_ <= 0.0f) return;
    curtain_ = Motion::reduced ? 0.0f : std::max(curtain_ - Motion::Delta() / kCurtain, 0.0f);
    ImGui::GetForegroundDrawList()->AddRectFilled({0.0f, 0.0f}, ImGui::GetIO().DisplaySize, Fade(kVoid, Motion::EaseInOut(curtain_)));
}

}
