#pragma once

#include <filesystem>
#include <optional>

#include "ui/UiContext.hpp"

namespace gravity {

// Pictures and videos: what to make, a preview, and the queue.
class RenderStudioPanel {
public:
    void Draw(UiContext& c);

private:
    void drawOutput(UiContext& c);
    void drawQuality(UiContext& c);
    void drawPreview(UiContext& c);
    void drawQueue(UiContext& c);
    void drawFfmpeg(UiContext& c);

    bool lockAspect_ = true, replace_ = false, custom_ = false;
    std::optional<std::filesystem::path> ffmpeg_, searchedFor_;  // found, and with which setting
};

}
