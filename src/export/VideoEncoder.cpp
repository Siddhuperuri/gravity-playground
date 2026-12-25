#include "export/VideoEncoder.hpp"

#include <cstdlib>

namespace gravity {

std::vector<std::string> FfmpegArguments(const RenderSettings& s, const std::string& name, const std::string& output) {
    std::vector<std::string> a = {"-hide_banner", "-nostdin", "-y", "-loglevel", "error", "-nostats", "-progress", "pipe:2",
                                  "-framerate", std::to_string(s.fps), "-start_number", "1",
                                  "-i", name + "_%06d" + kFrameExtensions[static_cast<int>(s.format)]};
    const bool prores = s.video == VideoFormat::Mov;
    // These codecs need even sides, and players expect the colours of HD television.
    a.insert(a.end(), {"-vf", std::string("pad=ceil(iw/2)*2:ceil(ih/2)*2,scale=out_color_matrix=bt709:out_range=tv,format=") + (prores ? "yuv422p10le" : "yuv420p"),
                       "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv"});
    switch (s.video) {
        case VideoFormat::WebM: a.insert(a.end(), {"-c:v", "libvpx-vp9", "-crf", "24", "-b:v", "0", "-row-mt", "1", "-cpu-used", "2", "-f", "webm"}); break;
        case VideoFormat::Mov: a.insert(a.end(), {"-c:v", "prores_ks", "-profile:v", "3", "-vendor", "apl0", "-f", "mov"}); break;
        default: a.insert(a.end(), {"-c:v", "libx264", "-preset", "medium", "-crf", "17", "-movflags", "+faststart", "-f", "mp4"}); break;
    }
    a.push_back(output);
    return a;
}

std::optional<int> FfmpegProgress(const std::string& text) {
    std::size_t at = text.rfind("frame=");
    if (at == std::string::npos) return std::nullopt;
    if (text.find('\n', at) == std::string::npos) {  // the number may be cut off
        if (at == 0) return std::nullopt;
        at = text.rfind("frame=", at - 1);
        if (at == std::string::npos) return std::nullopt;
    }
    return std::atoi(text.c_str() + at + 6);
}

}
