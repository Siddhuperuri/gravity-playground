#pragma once

#include <imgui.h>

#include <string>
#include <vector>

#include "ui/UiContext.hpp"

namespace gravity {

// What the animation editors share.
struct AnimationUi {
    std::vector<KeyRef> selection;
    bool openKeyMenu = false;  // "Insert keyframe" at the pointer, from the keyboard

    bool isSelected(const KeyRef& ref) const;
    void select(const KeyRef& ref, bool add);  // with add, picks or drops one more
    void prune(const AnimationClip& clip);     // forgets keys that no longer exist
};

std::string TargetName(const UiContext& c, uint64_t target, bool camera);
ImVec4 ChannelColor(Channel channel);  // on the panel's background

// Entries of a menu that keys the selected body, or the camera in use.
void KeyMenuItems(UiContext& c);
void KeyCamera(UiContext& c, uint64_t camera);  // all of its values as they are now

// Play, stop and stepping, for every panel with a timeline.
void TransportControls(UiContext& c);
// Delete, copy and move with the keyboard, while the panel has focus.
void KeyShortcuts(UiContext& c, AnimationUi& ui);
void InterpolationCombo(UiContext& c, AnimationUi& ui);  // of the selected keys
bool SameLineIfFits(float width);  // for toolbars that wrap

}
