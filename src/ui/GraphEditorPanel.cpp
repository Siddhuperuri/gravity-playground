#include "ui/GraphEditorPanel.hpp"

#include <implot.h>

#include <algorithm>
#include <cmath>

#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {

void GraphEditorPanel::drawCurves(UiContext& c, AnimationUi& ui) {
    std::vector<AnimationTrack*> tracks;
    for (AnimationTrack& t : c.clip.tracks) if (shown_.count({t.target, t.channel})) tracks.push_back(&t);
    if (tracks.empty()) {
        ImGui::TextWrapped("%s", c.clip.tracks.empty() ? "No keyframes yet. Select a body and press I in the viewport." : "Tick a track on the left to see its curve.");
        return;
    }
    // Metres and degrees do not fit on one axis, so several curves are each scaled to their own range.
    const bool scaled = tracks.size() > 1;
    if (!dragging_ || scales_.size() != tracks.size()) {
        scales_.assign(tracks.size(), {0.0, 1.0});
        for (std::size_t i = 0; scaled && i < tracks.size(); ++i) {
            double low = tracks[i]->keys[0].value, high = low;
            for (const Keyframe& k : tracks[i]->keys) low = std::min(low, k.value), high = std::max(high, k.value);
            scales_[i] = {low, high > low ? high - low : 1.0};
        }
    }
    dragging_ = false;
    if (fit_) ImPlot::SetNextAxesToFit();
    fit_ = false;
    ImPlot::PushStyleVar(ImPlotStyleVar_FitPadding, ImVec2(0.05f, 0.12f));  // room for the end points
    const bool open = ImPlot::BeginPlot("##curves", {-1.0f, -1.0f}, ImPlotFlags_NoTitle | ImPlotFlags_NoMouseText);
    ImPlot::PopStyleVar();
    if (!open) return;
    ImPlot::SetupAxes("Frame", scaled ? "Share of each range" : InfoOf(tracks[0]->channel).name);
    ImPlot::SetupFinish();
    const ImPlotRect view = ImPlot::GetPlotLimits();
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        AnimationTrack& t = *tracks[i];
        const auto [low, range] = scales_[i];
        const ImVec4 color = ChannelColor(t.channel);
        double xs[400], ys[400];
        const double from = std::min(view.X.Min, t.keys.front().frame), to = std::max(view.X.Max, t.keys.back().frame);
        const double start = std::max(from, view.X.Min), end = std::max(std::min(to, view.X.Max), start + 1.0e-3);
        for (int k = 0; k < 400; ++k) {
            xs[k] = start + (end - start) * k / 399.0;
            ys[k] = (t.Evaluate(xs[k]) - low) / range;
        }
        ImPlotSpec spec;
        spec.LineColor = color;
        spec.LineWeight = 2.0f;
        const std::string name = TargetName(c, t.target, IsCameraChannel(t.channel)) + ": " + InfoOf(t.channel).name;
        ImPlot::PlotLine(name.c_str(), xs, ys, 400, spec);

        bool changed = false;
        const ChannelInfo& info = InfoOf(t.channel);
        for (std::size_t k = 0; k < t.keys.size(); ++k) {
            Keyframe& key = t.keys[k];
            const KeyRef ref{t.target, t.channel, key.frame};
            const bool selected = ui.isSelected(ref);
            const int id = static_cast<int>(i * 100000 + k * 3);
            double px = key.frame, py = (key.value - low) / range;
            bool clicked = false, held = false;
            if (ImPlot::DragPoint(id, &px, &py, selected ? ImGui::ColorConvertU32ToFloat4(Palette::kWarning) : color, selected ? 7.0f : 5.0f, 0, &clicked, nullptr, &held)) {
                // Keys keep their order: they stop beside their neighbours.
                const double least = k > 0 ? t.keys[k - 1].frame + 1.0 : 0.0, most = k + 1 < t.keys.size() ? t.keys[k + 1].frame - 1.0 : AnimationClip::kMaxFrame;
                key.frame = std::clamp(std::round(px), least, most);
                key.value = std::clamp(low + py * range, info.min, info.max);
                for (KeyRef& r : ui.selection) if (r == ref) r.frame = key.frame;
                changed = true;
            }
            if (clicked) ui.select({t.target, t.channel, key.frame}, ImGui::GetIO().KeyShift);
            dragging_ |= held;
            if (!selected) continue;
            // The handles of a key belong to the curves on its two sides.
            const bool leads = key.interpolation == Interpolation::Bezier && k + 1 < t.keys.size();
            const bool follows = k > 0 && t.keys[k - 1].interpolation == Interpolation::Bezier;
            for (const bool out : {false, true}) {
                if (out ? !leads : !follows) continue;
                glm::dvec2& handle = out ? key.out : key.in;
                double hx = key.frame + handle.x, hy = (key.value + handle.y - low) / range;
                double lx[] = {key.frame, hx}, ly[] = {(key.value - low) / range, hy};
                ImPlotSpec thin;
                thin.LineColor = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
                thin.Flags = ImPlotItemFlags_NoLegend;
                ImPlot::PlotLine(out ? "##out" : "##in", lx, ly, 2, thin);
                if (ImPlot::DragPoint(id + (out ? 1 : 2), &hx, &hy, ImGui::GetStyleColorVec4(ImGuiCol_Text), 4.0f, 0, nullptr, nullptr, &held)) {
                    handle = {out ? std::max(hx - key.frame, 0.0) : std::min(hx - key.frame, 0.0), low + hy * range - key.value};
                    key.autoHandles = false;
                    changed = true;
                }
                dragging_ |= held;
            }
        }
        if (changed) t.Smooth();
    }
    double head = c.timeline.frame;
    if (ImPlot::DragLineX(-1, &head, ImGui::ColorConvertU32ToFloat4(Palette::kAccentBright), 2.0f, ImPlotDragToolFlags_NoFit)) {
        c.timeline.frame = std::clamp(std::round(head), static_cast<double>(c.clip.startFrame), static_cast<double>(c.clip.endFrame));
    }
    ImPlot::EndPlot();
}

