#pragma once

#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <unordered_map>

#include "rendering/Model3D.hpp"

namespace gravity {

// Loads each model once and shares it. Destroy it before the window, which owns the GL context.
class ModelManager {
public:
    // Blocks while loading. Returns nullptr on failure; failures are remembered, so a bad file is
    // reported once instead of being reread every frame.
    std::shared_ptr<Model3D> GetOrLoad(const std::filesystem::path& path);

    // Starts reading a model on another thread. GetOrLoad then only has to hand it to the graphics card.
    void Prepare(const std::filesystem::path& path);
    bool ready(const std::filesystem::path& path) const;  // GetOrLoad would not have to wait for the reading

private:
    std::unordered_map<std::string, std::future<std::shared_ptr<Model3D::Decoded>>> prepared_;  // by resolved path
    std::unordered_map<std::string, std::shared_ptr<Model3D>> cache_;  // by resolved path and by each spelling used
};

}
