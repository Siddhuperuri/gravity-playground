#include "ui/RenderStudioPanel.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

#include "rendering/RenderQueue.hpp"
#include "ui/AnimationUi.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"

namespace gravity {
namespace {

struct Size { const char* name; int height; };
constexpr Size kSizes[] = {{"720p", 720}, {"1080p", 1080}, {"1440p", 1440}, {"4K", 2160}};
void tip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", text);
}

}

void RenderStudioPanel::drawOutput(UiContext& c) {
    RenderSettings& s = c.settings.render;
    const float em = ImGui::GetFontSize();
    const int shape = custom_ ? -1 : AspectOf(s);
    const double aspect = shape >= 0 ? static_cast<double>(kAspectRatios[shape].width) / kAspectRatios[shape].height : static_cast<double>(s.width) / s.height;
    FieldLabel("Shape");
    if (ImGui::BeginCombo("##shape", shape >= 0 ? kAspectRatios[shape].name : "Custom")) {
        for (int i = 0; i < static_cast<int>(std::size(kAspectRatios)); ++i) {
            if (!ImGui::Selectable(kAspectRatios[i].name, i == shape)) continue;
            SetPictureSize(s, s.height, static_cast<double>(kAspectRatios[i].width) / kAspectRatios[i].height);
            custom_ = false;
            lockAspect_ = true;
        }
        if (ImGui::Selectable("Custom", shape < 0)) {
            custom_ = true;
            lockAspect_ = false;
        }
        ImGui::EndCombo();
    }
    tip("Width to height. Custom lets you type any two numbers under Pixels.");
    FieldLabel("Size");
    const Size* chosen = nullptr;
    for (const Size& size : kSizes) if (size.height == s.height) chosen = &size;
    if (ImGui::BeginCombo("##size", chosen ? chosen->name : "Custom")) {
        for (const Size& size : kSizes) {
            RenderSettings changed = s;
            SetPictureSize(changed, size.height, aspect);
            if (ImGui::Selectable((std::string(size.name) + "  " + std::to_string(changed.width) + " x " + std::to_string(changed.height)).c_str(), &size == chosen)) s = changed;
        }
        ImGui::EndCombo();
    }
    FieldLabel("Pixels");
    int size[] = {s.width, s.height};
    ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - 7.0f * em, 6.0f * em));
    ImGui::InputInt2("##pixels", size, ImGuiInputTextFlags_None);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        const auto limit = [](double v) { return std::clamp(static_cast<int>(std::lround(v)), 16, RenderSettings::kMaxSize); };
        const bool widthChanged = size[0] != s.width;
        s.width = limit(size[0]);
        s.height = limit(size[1]);
        if (lockAspect_ && widthChanged) s.height = limit(s.width / aspect);
        else if (lockAspect_) s.width = limit(s.height * aspect);
    }
    ImGui::SameLine();
    Checkbox("Lock", &lockAspect_);
    tip("Keeps the shape of the picture when one side changes.");
    FieldLabel("Frame rate");
    static constexpr int kRates[] = {24, 25, 30, 60};
    if (ImGui::BeginCombo("##fps", (std::to_string(s.fps) + " FPS").c_str())) {
        for (const int fps : kRates) if (ImGui::Selectable((std::to_string(fps) + " FPS").c_str(), fps == s.fps)) s.fps = fps;
        ImGui::EndCombo();
    }
    tip("The video lasts as long as the clip, whatever the rate.");
    FieldLabel("Animation as");
    EnumCombo("##video", s.video, kVideoFormatNames);
    FieldLabel("Pictures as");
    EnumCombo("##format", s.format, kFrameFormatNames);
    if (s.format == FrameFormat::Jpeg) {
        FieldLabel("JPEG quality");
        SliderInt("##jpeg", &s.jpegQuality, 1, 100, "%d", ImGuiSliderFlags_AlwaysClamp);
    }
    if (IsHdr(s.format) && s.video != VideoFormat::None) WarningText("HDR frames cannot become a video. Choose Frames only, or an ordinary format.");
    FieldLabel("Name");
    ImGui::InputText("##name", &s.name);
    FieldLabel("Folder");
    if (Button("Choose...")) c.actions.chooseRenderFolder = true;
    ImGui::SameLine();
    ImGui::TextDisabled("%s", OutputFolder(s).u8string().c_str());
    if (s.video != VideoFormat::None) Checkbox("Keep the frames after the video is made", &s.keepFrames);
    Checkbox("Replace an older render of this name", &replace_);
    tip("Without this, a changed scene needs a new name. An interrupted render of the same scene always goes on where it stopped.");
}

