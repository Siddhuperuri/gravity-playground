#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/KeyMap.hpp"
#include "export/RenderSettings.hpp"

namespace gravity {

enum class Theme { ObsidianDark, DeepSpaceBlue, HighContrast, LightLab };
enum class Quality { Low, Medium, High, Ultra };
enum class LayoutPreset { General, SolarSystem, PhysicsLab, DataAnalysis, Animation, Rendering, Minimal };
inline constexpr const char* kThemeNames[] = {"Obsidian Dark", "Deep Space Blue", "High-Contrast Scientific", "Light Lab"};
inline constexpr const char* kQualityNames[] = {"Low", "Medium", "High", "Ultra"};
inline constexpr const char* kLayoutNames[] = {"General", "Solar System", "Physics Lab", "Data Analysis", "Animation", "Rendering", "Minimal"};

struct QualityProfile {
    int msaaSamples;          // 0 for none
    float renderScale;        // of the viewport's size
    int bloomPasses;          // 0 for no bloom
    float minModelRadiusPx;   // smaller bodies are drawn as circles
    int maxTrailPoints;       // per body
    bool lensing, shadows;
};
const QualityProfile& ProfileOf(Quality quality);

struct AppSettings {
    static constexpr std::size_t kMaxRecent = 10;  // projects, and Library entries

    Theme theme = Theme::ObsidianDark;
    Quality quality = Quality::High;
    LayoutPreset layout = LayoutPreset::General;
    float uiScale = 1.0f;  // on top of the display's own scaling
    bool vsync = true;
    bool adaptiveResolution = false;
    int targetFps = 60;
    bool autosave = true;
    int autosaveSeconds = 60;
    bool welcomeSeen = false;
    bool toolShelf = true;
    bool animations = true, intro = true;  // of the interface, and the opening one
    int acceptedLegal = 0;                 // the version of the privacy policy and terms that the user agreed to
    std::vector<std::filesystem::path> recent;  // newest first
    std::vector<std::string> favourites, used;  // names in the Library; used has the newest first
    std::filesystem::path ffmpeg, blender;      // chosen by the user; empty to search for them
    RenderSettings render;
    KeyMap keys;

    void AddRecent(const std::filesystem::path& file);
    void AddUsed(const std::string& name);
    bool IsFavourite(const std::string& name) const;
    void ToggleFavourite(const std::string& name);
};

// Anything missing or invalid in the file keeps its standard value.
AppSettings LoadSettings(const std::filesystem::path& file);
std::string SettingsText(const AppSettings& settings);  // what the file holds
bool SaveSettings(const std::filesystem::path& file, const AppSettings& settings, std::string& outError);

// The next render scale, from 0.5 to 1, given how long the graphics card took for the last frame.
float AdaptRenderScale(float scale, double gpuMs, int targetFps);

// Marks a running session with a file, so that the next start can tell whether this one ended properly.
class SessionGuard {
public:
    explicit SessionGuard(std::filesystem::path folder);
    ~SessionGuard();  // removes the mark, unless an exception is ending the program
    SessionGuard(const SessionGuard&) = delete;
    SessionGuard& operator=(const SessionGuard&) = delete;

    bool owns() const { return handle_ != nullptr; }  // false if another window is already open: it has the autosave
    bool previousCrashed() const { return crashed_; }
    void KeepForNextStart() { keep_ = true; }  // the user has not decided about the backup yet
    std::filesystem::path autosaveFile() const { return folder_ / "autosave.gplay.json"; }

private:
    std::filesystem::path folder_;
    void* handle_ = nullptr;
    bool crashed_ = false, keep_ = false;
};

}
