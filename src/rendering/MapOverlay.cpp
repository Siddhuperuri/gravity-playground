#include "rendering/MapOverlay.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <utility>

#include "astronomy/OrbitalMechanics.hpp"
#include "physics/Constants.hpp"

namespace gravity {
namespace {

constexpr std::size_t kMostNames = 60, kMostOrbits = 40;  // the heaviest ones; more would cover the picture

struct Shown { const Body* body; const CelestialVisuals* looks; };
struct Box { glm::vec2 at, size; };

float radiusPx(const Shown& s, const Camera3D& camera, float scale) {
    return std::max(static_cast<float>(s.body->radius * s.looks->visualScale * camera.zoom * scale), MinPixelRadius(s.looks->type));
}

void addOrbit(const Shown& s, const PhysicsWorld& world, const Camera3D& camera, bool selected, MapOverlay& out) {
    if (s.body->isStatic) return;
    const Body* heaviest = FindDominantAttractor(*s.body, world);
    // Bodies of similar mass both move, so an ellipse around one of them would mislead.
    if (!heaviest || !(s.body->mass < 0.1 * heaviest->mass)) return;
    // Around a close pair of stars, the orbit is around their common centre.
    Body together = *heaviest;
    const double close = 0.4 * glm::length(s.body->position - heaviest->position);
    for (const Body& b : world.bodies) {
        if (b.id == heaviest->id || b.id == s.body->id || !b.affectsGravity || b.mass < 0.1 * heaviest->mass || glm::length(b.position - heaviest->position) > close) continue;
        const double share = b.mass / (together.mass + b.mass);
        together.position += share * (b.position - together.position);
        together.velocity += share * (b.velocity - together.velocity);
        together.mass += b.mass;
    }
    const Body* primary = &together;
    const OrbitalElements e = ComputeOrbitalElements(*s.body, *primary, world.gravityScale);
    if (!e.isBound || !(e.eccentricity < 0.999)) return;
    const double mu = G * world.gravityScale * (primary->mass + (s.body->affectsGravity ? s.body->mass : 0.0));
    const glm::dvec3 r = s.body->position - primary->position, v = s.body->velocity - primary->velocity, spin = glm::cross(r, v);
    if (!(glm::length(spin) > 0.0)) return;
    const Camera3D::Point centre = camera.Project(primary->position), here = camera.Project(s.body->position);
    if (centre.inFront && e.semiMajorAxisM * camera.zoom * centre.scale < 8.0) return;  // a dot around a dot

    const glm::dvec3 towards = e.eccentricity > 1.0e-6 ? glm::normalize(glm::cross(v, spin) / mu - r / e.distanceM) : r / e.distanceM;
    const double a = e.semiMajorAxisM, b = a * std::sqrt(1.0 - e.eccentricity * e.eccentricity);
    const glm::dvec3 across = glm::cross(glm::normalize(spin), towards);
    const double now = std::atan2(glm::dot(r, across) / b, glm::dot(r, towards) / a + e.eccentricity);
    const float hole = radiusPx(s, camera, here.scale) + 2.0f;  // the line stops at the body instead of crossing it
    const glm::vec2 bodyAt = camera.ToScreen(here);
    const float reach = 2.0f * static_cast<float>(camera.viewportWidth + camera.viewportHeight);

    glm::vec4 color = glm::mix(s.looks->color, glm::vec4(0.75f, 0.82f, 0.95f, 1.0f), 0.5f);
    const float brightest = std::max({color.r, color.g, color.b, 1.0f});  // glowing colours exceed 1
    color = glm::vec4(glm::vec3(color) / brightest, selected ? 0.9f : 0.38f);
    MapOverlay::Path path{s.body->id, {}, color, selected ? 2.0f : 1.2f};
    const auto finish = [&] {
        if (path.points.size() > 1) out.paths.push_back(path);
        path.points.clear();
    };
    static constexpr int kHalf = 128;
    for (int i = -kHalf; i <= kHalf; ++i) {
        // Closest together at the body, so that the line still meets it when it fills the view.
        const double u = static_cast<double>(i) / kHalf, angle = now + PI * u * u * u;
        const Camera3D::Point p = camera.Project(primary->position + a * (std::cos(angle) - e.eccentricity) * towards + b * std::sin(angle) * across);
        const glm::vec2 at = camera.ToScreen(p);
        const bool far = !(std::abs(at.x) < reach && std::abs(at.y) < reach);  // floats get too coarse to draw there
        if (!p.inFront || far || (here.inFront && glm::length(at - bodyAt) < hole)) finish();
        else path.points.push_back(at);
    }
    finish();
}

void addName(const Shown& s, const Camera3D& camera, float textHeight, std::vector<Box>& taken, MapOverlay& out) {
    const Camera3D::Point p = camera.Project(s.body->position);
    const std::string name = ShortName(s.looks->name);
    if (!p.inFront || name.empty()) return;
    const glm::vec2 at = camera.ToScreen(p), view(camera.viewportWidth, camera.viewportHeight);
    if (at.x < 0.0f || at.y < 0.0f || at.x > view.x || at.y > view.y) return;
    const float gap = radiusPx(s, camera, p.scale) + 5.0f;
    const glm::vec2 size(0.55f * textHeight * static_cast<float>(name.size()), textHeight);
    for (const glm::vec2 corner : {glm::vec2(gap, -0.5f * size.y), glm::vec2(-gap - size.x, -0.5f * size.y),
                                   glm::vec2(-0.5f * size.x, -gap - size.y), glm::vec2(-0.5f * size.x, gap)}) {
        const glm::vec2 from = at + corner;
        if (from.x < 0.0f || from.y < 0.0f || from.x + size.x > view.x || from.y + size.y > view.y) continue;
        const bool covered = std::any_of(taken.begin(), taken.end(), [&](const Box& b) {
            return from.x < b.at.x + b.size.x && b.at.x < from.x + size.x && from.y < b.at.y + b.size.y && b.at.y < from.y + size.y;
        });
        if (covered) continue;
        taken.push_back({from, size});
        out.labels.push_back({s.body->id, from, name});
        return;
    }
}

}

std::string ShortName(const std::string& name) {
    static constexpr std::size_t kLongest = 28;
    std::string line = name.substr(0, name.find_first_of("\r\n"));
    if (line.size() <= kLongest) return line;
    std::size_t end = kLongest;
    while (end > 0 && (static_cast<unsigned char>(line[end]) & 0xC0) == 0x80) --end;  // not inside a UTF-8 character
    return line.substr(0, end) + "...";
}

MapOverlay BuildMapOverlay(const PhysicsWorld& world, const VisualsMap& visuals, const Camera3D& camera,
                           bool names, bool orbits, uint64_t selectedId, float textHeight) {
    MapOverlay out;
    if (!names && !orbits) return out;
    std::vector<Shown> shown;
    for (const Body& b : world.bodies) {
        const auto it = visuals.find(b.id);
        if (it != visuals.end() && !it->second.hidden && (!it->second.isParticle || b.id == selectedId)) shown.push_back({&b, &it->second});
    }
    const std::size_t kept = std::min(shown.size(), kMostNames);
    std::partial_sort(shown.begin(), shown.begin() + static_cast<std::ptrdiff_t>(kept), shown.end(), [selectedId](const Shown& a, const Shown& b) {
        if ((a.body->id == selectedId) != (b.body->id == selectedId)) return a.body->id == selectedId;
        return a.body->mass > b.body->mass;
    });
    shown.resize(kept);
    if (orbits) {
        for (std::size_t i = 0; i < std::min(kept, kMostOrbits); ++i) addOrbit(shown[i], world, camera, shown[i].body->id == selectedId, out);
    }
    if (!names) return out;
    const float right = static_cast<float>(camera.viewportWidth);  // the view's name and the axes are there
    std::vector<Box> taken{{{right - 9.0f * textHeight, 0.0f}, {9.0f * textHeight, 2.0f * textHeight}},
                           {{right - 5.0f * textHeight, 0.0f}, {5.0f * textHeight, 7.0f * textHeight}}};
    for (const Shown& s : shown) {  // names never cover a body
        const Camera3D::Point p = camera.Project(s.body->position);
        const float r = radiusPx(s, camera, p.scale);
        if (p.inFront && r < 0.25f * static_cast<float>(camera.viewportHeight)) taken.push_back({camera.ToScreen(p) - glm::vec2(r), glm::vec2(2.0f * r)});
        if (!p.inFront || s.body->id != selectedId) continue;
        const float edge = 0.75f * (r + 5.0f);  // where the selection writes its own name
        taken.push_back({camera.ToScreen(p) + glm::vec2(edge + 4.0f, edge), {0.55f * textHeight * static_cast<float>(ShortName(s.looks->name).size()), textHeight}});
    }
    for (const Shown& s : shown) if (s.body->id != selectedId) addName(s, camera, textHeight, taken, out);
    return out;
}

}
