#include "core/AppSettings.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <exception>
#include <iterator>
#include <nlohmann/json.hpp>
#include <system_error>

#include "core/FileIO.hpp"

namespace gravity {
namespace {

using json = nlohmann::ordered_json;
namespace fs = std::filesystem;

template <class T>
void read(const json& j, const char* key, T& value) {
    try {
        if (j.contains(key)) value = j.at(key).get<T>();
    } catch (const json::exception&) {  // the standard value stays
    }
}
template <class Enum, std::size_t N>
void readName(const json& j, const char* key, Enum& value, const char* const (&names)[N]) {
    std::string text;
    read(j, key, text);
    const auto it = std::find(std::begin(names), std::end(names), text);
    if (it != std::end(names)) value = static_cast<Enum>(it - std::begin(names));
}
void readPath(const json& j, const char* key, fs::path& value) {
    std::string text;
    read(j, key, text);
    value = fs::u8path(text);
}

}

const QualityProfile& ProfileOf(Quality quality) {
    static const QualityProfile profiles[] = {
        {0, 0.75f, 0, 16.0f, 128, false, false},
        {0, 1.0f, 2, 8.0f, 256, true, false},
        {4, 1.0f, 3, 6.0f, 512, true, true},
        {8, 1.0f, 4, 4.0f, 2048, true, true}};
    return profiles[static_cast<std::size_t>(quality)];
}

void AppSettings::AddRecent(const fs::path& file) {
    recent.erase(std::remove(recent.begin(), recent.end(), file), recent.end());
    recent.insert(recent.begin(), file);
    if (recent.size() > kMaxRecent) recent.resize(kMaxRecent);
}

void AppSettings::AddUsed(const std::string& name) {
    used.erase(std::remove(used.begin(), used.end(), name), used.end());
    used.insert(used.begin(), name);
    if (used.size() > kMaxRecent) used.resize(kMaxRecent);
}

bool AppSettings::IsFavourite(const std::string& name) const { return std::find(favourites.begin(), favourites.end(), name) != favourites.end(); }

void AppSettings::ToggleFavourite(const std::string& name) {
    if (IsFavourite(name)) favourites.erase(std::remove(favourites.begin(), favourites.end(), name), favourites.end());
    else favourites.push_back(name);
}

AppSettings LoadSettings(const fs::path& file) {
    AppSettings s;
    const std::optional<std::string> text = ReadWholeFile(file);
    const json j = text ? json::parse(*text, nullptr, false) : json();
    if (!j.is_object()) return s;
    readName(j, "theme", s.theme, kThemeNames);
    readName(j, "quality", s.quality, kQualityNames);
    readName(j, "layout", s.layout, kLayoutNames);
    read(j, "uiScale", s.uiScale);
    s.uiScale = std::clamp(s.uiScale, 0.75f, 2.0f);
    read(j, "vsync", s.vsync);
    read(j, "adaptiveResolution", s.adaptiveResolution);
    read(j, "targetFps", s.targetFps);
    s.targetFps = std::clamp(s.targetFps, 20, 240);
    read(j, "autosave", s.autosave);
    read(j, "autosaveSeconds", s.autosaveSeconds);
    s.autosaveSeconds = std::clamp(s.autosaveSeconds, 10, 3600);
    read(j, "welcomeSeen", s.welcomeSeen);
    read(j, "toolShelf", s.toolShelf);
    read(j, "animations", s.animations);
    read(j, "intro", s.intro);
    read(j, "acceptedLegal", s.acceptedLegal);
    std::vector<std::string> recent;
    read(j, "recent", recent);
    for (auto it = recent.rbegin(); it != recent.rend(); ++it) s.AddRecent(fs::u8path(*it));
    read(j, "favourites", s.favourites);
    read(j, "used", s.used);
    if (s.used.size() > AppSettings::kMaxRecent) s.used.resize(AppSettings::kMaxRecent);
    readPath(j, "ffmpeg", s.ffmpeg);
    readPath(j, "blender", s.blender);
    if (j.contains("render")) s.render = RenderSettingsFrom(j["render"]);
    if (j.contains("keys") && j["keys"].is_object()) {
        // First free every key that moves, so that two actions can swap.
        std::vector<std::pair<Action, KeyChord>> changed;
        for (std::size_t i = 0; i < kActionCount; ++i) {
            const Action action = static_cast<Action>(i);
            std::string chordText = s.keys.Text(action);
            read(j["keys"], InfoOf(action).id, chordText);
            const auto chord = ParseChord(chordText);
            if (chord && *chord != s.keys[action]) changed.emplace_back(action, *chord);
        }
        for (const auto& c : changed) s.keys.Assign(c.first, {});
        for (const auto& c : changed) s.keys.Assign(c.first, c.second);
    }
    return s;
}

std::string SettingsText(const AppSettings& s) {
    json j = {{"theme", kThemeNames[static_cast<int>(s.theme)]}, {"quality", kQualityNames[static_cast<int>(s.quality)]},
              {"layout", kLayoutNames[static_cast<int>(s.layout)]}, {"uiScale", s.uiScale}, {"vsync", s.vsync},
              {"adaptiveResolution", s.adaptiveResolution}, {"targetFps", s.targetFps}, {"autosave", s.autosave},
              {"autosaveSeconds", s.autosaveSeconds}, {"welcomeSeen", s.welcomeSeen}, {"toolShelf", s.toolShelf},
              {"animations", s.animations}, {"intro", s.intro}, {"acceptedLegal", s.acceptedLegal}, {"ffmpeg", s.ffmpeg.u8string()},
              {"blender", s.blender.u8string()}, {"render", ToJson(s.render)}, {"favourites", s.favourites}, {"used", s.used}, {"recent", json::array()}, {"keys", json::object()}};
    for (const fs::path& p : s.recent) j["recent"].push_back(p.u8string());
    for (std::size_t i = 0; i < kActionCount; ++i) {  // only what differs, so that new standards reach old settings
        const Action action = static_cast<Action>(i);
        if (s.keys[action] != InfoOf(action).standard) j["keys"][InfoOf(action).id] = s.keys.Text(action);
    }
    return j.dump(2) + "\n";
}

bool SaveSettings(const fs::path& file, const AppSettings& s, std::string& outError) {
    return WriteFileSafely(file, SettingsText(s), outError);
}

float AdaptRenderScale(float scale, double gpuMs, int targetFps) {
    if (!(gpuMs > 0.0)) return scale;
    const double budget = 0.85 * 1000.0 / targetFps;  // the rest is for the interface
    // The gap between the two limits keeps the scale from going back and forth.
    if (gpuMs > budget) scale *= 0.95f;
    else if (gpuMs < 0.7 * budget) scale *= 1.02f;
    return std::clamp(scale, 0.5f, 1.0f);
}

SessionGuard::SessionGuard(fs::path folder) : folder_(std::move(folder)) {
    if (folder_.empty()) return;
    const std::wstring file = (folder_ / "session.lock").wstring();
    std::error_code ignored;
    const bool left = fs::exists(file, ignored);
    // Not shared: Windows refuses a second program, and lets go of the file if this one dies.
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return;
    handle_ = handle;
    crashed_ = left;
}

SessionGuard::~SessionGuard() {
    if (!handle_) return;
    CloseHandle(handle_);
    if (keep_ || std::uncaught_exceptions() > 0) return;
    std::error_code ignored;
    fs::remove(folder_ / "session.lock", ignored);
    fs::remove(autosaveFile(), ignored);
}

}
