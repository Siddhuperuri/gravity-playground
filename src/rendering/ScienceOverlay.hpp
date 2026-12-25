#pragma once

#include <array>
#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <string>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/PhysicsWorld.hpp"
#include "rendering/Camera3D.hpp"

namespace gravity {

enum class Science { Acceleration, Force, Field, Potential, EscapeVelocity, HillSpheres, RocheLimits, LagrangePoints, Count };

struct ScienceOptions {
    std::array<bool, static_cast<std::size_t>(Science::Count)> on{};
    bool& operator[](Science s) { return on[static_cast<std::size_t>(s)]; }
    bool operator[](Science s) const { return on[static_cast<std::size_t>(s)]; }
    bool any() const {
        for (const bool b : on) if (b) return true;
        return false;
    }
};

// Shapes and text in view pixels, for whoever has a font to draw them with. Every kind carries a label, so that
// colour is not needed to tell them apart.
struct ScienceOverlay {
    struct Line { glm::vec2 from, to; glm::vec4 color; float width; bool arrow; };
    struct Ring { glm::vec2 centre; float radius; glm::vec4 color; bool dashed; };
    struct Label { glm::vec2 at; std::string text; glm::vec4 color; };
    std::vector<Line> lines;
    std::vector<Ring> rings;
    std::vector<Label> labels;
};

// Reads the world and never changes it. selectedId decides which orbit the Lagrange points belong to; without one it
// is that of the heaviest body with a primary.
ScienceOverlay BuildScienceOverlay(const PhysicsWorld& world, const VisualsMap& visuals, const Camera3D& camera,
                                   const ScienceOptions& options, uint64_t selectedId);

}
