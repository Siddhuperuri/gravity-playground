#pragma once

#include <cstdint>
#include <optional>

namespace gravity {

// Bytes this program uses now. The graphics driver may not say.
uint64_t ProcessMemoryBytes();
std::optional<uint64_t> GpuMemoryBytes();

// Shown by the Performance panel.
struct FrameStats {
    double physicsMs = 0.0, renderMs = 0.0;  // processor
    double gpuMs = 0.0;                      // 0 while unknown
    int drawCalls = 0;
    int renderWidth = 0, renderHeight = 0;
    float renderScale = 1.0f;
};

}
