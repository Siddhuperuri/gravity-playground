#include "ui/DopeSheetPanel.hpp"

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

struct Row {
    uint64_t target;
    bool camera;
    int track;  // -1 for the row that sums up a target
};

std::vector<Row> rowsOf(const AnimationClip& clip) {
    std::vector<Row> rows;
    for (std::size_t i = 0; i < clip.tracks.size(); ++i) {
        const AnimationTrack& t = clip.tracks[i];
        const bool camera = IsCameraChannel(t.channel);
        if (rows.empty() || rows.back().target != t.target || rows.back().camera != camera) rows.push_back({t.target, camera, -1});
        rows.push_back({t.target, camera, static_cast<int>(i)});
    }
    return rows;
}

void diamond(ImDrawList& list, ImVec2 at, float r, ImU32 fill, ImU32 edge) {
    const ImVec2 p[] = {{at.x, at.y - r}, {at.x + r, at.y}, {at.x, at.y + r}, {at.x - r, at.y}};
    list.AddConvexPolyFilled(p, 4, fill);
    list.AddPolyline(p, 4, edge, 1.5f, ImDrawFlags_Closed);
}

}

void DopeSheetPanel::drawBake(UiContext& c) {
    using State = BakeStatus::State;
    const float em = ImGui::GetFontSize();
    if (c.bake.state == State::Running) {
        ImGui::ProgressBar(c.bake.progress, {9.0f * em, 0.0f});
        ImGui::SameLine();
        if (Button("Cancel bake")) c.actions.cancelBake = true;
        return;
    }
    if (Button(c.bake.state == State::None ? "Bake" : "Re-bake")) c.actions.bake = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Records the simulation from now to the last frame, so that you can scrub and play it backwards.\nOne second of the clip lasts %s in the simulation.", DurationText(c.time.timeScale).c_str());
    if (c.bake.state != State::None) {
        ImGui::SameLine();
        if (Button("Clear bake")) c.actions.clearBake = true;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(7.5f * em);
    SliderInt("##sample", &c.bake.sampleInterval, 1, 20, c.bake.sampleInterval == 1 ? "every frame" : "every %d frames", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Fewer samples make a smaller file. Frames in between are interpolated.");
    if (c.bake.state == State::Current) {
        SameLineIfFits(9.0f * em);
        ImGui::TextDisabled("Baked, %.1f MB", static_cast<double>(c.bake.bytes) / 1.0e6);
    } else if (c.bake.state == State::OutOfDate) {
        SameLineIfFits(12.0f * em);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kWarning);
        ImGui::TextUnformatted("The bake is out of date.");
        ImGui::PopStyleColor();
    }
}

void DopeSheetPanel::drawToolbar(UiContext& c, AnimationUi& ui) {
    const float em = ImGui::GetFontSize();
    TransportControls(c);
    SameLineIfFits(5.0f * em);
    Checkbox("Loop", &c.timeline.loop);
    SameLineIfFits(6.0f * em);
    int frame = static_cast<int>(std::floor(c.timeline.frame));
    ImGui::SetNextItemWidth(5.5f * em);
    if (ImGui::DragInt("##frame", &frame, 0.2f, c.clip.startFrame, c.clip.endFrame, "Frame %d", ImGuiSliderFlags_AlwaysClamp)) c.timeline.frame = frame;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drag, or double-click to type.");
    SameLineIfFits(10.0f * em);
    int range[] = {c.clip.startFrame, c.clip.endFrame};
    ImGui::SetNextItemWidth(9.5f * em);
    if (ImGui::DragIntRange2("##range", &range[0], &range[1], 0.5f, 0, 100000, "From %d", "To %d", ImGuiSliderFlags_AlwaysClamp) && range[1] > range[0]) {
        c.clip.startFrame = range[0];
        c.clip.endFrame = range[1];
        c.timeline.frame = std::clamp<double>(c.timeline.frame, range[0], range[1]);
    }
    SameLineIfFits(5.5f * em);
    static constexpr int kRates[] = {24, 30, 60};
    ImGui::SetNextItemWidth(5.0f * em);
    if (ImGui::BeginCombo("##fps", (std::to_string(c.clip.fps) + " FPS").c_str())) {
        for (const int fps : kRates) if (ImGui::Selectable((std::to_string(fps) + " FPS").c_str(), fps == c.clip.fps)) c.clip.fps = fps;
        ImGui::EndCombo();
    }
    SameLineIfFits(20.0f * em);
    drawBake(c);

    if (Button("Insert key...")) ImGui::OpenPopup("keys");
    if (ImGui::BeginPopup("keys")) {
        KeyMenuItems(c);
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(ui.selection.empty());
    if (Button("Duplicate")) c.clip.DuplicateKeys(ui.selection, 10);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copies the selected keys 10 frames later (Ctrl+D)");
    ImGui::SameLine();
    if (Button("Delete keys")) c.clip.DeleteKeys(ui.selection);
    ImGui::EndDisabled();
    SameLineIfFits(9.0f * em);
    InterpolationCombo(c, ui);
    SameLineIfFits(6.0f * em);
    if (Button("Markers...")) ImGui::OpenPopup("markers");
    if (ImGui::BeginPopup("markers")) {
        const int now = static_cast<int>(std::floor(c.timeline.frame));
        ImGui::SetNextItemWidth(12.0f * em);
        const bool enter = ImGui::InputTextWithHint("##name", "Name", &marker_, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if (Button(("Add at frame " + std::to_string(now)).c_str()) || enter) {
            c.clip.markers.push_back({now, marker_.empty() ? "Marker" : marker_});
            std::stable_sort(c.clip.markers.begin(), c.clip.markers.end(), [](const Marker& a, const Marker& b) { return a.frame < b.frame; });
            marker_.clear();
        }
        for (std::size_t i = 0; i < c.clip.markers.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            const Marker m = c.clip.markers[i];
            if (Button("Delete")) c.clip.markers.erase(c.clip.markers.begin() + static_cast<std::ptrdiff_t>(i));
            ImGui::SameLine();
            if (ImGui::Selectable((std::to_string(m.frame) + "  " + m.name).c_str(), false, ImGuiSelectableFlags_NoAutoClosePopups)) c.timeline.frame = m.frame;
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    SameLineIfFits(5.0f * em);
    if (Button("Fit")) pxPerFrame_ = 0.0f;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Shows the whole clip. The wheel zooms, a right drag moves the view.");
}

void DopeSheetPanel::drawSheet(UiContext& c, AnimationUi& ui) {
    const ImGuiIO& io = ImGui::GetIO();
    const float em = ImGui::GetFontSize(), rowHeight = 1.5f * em, labels = std::min(13.0f * em, 0.35f * ImGui::GetContentRegionAvail().x);
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, std::max(ImGui::GetContentRegionAvail().y, 5.0f * em));
    const float left = at.x + labels, width = std::max(size.x - labels - em, 50.0f), ruler = 1.7f * em;
    if (pxPerFrame_ <= 0.0f) {
        const double length = std::max(c.clip.endFrame - c.clip.startFrame, 1);
        pxPerFrame_ = static_cast<float>(width / (1.06 * length));
        first_ = c.clip.startFrame - 0.03 * length;
    }
    const auto x = [&](double frame) { return left + static_cast<float>((frame - first_) * pxPerFrame_); };
    const auto frameAt = [&](float px) { return first_ + (px - left) / pxPerFrame_; };
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled), line = ImGui::GetColorU32(ImGuiCol_Border);
    ImDrawList& list = *ImGui::GetWindowDrawList();

    // The ruler scrubs.
    ImGui::SetCursorScreenPos({left, at.y});
    ImGui::InvisibleButton("ruler", {width, ruler});
    if (ImGui::IsItemActive()) c.timeline.frame = std::clamp(std::round(frameAt(io.MousePos.x)), static_cast<double>(c.clip.startFrame), static_cast<double>(c.clip.endFrame));
    list.AddRectFilled({left, at.y}, {left + width, at.y + ruler}, ImGui::GetColorU32(ImGuiCol_FrameBg));
    list.PushClipRect({left, at.y}, {left + width, at.y + size.y}, true);
    list.AddRectFilled({x(c.clip.startFrame), at.y + ruler}, {x(c.clip.endFrame), at.y + size.y}, ImGui::GetColorU32(ImGuiCol_FrameBg, 0.4f));
    double step = 1.0;
    for (const double s : {1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 5000.0, 20000.0}) {
        step = s;
        if (s * pxPerFrame_ > 3.5f * em) break;
    }
    for (double f = std::ceil(first_ / step) * step; x(f) < left + width; f += step) {
        list.AddLine({x(f), at.y + 0.6f * ruler}, {x(f), at.y + size.y}, line);
        list.AddText({x(f) + 3.0f, at.y + 0.1f * ruler}, dim, std::to_string(static_cast<int>(f)).c_str());
    }
    list.PopClipRect();

    const std::vector<Row> rows = rowsOf(c.clip);
    ImGui::SetCursorScreenPos({at.x, at.y + ruler});
    ImGui::BeginChild("rows", {size.x, size.y - ruler});
    ImDrawList& draw = *ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float height = std::max(rowHeight * static_cast<float>(rows.size()), ImGui::GetContentRegionAvail().y);
    ImGui::Dummy({size.x - em, height});
    ImGui::SetCursorScreenPos({left, origin.y});
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("keys", {width, height});
    const bool hovered = ImGui::IsItemHovered(), pressed = ImGui::IsItemActivated(), active = ImGui::IsItemActive();
    const float reach = 0.45f * em;
    if (hovered) {
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);  // it zooms here; the scrollbar scrolls
        if (io.MouseWheel != 0.0f) {
            const double under = frameAt(io.MousePos.x);
            pxPerFrame_ = std::clamp(pxPerFrame_ * std::pow(1.2f, io.MouseWheel), 0.005f, 60.0f);
            first_ = under - (io.MousePos.x - left) / pxPerFrame_;
        }
        if (ImGui::IsMouseDragging(1) || ImGui::IsMouseDragging(2)) first_ -= io.MouseDelta.x / pxPerFrame_;
    }

    // Which keys does each diamond stand for?
    const auto keysAt = [&](const Row& row, double frame) {
        std::vector<KeyRef> refs;
        for (std::size_t i = 0; i < c.clip.tracks.size(); ++i) {
            const AnimationTrack& t = c.clip.tracks[i];
            if (row.track >= 0 ? static_cast<int>(i) != row.track : t.target != row.target || IsCameraChannel(t.channel) != row.camera) continue;
            for (const Keyframe& k : t.keys) if (k.frame == frame) refs.push_back({t.target, t.channel, k.frame});
        }
        return refs;
    };
    std::vector<KeyRef> hit;
    draw.PushClipRect({at.x, at.y + ruler}, {left + width, at.y + size.y}, true);
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const Row& row = rows[r];
        const float top = origin.y + rowHeight * static_cast<float>(r), mid = top + 0.5f * rowHeight;
        if (top > at.y + size.y || top + rowHeight < at.y) continue;
        const bool sum = row.track < 0;
        if (sum) draw.AddRectFilled({at.x, top}, {left + width, top + rowHeight}, ImGui::GetColorU32(ImGuiCol_Header, 0.5f));
        const std::string name = sum ? TargetName(c, row.target, row.camera) : InfoOf(c.clip.tracks[static_cast<std::size_t>(row.track)].channel).name;
        draw.PushClipRect({at.x, top}, {left - 4.0f, top + rowHeight}, true);
        draw.AddText({at.x + (sum ? 4.0f : 1.2f * em), mid - 0.5f * ImGui::GetTextLineHeight()}, sum ? text : dim, name.c_str());
        draw.PopClipRect();
        std::vector<double> frames;
        for (std::size_t i = 0; i < c.clip.tracks.size(); ++i) {
            const AnimationTrack& t = c.clip.tracks[i];
            if (sum ? t.target != row.target || IsCameraChannel(t.channel) != row.camera : static_cast<int>(i) != row.track) continue;
            for (const Keyframe& k : t.keys) frames.push_back(k.frame);
        }
        std::sort(frames.begin(), frames.end());
        frames.erase(std::unique(frames.begin(), frames.end()), frames.end());
        draw.PushClipRect({left, at.y + ruler}, {left + width, at.y + size.y}, true);
        for (const double f : frames) {
            const ImVec2 p(x(f), mid);
            if (p.x < left - em || p.x > left + width + em) continue;
            const std::vector<KeyRef> refs = keysAt(row, f);
            const bool selected = std::all_of(refs.begin(), refs.end(), [&](const KeyRef& k) { return ui.isSelected(k); });
            // Selected keys are larger too, for those who cannot tell the colours apart.
            diamond(draw, p, selected ? 0.42f * em : 0.3f * em, selected ? Palette::kWarning : ImGui::GetColorU32(ImGuiCol_Text, sum ? 0.6f : 0.9f), ImGui::GetColorU32(ImGuiCol_WindowBg));
            if (hovered && std::abs(io.MousePos.x - p.x) < reach && std::abs(io.MousePos.y - p.y) < 0.5f * rowHeight) hit = refs;
        }
        draw.PopClipRect();
    }

    if (pressed) {
        from_ = io.MousePos;
        if (hit.empty()) {
            drag_ = Drag::Box;
            if (!io.KeyShift) ui.selection.clear();
        } else {
            const bool selected = std::all_of(hit.begin(), hit.end(), [&](const KeyRef& k) { return ui.isSelected(k); });
            if (!selected || io.KeyShift) {
                if (!io.KeyShift) ui.selection.clear();
                for (const KeyRef& k : hit) if (io.KeyShift || !ui.isSelected(k)) ui.select(k, true);
            }
            drag_ = Drag::Keys;
            original_ = c.clip;
            originalSelection_ = ui.selection;
        }
    }
    if (active && drag_ == Drag::Keys && ImGui::IsMouseDragging(0, 3.0f)) {
        c.clip = original_;
        ui.selection = originalSelection_;
        c.clip.MoveKeys(ui.selection, static_cast<int>(std::lround((io.MousePos.x - from_.x) / pxPerFrame_)));
    }
    if (drag_ == Drag::Box && active) {
        const ImVec2 low(std::min(from_.x, io.MousePos.x), std::min(from_.y, io.MousePos.y)), high(std::max(from_.x, io.MousePos.x), std::max(from_.y, io.MousePos.y));
        draw.AddRectFilled(low, high, ImGui::GetColorU32(ImGuiCol_HeaderActive, 0.3f));
        draw.AddRect(low, high, Palette::kAccentBright);
    }
    if (drag_ == Drag::Box && ImGui::IsItemDeactivated()) {
        const float top = std::min(from_.y, io.MousePos.y), bottom = std::max(from_.y, io.MousePos.y);
        const double low = frameAt(std::min(from_.x, io.MousePos.x)), high = frameAt(std::max(from_.x, io.MousePos.x));
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const float mid = origin.y + rowHeight * (static_cast<float>(r) + 0.5f);
            if (rows[r].track < 0 || mid < top || mid > bottom) continue;
            const AnimationTrack& t = c.clip.tracks[static_cast<std::size_t>(rows[r].track)];
            for (const Keyframe& k : t.keys) {
                const KeyRef ref{t.target, t.channel, k.frame};
                if (k.frame >= low && k.frame <= high && !ui.isSelected(ref)) ui.selection.push_back(ref);
            }
        }
    }
    if (!active) drag_ = Drag::None;
    if (rows.empty()) {
        ImGui::SetCursorScreenPos({left + em, origin.y + 0.5f * em});
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - 2.0f * em);
        ImGui::TextDisabled("No keyframes yet. Select a body and use Insert key, or bake the simulation to scrub through it.");
        ImGui::PopTextWrapPos();
    }
    draw.PopClipRect();
    draw.PushClipRect({left, at.y}, {left + width, at.y + size.y}, false);
    for (const Marker& m : c.clip.markers) {
        draw.AddLine({x(m.frame), at.y + ruler}, {x(m.frame), at.y + size.y}, Palette::kGood);
        draw.AddText({x(m.frame) + 4.0f, at.y + size.y - 1.3f * em}, Palette::kGood, m.name.c_str());
    }
    for (const CameraCut& cut : c.clip.cuts) {
        draw.AddText({x(cut.frame) + 4.0f, at.y + size.y - 2.5f * em}, Palette::kViolet, TargetName(c, cut.camera, true).c_str());
        draw.AddLine({x(cut.frame), at.y + ruler}, {x(cut.frame), at.y + size.y}, Palette::kViolet);
    }
    const float head = x(c.timeline.frame);
    draw.AddLine({head, at.y}, {head, at.y + size.y}, Palette::kAccentBright, 2.0f);
    draw.AddTriangleFilled({head - 0.4f * em, at.y}, {head + 0.4f * em, at.y}, {head, at.y + 0.6f * em}, Palette::kAccentBright);
    draw.PopClipRect();
    ImGui::EndChild();
}

void DopeSheetPanel::Draw(UiContext& c, AnimationUi& ui) {
    if (ImGui::Begin("Dope sheet")) {
        drawToolbar(c, ui);
        drawSheet(c, ui);
        KeyShortcuts(c, ui);
    }
    ImGui::End();
}

}
