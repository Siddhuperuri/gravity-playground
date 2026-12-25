#pragma once

#include <cstdint>
#include <glm/vec3.hpp>

#include "astronomy/CelestialTypes.hpp"
#include "physics/PhysicsWorld.hpp"

namespace gravity {

enum class StructurePresetType {
    OpenCluster, GlobularCluster, SpiralGalaxy, EllipticalGalaxy, GalaxyGroup, GalaxyCluster, Supercluster, CosmicWeb
};

struct StructureGenParams {
    glm::dvec3 origin{0.0, 0.0, 0.0};  // m
    double scaleMultiplier = 1.0;
    uint32_t seed = 42;
    int bodyCount = 2000;  // clamped to 50..20000; a few central or decorative bodies come on top
    int spiralArms = 2;
    bool includeDarkMatterHalo = true;
};

// Adds a structure to the world and sets world.softeningLength to suit it, so do not mix scales in one world.
// Beyond clusters each particle stands for many stars or galaxies, and everything is tagged Approximate, with
// glowing gas tagged ProceduralVisual. Shapes are flat; distances between galaxies are compressed.
void GenerateStructure(StructurePresetType type, const StructureGenParams& params, PhysicsWorld& world, VisualsMap& visuals);

}
