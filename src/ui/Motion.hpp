#pragma once

#include <imgui.h>

namespace gravity {

// Small movements of the interface. Everything depends on the time that passed, not on the frame rate.
namespace Motion {

// Someone who switched off animations in Windows, or in the settings, gets the end state at once.
inline bool reduced = false;

float Delta();  // s since the last frame, never more than a frame of 20 FPS
// Goes most of the way to the target within about 3 / rate seconds, and never past it.
float Approach(float value, float target, float rate);
float EaseOut(float t);    // 0 to 1, fast at first
float EaseInOut(float t);
float Heartbeat(double time);  // 0 to 1: two beats close together, then rest

// Critically damped: as fast as possible without swinging past the target.
struct Spring {
    float value = 0.0f, speed = 0.0f;
    float Step(float target, float stiffness);  // stiffness in 1/s; settles in about 6 / stiffness
};

// A value that belongs to an item of the present window and moves towards its target.
// slot tells several values of one item apart.
float Of(ImGuiID id, int slot, float target, float rate, float start = 0.0f);

}

}
