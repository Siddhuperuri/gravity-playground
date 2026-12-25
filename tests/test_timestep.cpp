#include <gtest/gtest.h>

#include <limits>

#include "core/TimeStep.hpp"

using gravity::TimeStep;

namespace {
TimeStep quarterSecondSteps() {
    TimeStep t;
    t.fixedDt = 0.25;  // exact in binary, so counts are exact
    return t;
}
const auto noop = [](double) {};
}

TEST(TimeStep, CarriesRemainderBetweenFrames) {
    TimeStep t = quarterSecondSteps();
    EXPECT_EQ(t.advance(0.375, noop), 1);
    EXPECT_EQ(t.advance(0.125, noop), 1);
    EXPECT_DOUBLE_EQ(t.elapsedSimTime, 0.5);
}

TEST(TimeStep, StepCountIsIndependentOfFrameRate) {
    TimeStep slow = quarterSecondSteps(), fast = quarterSecondSteps();
    int slowSteps = 0, fastSteps = 0;
    for (int i = 0; i < 8; ++i) slowSteps += slow.advance(0.5, noop);
    for (int i = 0; i < 64; ++i) fastSteps += fast.advance(0.0625, noop);
    EXPECT_EQ(slowSteps, 16);
    EXPECT_EQ(fastSteps, 16);
}

TEST(TimeStep, ClampsSubstepsAndDropsBacklog) {
    TimeStep t = quarterSecondSteps();
    int calls = 0;
    EXPECT_EQ(t.advance(100.125, [&](double dt) { EXPECT_EQ(dt, 0.25); ++calls; }), 8);
    EXPECT_EQ(calls, 8);
    EXPECT_DOUBLE_EQ(t.elapsedSimTime, 2.0);
    EXPECT_LT(t.accumulator, t.fixedDt);
    EXPECT_EQ(t.advance(0.0625, noop), 0);  // no catch-up on the next frame
}

TEST(TimeStep, PauseFreezesSimulationWithoutBacklog) {
    TimeStep t = quarterSecondSteps();
    t.advance(0.125, noop);
    t.paused = true;
    EXPECT_EQ(t.advance(10.0, noop), 0);
    EXPECT_DOUBLE_EQ(t.elapsedSimTime, 0.0);
    EXPECT_DOUBLE_EQ(t.accumulator, 0.125);
    t.paused = false;
    EXPECT_EQ(t.advance(0.125, noop), 1);
}

TEST(TimeStep, TimeScaleMultipliesRealTime) {
    TimeStep t = quarterSecondSteps();
    t.timeScale = 4.0;
    EXPECT_EQ(t.advance(0.25, noop), 4);
}

TEST(TimeStep, IgnoresInvalidInput) {
    TimeStep t = quarterSecondSteps();
    EXPECT_EQ(t.advance(-1.0, noop), 0);
    EXPECT_EQ(t.advance(std::numeric_limits<double>::quiet_NaN(), noop), 0);
    t.fixedDt = 0.0;
    EXPECT_EQ(t.advance(1.0, noop), 0);
    EXPECT_DOUBLE_EQ(t.accumulator, 0.0);
}

TEST(TimeStep, CallbackMayChangeTheStepSize) {
    gravity::TimeStep time;
    time.fixedDt = 4.0;
    double total = 0.0;
    const int steps = time.advance(10.0, [&](double dt) {
        total += dt;
        time.fixedDt = 1.0;
    });
    EXPECT_EQ(steps, 7);  // one of 4 s, then six of 1 s
    EXPECT_DOUBLE_EQ(total, 10.0);
    EXPECT_DOUBLE_EQ(time.elapsedSimTime, 10.0);
}
