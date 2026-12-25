#include "rendering/LensingPass.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <cmath>
#include <glm/vec4.hpp>

#include "rendering/CelestialOverlayRenderer.hpp"
#include "rendering/GlCheck.hpp"

namespace gravity {

std::vector<LensSource> BuildLensSources(const std::vector<Body>& bodies, const VisualsMap& visuals, const Camera3D& camera) {
    const glm::vec2 view(camera.viewportWidth, camera.viewportHeight);
    std::vector<LensSource> sources;
    for (const Body& body : bodies) {
        if (!body.isBlackHole) continue;
        const auto it = visuals.find(body.id);
        if (it != visuals.end() && it->second.isParticle) continue;
        const Camera3D::Point p = camera.Project(body.position);
        if (!p.inFront) continue;
        const float radius = std::max(static_cast<float>(body.radius * camera.zoom * p.scale), MinPixelRadius(CelestialType::BlackHole));
        const float einstein = 3.0f * radius;
        const glm::vec2 at = p.relPx;
        if (std::abs(at.x) > 0.5f * view.x + 3.0f * einstein || std::abs(at.y) > 0.5f * view.y + 3.0f * einstein) continue;
        sources.push_back({at / view + 0.5f, einstein / view.y, radius / view.y});
    }
    std::stable_sort(sources.begin(), sources.end(), [](const LensSource& a, const LensSource& b) {
        return a.schwarzschildRadiusUV > b.schwarzschildRadiusUV;
    });
    if (sources.size() > static_cast<std::size_t>(LensingPass::MAX_LENS_SOURCES)) {
        sources.resize(LensingPass::MAX_LENS_SOURCES);
    }
    return sources;
}

LensingPass::LensingPass()
    : shader_(Shader::LoadFromFiles("lensing.vert", "lensing.frag")),
      emptyVao_(GlHandle<GlObject::VertexArray>::Create()) {}

const Framebuffer& LensingPass::Apply(const Framebuffer& scene, const std::vector<LensSource>& sources) {
    if (sources.empty()) return scene;
    std::vector<glm::vec4> packed;
    for (const LensSource& s : sources) {
        if (packed.size() == static_cast<std::size_t>(MAX_LENS_SOURCES)) break;
        packed.emplace_back(s.screenUV, s.einsteinRadiusUV, s.schwarzschildRadiusUV);
    }
    target_.Resize(scene.width(), scene.height());
    target_.Bind();
    // Black holes are drawn on top later, but not in front of what hides them.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, scene.id());
    glBlitFramebuffer(0, 0, scene.width(), scene.height(), 0, 0, scene.width(), scene.height(), GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    target_.Bind();
    glDisable(GL_BLEND);
    shader_.Use();
    shader_.SetInt("uScene", 0);
    shader_.SetFloat("uAspect", static_cast<float>(scene.width()) / static_cast<float>(scene.height()));
    shader_.SetInt("uLensCount", static_cast<int>(packed.size()));
    shader_.SetVec4Array("uLenses", packed.data(), static_cast<int>(packed.size()));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene.colorTexture());
    glBindVertexArray(emptyVao_.id());
    GL_DRAW(glDrawArrays(GL_TRIANGLES, 0, 3));
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glEnable(GL_BLEND);
    return target_;
}

}
