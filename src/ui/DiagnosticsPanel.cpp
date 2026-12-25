#include "ui/DiagnosticsPanel.hpp"

#include <implot.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <glm/geometric.hpp>

#include "astronomy/RelativisticEffects.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

constexpr double kSecondsPerYear = 365.25 * 86400.0;
constexpr double kRoundOff = 1.0e-12;  // graphs never zoom in further than this, or noise would look like an error

DiagnosticSample measure(const PhysicsWorld& world, DiagnosticSample sample) {
    sample.kineticEnergyJ = world.ComputeTotalKineticEnergy();
    sample.potentialEnergyJ = world.ComputeTotalPotentialEnergy();
    sample.totalEnergyJ = sample.kineticEnergyJ + sample.potentialEnergyJ;
    sample.linearMomentumNorm = glm::length(world.ComputeTotalMomentum());
    for (const Body& b : world.bodies) sample.momentumScale += InertialMass(b) * glm::length(b.velocity);
    sample.angularMomentum = glm::length(world.ComputeTotalAngularMomentum());
    return sample;
}

double momentumError(const DiagnosticSample& s) { return s.momentumScale > 0.0 ? s.linearMomentumNorm / s.momentumScale : 0.0; }

struct Line {
    const char* label;
    ImU32 color;
    double (*value)(const DiagnosticSample& sample, const DiagnosticSample& baseline);
};

template <std::size_t N>
void graph(const char* title, ImVec2 size, const DiagnosticsPanel& data, const DiagnosticSample& baseline,
           double minSpan, bool follow, const Line (&lines)[N]) {
    // Years suit a solar system, not two black holes or a galaxy.
    const double latest = data.size() ? data.at(data.size() - 1).elapsedTimeYears : 0.0;
    const struct { const char* name; double years; } units[] = {
        {"million years", 1.0e6}, {"years", 1.0}, {"days", 1.0 / 365.25},
        {"hours", 1.0 / 8766.0}, {"seconds", 1.0 / kSecondsPerYear}};
    auto time = units[4];
    for (const auto& u : units) {
        if (latest >= 2.0 * u.years) { time = u; break; }
    }
    double low = 0.0, high = 0.0;
    for (std::size_t i = 0; i < data.size(); ++i) {
        for (const Line& line : lines) {
            const double y = line.value(data.at(i), baseline);
            if (!std::isfinite(y)) continue;
            low = std::min(low, y);
            high = std::max(high, y);
        }
    }
    const double margin = std::max(0.08 * (high - low), 0.5 * minSpan);
    if (!ImPlot::BeginPlot(title, size, ImPlotFlags_NoMouseText | (N == 1 ? ImPlotFlags_NoLegend : 0))) return;
    ImPlot::SetupAxes(time.name, nullptr);
    ImPlot::SetupAxisFormat(ImAxis_Y1, "%.2g");
    ImPlot::SetupLegend(ImPlotLocation_South, ImPlotLegendFlags_Outside | ImPlotLegendFlags_Horizontal);  // never over the lines
    // While time runs the graph keeps up; once paused it can be dragged and zoomed.
    const ImPlotCond when = follow ? ImPlotCond_Always : ImPlotCond_Once;
    const double first = data.size() ? data.at(0).elapsedTimeYears : 0.0;
    ImPlot::SetupAxisLimits(ImAxis_X1, first / time.years, std::max(latest, first + 1.0e-9) / time.years, when);
    ImPlot::SetupAxisLimits(ImAxis_Y1, low - margin, high + margin, when);
    for (const Line& line : lines) {
        struct Source {
            const DiagnosticsPanel& data;
            const DiagnosticSample& baseline;
            const Line& line;
            double years;
        } source{data, baseline, line, time.years};
        ImPlotSpec spec;
        spec.LineColor = ImGui::ColorConvertU32ToFloat4(line.color);
        spec.LineWeight = 1.5f;
        ImPlot::PlotLineG(line.label, [](int i, void* p) {
            const Source& s = *static_cast<const Source*>(p);
            const DiagnosticSample& sample = s.data.at(static_cast<std::size_t>(i));
            return ImPlotPoint(sample.elapsedTimeYears / s.years, s.line.value(sample, s.baseline));
        }, &source, static_cast<int>(data.size()), spec);
    }
    ImPlot::EndPlot();
}

}

SolverChoice CurrentSolver(const UiContext& c) {
    if (c.physics.autoSolver) return SolverChoice::Automatic;
    return c.world.solver == SolverType::Direct ? SolverChoice::Direct : SolverChoice::BarnesHut;
}

void ChooseSolver(UiContext& c, SolverChoice choice) {
    c.physics.autoSolver = choice == SolverChoice::Automatic;
    if (c.physics.autoSolver) return;  // decided before the next step
    c.world.solver = choice == SolverChoice::Direct ? SolverType::Direct : SolverType::BarnesHut;
    c.world.accelerationsStale = true;
}

