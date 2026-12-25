#include "ui/Motion.hpp"

#include <algorithm>
#include <cmath>

namespace gravity::Motion {

float Delta() { return std::min(ImGui::GetIO().DeltaTime, 0.05f); }

float Approach(float value, float target, float rate) {
    if (reduced) return target;
    const float next = target + (value - target) * std::exp(-rate * Delta());
    return std::abs(next - target) < 1.0e-3f ? target : next;
}

float EaseOut(float t) {
    t = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - t * t * t * t;
}

float EaseInOut(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * t * (t * (6.0f * t - 15.0f) + 10.0f);
}

float Heartbeat(double time) {
    if (reduced) return 0.5f;
    const float beat = static_cast<float>(std::fmod(time, 1.15));
    const auto bump = [beat](float at, float width) { return std::exp(-(beat - at) * (beat - at) / (width * width)); };
    return std::min(bump(0.12f, 0.06f) + 0.6f * bump(0.36f, 0.08f), 1.0f);
}

float Spring::Step(float target, float stiffness) {
    if (reduced) return speed = 0.0f, value = target;
    // The exact solution, so that long frames cannot make it unstable.
    const float dt = Delta(), decay = std::exp(-stiffness * dt), offset = value - target, push = speed + stiffness * offset;
    value = target + (offset + push * dt) * decay;
    speed = (speed - stiffness * push * dt) * decay;
    return value;
}

float Of(ImGuiID id, int slot, float target, float rate, float start) {
    float& value = *ImGui::GetStateStorage()->GetFloatRef(id ^ (0x9E3779B9u * static_cast<ImGuiID>(slot + 1)), start);
    return value = Approach(value, target, rate);
}

}
