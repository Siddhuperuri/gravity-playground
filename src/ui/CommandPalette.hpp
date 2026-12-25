#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/UiContext.hpp"

namespace gravity {

// Finds and runs anything by typing part of its name.
class CommandPalette {
public:
    struct Entry {
        std::string name, hint;
        std::function<void(UiContext&)> run;
    };
    void Open() { opening_ = true; }
    void Draw(UiContext& c, const std::function<std::vector<Entry>()>& collect);  // collect is called when it opens

private:
    bool opening_ = false;
    std::string query_;
    std::vector<Entry> entries_;
    std::vector<std::size_t> found_;  // best first
    int chosen_ = 0;
};

}