void RenderStudioPanel::drawQuality(UiContext& c) {
    RenderSettings& s = c.settings.render;
    FieldLabel("Anti-aliasing");
    static constexpr int kSamples[] = {0, 2, 4, 8};
    if (ImGui::BeginCombo("##msaa", s.msaaSamples ? (std::to_string(s.msaaSamples) + "x MSAA").c_str() : "Off")) {
        for (const int n : kSamples) if (ImGui::Selectable(n ? (std::to_string(n) + "x MSAA").c_str() : "Off", n == s.msaaSamples)) s.msaaSamples = n;
        ImGui::EndCombo();
    }
    FieldLabel("Supersampling");
    SliderFloat("##super", &s.supersampling, 1.0f, 2.0f, "%.2f x", ImGuiSliderFlags_AlwaysClamp);
    tip("Draws larger and scales down. Smoother, but twice the side takes four times the work.");
    FieldLabel("Textures");
    static constexpr const char* kTextures[] = {"Low", "Medium", "Full"};
    Combo("##textures", &s.textureQuality, kTextures, 3);
    FieldLabel("Motion blur");
    SliderInt("##blur", &s.motionBlurSamples, 1, 64, s.motionBlurSamples > 1 ? "%d pictures per frame" : "Off", ImGuiSliderFlags_AlwaysClamp);
    tip("Averages pictures taken while the shutter is open. The time to render grows with their number.");
    if (s.motionBlurSamples > 1) {
        FieldLabel("Shutter");
        SliderFloat("##shutter", &s.shutter, 0.05f, 1.0f, "%.2f of a frame", ImGuiSliderFlags_AlwaysClamp);
    }
    Checkbox("Depth of field", &s.depthOfField);
    tip("For cameras with an aperture. The scene is flat, so what is far from the centre of the picture is blurred.");
    Checkbox("Shadows", &s.shadows);
    Checkbox("Glow", &s.bloom);
    Checkbox("Gravitational lensing", &s.lensing);
    Checkbox("Trails", &s.trails);
    Checkbox("Background stars", &s.stars);
    Checkbox("Grid", &s.grid);
}

void RenderStudioPanel::drawPreview(UiContext& c) {
    const float em = ImGui::GetFontSize();
    if (Button("Preview")) c.actions.render = RenderKind::Preview;
    tip("Draws this frame with these settings, at a smaller size.");
    SameLineIfFits(8.0f * em);
    if (Button("Render picture")) c.actions.render = RenderKind::Still;
    SameLineIfFits(9.0f * em);
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const bool animation = Button("Render animation");
    ImGui::PopStyleColor();
    const int frames = OutputFrameCount(c.clip, c.settings.render.fps);
    ImGui::TextDisabled("%d frames, %.1f s", frames, static_cast<double>(frames) / c.settings.render.fps);
    for (const RenderJob& job : c.queue.jobs()) {
        if (job.finished() || job.paused || job.request.kind == RenderKind::Preview) continue;
        ImGui::ProgressBar(job.progress, {-1.0f, 0.0f}, (job.request.settings.name + ": " + kRenderStateNames[static_cast<int>(job.state)]).c_str());
        break;
    }
    c.actions.replaceRender = replace_;
    if (animation) {
        if (!ffmpeg_ || searchedFor_ != c.settings.ffmpeg) ffmpeg_ = FindFfmpeg(c.settings.ffmpeg);
        searchedFor_ = c.settings.ffmpeg;
        if (c.settings.render.video != VideoFormat::None && ffmpeg_->empty()) ImGui::OpenPopup("Making videos needs ffmpeg");
        else c.actions.render = RenderKind::Animation;
    }
    drawFfmpeg(c);
    const Framebuffer* picture = c.queue.preview();
    if (!picture) {
        ImGui::TextWrapped("The preview appears here.");
        return;
    }
    const ImVec2 space = ImGui::GetContentRegionAvail();
    const float scale = std::min(space.x / static_cast<float>(picture->width()), std::max(space.y, 6.0f * em) / static_cast<float>(picture->height()));
    ImGui::Image(static_cast<ImTextureID>(picture->colorTexture()), {scale * static_cast<float>(picture->width()), scale * static_cast<float>(picture->height())}, {0, 1}, {1, 0});
}

