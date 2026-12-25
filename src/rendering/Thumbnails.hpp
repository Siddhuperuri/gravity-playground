#pragma once

#include <string>
#include <unordered_map>

#include "rendering/GlHandle.hpp"

namespace gravity {

// Small pictures from the assets folder, read when they are first needed. Destroy it before the window.
class Thumbnails {
public:
    unsigned Get(const std::string& path);  // an OpenGL texture, or 0 if there is no such picture

private:
    std::unordered_map<std::string, GlHandle<GlObject::Texture>> textures_;
};

}
