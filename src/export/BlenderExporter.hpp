#pragma once

#include <filesystem>
#include <string>

#include "export/ExportManager.hpp"

namespace gravity {

// Writes export_to_blender.py, scene_data.json, models/*.glb and a README into the folder. The script builds the scene
// in any Blender from 4.2 on.
bool WriteBlenderPackage(const std::filesystem::path& folder, const ExportScene& scene, std::string& outError);

// Runs the script in the background and waits. The extension of the output chooses the format.
bool RunBlender(const std::filesystem::path& blender, const std::filesystem::path& folder, const std::filesystem::path& output,
                ExportProgress& progress, std::string& outError);

}
