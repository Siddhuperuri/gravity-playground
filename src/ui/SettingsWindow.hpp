#pragma once

#include <optional>

#include "ui/UiContext.hpp"

namespace gravity {

// Appearance, performance, shortcuts and files.
class SettingsWindow {
public:
    bool open = false;
    void Draw(UiContext& c);
    bool tookEscape() const { return tookEscape_; }  // to stop waiting for a key

private:
    void drawShortcuts(UiContext& c);
    std::optional<Action> recording_;  // waits for its new key
    std::string conflict_;
    bool tookEscape_ = false;
};

}