void RenderStudioPanel::drawFfmpeg(UiContext& c) {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal("Making videos needs ffmpeg", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::PushTextWrapPos(30.0f * ImGui::GetFontSize());
    ImGui::TextUnformatted("ffmpeg is a free program that turns frames into a video. It was not found on this computer. Download it, then show where ffmpeg.exe is, or put it into the tools folder beside this program.");
    ImGui::PopTextWrapPos();
    if (Button("Open the download page")) c.actions.openPath = "https://ffmpeg.org/download.html#build-windows";
    ImGui::SameLine();
    if (Button("Locate ffmpeg.exe...")) {
        c.actions.locateFfmpeg = true;
        ffmpeg_.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (Button("Render frames only")) {
        c.settings.render.video = VideoFormat::None;
        c.actions.render = RenderKind::Animation;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ffmpeg_.reset();  // it may be there next time
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void RenderStudioPanel::drawQueue(UiContext& c) {
    bool any = false, finished = false;
    for (RenderJob& job : c.queue.jobs()) {
        if (job.request.kind == RenderKind::Preview) continue;
        any = true;
        finished |= job.finished();
        ImGui::PushID(job.id);
        ImGui::SeparatorText((job.request.settings.name + (job.request.title.empty() ? "" : "  (" + job.request.title + ")")).c_str());
        const char* state = job.paused ? "Paused" : kRenderStateNames[static_cast<int>(job.state)];
        if (!job.finished()) {
            char text[96];
            if (job.state == RenderState::Rendering) std::snprintf(text, sizeof(text), "%s, frame %d of %d", state, std::min(job.done + 1, job.total), job.total);
            else std::snprintf(text, sizeof(text), "%s", state);
            ImGui::ProgressBar(job.state == RenderState::Waiting ? 0.0f : job.progress, {-1.0f, 0.0f}, text);
            const int drawn = job.done - job.skipped;
            if (job.state == RenderState::Rendering && drawn > 0) {
                ImGui::TextDisabled("%.2f s per frame", job.seconds / drawn);
            }
            const bool canPause = job.state == RenderState::Rendering || job.state == RenderState::Waiting;
            ImGui::BeginDisabled(!canPause);
            if (Button(job.paused ? "Resume" : "Pause")) job.paused = !job.paused;
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (Button("Cancel")) c.queue.Cancel(job);
            tip("Keeps the frames that are done, so that you can go on later.");
        } else {
            ImGui::TextUnformatted(state);
            if (job.state == RenderState::Done) {
                ImGui::SameLine();
                if (SmallButton("Open")) c.actions.openPath = job.output.u8string();
                ImGui::SameLine();
                if (SmallButton("Show folder")) c.actions.openPath = job.output.parent_path().u8string();
                ImGui::TextDisabled("%s", job.output.u8string().c_str());
            } else {
                ImGui::SameLine();
                if (SmallButton("Go on")) c.queue.Retry(job);
            }
        }
        for (const std::string& line : job.log) {
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kError);
            ImGui::TextWrapped("%s", line.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::PopID();
    }
    if (finished && Button("Clear finished")) c.queue.RemoveFinished();
    if (!any) ImGui::TextWrapped("Nothing to render yet. Renders run here while you go on working.");
}

void RenderStudioPanel::Draw(UiContext& c) {
    if (ImGui::Begin("Render studio")) {
        // Side by side where there is room, one below the other in a narrow panel.
        const float em = ImGui::GetFontSize(), width = ImGui::GetContentRegionAvail().x;
        const int columns = width > 62.0f * em ? 4 : width > 32.0f * em ? 2 : 1;
        if (ImGui::BeginTable("studio", columns, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
            const auto part = [&](const char* title, auto draw) {
                ImGui::TableNextColumn();
                ImGui::PushID(title);
                ImGui::SeparatorText(title);
                (this->*draw)(c);
                ImGui::PopID();
            };
            part("Picture", &RenderStudioPanel::drawPreview);
            part("Output", &RenderStudioPanel::drawOutput);
            part("Quality", &RenderStudioPanel::drawQuality);
            part("Queue", &RenderStudioPanel::drawQueue);
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

}
