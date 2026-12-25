#include "rendering/CelestialOverlayRenderer.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <glm/geometric.hpp>

#include "astronomy/Random.hpp"
#include "physics/Constants.hpp"
#include "rendering/GlCheck.hpp"

namespace gravity {
namespace {

// Points away from the nearest star. Length and brightness fall with distance from it, ending near 6 AU,
// where sunlight no longer boils off much ice. Every star is treated as being as bright as the Sun.
bool buildCometTail(const Body& comet, const std::vector<const Body*>& stars, const Camera3D& camera, double pxPerMetre,
                    double viewDiagonal, OverlayInstance& out) {
    const Body* nearest = NearestStar(comet.position, stars);
    if (!nearest) return false;
    const double nearestDistance = glm::length(comet.position - nearest->position);
    const double distanceAu = nearestDistance / AU;
    if (!(nearestDistance > 0.0) || distanceAu >= 6.0) return false;

    const glm::dvec3 away = (comet.position - nearest->position) / nearestDistance * camera.axes();  // as seen
    const float activity = static_cast<float>(1.0 - std::clamp((distanceAu - 2.0) / 4.0, 0.0, 1.0));
    const double lengthM = std::min(0.4 * AU / std::max(distanceAu, 0.4), AU);
    out.halfSizePx = static_cast<float>(std::clamp(lengthM * pxPerMetre * std::hypot(away.x, away.y), 30.0, viewDiagonal));
    out.angle = static_cast<float>(std::atan2(away.y, away.x));
    // Up close the haze would flood the view and hide the nucleus.
    out.color.a *= activity * std::min(1.0f, 25.0f / out.radiusPx);

    // Dust trails behind the orbital motion, so it bends to the opposite side.
    const glm::dvec3 velocity = (comet.velocity - nearest->velocity) * camera.axes();
    const double sideways = away.x * velocity.y - away.y * velocity.x;
    const double speed = glm::length(velocity);
    out.param = speed > 0.0 ? static_cast<float>(-0.3 * sideways / speed) : 0.0f;
    return true;
}

void attribute(GLuint index, GLint components, std::size_t offset) {
    glEnableVertexAttribArray(index);
    glVertexAttribPointer(index, components, GL_FLOAT, GL_FALSE, sizeof(OverlayInstance),
                          reinterpret_cast<const void*>(offset));
    glVertexAttribDivisor(index, 1);
}

}

std::vector<OverlayInstance> BuildOverlays(const std::vector<Body>& bodies, const VisualsMap& visuals,
                                           const Camera3D& camera) {
    const double diagonal = std::hypot(static_cast<double>(camera.viewportWidth), static_cast<double>(camera.viewportHeight));
    const std::vector<const Body*> stars = LuminousStars(bodies, visuals);

    std::vector<OverlayInstance> overlays;
    for (const Body& body : bodies) {
        const auto it = visuals.find(body.id);
        if (it == visuals.end() || it->second.isParticle) continue;
        const CelestialVisuals& v = it->second;

        const Camera3D::Point p = camera.Project(body.position);
        if (!p.inFront) continue;
        const float radius = std::max(static_cast<float>(body.radius * camera.zoom * p.scale), MinPixelRadius(v.type));
        // Beams and magnetic axes turn in the xy plane and look shorter when they point at the viewer.
        const glm::dvec3 axis = glm::dvec3(std::cos(v.spinAngleRad), std::sin(v.spinAngleRad), 0.0) * camera.axes();
        const float share = std::max(static_cast<float>(std::hypot(axis.x, axis.y)), 0.25f);
        const float turn = static_cast<float>(std::atan2(axis.y, axis.x)), flat = v.spinAngleRad - static_cast<float>(camera.rotation + camera.roll);
        OverlayInstance o{p.relPx, 0.0f, radius, flat, 0.0f, v.color, 0.0f, camera.Depth(p.z + body.radius * camera.zoom)};
        switch (v.type) {
            case CelestialType::Nebula:
                o.kind = OverlayInstance::Nebula;
                o.halfSizePx = std::max(radius, 60.0f);
                o.param = static_cast<float>(body.id % 97);
                // Fade out when zoomed far inside, where it would only tint the whole screen.
                o.color.a *= std::min(1.0f, static_cast<float>(4.0 * diagonal) / o.halfSizePx);
                break;
            case CelestialType::Comet:
                o.kind = OverlayInstance::CometTail;
                if (!buildCometTail(body, stars, camera, camera.zoom * p.scale, diagonal, o)) continue;
                break;
            case CelestialType::Pulsar:
                o.kind = OverlayInstance::PulsarBeams;
                o.halfSizePx = std::max(14.0f * radius, 90.0f) * share;
                o.angle = turn;
                break;
            case CelestialType::Magnetar:
                o.kind = OverlayInstance::MagneticField;
                o.halfSizePx = 10.0f * radius;
                o.angle = turn;
                break;
            case CelestialType::BlackHole:
                o.kind = OverlayInstance::BlackHole;
                o.halfSizePx = 5.0f * radius;
                break;
            default: continue;
        }
        // The quad may be turned, so its corners reach further than its half size.
        if (camera.IsSphereVisible(body.position, 0.0, 1.5 * o.halfSizePx)) overlays.push_back(o);
    }
    // Nebulae go behind everything else, then from far to near.
    std::stable_sort(overlays.begin(), overlays.end(), [](const OverlayInstance& a, const OverlayInstance& b) {
        const bool nebulaA = a.kind == OverlayInstance::Nebula, nebulaB = b.kind == OverlayInstance::Nebula;
        return nebulaA != nebulaB ? nebulaA : a.depth > b.depth;
    });
    return overlays;
}

CelestialOverlayRenderer::CelestialOverlayRenderer()
    : shader_(Shader::LoadFromFiles("overlay.vert", "overlay.frag")),
      vao_(GlHandle<GlObject::VertexArray>::Create()),
      quad_(GlHandle<GlObject::Buffer>::Create()),
      instances_(GlHandle<GlObject::Buffer>::Create()),
      noise_(GlHandle<GlObject::Texture>::Create()) {
    static constexpr int kNoiseSize = 256;
    Random random(1);
    std::vector<unsigned char> noise(kNoiseSize * kNoiseSize);
    for (unsigned char& value : noise) value = static_cast<unsigned char>(random.Uniform(0.0, 256.0));
    glBindTexture(GL_TEXTURE_2D, noise_.id());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kNoiseSize, kNoiseSize, 0, GL_RED, GL_UNSIGNED_BYTE, noise.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);  // the default expects mipmaps
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);

    glBindVertexArray(vao_.id());
    const float corners[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    glBindBuffer(GL_ARRAY_BUFFER, quad_.id());
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    glBindBuffer(GL_ARRAY_BUFFER, instances_.id());
    attribute(1, 2, offsetof(OverlayInstance, relPosPx));
    attribute(2, 1, offsetof(OverlayInstance, halfSizePx));
    attribute(3, 1, offsetof(OverlayInstance, radiusPx));
    attribute(4, 1, offsetof(OverlayInstance, angle));
    attribute(5, 1, offsetof(OverlayInstance, kind));
    attribute(6, 4, offsetof(OverlayInstance, color));
    attribute(7, 1, offsetof(OverlayInstance, param));
    attribute(8, 1, offsetof(OverlayInstance, depth));
    glBindVertexArray(0);
}

void CelestialOverlayRenderer::Draw(const std::vector<Body>& bodies, const VisualsMap& visuals,
                                    const Camera3D& camera) {
    const std::vector<OverlayInstance> overlays = BuildOverlays(bodies, visuals, camera);
    if (overlays.empty()) return;

    glBindBuffer(GL_ARRAY_BUFFER, instances_.id());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(overlays.size() * sizeof(OverlayInstance)),
                 overlays.data(), GL_STREAM_DRAW);
    shader_.Use();
    shader_.SetMat4("uProjection", camera.GetProjection());
    shader_.SetInt("uNoise", 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, noise_.id());

    // Premultiplied alpha lets one draw call both add light and, for black holes, block it.
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(vao_.id());
    GL_DRAW(glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(overlays.size())));
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

}
