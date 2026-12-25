#pragma once

#include <cstddef>
#include <cstdint>
#include <glm/vec3.hpp>
#include <unordered_map>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/Body.hpp"
#include "rendering/Camera3D.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

// Fading lines along the recent path of every body.
class TrailRenderer {
public:
    static constexpr std::size_t maxTrailPoints = 512;  // per body unless SetLimit says otherwise; the oldest are overwritten

    TrailRenderer();

    // Call after every physics step, so tight orbits stay round. Bodies that moved less than minDistance
    // metres since their last point are skipped, and so are test particles: hundreds of trails would only blur.
    void Record(const std::vector<Body>& bodies, double minDistance);

    // Trails then show motion as seen from this body; 0 means fixed space. A change restarts all trails.
    void SetReferenceBody(uint64_t referenceBodyId);
    uint64_t referenceBodyId() const { return referenceBodyId_; }

    void Remove(uint64_t bodyId);  // for a body that was moved by hand
    void CopyFrom(const TrailRenderer& other);  // the paths, not the settings
    void Clear();                  // for a new scene
    void SetLimit(std::size_t points);  // restarts all trails if it changes

    // Also forgets bodies that no longer exist.
    void Draw(const std::vector<Body>& bodies, const VisualsMap& visuals, const Camera3D& camera);

    // Oldest first, relative to the reference body. Empty if there is no trail.
    std::vector<glm::dvec3> Points(uint64_t bodyId) const;

private:
    struct Trail {
        std::vector<glm::dvec3> ring;  // m
        std::size_t next = 0;          // where the next point goes once the ring is full
    };

    std::unordered_map<uint64_t, Trail> trails_;
    uint64_t referenceBodyId_ = 0;
    std::size_t limit_ = maxTrailPoints;

    Shader shader_;
    GlHandle<GlObject::VertexArray> vao_;
    GlHandle<GlObject::Buffer> vbo_;
};

}
