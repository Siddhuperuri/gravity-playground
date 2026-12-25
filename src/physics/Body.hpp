#pragma once

#include <cmath>
#include <cstdint>
#include <glm/vec3.hpp>

#include "physics/Constants.hpp"

namespace gravity {

struct Body {
    uint64_t id = 0;                     // assigned by PhysicsWorld
    glm::dvec3 position{0.0, 0.0, 0.0};       // m
    glm::dvec3 velocity{0.0, 0.0, 0.0};       // m/s
    glm::dvec3 acceleration{0.0, 0.0, 0.0};   // m/s^2
    double mass = 1.0e24;                // kg
    double density = 5515.0;             // kg/m^3
    double radius = 1.0;                 // m
    bool isStatic = false;               // not integrated, but still exerts gravity
    bool affectsGravity = true;          // false: test particle that feels gravity but exerts none
    bool isBlackHole = false;            // swallows what it merges with; radius is its event horizon
    bool collides = true;                // false: other bodies pass straight through
    // Dark matter that moves with this body: a Plummer sphere that pulls and has inertia but no surface.
    double haloMass = 0.0;               // kg
    double haloRadius = 0.0;             // m
};

inline double InertialMass(const Body& body) { return body.mass + body.haloMass; }

// Radius of a uniform sphere in metres, or 0 if either input is not positive.
inline double ComputeRadiusFromMassDensity(double massKg, double densityKgM3) {
    if (!(massKg > 0.0) || !(densityKgM3 > 0.0)) return 0.0;
    return std::cbrt((3.0 * massKg) / (4.0 * PI * densityKgM3));
}

// Event horizon of a non-rotating black hole, in metres.
inline double SchwarzschildRadius(double massKg) { return 2.0 * G * massKg / (c * c); }

// Sets the mass and the radius that goes with it.
inline void SetMass(Body& body, double massKg) {
    body.mass = massKg;
    if (body.isBlackHole) {  // the horizon grows with mass, not with volume
        body.radius = SchwarzschildRadius(massKg);
        body.density = 3.0 * massKg / (4.0 * PI * body.radius * body.radius * body.radius);
    } else {
        body.radius = ComputeRadiusFromMassDensity(massKg, body.density);
    }
}

}
