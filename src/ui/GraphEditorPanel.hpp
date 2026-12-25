#pragma once

#include <set>
#include <utility>

#include "ui/AnimationUi.hpp"

namespace gravity {

// The curves between keys, with handles to shape them.
class GraphEditorPanel {
public:
    void Draw(UiContext& c, AnimationUi& ui);

private:
    void drawCurves(UiContext& c, AnimationUi& ui);
    std::set<std::pair<uint64_t, Channel>> shown_;
    bool fit_ = true;
    // While a point is dragged, the scale of several curves shown together stays as it was.
    std::vector<std::pair<double, double>> scales_;  // lowest value and range
    bool dragging_ = false;
};

}
