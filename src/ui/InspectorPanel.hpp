#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ui/UiContext.hpp"
#include "ui/Widgets.hpp"

namespace gravity {

const char* CelestialTypeName(CelestialType type);

// Changes a body's type together with the physics that comes with it: black holes have a horizon for a
// surface, and nebulae do not collide.
void SetCelestialType(Body& body, CelestialVisuals& visuals, CelestialType type);

// Right sidebar: shows and edits the selected body.
class InspectorPanel {
public:
    bool autoRadius = true;  // radius follows mass and density; otherwise density follows mass and radius

    void Draw(UiContext& c);

private:
    void drawActions(UiContext& c, const CelestialVisuals& visuals);
    void drawPhysical(UiContext& c, Body& body, CelestialVisuals& visuals);
    void drawMotion(UiContext& c, Body& body);
    void drawAppearance(CelestialVisuals& visuals);
    void drawOrbit(UiContext& c, const Body& body);

    NumberEditor numbers_;
    uint64_t shownId_ = 0;
    std::vector<std::string> models_;  // refreshed whenever the list is opened
};

}
