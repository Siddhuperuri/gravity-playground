#pragma once

#include <filesystem>
#include <optional>

#include "ui/UiContext.hpp"

namespace gravity {

// Exports the scene for other programs, and shows how far that is.
class ExportModal {
public:
    void Open() { opening_ = true; }
    void Draw(UiContext& c);

private:
    void drawProgress(UiContext& c);
    void drawBlender(UiContext& c);

    ExportSettings settings_;
    bool opening_ = false;
    std::optional<std::filesystem::path> blender_;  // where it was found; looked up each time the dialog opens
    std::filesystem::path searchedFor_;
};

}
