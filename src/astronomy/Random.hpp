#pragma once

#include <cmath>
#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <random>

#include "physics/Constants.hpp"

namespace gravity {

// The same seed gives the same scene with every compiler; the standard distributions do not promise that.
class Random {
public:
    explicit Random(uint32_t seed) : engine_(seed) {}
    double Uniform(double low = 0.0, double high = 1.0) { return low + (high - low) * (engine_() / 4294967296.0); }
    double Angle() { return Uniform(0.0, 2.0 * PI); }
    glm::dvec2 Gaussian2() {  // two independent values with standard deviation 1
        const double radius = std::sqrt(-2.0 * std::log(1.0 - Uniform())), angle = Angle();
        return {radius * std::cos(angle), radius * std::sin(angle)};
    }
    glm::dvec3 Gaussian3() {
        const glm::dvec2 flat = Gaussian2();
        return {flat.x, flat.y, Gaussian2().x};
    }
    glm::dvec3 Direction() {  // a unit vector, every direction equally likely
        const double z = Uniform(-1.0, 1.0), flat = std::sqrt(1.0 - z * z), angle = Angle();
        return {flat * std::cos(angle), flat * std::sin(angle), z};
    }

private:
    std::mt19937 engine_;
};

}
