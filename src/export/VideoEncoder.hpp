#pragma once

#include <optional>
#include <string>
#include <vector>

#include "export/RenderSettings.hpp"

namespace gravity {

// What to pass to ffmpeg, which runs in the folder of the frames. output may name another folder.
std::vector<std::string> FfmpegArguments(const RenderSettings& settings, const std::string& name, const std::string& output);
// The newest frame number in what ffmpeg prints with -progress.
std::optional<int> FfmpegProgress(const std::string& text);

}
