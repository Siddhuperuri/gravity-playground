#pragma once

#include <imgui.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "ui/UiContext.hpp"

namespace gravity {

// A list of every body, in groups, with switches to hide and lock them.
class OutlinerPanel {
public:
    void Draw(UiContext& c);

private:
    enum class Grouping { Type, System, Parent };
    struct Group {
        std::string name;
        std::vector<uint64_t> ids;
    };
    void rebuild(const UiContext& c);
    void drawGroup(UiContext& c, const Group& group);
    void drawTree(UiContext& c, uint64_t id, int depth);
    void drawRow(UiContext& c, uint64_t id, bool leaf, bool* open);
    void drawSwitches(UiContext& c, const std::vector<uint64_t>& ids);
    void drawMenu(UiContext& c, uint64_t id);
    CelestialVisuals& edit(UiContext& c, uint64_t id);  // so that it can be undone

    Grouping grouping_ = Grouping::Type;
    ImGuiTextFilter filter_;
    std::vector<Group> groups_;
    std::unordered_map<uint64_t, std::vector<uint64_t>> children_;  // of 0: the bodies without a parent
    std::string collection_;  // being typed
    std::size_t builtBodies_ = 0, builtRevision_ = 0;
    uint64_t builtNextId_ = 0;
    int builtFrame_ = -1000;
};

}
