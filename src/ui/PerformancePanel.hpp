#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "ui/UiContext.hpp"

namespace gravity {

// How fast the program runs and what it uses.
class PerformancePanel {
public:
    void Record(double frameMs);  // every frame, also while the panel is closed
    void Draw(const UiContext& c);

private:
    std::array<float, 240> frames_{};  // ms, a ring
    int next_ = 0, count_ = 0;
    uint64_t memory_ = 0;
    std::optional<uint64_t> gpuMemory_;
    double sinceMemory_ = 1.0e9;  // ms
};

}