double RelativeChange(double value, double baseline) { return baseline != 0.0 ? (value - baseline) / std::abs(baseline) : 0.0; }

void DiagnosticsPanel::Push(DiagnosticSample sample) {
    if (count_ == 0) baseline_ = sample;
    sample.relativeEnergyDrift = RelativeChange(sample.totalEnergyJ, baseline_.totalEnergyJ);
    ring_[next_] = sample;
    next_ = (next_ + 1) % kCapacity;
    count_ = std::min(count_ + 1, kCapacity);
}

void DiagnosticsPanel::ResetBaseline() {
    count_ = 0;
    baseline_ = {};
    discardPending_ = pending_.valid();
    sinceSample_ = 1.0e9;  // sample at once
    lastSimTime_ = -1.0;
}

void DiagnosticsPanel::Record(const PhysicsWorld& world, double simTime, double realDt, double physicsMs, double renderMs) {
    if (pending_.valid()) {
        if (pending_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        const DiagnosticSample sample = pending_.get();
        if (!discardPending_) Push(sample);
        discardPending_ = false;
    }
    sinceSample_ += realDt;
    if (sinceSample_ < interval_ || simTime == lastSimTime_ || world.bodies.empty()) return;
    sinceSample_ = 0.0;
    lastSimTime_ = simTime;
    if (count_ == 0) baselineBodies_ = world.bodies.size();
    DiagnosticSample sample;
    sample.elapsedTimeYears = simTime / kSecondsPerYear;
    sample.physicsStepMs = physicsMs;
    sample.renderFrameMs = renderMs;
    if (world.bodies.size() <= 500) Push(measure(world, sample));
    else pending_ = std::async(std::launch::async, [world, sample] { return measure(world, sample); });  // on a copy
}

void DiagnosticsPanel::DrawGraphs(UiContext& c) {
    if (Button("Reset baseline")) ResetBaseline();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Starts the graphs again and measures drift from the present energy.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(9.0f * ImGui::GetFontSize());
    SliderFloat("##interval", &interval_, 0.05f, 5.0f, "every %.2f s", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("How often to take a sample. The newest %d are kept.", static_cast<int>(kCapacity));
    if (count_ > 0) {
        const DiagnosticSample& s = at(count_ - 1);
        ImGui::SameLine();
        ImGui::Text("Energy drift %+.2e", s.relativeEnergyDrift);
        if (c.world.bodies.size() != baselineBodies_) {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kWarning);
            ImGui::TextUnformatted("Bodies were added or lost since the baseline.");
            ImGui::PopStyleColor();
        }
    } else {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", c.time.paused ? "Press Play to start recording." : "Waiting for the first sample.");
    }
    ImGui::BeginChild("graphs");
    const ImVec2 space = ImGui::GetContentRegionAvail();
    const float gap = ImGui::GetStyle().ItemSpacing.x, narrowest = 11.5f * ImGui::GetFontSize();
    const int columns = std::clamp(static_cast<int>((space.x + gap) / (narrowest + gap)), 1, 4);
    const ImVec2 size((space.x - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns),
                      std::max(columns == 4 ? space.y : space.y - gap, 7.5f * ImGui::GetFontSize()));
    const bool follow = !c.time.paused;
    using D = DiagnosticSample;
    const Line energy[] = {
        {"Total", Palette::kAccentBright, [](const D& s, const D&) { return s.totalEnergyJ; }},
        {"Kinetic", Palette::kWarning, [](const D& s, const D&) { return s.kineticEnergyJ; }},
        {"Potential", Palette::kViolet, [](const D& s, const D&) { return s.potentialEnergyJ; }}};
    const Line drift[] = {{"(E - E0) / |E0|", Palette::kAccentBright, [](const D& s, const D&) { return s.relativeEnergyDrift; }}};
    const Line momentum[] = {
        {"Linear", Palette::kGood, [](const D& s, const D&) { return momentumError(s); }},
        {"Angular", Palette::kWarning, [](const D& s, const D& b) { return RelativeChange(s.angularMomentum, b.angularMomentum); }}};
    const Line timing[] = {
        {"Physics", Palette::kWarning, [](const D& s, const D&) { return s.physicsStepMs; }},
        {"Render", Palette::kAccentBright, [](const D& s, const D&) { return s.renderFrameMs; }}};
    int k = 0;
    const auto next = [&k, columns] { if (++k % columns != 0) ImGui::SameLine(); };
    graph("Energy (J)", size, *this, baseline_, 0.0, follow, energy); next();
    graph("Relative energy drift", size, *this, baseline_, kRoundOff, follow, drift); next();
    graph("Relative momentum error", size, *this, baseline_, kRoundOff, follow, momentum); next();
    graph("Time per frame (ms)", size, *this, baseline_, 0.1, follow, timing);
    ImGui::EndChild();
}

void DiagnosticsPanel::DrawStepSettings(UiContext& c) {
    if (Checkbox("Automatic timestep", &c.physics.autoStep) && !c.physics.autoStep) c.physics.fixedStep = c.time.fixedDt;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("On: follows the time speed, and shrinks for tight orbits.\nOff: every step is exactly as long as you say, right or wrong.");
    if (c.physics.autoStep) {
        ImGui::TextDisabled("Now %s per step", DurationText(c.time.fixedDt).c_str());
        return;
    }
    ImGui::SetNextItemWidth(5.5f * ImGui::GetFontSize());
    numbers_.Edit("##step", c.physics.fixedStep, {1.0e-9, 1.0e18, "Enter a number above 0."});
    ImGui::SameLine();
    ImGui::Text("s = %s", DurationText(c.physics.fixedStep).c_str());
}

void DiagnosticsPanel::DrawSoftening(UiContext& c) {
    ImGui::SetNextItemWidth(5.5f * ImGui::GetFontSize());
    if (numbers_.Edit("##softening", c.world.softeningLength, {0.0, 1.0e25, "Enter 0 or more."})) c.world.accelerationsStale = true;
    ImGui::SameLine();
    ImGui::TextUnformatted("m softening");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Gravity weakens below this distance, which tames close encounters.");
}

void DiagnosticsPanel::DrawSolverSettings(UiContext& c) {
    const float width = -FLT_MIN;
    const int columns = std::clamp(static_cast<int>(ImGui::GetContentRegionAvail().x / (12.0f * ImGui::GetFontSize())), 1, 4);
    if (!ImGui::BeginTable("solver", columns, ImGuiTableFlags_SizingStretchSame)) return;
    ImGui::TableNextColumn();
    ImGui::SeparatorText("Integrator");
    ImGui::SetNextItemWidth(width);
    EnumCombo("##integrator", c.physics.integrator, kIntegratorNames);
    DrawStepSettings(c);

    ImGui::TableNextColumn();
    ImGui::SeparatorText("Gravity");
    SolverChoice solver = CurrentSolver(c);
    ImGui::SetNextItemWidth(width);
    if (EnumCombo("##solver", solver, kSolverNames)) ChooseSolver(c, solver);
    const auto pulling = std::count_if(c.world.bodies.begin(), c.world.bodies.end(), [](const Body& b) { return b.affectsGravity; });
    if (c.physics.autoSolver) {
        ImGui::TextDisabled("Using %s", c.world.solver == SolverType::Direct ? "the direct sum" : "Barnes-Hut");
    } else if (c.world.solver == SolverType::Direct && pulling > kDirectLimit) {
        WarningText("Slow with this many bodies. Barnes-Hut is recommended.");
    }
    ImGui::BeginDisabled(c.world.solver == SolverType::Direct);
    float theta = static_cast<float>(c.world.barnesHutTheta);
    ImGui::SetNextItemWidth(width);
    if (SliderFloat("##theta", &theta, 0.2f, 1.1f, "opening angle %.2f", ImGuiSliderFlags_AlwaysClamp)) {
        c.world.barnesHutTheta = theta;
        c.world.accelerationsStale = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Barnes-Hut only. Smaller is more accurate and slower.");
    DrawSoftening(c);
    float scale = static_cast<float>(c.world.gravityScale);
    ImGui::SetNextItemWidth(width);
    if (SliderFloat("##gravity", &scale, 0.0f, 10.0f, "gravity x %.2f", ImGuiSliderFlags_AlwaysClamp)) {
        c.world.gravityScale = scale;
        c.world.accelerationsStale = true;
    }
    if (c.world.gravityScale != 1.0) {
        WarningText("Gravity is not at its real strength.");
        if (Button("Restore real gravity")) {
            c.world.gravityScale = 1.0;
            c.world.accelerationsStale = true;
        }
    }

    ImGui::TableNextColumn();
    ImGui::SeparatorText("Collisions");
    ImGui::SetNextItemWidth(width);
    EnumCombo("##collisions", c.physics.collisions.mode, kCollisionNames);
    const CollisionMode mode = c.physics.collisions.mode;
    ImGui::BeginDisabled(mode != CollisionMode::InelasticBounce);
    float restitution = static_cast<float>(c.physics.collisions.restitution);
    ImGui::SetNextItemWidth(width);
    if (SliderFloat("##restitution", &restitution, 0.0f, 1.0f, "restitution %.2f", ImGuiSliderFlags_AlwaysClamp)) c.physics.collisions.restitution = restitution;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Inelastic bounce only: the share of speed kept.");

    ImGui::TableNextColumn();
    ImGui::SeparatorText("Black holes");
    DrawModelingBadge(kRelativisticModelingKind);
    Checkbox("Waves shrink tight orbits", &c.physics.inspiral);
    Checkbox("Tides tear bodies apart", &c.physics.tidalDisruption);
    ImGui::EndTable();
}

}
