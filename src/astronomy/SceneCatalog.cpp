#include "astronomy/SceneCatalog.hpp"

#include <algorithm>
#include <cmath>

#include "physics/Constants.hpp"

namespace gravity::SceneCatalog {
namespace {

constexpr double kDay = 86400.0, kMyr = 1.0e6 * 365.25 * kDay;
constexpr double kParsec = 3.0857e16, kKpc = 1.0e3 * kParsec, kMpc = 1.0e6 * kParsec;

using S = SystemPresetType;
using T = StructurePresetType;

Scene system(const char* category, const char* name, S type, double viewRadius, double timeScale,
             ModelingKind kind = ModelingKind::Approximate) {
    return {category, name, kind, false, static_cast<int>(type), viewRadius, timeScale};
}
Scene structure(const char* category, const char* name, T type, double viewRadius, double timeScale) {
    return {category, name, ModelingKind::Approximate, true, static_cast<int>(type), viewRadius, timeScale};
}

}

const std::vector<Scene>& All() {
    static const std::vector<Scene> scenes = {
        system("Planets", "Solar System", S::SolarSystem, 3.6e11, 5.0 * kDay, ModelingKind::Physical),
        system("Planets", "Earth-Moon System", S::LegacyEarthMoon, 5.0e8, 2.0 * kDay, ModelingKind::Physical),
        system("Planets", "Jupiter System", S::JupiterSystem, 2.1e9, 0.4 * kDay, ModelingKind::Physical),
        system("Planets", "Saturn System", S::SaturnSystem, 1.4e9, 0.4 * kDay, ModelingKind::Physical),
        system("Planets", "Exoplanet System", S::ExoplanetSystem, 3.5 * AU, 10.0 * kDay),
        system("Planets", "Trojan asteroids", S::LagrangeTrojans, 6.0 * AU, 300.0 * kDay),
        system("Belts and clouds", "Asteroid Belt", S::AsteroidBelt, 3.8 * AU, 60.0 * kDay),
        system("Belts and clouds", "Kuiper Belt", S::KuiperBelt, 52.0 * AU, 3.0 * 365.25 * kDay),
        system("Belts and clouds", "Oort Cloud", S::OortCloud, 7.0e4 * AU, 0.2 * kMyr),
        system("Stars", "Binary Star System", S::BinaryStar, 3.0 * AU, 20.0 * kDay),
        system("Stars", "Triple Star System", S::TripleStarHierarchical, 5.0 * AU, 20.0 * kDay),
        system("Stars", "Figure-eight stars", S::FigureEightThreeBody, 1.4 * AU, 50.0 * kDay),
        system("Stars", "Merging black holes", S::CompactBinary, 1.5e6, 1.0),
        system("Experiments", "Three-body problem", S::ThreeBody, 4.5 * AU, 30.0 * kDay),
        system("Experiments", "Restricted three-body problem", S::RestrictedThreeBody, 5.5e8, 2.0 * kDay),
        system("Experiments", "Gravitational slingshot", S::Slingshot, 7.0 * AU, 40.0 * kDay),
        system("Experiments", "Asteroid approach", S::AsteroidApproach, 4.6e8, 0.08 * kDay),
        system("Experiments", "Planetary collision", S::PlanetaryCollision, 1.4e8, 3600.0),
        system("Experiments", "Orbital instability", S::OrbitalInstability, 3.6 * AU, 60.0 * kDay),
        system("First prototypes", "Star and two planets", S::LegacyThreeBody, 6.5e8, 2.0 * kDay),
        structure("Clusters and galaxies", "Open cluster", T::OpenCluster, 7.0 * kParsec, 0.4 * kMyr),
        structure("Clusters and galaxies", "Globular cluster", T::GlobularCluster, 5.0 * kParsec, 0.4 * kMyr),
        structure("Clusters and galaxies", "Spiral galaxy", T::SpiralGalaxy, 12.0 * kKpc, 10.0 * kMyr),
        structure("Clusters and galaxies", "Elliptical galaxy", T::EllipticalGalaxy, 12.0 * kKpc, 5.0 * kMyr),
        structure("Clusters and galaxies", "Galaxy group", T::GalaxyGroup, 75.0 * kKpc, 25.0 * kMyr),
        structure("Clusters and galaxies", "Galaxy cluster", T::GalaxyCluster, 140.0 * kKpc, 30.0 * kMyr),
        structure("Universe", "Supercluster", T::Supercluster, 32.0 * kMpc, 200.0 * kMyr),
        structure("Universe", "Cosmic web", T::CosmicWeb, 70.0 * kMpc, 300.0 * kMyr),
    };
    return scenes;
}

Scene CustomSystem(const CustomSystemParams& params) {
    const CustomSystemParams p = Sanitized(params);
    // The view shows all planets, and the innermost one takes a few seconds for an orbit.
    const double year = 365.25 * kDay * std::pow(p.minDistanceAu, 1.5);
    return system("Custom", "Custom system", S::Custom, 1.15 * p.maxDistanceAu * (1.0 + p.maxEccentricity) * AU, year / 6.0);
}

const Scene* Find(std::string_view name) {
    const auto it = std::find_if(All().begin(), All().end(), [name](const Scene& s) { return s.name == name; });
    return it == All().end() ? nullptr : &*it;
}

}
