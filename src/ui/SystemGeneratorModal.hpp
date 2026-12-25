#pragma once

#include <string>
#include <vector>

#include "ui/UiContext.hpp"

namespace gravity {

// Builds a planetary system to order.
class SystemGeneratorModal {
public:
    void Open() { opening_ = true; }
    void Draw(UiContext& c);

private:
    CustomSystemParams params_;
    int seed_ = 42;
    bool add_ = false, opening_ = false;
    std::vector<std::string> warnings_;
};

}
