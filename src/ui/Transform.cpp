#include "ui/Transform.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include "physics/Constants.hpp"

namespace gravity {

std::optional<glm::dvec3> DragPoint(const Camera3D& camera, glm::vec2 screen, const glm::dvec3& pivot, AxisLock lock) {
    const glm::dvec3 near = camera.ScreenToWorld(screen, pivot);
    if (lock.axis < 0) return near;
    const glm::dvec3 way = camera.perspective ? glm::normalize(near - camera.Eye()) : -camera.Toward();
    const glm::dvec3 axis = lock.Direction(), offset = near - pivot;
    const double along = glm::dot(axis, way);
    glm::dvec3 point;
    if (lock.plane) {
        if (std::abs(along) < 0.02) return std::nullopt;
        point = near - glm::dot(offset, axis) / along * way;
    } else {
        const double apart = 1.0 - along * along;
        if (apart < 1.0e-3) return std::nullopt;
        point = pivot + (glm::dot(offset, axis) - along * glm::dot(offset, way)) / apart * axis;
    }
    if (!camera.Project(point).inFront) return std::nullopt;  // beyond the horizon
    return point;
}

double DragAngle(const Camera3D& camera, glm::vec2 screen, const glm::dvec3& pivot) {
    const glm::vec2 from = screen - camera.WorldToScreen(pivot);
    return std::atan2(-from.y, from.x);
}

glm::dvec3 Rotated(const glm::dvec3& v, const glm::dvec3& axis, double angle) { return glm::angleAxis(angle, axis) * v; }

void TurnPole(CelestialVisuals& v, const glm::dvec3& axis, double angle) {
    if (angle == 0.0) return;
    const double tilt = v.axialTiltDeg * PI / 180.0, azimuth = v.poleAzimuthDeg * PI / 180.0;
    const glm::dvec3 pole = Rotated({std::sin(azimuth) * std::sin(tilt), -std::cos(azimuth) * std::sin(tilt), std::cos(tilt)}, axis, angle);
    const double flat = std::hypot(pole.x, pole.y);
    v.axialTiltDeg = static_cast<float>(std::atan2(flat, pole.z) * 180.0 / PI);
    if (flat > 1.0e-9) v.poleAzimuthDeg = static_cast<float>(std::atan2(pole.x, -pole.y) * 180.0 / PI);
}

std::optional<double> TypedNumber(const std::string& text) {
    if (text.empty()) return std::nullopt;
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (*end != '\0' || !std::isfinite(value)) return std::nullopt;
    return value;
}

}
