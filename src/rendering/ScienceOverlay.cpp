#include "rendering/ScienceOverlay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <glm/geometric.hpp>
#include <limits>
#include <set>

#include "astronomy/GravityField.hpp"
#include "astronomy/OrbitalMechanics.hpp"

namespace gravity {
namespace {

constexpr glm::vec4 kAcceleration{1.0f, 0.72f, 0.30f, 1.0f}, kForce{1.0f, 0.47f, 0.60f, 1.0f}, kField{0.45f, 0.80f, 0.95f, 1.0f},
    kPotential{0.72f, 0.62f, 1.0f, 0.75f}, kEscape{0.90f, 0.93f, 1.0f, 1.0f}, kHill{0.45f, 0.90f, 0.60f, 0.9f},
    kRoche{1.0f, 0.50f, 0.40f, 0.9f}, kLagrange{1.0f, 0.90f, 0.40f, 1.0f};
constexpr std::size_t kMostBodies = 200;  // the heaviest ones; more would cover the picture

std::string number(const char* format, double value) {
    char text[96];
    std::snprintf(text, sizeof(text), format, value);
    return text;
}

class Builder {
public:
    Builder(const PhysicsWorld& world, const VisualsMap& visuals, const Camera3D& camera, const ScienceOptions& options, uint64_t selectedId)
        : world_(world), visuals_(visuals), camera_(camera), options_(options), selectedId_(selectedId),
          view_(camera.viewportWidth, camera.viewportHeight) {
        boxes_.push_back({{view_.x - 150.0f, 0.0f}, {150.0f, 125.0f}});  // the axes are there
        for (const Body& b : world.bodies) {
            const auto it = visuals.find(b.id);
            if (it == visuals.end() || (!it->second.hidden && !it->second.isParticle)) shown_.push_back({&b, nullptr});
        }
        const std::size_t kept = std::min(shown_.size(), kMostBodies);  // the selected one first, so that its labels win
        std::partial_sort(shown_.begin(), shown_.begin() + static_cast<std::ptrdiff_t>(kept), shown_.end(), [&](const Shown& a, const Shown& b) {
            if ((a.body->id == selectedId) != (b.body->id == selectedId)) return a.body->id == selectedId;
            return a.body->mass > b.body->mass;
        });
        shown_.resize(kept);
        if (on(Science::EscapeVelocity) || on(Science::HillSpheres) || on(Science::RocheLimits) || on(Science::LagrangePoints)) {
            for (Shown& s : shown_) s.primary = FindDominantAttractor(*s.body, world);
        }
    }

    ScienceOverlay Build() {
        // The most important labels first, because later ones give way.
        if (on(Science::LagrangePoints)) lagrangePoints();
        if (on(Science::Field)) field();
        if (on(Science::HillSpheres)) hillSpheres();
        if (on(Science::RocheLimits)) rocheLimits();
        if (on(Science::Force)) arrows(true);
        if (on(Science::Acceleration)) arrows(false);
        if (on(Science::EscapeVelocity)) escapeVelocities();
        if (on(Science::Potential)) potential();
        return std::move(out_);
    }

private:
    struct Shown { const Body* body; const Body* primary; };

    bool on(Science s) const { return options_[s]; }
    std::string nameOf(const Body& b) const {
        const auto it = visuals_.find(b.id);
        return it != visuals_.end() ? it->second.name : "Debris";
    }
    bool isInView(glm::vec2 p, float margin = 0.0f) const {
        return p.x >= -margin && p.y >= -margin && p.x <= view_.x + margin && p.y <= view_.y + margin;
    }
    // Leaves out a label that would cover an earlier one, or come closer to it than the gap.
    bool label(glm::vec2 at, std::string text, const glm::vec4& color, float gap = 0.0f) {
        const glm::vec2 size(8.0f * static_cast<float>(text.size()), 18.0f + gap);
        if (!isInView(at)) return false;
        at.x = std::max(std::min(at.x, view_.x - size.x - 6.0f), 0.0f);
        for (const Box& b : boxes_) {
            if (at.x < b.at.x + b.size.x && b.at.x < at.x + size.x && at.y < b.at.y + b.size.y && b.at.y < at.y + size.y) return false;
        }
        boxes_.push_back({at, size});
        out_.labels.push_back({at, std::move(text), glm::vec4(glm::vec3(color), 1.0f)});
        return true;
    }

