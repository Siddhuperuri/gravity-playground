#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "export/RenderSettings.hpp"

namespace gravity {

// Red, green, blue; the top row first. Bytes for ordinary formats, light as floats for HDR ones.
struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> bytes;
    std::vector<float> light;
};

// The file appears only when it is complete, so what exists can be trusted.
bool WritePicture(const std::filesystem::path& file, const Picture& picture, FrameFormat format, int jpegQuality, std::string& outError);

}
