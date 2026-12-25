#pragma once

#include <cmath>
#include <optional>

namespace gravity {

// Fixed-timestep accumulator: physics always advances in fixedDt slices, whatever the frame rate.
struct TimeStep {
    double fixedDt = 1.0 / 120.0;  // simulated seconds per physics step
    double timeScale = 1.0;        // simulated seconds per real second
    bool paused = false;
    int maxSubstepsPerFrame = 8;
    double elapsedSimTime = 0.0;
    double accumulator = 0.0;
    std::optional<double> startDay;  // days since J2000 where elapsedSimTime is 0, for scenes that have a date

    // Runs step(fixedDt) as often as this frame requires and returns the count. The callback may change
    // fixedDt for the steps that follow.
    template <class Step>
    int advance(double realDt, Step&& step) {
        // Negated comparisons also reject NaN.
        if (paused || !(realDt > 0.0) || !(timeScale > 0.0) || !(fixedDt > 0.0)) return 0;

        accumulator += realDt * timeScale;
        int steps = 0;
        while (accumulator >= fixedDt && steps < maxSubstepsPerFrame) {
            const double dt = fixedDt;
            step(dt);
            accumulator -= dt;
            elapsedSimTime += dt;
            ++steps;
        }
        // Spiral-of-death guard: drop the backlog instead of carrying it into later frames.
        if (accumulator >= fixedDt) accumulator = std::fmod(accumulator, fixedDt);
        return steps;
    }
};

}