    // Lengths follow the logarithm, because pulls differ by many powers of ten.
    static float lengthOf(double value, double strongest, float shortest, float longest) {
        return shortest + (longest - shortest) * static_cast<float>(std::clamp(1.0 + std::log10(value / strongest) / 6.0, 0.0, 1.0));
    }
    // False if it points at the viewer or away.
    bool arrow(glm::vec2 from, const glm::dvec3& way, float length, const glm::vec4& color, float width, glm::vec2* tip = nullptr) {
        const glm::dvec3 seen = glm::normalize(way) * camera_.axes();
        const glm::vec2 along(seen.x, -seen.y);  // shorter if it points at the viewer
        if (glm::length(along) * length < 4.0f) return false;
        out_.lines.push_back({from, from + length * along, color, width, true});
        if (tip) *tip = from + length * along;
        return true;
    }

    void arrows(bool force) {
        std::vector<glm::dvec3> pulls;
        double strongest = 0.0;
        for (const Shown& s : shown_) {
            pulls.push_back(FieldAt(world_, s.body->position, s.body->id).acceleration * (force ? s.body->mass : 1.0));
            strongest = std::max(strongest, glm::length(pulls.back()));
        }
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            const Camera3D::Point p = camera_.Project(shown_[i].body->position);
            const double size = glm::length(pulls[i]);
            const glm::vec2 at = camera_.ToScreen(p);
            if (!p.inFront || !(size > 0.0) || !isInView(at)) continue;
            glm::vec2 tip;  // both point the same way, so force is the wider one below
            if (!arrow(at, pulls[i], lengthOf(size, strongest, 18.0f, force ? 86.0f : 64.0f), force ? kForce : kAcceleration, force ? 4.5f : 2.0f, &tip)) continue;
            label(tip + glm::vec2(6.0f, force ? 4.0f : -18.0f), number(force ? "F %.3g N" : "a %.3g m/s\u00b2", size), force ? kForce : kAcceleration);
        }
    }

    // Places in the horizontal plane through the pivot, or facing the viewer where that plane is seen from its edge.
    bool facesViewer() const { return std::abs(camera_.Toward().z) < 0.15; }
    bool place(glm::vec2 screen, glm::dvec3& out) const {
        out = facesViewer() ? camera_.ScreenToWorld(screen) : camera_.ScreenToPlane(screen, camera_.position.z);
        const Camera3D::Point p = camera_.Project(out);
        return p.inFront && p.scale > 0.02f && glm::length(camera_.ToScreen(p) - screen) < 1.0f && (facesViewer() || std::abs(out.z - camera_.position.z) <= 1.0e-9 * std::abs(camera_.position.z));
    }
    const char* planeName() const { return facesViewer() ? "in the plane of the view" : "in the horizontal plane"; }

    void field() {
        std::vector<glm::dvec3> places;
        std::vector<glm::vec2> screens;
        const float step = std::max(56.0f, std::sqrt(view_.x * view_.y / 1200.0f));
        for (float y = 0.5f * step; y < view_.y; y += step) {
            for (float x = 0.5f * step; x < view_.x; x += step) {
                glm::dvec3 p;
                if (!place({x, y}, p)) continue;
                places.push_back(p);
                screens.push_back({x, y});
            }
        }
        const std::vector<FieldSample> samples = FieldAt(world_, places);
        double strongest = 0.0;
        for (const FieldSample& s : samples) strongest = std::max(strongest, glm::length(s.acceleration));
        if (!(strongest > 0.0)) return;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const double size = glm::length(samples[i].acceleration);
            if (!(size > 0.0)) continue;
            glm::vec4 color = kField;
            color.a = lengthOf(size, strongest, 0.35f, 1.0f);
            arrow(screens[i], samples[i].acceleration, lengthOf(size, strongest, 12.0f, 40.0f), color, 1.5f);
        }
        label({12.0f, 10.0f}, std::string("Gravitational field ") + planeName() + number(", up to %.3g m/s\u00b2", strongest), kField);
    }

