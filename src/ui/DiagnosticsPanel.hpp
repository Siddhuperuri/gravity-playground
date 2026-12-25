#pragma once

#include <array>
#include <cstddef>
#include <future>

#include "ui/UiContext.hpp"
#include "ui/Widgets.hpp"

namespace gravity {

// Names in the order of the enums; shared with the menus.
inline constexpr const char* kIntegratorNames[] = {"Velocity Verlet", "Symplectic Euler", "RK4", "Leapfrog"};
inline constexpr const char* kCollisionNames[] = {"None", "Elastic bounce", "Inelastic bounce", "Merge", "Fragment"};
inline constexpr const char* kSolverNames[] = {"Automatic", "Direct O(N\u00b2)", "Barnes-Hut O(N log N)"};
enum class SolverChoice { Automatic, Direct, BarnesHut };
SolverChoice CurrentSolver(const UiContext& c);
void ChooseSolver(UiContext& c, SolverChoice choice);

struct DiagnosticSample {
    double elapsedTimeYears = 0.0;
    double totalEnergyJ = 0.0, kineticEnergyJ = 0.0, potentialEnergyJ = 0.0;
    double relativeEnergyDrift = 0.0;  // since the baseline
    double linearMomentumNorm = 0.0;   // kg m/s
    double momentumScale = 0.0;        // the sum of all |p|, which the norm is compared with
    double angularMomentum = 0.0;      // kg m^2/s
    double physicsStepMs = 0.0, renderFrameMs = 0.0;
};

double RelativeChange(double value, double baseline);  // 0 if the baseline is 0

// Conservation graphs, and the settings that decide how good they look.
class DiagnosticsPanel {
public:
    static constexpr std::size_t kCapacity = 2000;  // then the oldest are overwritten

    // Call every frame. Takes a sample if one is due and simulated time has moved on.
    void Record(const PhysicsWorld& world, double simTime, double realDt, double physicsMs, double renderMs);
    void Push(DiagnosticSample sample);  // fills in the drift
    void ResetBaseline();                // the next sample becomes the reference, and the graphs start again

    std::size_t size() const { return count_; }
    const DiagnosticSample& at(std::size_t i) const { return ring_[(next_ + kCapacity - count_ + i) % kCapacity]; }  // oldest first

    void DrawGraphs(UiContext& c);
    void DrawSolverSettings(UiContext& c);
    void DrawStepSettings(UiContext& c);  // also in the Settings menu
    void DrawSoftening(UiContext& c);

private:
    std::array<DiagnosticSample, kCapacity> ring_;
    std::size_t next_ = 0, count_ = 0;
    DiagnosticSample baseline_;
    std::size_t baselineBodies_ = 0;
    std::future<DiagnosticSample> pending_;  // energy of large worlds takes too long for one frame
    bool discardPending_ = false;
    float interval_ = 0.1f;  // real seconds
    double sinceSample_ = 0.0, lastSimTime_ = 0.0;
    NumberEditor numbers_;
};

}
