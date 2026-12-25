#include "ui/PerformancePanel.hpp"

#include <imgui.h>

#include <algorithm>
#include <numeric>
#include <string>

namespace gravity {
namespace {

void row(const char* label, const std::string& value) {
    ImGui::TextDisabled("%s", label);
    ImGui::SameLine(9.0f * ImGui::GetFontSize());
    ImGui::TextUnformatted(value.c_str());
}
std::string number(const char* format, double value) {
    char text[64];
    std::snprintf(text, sizeof(text), format, value);
    return text;
}

}

void PerformancePanel::Record(double frameMs) {
    frames_[static_cast<std::size_t>(next_)] = static_cast<float>(frameMs);
    next_ = (next_ + 1) % static_cast<int>(frames_.size());
    count_ = std::min(count_ + 1, static_cast<int>(frames_.size()));
    sinceMemory_ += frameMs;
}

void PerformancePanel::Draw(const UiContext& c) {
    if (ImGui::Begin("Performance")) {
        if (sinceMemory_ > 1000.0) {
            sinceMemory_ = 0.0;
            memory_ = ProcessMemoryBytes();
            gpuMemory_ = GpuMemoryBytes();
        }
        const float worst = *std::max_element(frames_.begin(), frames_.end());
        const float mean = std::accumulate(frames_.begin(), frames_.end(), 0.0f) / static_cast<float>(std::max(count_, 1));
        const FrameStats& s = c.stats;
        const float width = std::min(18.0f * ImGui::GetFontSize(), ImGui::GetContentRegionAvail().x);
        ImGui::BeginGroup();
        row("Frame rate", number("%.0f per second", mean > 0.0f ? 1000.0f / mean : 0.0f));
        row("Slowest frame", number("%.1f ms", worst));
        row("Physics", number("%.2f ms", s.physicsMs));
        row("Drawing", number("%.2f ms", s.renderMs));
        row("Graphics card", s.gpuMs > 0.0 ? number("%.2f ms", s.gpuMs) : "Not measured yet");
        ImGui::EndGroup();
        if (ImGui::GetContentRegionAvail().x > 2.2f * width) ImGui::SameLine(0.0f, 2.0f * ImGui::GetFontSize());
        ImGui::BeginGroup();
        row("Draw calls", std::to_string(s.drawCalls));
        row("Resolution", std::to_string(s.renderWidth) + " x " + std::to_string(s.renderHeight) + number(" (%.0f%%)", 100.0 * s.renderScale));
        row("Memory", number("%.0f MB", static_cast<double>(memory_) / 1048576.0));
        row("Video memory", gpuMemory_ ? number("%.0f MB", static_cast<double>(*gpuMemory_) / 1048576.0) : "Not reported by the driver");
        row("Bodies", std::to_string(c.world.bodies.size()));
        ImGui::EndGroup();
        ImGui::PlotLines("##frames", frames_.data(), static_cast<int>(frames_.size()), next_, "ms per frame", 0.0f,
                         std::max(1.2f * worst, 20.0f), {-FLT_MIN, std::max(ImGui::GetContentRegionAvail().y, 3.0f * ImGui::GetFontSize())});
    }
    ImGui::End();
}

}
