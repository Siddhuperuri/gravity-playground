#pragma once

#include <cmath>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

namespace gravity {

// The unit vector across `along` that points most nearly the way `hint` does. If the hint gives no direction, it
// is a quarter turn counterclockwise as seen from above (+z). `along` must not be zero.
inline glm::dvec3 Sideways(const glm::dvec3& along, const glm::dvec3& hint = glm::dvec3(0.0)) {
    const glm::dvec3 a = glm::normalize(along), across = hint - glm::dot(hint, a) * a;
    const double length = glm::length(across);
    if (length > 1.0e-9 * glm::length(hint)) return across / length;
    const double flat = std::hypot(a.x, a.y);
    return flat > 1.0e-9 ? glm::dvec3(-a.y / flat, a.x / flat, 0.0) : glm::dvec3(0.0, 1.0, 0.0);
}

}
