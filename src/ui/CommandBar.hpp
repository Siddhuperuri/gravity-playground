#pragma once

#include <imgui.h>

#include <functional>
#include <glm/vec4.hpp>

#include "core/Window.hpp"
#include "ui/UiContext.hpp"

namespace gravity {

// Minimize, maximize and close, in the top right corner. They are drawn in front of everything and work even
// while a dialog waits for an answer, like those of any other window.
class WindowButtons {
public:
    enum class Press { None, Minimize, Maximize, Close };
    static float Width();  // of all three
    Press Draw(float height, bool maximized);
    void Reserve(Caption& caption) const;  // their places

private:
    ImVec4 places_[3]{};
    int held_ = -1;
    float hover_[3]{}, press_[3]{};
};

// The top of the window: name, scene, workspaces, transport, search, numbers and window buttons.
class CommandBar {
public:
    void Draw(UiContext& c, const std::function<void(Action)>& run);
    const Caption& caption() const { return caption_; }  // which parts of it take clicks; empty while it is hidden
    void Hide() { caption_ = {}; }

private:
    bool workspaces(UiContext& c, bool room);

    Caption caption_;
    WindowButtons buttons_;
    double numbersAt_ = -1.0;
    float fps_ = 0.0f, markLeft_ = 0.0f, markRight_ = 0.0f;
};

}
