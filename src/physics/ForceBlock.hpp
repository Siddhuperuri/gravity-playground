#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace gravity {

struct PointMass {
    double x, y, z;  // m
    double gm;       // m^3/s^2
};

// A few bodies that are pulled together. Separate arrays let the compiler work on several bodies at once.
struct ForceBlock {
    static constexpr int kSize = 16;
    double x[kSize], y[kSize], z[kSize];
    double ax[kSize] = {}, ay[kSize] = {}, az[kSize] = {};
    int count = 0;

    void Add(const PointMass* sources, std::size_t sourceCount, double softeningLength) {
        // The tiny floor makes a body at distance zero, such as the body itself, pull with exactly zero force
        // instead of 0 / 0. It is far too small to change any other distance, and large enough not to overflow.
        const double softeningSq = std::max(softeningLength * softeningLength, 1.0e-160);
        for (std::size_t s = 0; s < sourceCount; ++s) {
            const PointMass source = sources[s];
            for (int k = 0; k < count; ++k) {
                const double dx = source.x - x[k], dy = source.y - y[k], dz = source.z - z[k];
                const double distSq = dx * dx + dy * dy + dz * dz + softeningSq;
                const double pull = source.gm / (distSq * std::sqrt(distSq));
                ax[k] += pull * dx;
                ay[k] += pull * dy;
                az[k] += pull * dz;
            }
        }
    }
};

}
