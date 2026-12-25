#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/PhysicsWorld.hpp"
#include "rendering/Camera3D.hpp"

namespace gravity {

// A guided flight from body to body that ends where it began.
class Tour {
public:
    static bool Possible(const PhysicsWorld& world, const VisualsMap& visuals);
    void Start(const PhysicsWorld& world, const VisualsMap& visuals, const Camera3D& camera, uint64_t followedId);
    void Stop() { stops_.clear(); }
    bool active() const { return !stops_.empty(); }
    // Call after the bodies have moved. True once, when it has come home.
    bool Update(const PhysicsWorld& world, const VisualsMap& visuals, Camera3D& camera, double realDt);
    uint64_t homeId() const { return home_.id; }  // the body that was followed before

    // Slows time down so that planets turn instead of flicker. To multiply the speed with.
    double SpeedFactor(double timeScale) const;

    struct Caption {
        std::string title, text;
        float opacity = 0.0f;
    };
    const Caption& caption() const { return caption_; }

private:
    // What is in the middle, and how many metres fit into the smaller side of the view.
    struct View {
        uint64_t id = 0;  // moves with this body; 0 for a fixed place
        glm::dvec3 at{0.0};
        double width = 1.0, rotation = 0.0, elevation = 0.0;
    };
    View viewOf(uint64_t id, const PhysicsWorld& world, const VisualsMap& visuals) const;
    void next(const PhysicsWorld& world, const VisualsMap& visuals);

    std::vector<uint64_t> stops_;  // the last is 0: home
    std::size_t at_ = 0;
    double time_ = 0.0;            // s, since the flight to this stop began
    View from_, to_, home_;
    bool homePerspective_ = false;
    Caption caption_;
};

}
