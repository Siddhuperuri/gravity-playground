#pragma once

#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <string>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/PhysicsWorld.hpp"
#include "rendering/Camera3D.hpp"

namespace gravity {

// Names beside bodies and the ellipses they follow, in view pixels.
struct MapOverlay {
    struct Path { uint64_t bodyId; std::vector<glm::vec2> points; glm::vec4 color; float width; };
    struct Label { uint64_t bodyId; glm::vec2 at; std::string text; };
    std::vector<Path> paths;
    std::vector<Label> labels;
};

// The first line of a name, cut if it is long, for writing into the picture.
std::string ShortName(const std::string& name);

// Reads the world and never changes it. An ellipse is the orbit around the body's primary as if nothing else pulled.
// The selected body gets no label here, because the selection has its own.
MapOverlay BuildMapOverlay(const PhysicsWorld& world, const VisualsMap& visuals, const Camera3D& camera,
                           bool names, bool orbits, uint64_t selectedId, float textHeight);

}