void GraphEditorPanel::Draw(UiContext& c, AnimationUi& ui) {
    if (ImGui::Begin("Graph editor")) {
        const float em = ImGui::GetFontSize();
        TransportControls(c);
        SameLineIfFits(9.0f * em);
        InterpolationCombo(c, ui);
        SameLineIfFits(9.0f * em);
        ImGui::BeginDisabled(ui.selection.empty());
        if (Button("Smooth handles")) {
            for (AnimationTrack& t : c.clip.tracks) {
                for (Keyframe& k : t.keys) k.autoHandles |= ui.isSelected({t.target, t.channel, k.frame});
                t.Smooth();
            }
        }
        ImGui::EndDisabled();
        SameLineIfFits(3.0f * em);
        fit_ |= Button("Fit");
        ImGui::BeginChild("tracks", {std::min(15.0f * em, 0.4f * ImGui::GetContentRegionAvail().x), 0.0f}, ImGuiChildFlags_Borders);
        uint64_t target = 0;
        bool camera = false, any = false;
        for (const AnimationTrack& t : c.clip.tracks) {
            if (t.channel == Channel::CameraTarget) continue;  // body ids make no curve
            if (!any || t.target != target || IsCameraChannel(t.channel) != camera) {
                target = t.target;
                camera = IsCameraChannel(t.channel);
                any = true;
                ImGui::SeparatorText(TargetName(c, target, camera).c_str());
            }
            ImGui::PushID(static_cast<int>(target));
            const std::pair<uint64_t, Channel> id{t.target, t.channel};
            bool on = shown_.count(id) != 0;
            if (Checkbox(InfoOf(t.channel).name, &on)) {
                if (on) shown_.insert(id);
                else shown_.erase(id);
                fit_ = true;
            }
            ImGui::PopID();
        }
        if (!any) ImGui::TextDisabled("No tracks");
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("plot");
        drawCurves(c, ui);
        ImGui::EndChild();
        KeyShortcuts(c, ui);
    }
    ImGui::End();
}

}
