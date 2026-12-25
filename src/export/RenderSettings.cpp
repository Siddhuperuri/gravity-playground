#include "export/RenderSettings.hpp"

#include <iterator>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <nlohmann/json.hpp>

namespace gravity {

using nlohmann::json;

int AspectOf(const RenderSettings& s) {
    for (int i = 0; i < static_cast<int>(std::size(kAspectRatios)); ++i) {
        if (std::abs(s.width - static_cast<double>(s.height) * kAspectRatios[i].width / kAspectRatios[i].height) <= 1.0) return i;
    }
    return -1;
}

void SetPictureSize(RenderSettings& s, int height, double aspect) {
    height = std::min(height, static_cast<int>(RenderSettings::kMaxSize / aspect));
    s.height = std::clamp(height, 16, RenderSettings::kMaxSize);
    s.width = std::clamp(2 * static_cast<int>(std::lround(s.height * aspect / 2.0)), 16, RenderSettings::kMaxSize);  // videos want even sides
}

json ToJson(const RenderSettings& s) {
    return {{"width", s.width}, {"height", s.height}, {"fps", s.fps}, {"format", static_cast<int>(s.format)},
            {"video", static_cast<int>(s.video)}, {"jpegQuality", s.jpegQuality}, {"msaa", s.msaaSamples},
            {"supersampling", s.supersampling}, {"textures", s.textureQuality}, {"shadows", s.shadows}, {"bloom", s.bloom},
            {"lensing", s.lensing}, {"grid", s.grid}, {"trails", s.trails}, {"stars", s.stars}, {"depthOfField", s.depthOfField},
            {"motionBlur", s.motionBlurSamples}, {"shutter", s.shutter}, {"keepFrames", s.keepFrames},
            {"folder", s.folder.u8string()}, {"name", s.name}};
}

RenderSettings RenderSettingsFrom(const json& j) {
    RenderSettings s;
    if (!j.is_object()) return s;
    const auto number = [&](const char* key, auto& value, double least, double most) {
        const auto it = j.find(key);
        if (it == j.end() || !it->is_number()) return;
        const double v = it->get<double>();
        if (v >= least && v <= most) value = static_cast<std::decay_t<decltype(value)>>(v);
    };
    const auto flag = [&](const char* key, bool& value) {
        const auto it = j.find(key);
        if (it != j.end() && it->is_boolean()) value = it->get<bool>();
    };
    number("width", s.width, 16, RenderSettings::kMaxSize);
    number("height", s.height, 16, RenderSettings::kMaxSize);
    number("fps", s.fps, 1, 240);
    number("format", s.format, 0, 5);
    number("video", s.video, 0, 3);
    number("jpegQuality", s.jpegQuality, 1, 100);
    number("msaa", s.msaaSamples, 0, 16);
    number("supersampling", s.supersampling, 1.0, 2.0);
    number("textures", s.textureQuality, 0, 2);
    number("motionBlur", s.motionBlurSamples, 1, 64);
    number("shutter", s.shutter, 0.05, 1.0);
    flag("shadows", s.shadows), flag("bloom", s.bloom), flag("lensing", s.lensing), flag("grid", s.grid), flag("trails", s.trails);
    flag("stars", s.stars), flag("depthOfField", s.depthOfField), flag("keepFrames", s.keepFrames);
    if (j.contains("folder") && j["folder"].is_string()) s.folder = std::filesystem::u8path(j["folder"].get<std::string>());
    if (j.contains("name") && j["name"].is_string()) s.name = j["name"].get<std::string>();
    return s;
}

std::string SafeFileName(std::string name) {
    for (char& c : name) {
        if (static_cast<unsigned char>(c) < 32 || std::string("<>:\"/\\|?*%").find(c) != std::string::npos) c = '_';
    }
    while (!name.empty() && (name.back() == '.' || name.back() == ' ')) name.pop_back();
    while (!name.empty() && (name.front() == ' ' || name.front() == '-')) name.erase(0, 1);  // a dash would look like an option
    if (name.size() > 120) {
        name.resize(120);
        while (!name.empty() && (static_cast<unsigned char>(name.back()) & 0xC0) == 0x80) name.pop_back();  // not half a letter
        if (!name.empty() && static_cast<unsigned char>(name.back()) >= 0xC0) name.pop_back();
    }
    std::string stem = name.substr(0, name.find('.'));
    std::transform(stem.begin(), stem.end(), stem.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    const bool device = stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" ||
                        (stem.size() == 4 && (stem.compare(0, 3, "COM") == 0 || stem.compare(0, 3, "LPT") == 0) && std::isdigit(static_cast<unsigned char>(stem[3])));
    if (device) name = "_" + name;
    return name.empty() ? "Render" : name;
}

std::filesystem::path OutputFolder(const RenderSettings& s) {
    if (!s.folder.empty()) return s.folder;
    const wchar_t* home = _wgetenv(L"USERPROFILE");
    return std::filesystem::path(home ? home : L".") / "Videos" / "Gravity Playground";
}

std::string FrameFileName(const std::string& name, int number, FrameFormat format) {
    char digits[16];
    std::snprintf(digits, sizeof(digits), "_%06d", number);
    return name + digits + kFrameExtensions[static_cast<int>(format)];
}

}