    // Lines of equal potential, at even steps of its logarithm.
    void potential() {
        const double work = static_cast<double>(view_.x) * view_.y * static_cast<double>(std::max<std::size_t>(world_.bodies.size(), 1));
        const float cell = static_cast<float>(std::max(10.0, std::sqrt(work / 3.0e6)));  // coarser with thousands of bodies
        const int columns = static_cast<int>(std::ceil(view_.x / cell)) + 1, rows = static_cast<int>(std::ceil(view_.y / cell)) + 1;
        std::vector<glm::dvec3> places(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows));
        std::vector<char> valid(places.size());
        const auto index = [columns](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(x); };
        const auto screen = [cell](int x, int y) { return glm::vec2(x, y) * cell; };
        for (int y = 0; y < rows; ++y) for (int x = 0; x < columns; ++x) valid[index(x, y)] = place(screen(x, y), places[index(x, y)]);
        const std::vector<FieldSample> samples = FieldAt(world_, places);
        std::vector<double> values(samples.size()), sorted;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            values[i] = std::log10(-samples[i].potential);
            valid[i] = valid[i] && std::isfinite(values[i]);
            if (valid[i]) sorted.push_back(values[i]);
        }
        if (sorted.empty()) return;
        label({12.0f, 30.0f}, std::string("Gravitational potential ") + planeName(), kPotential);
        std::sort(sorted.begin(), sorted.end());
        const double range = sorted[sorted.size() - 1 - sorted.size() / 100] - sorted[sorted.size() / 100];  // without the spikes at bodies
        double step = 1.0;
        for (const double s : {0.5, 0.2, 0.1, 0.05, 0.02, 0.01, 0.005}) if (range / s <= 16.0) step = s;
        std::set<int> labelled;
        const auto crossing = [&](std::size_t a, std::size_t b, glm::vec2 pa, glm::vec2 pb, double level, glm::vec2& at) {
            if ((values[a] < level) == (values[b] < level)) return false;
            at = pa + static_cast<float>((level - values[a]) / (values[b] - values[a])) * (pb - pa);
            return true;
        };
        const auto triangle = [&](const std::size_t (&i)[3], const glm::vec2 (&p)[3]) {
            if (!valid[i[0]] || !valid[i[1]] || !valid[i[2]]) return;
            const double low = std::min({values[i[0]], values[i[1]], values[i[2]]}), high = std::max({values[i[0]], values[i[1]], values[i[2]]});
            const int first = static_cast<int>(std::ceil(low / step)), last = std::min(static_cast<int>(std::floor(high / step)), first + 7);
            for (int k = first; k <= last; ++k) {
                glm::vec2 ends[3];
                int found = 0;
                for (int side = 0; side < 3; ++side) {
                    const int next = (side + 1) % 3;
                    if (crossing(i[side], i[next], p[side], p[next], k * step, ends[found])) ++found;
                }
                if (found < 2) continue;
                out_.lines.push_back({ends[0], ends[1], kPotential, 1.0f, false});
                if (ends[0].x > 0.35f * view_.x && ends[0].y > 40.0f && ends[0].x < view_.x - 90.0f && !labelled.count(k)) {
                    const std::size_t before = out_.labels.size();
                    label(ends[0], number("%.3g MJ/kg", -std::pow(10.0, k * step) / 1.0e6), kPotential, 22.0f);
                    if (out_.labels.size() > before) labelled.insert(k);
                }
            }
        };
        for (int y = 0; y + 1 < rows; ++y) {
            for (int x = 0; x + 1 < columns; ++x) {
                const std::size_t a = index(x, y), b = index(x + 1, y), c = index(x, y + 1), d = index(x + 1, y + 1);
                const glm::vec2 pa = screen(x, y), pb = screen(x + 1, y), pc = screen(x, y + 1), pd = screen(x + 1, y + 1);
                triangle({a, b, c}, {pa, pb, pc});
                triangle({b, d, c}, {pb, pd, pc});
            }
        }
    }

    void ring(const Body& around, double radiusM, const std::string& text, const glm::vec4& color, bool dashed, float labelAngle) {
        const Camera3D::Point p = camera_.Project(around.position);
        if (!p.inFront || !(radiusM > around.radius)) return;
        const float radius = static_cast<float>(radiusM * camera_.zoom * p.scale);
        const glm::vec2 centre = camera_.ToScreen(p);
        if (radius < 8.0f || radius > 3.0f * (view_.x + view_.y) || !isInView(centre, radius)) return;
        out_.rings.push_back({centre, radius, color, dashed});
        for (const float turn : {0.0f, 0.6f, -0.6f, 1.6f, 3.1f}) {  // the first place that is free
            if (label(centre + (radius + 4.0f) * glm::vec2(std::cos(labelAngle + turn), std::sin(labelAngle + turn)), text, color)) break;
        }
    }

    void hillSpheres() {
        for (const Shown& s : shown_) {
            if (!s.primary || !s.body->affectsGravity) continue;
            const double r = HillRadius(*s.body, *s.primary, world_.gravityScale);
            ring(*s.body, r, "Hill sphere of " + nameOf(*s.body) + number(", %.3g km", r / 1000.0), kHill, false, -0.8f);
        }
    }

    // Around each primary, for the selected body if it is a satellite, or else for the nearest one.
    void rocheLimits() {
        std::set<uint64_t> done;
        for (const Shown& s : shown_) {
            if (!s.primary || !done.insert(s.primary->id).second) continue;
            const Body* satellite = s.body;
            for (const Shown& other : shown_) {
                if (other.primary != s.primary || satellite->id == selectedId_) continue;
                if (other.body->id == selectedId_ || glm::length(other.body->position - s.primary->position) < glm::length(satellite->position - s.primary->position)) satellite = other.body;
            }
            const double r = RocheLimit(*s.primary, satellite->density);
            ring(*s.primary, r, "Roche limit for " + nameOf(*satellite) + number(", %.3g km", r / 1000.0), kRoche, true, 0.8f);
        }
    }

    void lagrangePoints() {
        const auto it = std::find_if(shown_.begin(), shown_.end(), [](const Shown& s) { return s.primary != nullptr && s.body->mass > 0.0; });  // the selected one or the heaviest
        if (it == shown_.end()) return;
        const LagrangePoints l = ComputeLagrangePoints(*it->primary, *it->body);
        label({12.0f, 50.0f}, "Lagrange points of " + nameOf(*it->primary) + " and " + nameOf(*it->body), kLagrange);
        for (int i = 0; i < 5; ++i) {
            const Camera3D::Point p = camera_.Project(l.points[static_cast<std::size_t>(i)]);
            const glm::vec2 at = camera_.ToScreen(p);
            if (!p.inFront || !isInView(at)) continue;
            out_.lines.push_back({at - glm::vec2(6.0f, 0.0f), at + glm::vec2(6.0f, 0.0f), kLagrange, 2.0f, false});
            out_.lines.push_back({at - glm::vec2(0.0f, 6.0f), at + glm::vec2(0.0f, 6.0f), kLagrange, 2.0f, false});
            label(at + glm::vec2(8.0f, i == 0 ? -22.0f : 4.0f), "L" + std::to_string(i + 1) + (i >= 3 && l.triangularStable ? " (stable)" : ""), kLagrange);
        }
    }

    void escapeVelocities() {
        for (const Shown& s : shown_) {
            const Camera3D::Point p = camera_.Project(s.body->position);
            if (!p.inFront) continue;
            std::string text;
            if (s.primary) {
                const OrbitalElements e = ComputeOrbitalElements(*s.body, *s.primary, world_.gravityScale);
                text = number("escape %.3g km/s, ", e.escapeVelocityMs / 1000.0) + number(e.isBound ? "now %.3g" : "now %.3g: escaping", e.speedMs / 1000.0);
            } else if (s.body->radius > 0.0) {
                text = number("escape from surface %.3g km/s", std::sqrt(2.0 * G * world_.gravityScale * s.body->mass / s.body->radius) / 1000.0);
            }
            label(camera_.ToScreen(p) + glm::vec2(10.0f, -26.0f), text, kEscape);
        }
    }

    struct Box { glm::vec2 at, size; };
    const PhysicsWorld& world_;
    const VisualsMap& visuals_;
    const Camera3D& camera_;
    const ScienceOptions& options_;
    uint64_t selectedId_;
    glm::vec2 view_;
    std::vector<Shown> shown_;
    std::vector<Box> boxes_;
    ScienceOverlay out_;
};

}

ScienceOverlay BuildScienceOverlay(const PhysicsWorld& world, const VisualsMap& visuals, const Camera3D& camera,
                                   const ScienceOptions& options, uint64_t selectedId) {
    return Builder(world, visuals, camera, options, selectedId).Build();
}

}
