#include "astronomy/WhatIf.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <iterator>

#include "astronomy/ObjectCatalog.hpp"
#include "physics/Constants.hpp"

namespace gravity {
namespace {

// The heaviest body, or the second heaviest.
const Body* heavy(const PhysicsWorld& world, bool second) {
    const Body *first = nullptr, *next = nullptr;
    for (const Body& b : world.bodies) {
        if (!b.affectsGravity) continue;
        if (!first || b.mass > first->mass) next = first, first = &b;
        else if (!next || b.mass > next->mass) next = &b;
    }
    return second ? next : first;
}

const CelestialVisuals* looks(const Body* body, const VisualsMap& visuals) {
    const auto it = body ? visuals.find(body->id) : visuals.end();
    return it == visuals.end() ? nullptr : &it->second;
}

std::string nameOf(const CelestialVisuals& v) {
    const bool article = v.name == "Sun" || v.name == "Moon" || v.name == "Earth";
    return article ? "the " + v.name : v.name;
}

// Turns a body into something else at the same place, under the same name.
void become(Body& body, CelestialVisuals& v, const ObjectPreset& preset, double mass, double density) {
    const CelestialVisuals old = v;
    v = ObjectCatalog::MakeVisuals(preset, body.id);
    v.name = old.name;
    v.group = old.group;
    v.parentId = old.parentId;
    v.modelingKind = ModelingKind::Approximate;
    body.isBlackHole = preset.type == CelestialType::BlackHole;
    body.density = density;
    SetMass(body, mass);
}

}

std::string WhatIfText(WhatIf what, const PhysicsWorld& world, const VisualsMap& visuals) {
    const bool second = what == WhatIf::SecondStar;
    const Body* body = heavy(world, second);
    const CelestialVisuals* v = looks(body, visuals);
    if (!v || v->isParticle || v->locked || world.bodies.size() < 2) return "";
    const double suns = body->mass / SOLAR_MASS;
    switch (what) {
        case WhatIf::Vanish: return nameOf(*v) + " vanished";
        case WhatIf::BlackHole: return v->type == CelestialType::BlackHole ? "" : nameOf(*v) + " became a black hole";
        case WhatIf::TwiceAsHeavy: return nameOf(*v) + " were twice as heavy";
        case WhatIf::HalfAsHeavy: return nameOf(*v) + " were half as heavy";
        case WhatIf::SecondStar: return suns < 0.01 && suns > 1.0e-5 ? nameOf(*v) + " became a star" : "";
        case WhatIf::PassingStar: return suns > 0.05 && suns < 100.0 ? "another star flew past" : "";
        case WhatIf::Stop: return "every orbit stopped";
        case WhatIf::Backwards: return "time ran backwards";
        default: return "";
    }
}

const char* WhatIfHint(WhatIf what) {
    static constexpr const char* kHints[] = {
        "Everything flies on in a straight line. Moons stay with their planets.",
        "It keeps its mass, so no orbit changes. Only the light goes out.",
        "Orbits become narrow ellipses that dip far inwards.",
        "Round orbits are now just fast enough to escape. Some planets may leave for good.",
        "A red dwarf with 0.3 times the mass of the Sun. The neighbours will not like it.",
        "Half as heavy as the biggest body, coming in from the lower left.",
        "Nothing holds anything up any more. Watch it fall.",
        "Every velocity turns round, and everything retraces its path."};
    static_assert(std::size(kHints) == static_cast<std::size_t>(WhatIf::Count), "one hint each");
    return kHints[static_cast<int>(what)];
}

void RunWhatIf(WhatIf what, PhysicsWorld& world, VisualsMap& visuals, double viewRadiusM) {
    if (WhatIfText(what, world, visuals).empty()) return;
    const uint64_t id = heavy(world, what == WhatIf::SecondStar)->id;
    Body& body = *world.FindBody(id);
    CelestialVisuals& v = visuals.at(id);
    world.accelerationsStale = true;
    switch (what) {
        case WhatIf::Vanish:
            world.RemoveBody(id);
            visuals.erase(id);
            break;
        case WhatIf::BlackHole: become(body, v, *ObjectCatalog::Find("Stellar Black Hole"), body.mass, body.density); break;
        case WhatIf::TwiceAsHeavy: SetMass(body, 2.0 * body.mass); break;
        case WhatIf::HalfAsHeavy: SetMass(body, 0.5 * body.mass); break;
        case WhatIf::SecondStar: {
            const ObjectPreset star = ObjectCatalog::MainSequenceStar(0.3);
            become(body, v, star, star.massKg, star.densityKgM3);
            break;
        }
        case WhatIf::PassingStar: {
            ObjectPreset star = ObjectCatalog::MainSequenceStar(0.5 * body.mass / SOLAR_MASS);
            star.name = "Passing star";
            const glm::dvec3 away(-1.3 * viewRadiusM, -0.7 * viewRadiusM, 0.0);
            const double escape = std::sqrt(2.0 * G * world.gravityScale * (body.mass + star.massKg) / glm::length(away));
            const Body b = ObjectCatalog::MakeBody(star, body.position + away, body.velocity + glm::dvec3(1.4 * escape, 0.0, 0.0));
            const uint64_t added = world.AddBody(b);  // body is no longer valid
            visuals[added] = ObjectCatalog::MakeVisuals(star, added);
            break;
        }
        case WhatIf::Stop: {
            const glm::dvec3 still = body.velocity;
            for (Body& b : world.bodies) b.velocity = still;
            break;
        }
        case WhatIf::Backwards:
            for (Body& b : world.bodies) b.velocity = -b.velocity;
            break;
        default: break;
    }
}

}
