#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <string>

#include "astronomy/CelestialTypes.hpp"
#include "rendering/Camera3D.hpp"

namespace gravity {

enum class TransformKind { Move, Rotate, Scale };  // Scale only changes how large a body is drawn

struct AxisLock {
    int axis = -1;       // 0 to 2 for x to z; -1 for none
    bool plane = false;  // everything but this axis
    bool operator==(const AxisLock& o) const { return axis == o.axis && plane == o.plane; }
    glm::dvec3 Direction() const { return {axis == 0 ? 1.0 : 0.0, axis == 1 ? 1.0 : 0.0, axis == 2 ? 1.0 : 0.0}; }
};

// The place under the pointer: on the axis or plane through the pivot, or as far from the viewer as the pivot without
// a lock. Nothing if the axis points at the viewer or the plane is seen from its edge.
std::optional<glm::dvec3> DragPoint(const Camera3D& camera, glm::vec2 screen, const glm::dvec3& pivot, AxisLock lock);

// Angle of the pointer around the pivot, counterclockwise as seen, rad.
double DragAngle(const Camera3D& camera, glm::vec2 screen, const glm::dvec3& pivot);

glm::dvec3 Rotated(const glm::dvec3& v, const glm::dvec3& axis, double angle);

// Turns the axis a body spins about.
// shortcut: the turn about that axis itself is dropped; it would need a third angle, and spin hides it anyway.
void TurnPole(CelestialVisuals& visuals, const glm::dvec3& axis, double angle);

// The number typed so far, or nothing while it is not one yet, such as "-".
std::optional<double> TypedNumber(const std::string& text);

}
