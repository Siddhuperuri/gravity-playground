#pragma once

#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

#include "export/ExportScene.hpp"
#include "physics/SimulationBake.hpp"

namespace gravity {

enum class ExportFormat { Blend, Glb, Gltf, Obj, Usd, Alembic, Fbx, Csv, Json };

struct ExportFormatInfo {
    const char* name;
    const char* extension;
    bool needsBlender;  // Blender writes it; without Blender the user gets the files and a script for it
    bool animates;
    const char* description;
};
inline constexpr ExportFormatInfo kExportFormats[] = {
    {"Blender project", ".blend", true, true, "Bodies, materials, cameras, starlight and motion, ready to edit in Blender."},
    {"GLB", ".glb", false, true, "One 3D file with models, pictures and motion. Most 3D programs and game engines read it."},
    {"glTF", ".gltf", false, true, "The same as GLB, as text. The file is larger."},
    {"OBJ", ".obj", false, false, "Shapes and pictures of this moment, for older programs. Has no motion or cameras."},
    {"USD", ".usdc", true, true, "For film and 3D pipelines. Pictures go into a textures folder beside it."},
    {"Alembic", ".abc", true, true, "Shapes and motion without materials."},
    {"FBX", ".fbx", true, true, "For game engines and older 3D programs."},
    {"CSV table", ".csv", false, true, "Position, speed, mass and radius of every body in every frame, in SI units."},
    {"JSON data", ".json", false, true, "The same numbers as the CSV table, grouped by body."},
};
inline const ExportFormatInfo& InfoOf(ExportFormat format) { return kExportFormats[static_cast<int>(format)]; }

struct ExportSettings {
    ExportFormat format = ExportFormat::Blend;
    bool animation = true;       // otherwise only this moment
    bool enlargeBodies = true;   // as in the viewport, where planets would be too small to see at their real size
    int step = 0;                // frames between samples; 0 chooses by the size of the scene
};

struct ExportRequest {
    ExportSettings settings;
    std::filesystem::path file;
    std::string title;
    SceneState scene;   // for motion as it was when time began, otherwise as it is on screen
    SceneCamera view;   // free view; gives the scale and the origin
    double frame = 1.0; // if there is no motion
    BakeSettings bake;
    std::filesystem::path bakeFolder, modelFolder, blender;  // blender empty: not installed
};

struct ExportResult {
    bool ok = false;
    std::string error;            // empty after a cancellation
    std::string note;             // what the user should know about a success
    std::filesystem::path file;   // what was made, or the folder for Blender if Blender is missing
    std::vector<std::string> preserved, approximated, omitted;  // of this scene, in this format
    std::string checked;          // what reading the file back has shown; empty if there is no file yet
};

enum class ExportStage { Simulating, Writing, Blender, Checking };
inline constexpr const char* kExportStageNames[] = {"Simulating", "Writing", "Blender is working", "Checking the file"};
struct ExportProgress {
    std::atomic<ExportStage> stage{ExportStage::Simulating};
    std::atomic<float> part{0.0f};  // of the stage
    std::atomic<bool> cancel{false};
};

ExportScene CollectScene(const ExportRequest& request, ExportProgress& progress);  // throws std::runtime_error
void DescribeExport(const ExportRequest& request, const ExportScene& scene, ExportResult& result);  // fills the three lists
// Reads the file back. Empty if it is whole, otherwise what is wrong. Blender checks its own files.
std::string CheckExport(const ExportRequest& request, const ExportScene& scene);
// Meant for another thread. Simulates first if there is no recording of this scene yet.
ExportResult RunExport(const ExportRequest& request, ExportProgress& progress);

}
