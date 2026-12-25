#include "ui/ExportModal.hpp"

#include <algorithm>
#include <cfloat>
#include <iterator>

#include "export/ChildProcess.hpp"
#include "ui/Widgets.hpp"

namespace gravity {

void ExportModal::drawProgress(UiContext& c) {
    ExportStatus& e = c.exporting;
    if (e.running) {
        const std::string stage = kExportStageNames[static_cast<int>(e.stage)];
        ImGui::TextUnformatted((stage + "...").c_str());
        ImGui::ProgressBar(e.part, {-FLT_MIN, 0.0f});
        ImGui::TextDisabled("You can close this window and go on working.");
        if (Button("Cancel export")) c.actions.cancelExport = true;
        ImGui::SameLine();
        if (Button("Close")) ImGui::CloseCurrentPopup();
        return;
    }
    if (!e.result.error.empty()) {
        WarningText(e.result.error.c_str());
    } else {
        ImGui::TextWrapped("Exported %s", e.result.file.u8string().c_str());
        if (!e.result.note.empty()) ImGui::TextWrapped("%s", e.result.note.c_str());
        if (!e.result.checked.empty()) ImGui::TextWrapped("%s", e.result.checked.c_str());
        else ImGui::TextWrapped("The file could not be checked, because it does not exist yet.");
        const float em = ImGui::GetFontSize();
        ImGui::SetNextWindowSizeConstraints({0.0f, 0.0f}, {FLT_MAX, 20.0f * em});
        if (ImGui::BeginChild("report", {0.0f, 0.0f}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize)) {
            const auto list = [](const char* title, const std::vector<std::string>& lines) {
                if (lines.empty()) return;
                ImGui::SeparatorText(title);
                for (const std::string& line : lines) {
                    ImGui::Bullet();
                    ImGui::TextWrapped("%s", line.c_str());
                }
            };
            list("Kept", e.result.preserved);
            list("Changed", e.result.approximated);
            list("Left out", e.result.omitted);
        }
        ImGui::EndChild();
        const bool folder = !e.result.file.has_extension();
        if (Button("Show in folder")) c.actions.openPath = (folder ? e.result.file : e.result.file.parent_path()).u8string();
        ImGui::SameLine();
    }
    if (Button("Export something else")) e.finished = false;
    ImGui::SameLine();
    if (Button("Close")) {
        e.finished = false;
        ImGui::CloseCurrentPopup();
    }
}

void ExportModal::drawBlender(UiContext& c) {
    if (!blender_ || searchedFor_ != c.settings.blender) {
        blender_ = FindBlender(c.settings.blender);
        searchedFor_ = c.settings.blender;
    }
    if (blender_->empty()) {
        WarningText("Blender was not found. You get a folder with the scene and a script that makes this file in Blender.");
        if (Button("Get Blender (free)")) c.actions.openPath = "https://www.blender.org/download/";
        ImGui::SameLine();
    } else {
        ImGui::TextDisabled("Uses %s", blender_->u8string().c_str());
    }
    if (Button("Locate blender.exe...")) c.actions.locateBlender = true;
}

void ExportModal::Draw(UiContext& c) {
    const char* title = "Export 3D and data";
    if (opening_) {
        opening_ = false;
        blender_.reset();
        ImGui::OpenPopup(title);
    }
    const ImGuiViewport& main = *ImGui::GetMainViewport();
    const float width = std::min(36.0f * ImGui::GetFontSize(), main.WorkSize.x);
    ImGui::SetNextWindowPos(main.GetWorkCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::SetNextWindowSizeConstraints({width, 0.0f}, {width, main.WorkSize.y});
    bool open = true;
    if (!ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    if (c.exporting.running || c.exporting.finished) {
        drawProgress(c);
        ImGui::EndPopup();
        return;
    }
    const ExportFormatInfo& info = InfoOf(settings_.format);
    FieldLabel("Format");
    if (ImGui::BeginCombo("##format", (std::string(info.name) + " (" + info.extension + ")").c_str(), ImGuiComboFlags_HeightLargest)) {
        for (int i = 0; i < static_cast<int>(std::size(kExportFormats)); ++i) {
            const ExportFormatInfo& f = kExportFormats[i];
            const bool chosen = i == static_cast<int>(settings_.format);
            if (ImGui::Selectable((std::string(f.name) + " (" + f.extension + ")" + (f.needsBlender ? ", made by Blender" : "")).c_str(), chosen)) settings_.format = static_cast<ExportFormat>(i);
            if (chosen) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::TextWrapped("%s", info.description);
    if (info.needsBlender) drawBlender(c);
    ImGui::Spacing();
    if (info.animates) {
        if (ImGui::RadioButton("The whole animation", settings_.animation)) settings_.animation = true;
        ImGui::SameLine();
        if (ImGui::RadioButton("Only this moment", !settings_.animation)) settings_.animation = false;
        if (settings_.animation) {
            ImGui::TextDisabled("Frames %d to %d at %d FPS. Change them in the Dope sheet.", c.clip.startFrame, c.clip.endFrame, c.clip.fps);
            FieldLabel("One sample every");
            SliderInt("##step", &settings_.step, 0, 20, settings_.step == 0 ? "Automatic" : "%d frames", ImGuiSliderFlags_AlwaysClamp);
        }
    }
    const bool data = settings_.format == ExportFormat::Csv || settings_.format == ExportFormat::Json;
    if (data) {
        ImGui::TextDisabled("HDF5 is not built into this program. Python, MATLAB and R read both of these.");
    } else {
        Checkbox("Enlarge bodies so that they can be seen", &settings_.enlargeBodies);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("As in the viewport. At their real size, planets are specks beside their orbits.\nThe size follows the present zoom.");
    }
    ImGui::Spacing();
    if (Button("Export...")) c.actions.exportScene = settings_;
    ImGui::SameLine();
    if (Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

}
