#include "rendering/GridRenderer.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <glm/geometric.hpp>

#include "physics/Constants.hpp"
#include "rendering/GlCheck.hpp"
#include "rendering/Projection.hpp"

namespace gravity {
namespace {

constexpr double kMinSpacingPx = 12.0;
constexpr float kWellPullPx = 40.0f;  // for the dominant body in view

struct GridLine {
    glm::vec2 from, to;  // pixels from the grid's centre, along x and y
    float alpha;
};

double viewDiagonal(const Camera3D& camera) {
    return std::hypot(static_cast<double>(camera.viewportWidth), static_cast<double>(camera.viewportHeight));
}

}

GridSpacing ComputeGridSpacing(double zoom) {
    const double step = std::pow(10.0, std::ceil(std::log10(kMinSpacingPx / zoom)));
    const double fade = std::log10(step * zoom / kMinSpacingPx);
    return {step, static_cast<float>(std::clamp(fade, 0.0, 1.0))};
}

// The real warp is far below a pixel, so the picture is exaggerated: the body that dominates the view
// always gets kWellPullPx, and the rest scale with their Schwarzschild radius relative to it.
std::vector<glm::vec4> ComputeGravityWells(const std::vector<Body>& bodies, const Camera3D& camera, const glm::dvec3& centre) {
    struct Candidate {
        glm::dvec2 relPx;
        double rs, weight;
    };
    const double diagonal = viewDiagonal(camera);
    std::vector<Candidate> candidates;
    for (const Body& b : bodies) {
        if (!b.affectsGravity || !(b.mass > 0.0)) continue;
        const glm::dvec3 offset = (b.position - centre) * camera.zoom;
        const glm::dvec2 relPx(offset);
        const double distance = glm::length(offset) / diagonal;  // bodies far above the grid hardly bend it
        if (!(distance < 3.0)) continue;  // too far away to bend anything visible
        const double rs = SchwarzschildRadius(b.mass);
        candidates.push_back({relPx, rs, rs * std::exp(-distance * distance)});
    }
    const auto heavier = [](const Candidate& a, const Candidate& b) { return a.weight > b.weight; };
    const std::size_t count = std::min<std::size_t>(candidates.size(), kMaxGravityWells);
    std::partial_sort(candidates.begin(), candidates.begin() + count, candidates.end(), heavier);

    std::vector<glm::vec4> wells;
    for (std::size_t i = 0; i < count; ++i) {
        const Candidate& w = candidates[i];
        const float pull = kWellPullPx * static_cast<float>(w.weight / candidates[0].weight);
        wells.emplace_back(glm::vec2(w.relPx), pull, static_cast<float>(w.rs * camera.zoom));
    }
    return wells;
}

GridRenderer::GridRenderer()
    : shader_(Shader::LoadFromFiles("grid.vert", "grid.frag")),
      vao_(GlHandle<GlObject::VertexArray>::Create()),
      lines_(GlHandle<GlObject::Buffer>::Create()) {
    glBindVertexArray(vao_.id());
    glBindBuffer(GL_ARRAY_BUFFER, lines_.id());
    const GLint components[] = {2, 2, 1};
    const std::size_t offsets[] = {offsetof(GridLine, from), offsetof(GridLine, to), offsetof(GridLine, alpha)};
    for (GLuint i = 0; i < 3; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, components[i], GL_FLOAT, GL_FALSE, sizeof(GridLine),
                              reinterpret_cast<const void*>(offsets[i]));
        glVertexAttribDivisor(i, 1);
    }
    glBindVertexArray(0);
}

void GridRenderer::Draw(const std::vector<Body>& bodies, const Camera3D& camera) {
    // The grid lies in the plane z = 0, centred on what the middle of the view shows of it.
    const glm::dvec3 toward = camera.Toward();
    glm::dvec3 centre = camera.position;
    if (centre.z != 0.0) {
        if (std::abs(toward.z) < 0.02) return;  // seen from the side, and not in the middle
        centre -= centre.z / toward.z * toward;
        centre.z = 0.0;
    }
    const Camera3D::Point middle = camera.Project(centre);
    if (!middle.inFront) return;
    std::vector<glm::vec4> wells;
    if (deform) wells = ComputeGravityWells(bodies, camera, centre);

    // Bent lines can be pulled in from outside the view, so cover a margin around it.
    const double margin = wells.empty() ? 1.0 : 200.0, slant = std::max(std::abs(toward.z), 0.25);
    const bool fromAbove = !camera.perspective && std::abs(toward.z) > 0.9999;
    glm::dvec2 half(0.5 * camera.viewportWidth + margin, 0.5 * camera.viewportHeight + margin);
    if (camera.rotation != 0.0 || camera.roll != 0.0) half = glm::dvec2(0.5 * viewDiagonal(camera) + margin);
    if (!fromAbove) half = glm::dvec2((viewDiagonal(camera) / slant + margin) / middle.scale);
    const GridSpacing spacing = ComputeGridSpacing(camera.zoom * (fromAbove ? 1.0 : slant * middle.scale));

    std::vector<GridLine> lines;
    for (int axis = 0; axis < 2; ++axis) {
        const float extent = static_cast<float>(half[1 - axis]);
        const double first = std::ceil((centre[axis] - half[axis] / camera.zoom) / spacing.step);
        const double last = std::floor((centre[axis] + half[axis] / camera.zoom) / spacing.step);
        const int count = static_cast<int>(last - first) + 1;
        for (int i = 0; i < count; ++i) {
            const double index = first + i;
            const float at = static_cast<float>((index * spacing.step - centre[axis]) * camera.zoom);
            const float alpha = std::fmod(index, 10.0) == 0.0 ? 1.0f : spacing.minorFade;
            if (axis == 0) {
                lines.push_back({{at, -extent}, {at, extent}, alpha});
            } else {
                lines.push_back({{-extent, at}, {extent, at}, alpha});
            }
        }
    }
    if (lines.empty()) return;

    // Straight lines need one segment; bent ones need a vertex every few pixels.
    const int segments = wells.empty() ? 1 : std::max(1, static_cast<int>(std::max(half.x, half.y) * middle.scale / 3.0));

    glBindBuffer(GL_ARRAY_BUFFER, lines_.id());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(lines.size() * sizeof(GridLine)), lines.data(),
                 GL_STREAM_DRAW);
    shader_.Use();
    SetProjection(shader_, camera);
    shader_.SetVec3("uOrigin", glm::vec3(camera.WorldToView(centre)));
    shader_.SetMat4("uAxes", glm::mat4(glm::mat3(camera.axes())));
    shader_.SetFloat("uFadePx", fromAbove ? 0.0f : static_cast<float>(half.x));
    shader_.SetVec4("uColor", color);
    shader_.SetInt("uSegments", segments);
    shader_.SetInt("uWellCount", static_cast<int>(wells.size()));
    shader_.SetFloat("uFalloffPx", static_cast<float>(0.15 * viewDiagonal(camera)));
    if (!wells.empty()) shader_.SetVec4Array("uWells", wells.data(), static_cast<int>(wells.size()));

    glEnable(GL_LINE_SMOOTH);
    glBindVertexArray(vao_.id());
    GL_DRAW(glDrawArraysInstanced(GL_LINE_STRIP, 0, segments + 1, static_cast<GLsizei>(lines.size())));
    glBindVertexArray(0);
    glDisable(GL_LINE_SMOOTH);
}

}
