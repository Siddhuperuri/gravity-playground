#include "rendering/ModelManager.hpp"

#include <algorithm>
#include <chrono>
#include <system_error>

namespace gravity {
namespace {

std::string cacheKey(const std::filesystem::path& path) {
    std::error_code error;
    const auto resolved = std::filesystem::weakly_canonical(path, error);
    std::string key = (error ? path.lexically_normal() : resolved).generic_u8string();
    // Windows file names ignore case.
    std::transform(key.begin(), key.end(), key.begin(),
                   [](char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch; });
    return key;
}

}

void ModelManager::Prepare(const std::filesystem::path& path) {
    const std::string key = cacheKey(path);
    if (cache_.count(key) || prepared_.count(key)) return;
    prepared_[key] = std::async(std::launch::async, &Model3D::Decode, path);
}

bool ModelManager::ready(const std::filesystem::path& path) const {
    const std::string key = cacheKey(path);
    const auto it = prepared_.find(key);
    return it != prepared_.end() ? it->second.wait_for(std::chrono::seconds(0)) == std::future_status::ready : cache_.count(key) != 0;
}

std::shared_ptr<Model3D> ModelManager::GetOrLoad(const std::filesystem::path& path) {
    // Resolving a path asks the file system, which is too slow to do for every body in every frame.
    const std::string spelling = path.generic_u8string();
    const auto known = cache_.find(spelling);
    if (known != cache_.end()) return known->second;

    const std::string key = cacheKey(path);
    const auto found = cache_.find(key);
    if (found != cache_.end()) return cache_[spelling] = std::shared_ptr<Model3D>(found->second);

    std::shared_ptr<Model3D> model;
    const auto prepared = prepared_.find(key);
    std::shared_ptr<Model3D::Decoded> decoded;
    if (prepared != prepared_.end()) {
        decoded = prepared->second.get();
        prepared_.erase(prepared);
    } else {
        decoded = Model3D::Decode(path);
    }
    if (decoded) {
        if (auto loaded = Model3D::Upload(*decoded)) model = std::make_shared<Model3D>(std::move(*loaded));
    }
    cache_[key] = model;
    cache_[spelling] = model;
    return model;
}

}
