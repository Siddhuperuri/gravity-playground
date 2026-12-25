#include "rendering/TrailRenderer.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <cstddef>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
#include <iterator>
#include <unordered_set>

#include "rendering/GlCheck.hpp"
#include "rendering/Projection.hpp"

namespace gravity {
namespace {

struct TrailVertex {
    glm::vec3 viewPos;
    glm::vec4 color;
};

const Body* find(const std::vector<Body>& bodies, uint64_t id) {
    const auto it = std::find_if(bodies.begin(), bodies.end(), [id](const Body& b) { return b.id == id; });
    return it == bodies.end() ? nullptr : &*it;
}

}

TrailRenderer::TrailRenderer()
    : shader_(Shader::LoadFromFiles("trail.vert", "trail.frag")),
      vao_(GlHandle<GlObject::VertexArray>::Create()),
      vbo_(GlHandle<GlObject::Buffer>::Create()) {
    glBindVertexArray(vao_.id());
    glBindBuffer(GL_ARRAY_BUFFER, vbo_.id());
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(TrailVertex),
                          reinterpret_cast<const void*>(offsetof(TrailVertex, viewPos)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(TrailVertex),
                          reinterpret_cast<const void*>(offsetof(TrailVertex, color)));
    glBindVertexArray(0);
}

void TrailRenderer::SetReferenceBody(uint64_t referenceBodyId) {
    if (referenceBodyId == referenceBodyId_) return;
    referenceBodyId_ = referenceBodyId;
    Clear();
}

void TrailRenderer::CopyFrom(const TrailRenderer& other) {
    trails_ = other.trails_;
    referenceBodyId_ = other.referenceBodyId_;
    limit_ = other.limit_;
}

void TrailRenderer::Clear() { trails_.clear(); }

void TrailRenderer::SetLimit(std::size_t points) {
    if (points == limit_) return;
    limit_ = points;
    Clear();
}

void TrailRenderer::Remove(uint64_t bodyId) {
    if (bodyId != 0 && bodyId == referenceBodyId_) Clear();  // every trail is measured from it
    else trails_.erase(bodyId);
}

void TrailRenderer::Record(const std::vector<Body>& bodies, double minDistance) {
    const Body* reference = find(bodies, referenceBodyId_);
    if (!reference) SetReferenceBody(0);
    const glm::dvec3 origin = reference ? reference->position : glm::dvec3(0.0);
    for (const Body& body : bodies) {
        if (&body == reference || !body.affectsGravity) continue;
        const glm::dvec3 point = body.position - origin;
        Trail& trail = trails_[body.id];
        const bool full = trail.ring.size() == limit_;
        if (!trail.ring.empty()) {
            const glm::dvec3& last = full ? trail.ring[(trail.next + limit_ - 1) % limit_] : trail.ring.back();
            if (glm::length(point - last) < minDistance) continue;
        }
        if (full) {
            trail.ring[trail.next] = point;
            trail.next = (trail.next + 1) % limit_;
        } else {
            trail.ring.push_back(point);
        }
    }
}

std::vector<glm::dvec3> TrailRenderer::Points(uint64_t bodyId) const {
    const auto it = trails_.find(bodyId);
    if (it == trails_.end()) return {};
    std::vector<glm::dvec3> points = it->second.ring;
    std::rotate(points.begin(), points.begin() + static_cast<std::ptrdiff_t>(it->second.next), points.end());
    return points;
}

void TrailRenderer::Draw(const std::vector<Body>& bodies, const VisualsMap& visuals, const Camera3D& camera) {
    if (trails_.empty()) {
        if (!find(bodies, referenceBodyId_)) SetReferenceBody(0);
        return;
    }
    std::unordered_set<uint64_t> alive;
    for (const Body& body : bodies) alive.insert(body.id);
    if (referenceBodyId_ != 0 && !alive.count(referenceBodyId_)) SetReferenceBody(0);
    for (auto it = trails_.begin(); it != trails_.end();) it = alive.count(it->first) ? std::next(it) : trails_.erase(it);

    const Body* reference = find(bodies, referenceBodyId_);
    const glm::dvec3 origin = reference ? reference->position : glm::dvec3(0.0);
    std::vector<TrailVertex> vertices;
    std::vector<GLint> firsts;
    std::vector<GLsizei> counts;
    for (const Body& body : bodies) {
        const auto trail = trails_.find(body.id);
        if (trail == trails_.end()) continue;
        glm::dvec3 low = body.position - origin, high = low;
        for (const glm::dvec3& p : trail->second.ring) {
            low = glm::min(low, p);
            high = glm::max(high, p);
        }
        if (!camera.IsSphereVisible(origin + 0.5 * (low + high), 0.5 * glm::length(high - low), 0.0)) continue;
        std::vector<glm::dvec3> points = Points(body.id);
        points.push_back(body.position - origin);  // join the trail to the body
        const auto it = visuals.find(body.id);
        const glm::vec3 color = it != visuals.end() ? glm::vec3(it->second.color) : glm::vec3(0.6f);
        firsts.push_back(static_cast<GLint>(vertices.size()));
        counts.push_back(static_cast<GLsizei>(points.size()));
        for (std::size_t i = 0; i < points.size(); ++i) {
            const float age = static_cast<float>(i) / static_cast<float>(points.size() - 1);  // 0 is the oldest
            // Subtracts the camera in double, like everything else in world space.
            vertices.push_back({glm::vec3(camera.WorldToView(points[i] + origin)), glm::vec4(color, 0.75f * age)});
        }
    }
    if (vertices.empty()) return;

    glBindBuffer(GL_ARRAY_BUFFER, vbo_.id());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(TrailVertex)), vertices.data(),
                 GL_STREAM_DRAW);
    shader_.Use();
    SetProjection(shader_, camera);
    glEnable(GL_LINE_SMOOTH);
    glBindVertexArray(vao_.id());
    GL_DRAW(glMultiDrawArrays(GL_LINE_STRIP, firsts.data(), counts.data(), static_cast<GLsizei>(firsts.size())));
    glBindVertexArray(0);
    glDisable(GL_LINE_SMOOTH);
}

}
