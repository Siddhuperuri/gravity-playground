#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gravity {

std::filesystem::path GetExecutableDir();

// Looks for assets/<relativePath> beside the executable, then in the working directory. If it is in neither,
// returns the first, so that error messages name the place where it belongs. Asks the file system: keep the result.
std::filesystem::path ResolveAssetPath(const std::filesystem::path& relativePath);

// Shaders and sample scenes are built into the program. Names are like "shaders/circle.vert".
std::optional<std::string_view> FindEmbeddedAsset(std::string_view name);
std::vector<std::string_view> EmbeddedPresetNames();
std::string SampleTitle(std::string_view presetName);  // "presets/figure_eight.gplay.json" is "Figure eight"

// File names (UTF-8) of assets/models/*.glb, sorted. Empty if the folder is missing.
std::vector<std::string> DiscoverAvailableModels();

}
