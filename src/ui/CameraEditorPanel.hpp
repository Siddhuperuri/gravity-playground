#pragma once

#include "ui/AnimationUi.hpp"
#include "ui/Widgets.hpp"

namespace gravity {

// Cameras, the cuts between them, their moves and saved views.
class CameraEditorPanel {
public:
    void Draw(UiContext& c, AnimationUi& ui);
    void NewCamera(UiContext& c);  // shows what the viewport shows

private:
    void drawCamera(UiContext& c, SceneCamera& camera);
    void drawBookmarks(UiContext& c);
    uint64_t selected_ = 0;
    CameraPath path_ = CameraPath::Orbit;
    float amount_ = 1.0f;
    bool wholeClip_ = true;
    int range_[2] = {1, 60};
    NumberEditor numbers_;
    std::string bookmark_;
};

}
