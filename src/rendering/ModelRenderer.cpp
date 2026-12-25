#include "rendering/ModelRenderer.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <utility>

#include "core/AssetPaths.hpp"
#include "rendering/CelestialOverlayRenderer.hpp"
#include "rendering/GlCheck.hpp"
#include "rendering/Projection.hpp"

namespace gravity {
namespace {

struct Item {
    std::shared_ptr<Model3D> model;
    glm::mat4 transform;
    glm::vec3 light;
    bool starlit;  // otherwise light is only the viewer's
    bool emissive;
    float glow;
    float lightIntensity;
    const CelestialVisuals* look;
    glm::vec4 sphere;  // centre and radius of the body, view pixels
    glm::vec3 depthFit;
};

// Bodies whose shadow could fall on this one. shortcut: only bodies drawn as models cast shadows, and their edges
// do not soften with distance; upgrade if eclipses have to be measured.
std::vector<glm::vec4> shadowCasters(const std::vector<Item>& items, const Item& lit) {
    std::vector<glm::vec4> casters;
    const glm::vec3 centre(lit.sphere), toLight = lit.light - centre;
    const float distance = glm::length(toLight);
    if (!lit.starlit || !(distance > 0.0f)) return casters;
    const glm::vec3 along = toLight / distance;
    for (const Item& other : items) {
        if (&other == &lit || other.emissive) continue;
        const glm::vec3 offset = glm::vec3(other.sphere) - centre;
        const float ahead = glm::dot(offset, along), aside = glm::length(offset - ahead * along);
        if (ahead <= 0.0f || ahead >= distance || aside > 2.5f * lit.sphere.w + other.sphere.w) continue;  // 2.5 for rings
        casters.push_back(other.sphere);
        if (casters.size() == 8) break;
    }
    return casters;
}

glm::mat4 modelTransform(glm::vec3 viewPos, const Camera3D& camera, const CelestialVisuals& v, float scalePx) {
    glm::mat4 m = glm::translate(glm::mat4(1.0f), viewPos) * glm::mat4(glm::transpose(glm::mat3(camera.axes())));
    m = glm::rotate(m, glm::radians(v.poleAzimuthDeg), glm::vec3(0.0f, 0.0f, 1.0f));
    // Models have their axis along y. Without a tilt it points along z, away from the plane of the orbits.
    m = glm::rotate(m, glm::radians(v.axialTiltDeg + 90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    m = glm::rotate(m, v.spinAngleRad, glm::vec3(0.0f, 1.0f, 0.0f));
    return glm::scale(m, scalePx * glm::vec3(v.stretch.x, v.stretch.z, v.stretch.y));  // the model's y is its pole
}

}

ModelRenderer::ModelRenderer()
    : shader_(Shader::LoadFromFiles("model3d.vert", "model3d.frag")), folder_(ResolveAssetPath("models")) {}

std::shared_ptr<Model3D> ModelRenderer::load(const std::string& modelPath) {
    if (modelPath.empty()) return nullptr;
    return models_.GetOrLoad(folder_ / std::filesystem::u8path(modelPath));
}

void ModelRenderer::Preload(const CelestialVisuals& visuals) { load(visuals.modelPath); }

void ModelRenderer::Draw(const std::vector<Body>& bodies, const VisualsMap& visuals, const Camera3D& camera,
                         std::vector<CircleInstance>& circles) {
    const std::vector<const Body*> stars = LuminousStars(bodies, visuals);
    std::vector<Item> items;
    std::vector<std::pair<double, CircleInstance>> found;  // with their distance
    for (const Body& body : bodies) {
        const Camera3D::Point p = camera.Project(body.position);
        const auto it = visuals.find(body.id);
        if (it == visuals.end()) {  // collision debris
            const CircleInstance debris = MakeCircleInstance(body, camera, {0.6f, 0.6f, 0.6f, 1.0f});
            if (p.inFront && camera.IsSphereVisible(body.position, 0.0, debris.radiusPx)) found.emplace_back(p.z, debris);
            continue;
        }
        const CelestialVisuals& v = it->second;
        CircleInstance circle = MakeCircleInstance(body, camera, v.color, v.glowIntensity,
                                                   v.isParticle ? 1.2f : MinPixelRadius(v.type));
        if (v.isParticle) {
            circle.radiusPx *= particleSize;
            circle.glowIntensity *= particleGlow;
        }
        const float real = static_cast<float>(body.radius * camera.zoom);
        // Right above a large body its centre can be beside the viewer.
        const float radius = p.inFront ? circle.radiusPx : 1.0e6f;
        const float reach = std::max({v.stretch.x, v.stretch.y, v.stretch.z, 1.0f}) / v.modelBodyFraction;
        const bool visible = p.inFront ? camera.IsSphereVisible(body.position, 0.0, radius * reach)
                                       : camera.IsSphereVisible(body.position, body.radius * reach, 0.0);
        if (!visible) continue;

        if (radius >= minRadiusPx && !v.modelPath.empty()) {
            if (auto model = load(v.modelPath)) {
                const glm::vec3 centre(camera.WorldToView(body.position));
                const float size = p.inFront ? radius / p.scale : real, scale = size / v.modelBodyFraction;
                const Body* star = NearestStar(body.position, stars);
                const bool starlit = star && star->position != body.position;
                // Without a star, light the body from the viewer's side.
                const glm::vec3 light = starlit ? glm::vec3(camera.WorldToView(star->position)) : centre + glm::vec3(0.0f, 0.0f, 1.0e3f * scale);
                const glm::vec3 fit = size > 1.01f * real ? glm::vec3(centre.z, real / size, real) : glm::vec3(0.0f, 1.0f, 0.0f);
                const auto lamp = starlit ? visuals.find(star->id) : visuals.end();
                items.push_back({std::move(model), modelTransform(centre, camera, v, scale), light, starlit, IsLuminousStar(v.type),
                                 v.glowIntensity, lamp != visuals.end() ? lamp->second.lightIntensity : 1.0f, &v, {centre, size}, fit});
                circle.color.a *= 1.0f - std::clamp((radius / minRadiusPx - 1.0f) /
                                                        (kFullModelRadiusPx / kMinModelRadiusPx - 1.0f), 0.0f, 1.0f);
            }
        }
        if (p.inFront && (DrawsAsCircle(v.type) || v.isParticle) && circle.color.a > 0.0f) found.emplace_back(p.z, circle);
    }
    // From far to near, because circles blend.
    const auto further = [](const auto& a, const auto& b) { return a.first < b.first; };
    if (!std::is_sorted(found.begin(), found.end(), further)) std::stable_sort(found.begin(), found.end(), further);
    for (const auto& circle : found) circles.push_back(circle.second);
    if (items.empty()) return;

    shader_.Use();
    SetProjection(shader_, camera);
    shader_.SetInt("uBaseColorMap", 0);
    shader_.SetFloat("uTextureBias", textureBias);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_DEPTH_TEST);

    // See-through parts, such as rings, go last and leave no depth, so they never hide what is behind them.
    for (const bool blended : {false, true}) {
        glDepthMask(blended ? GL_FALSE : GL_TRUE);
        for (const Item& item : items) {
            shader_.SetMat4("uModel", item.transform);
            shader_.SetVec3("uDepthFit", item.depthFit);
            shader_.SetVec3("uPrimaryLightPos", item.light);
            shader_.SetBool("uIsEmissive", item.emissive);
            shader_.SetFloat("uGlowIntensity", item.glow);
            shader_.SetFloat("uLightIntensity", item.lightIntensity);
            shader_.SetVec4("uTint", {glm::vec3(item.look->color), item.look->tint});
            shader_.SetFloat("uEmission", item.look->emission);
            shader_.SetVec3("uStretch", {item.look->stretch.x, item.look->stretch.z, item.look->stretch.y});
            const std::vector<glm::vec4> blockers = shadows && !item.emissive ? shadowCasters(items, item) : std::vector<glm::vec4>();
            shader_.SetInt("uBlockerCount", static_cast<int>(blockers.size()));
            if (!blockers.empty()) shader_.SetVec4Array("uBlockers", blockers.data(), static_cast<int>(blockers.size()));
            for (const MeshPrimitive& mesh : item.model->primitives()) {
                if ((mesh.alphaMode == AlphaMode::Blend) != blended) continue;
                if (mesh.doubleSided) glDisable(GL_CULL_FACE);
                else glEnable(GL_CULL_FACE);
                shader_.SetVec4("uBaseColorFactor", mesh.baseColorFactor);
                shader_.SetInt("uAlphaMode", static_cast<int>(mesh.alphaMode));
                shader_.SetFloat("uAlphaCutoff", mesh.alphaCutoff);
                glBindTexture(GL_TEXTURE_2D, mesh.baseColorTex);
                glBindVertexArray(mesh.vao.id());
                GL_DRAW(glDrawElements(GL_TRIANGLES, mesh.indexCount, mesh.indexType, nullptr));
            }
        }
    }
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
}

}
