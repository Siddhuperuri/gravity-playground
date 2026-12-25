#include "rendering/SceneRenderer.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <cmath>

#include "physics/Constants.hpp"
#include "rendering/GlCheck.hpp"

namespace gravity {
namespace {

// What is drawn: without hidden bodies, and at the size they were given for display. The simulation keeps its own.
bool needsCopy(const VisualsMap& visuals) {
    return std::any_of(visuals.begin(), visuals.end(), [](const auto& v) { return v.second.hidden || v.second.visualScale != 1.0f; });
}
std::vector<Body> shownBodies(const std::vector<Body>& bodies, const VisualsMap& visuals) {
    std::vector<Body> shown;
    shown.reserve(bodies.size());
    for (Body body : bodies) {
        const auto it = visuals.find(body.id);
        if (it != visuals.end()) {
            if (it->second.hidden) continue;
            body.radius *= it->second.visualScale;
        }
        shown.push_back(body);
    }
    return shown;
}

}

const Framebuffer& SceneRenderer::blur(const Framebuffer& scene, const Camera3D& camera, const RenderOptions& o) {
    if (!(o.blurPx > 0.05f)) return scene;
    blurred_.Resize(scene.width(), scene.height());
    blurred_.Bind();
    glDisable(GL_BLEND);
    blurShader_.Use();
    blurShader_.SetInt("uScene", 0);
    const glm::vec2 at = camera.WorldToScreen(o.focus), view(camera.viewportWidth, camera.viewportHeight);
    blurShader_.SetVec2("uFocus", {at.x / view.x, 1.0f - at.y / view.y});
    blurShader_.SetFloat("uAspect", view.x / view.y);
    blurShader_.SetFloat("uMaxBlur", o.blurPx / view.y);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene.colorTexture());
    glBindVertexArray(emptyVao_.id());
    GL_DRAW(glDrawArrays(GL_TRIANGLES, 0, 3));
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glEnable(GL_BLEND);
    return blurred_;
}

Camera3D ViewOf(const SceneCamera& camera, int width, int height) {
    Camera3D view;
    view.position = camera.position;
    view.rotation = camera.rotationDeg * PI / 180.0;
    view.elevation = camera.elevationDeg * PI / 180.0;
    view.perspective = camera.perspective;
    view.focalLengthMm = camera.focalLengthMm;
    view.viewportWidth = width;
    view.viewportHeight = height;
    view.zoom = height / camera.heightM * camera.focalLengthMm / 50.0;
    return view;
}

void SetFocus(const SceneCamera& camera, const Camera3D& view, RenderOptions& options) {
    options.focus = camera.position;
    // As with a real lens, a longer one and a smaller f-number blur more.
    const double lens = camera.focalLengthMm / 50.0;
    options.blurPx = camera.aperture > 0.0 ? static_cast<float>(std::min(0.03 * lens / camera.aperture, 0.03) * view.viewportHeight) : 0.0f;
}

void SetParticles(const AnimationClip& clip, double frame, RenderOptions& options) {
    options.particleSize = static_cast<float>(SceneValue(clip, Channel::ParticleSize, frame));
    options.particleGlow = static_cast<float>(SceneValue(clip, Channel::ParticleGlow, frame));
}

void SceneRenderer::Render(const std::vector<Body>& allBodies, const VisualsMap& visuals,
                           const std::vector<PhenomenonInstance>& phenomena, const Camera3D& camera, const RenderOptions& o,
                           TrailRenderer* trails, const Framebuffer& target) {
    if (o.measure && read_ < started_) {
        const GLuint oldest = timers_[read_ % timers_.size()].id();
        GLint ready = 0;
        glGetQueryObjectiv(oldest, GL_QUERY_RESULT_AVAILABLE, &ready);
        if (ready) {
            GLuint64 ns = 0;
            glGetQueryObjectui64v(oldest, GL_QUERY_RESULT, &ns);
            gpuMs_ = static_cast<double>(ns) / 1.0e6;
            ++read_;
        }
    }
    const bool timing = o.measure && started_ - read_ < timers_.size();
    if (timing) glBeginQuery(GL_TIME_ELAPSED, timers_[started_ % timers_.size()].id());

    std::vector<Body> copy;
    if (needsCopy(visuals)) copy = shownBodies(allBodies, visuals);
    const std::vector<Body>& bodies = copy.empty() && !needsCopy(visuals) ? allBodies : copy;

    const int width = static_cast<int>(std::lround(target.width() * o.renderScale));
    const int height = static_cast<int>(std::lround(target.height() * o.renderScale));
    scene_.Resize(width, height);
    if (o.msaaSamples > 0) multisampled_.Resize(width, height, o.msaaSamples);
    const Framebuffer& canvas = o.msaaSamples > 0 ? multisampled_ : scene_;
    canvas.Bind();
    glClearColor(0.02f, 0.02f, 0.05f, 1.0f);  // dark space
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    if (o.stars) stars_.Draw(camera, static_cast<float>(scene_.height()) / static_cast<float>(camera.viewportHeight));
    grid_.deform = o.warpGrid;
    models_->minRadiusPx = o.minModelRadiusPx;
    models_->textureBias = o.textureBias;
    models_->shadows = o.shadows;
    models_->particleSize = o.particleSize;
    models_->particleGlow = o.particleGlow;
    std::vector<LensSource> lenses;
    if (o.lensing) lenses = BuildLensSources(bodies, visuals, camera);
    // Black holes bend everything else, then are drawn on top, or they would distort their own picture.
    // shortcut: what passes in front of a hole is bent and hidden too; upgrade with a second picture of the foreground.
    std::vector<Body> holes, others;
    if (!lenses.empty()) for (const Body& b : bodies) (b.isBlackHole ? holes : others).push_back(b);

    // Only models leave depth. Everything else is blended and drawn after them.
    const auto depthTest = [](bool on) {
        if (on) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        glDepthFunc(on ? GL_LEQUAL : GL_LESS);
        glDepthMask(on ? GL_FALSE : GL_TRUE);
    };
    const std::vector<Body>& direct = lenses.empty() ? bodies : others;
    instances_.clear();
    models_->Draw(direct, visuals, camera, instances_);
    depthTest(true);
    if (o.grid) grid_.Draw(bodies, camera);
    if (o.trails && trails) trails->Draw(bodies, visuals, camera);
    overlays_.Draw(direct, visuals, camera);
    circles_.Draw(instances_, camera);
    phenomena_.Draw(phenomena, camera);
    depthTest(false);
    if (o.msaaSamples > 0) multisampled_.ResolveTo(scene_);
    const Framebuffer* finished = &scene_;
    if (!lenses.empty()) {
        finished = &lensing_.Apply(scene_, lenses);
        instances_.clear();
        models_->Draw(holes, visuals, camera, instances_);
        depthTest(true);
        overlays_.Draw(holes, visuals, camera);
        circles_.Draw(instances_, camera);
        depthTest(false);
    }
    const Framebuffer& sharp = blur(*finished, camera, o);
    bloom_.strength = o.bloomPasses > 0 ? 1.0f : 0.0f;
    bloom_.passes = o.bloomPasses;
    bloom_.toneMap = o.toneMap;
    bloom_.Render(sharp, target.id(), target.width(), target.height());

    if (timing) {
        glEndQuery(GL_TIME_ELAPSED);
        ++started_;
    }
}

}
