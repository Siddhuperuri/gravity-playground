#pragma once

#include "ui/AnimationUi.hpp"

namespace gravity {

// The timeline: every key of every track, the playhead, markers and the bake.
class DopeSheetPanel {
public:
    void Draw(UiContext& c, AnimationUi& ui);

private:
    void drawToolbar(UiContext& c, AnimationUi& ui);
    void drawBake(UiContext& c);
    void drawSheet(UiContext& c, AnimationUi& ui);

    double first_ = 0.0;     // frame at the left edge
    float pxPerFrame_ = 0.0f;  // 0: fit the clip
    enum class Drag { None, Keys, Box } drag_ = Drag::None;
    ImVec2 from_{0.0f, 0.0f};
    AnimationClip original_;  // before the drag, because moved keys replace those they land on
    std::vector<KeyRef> originalSelection_;
    std::string marker_;
};

}
