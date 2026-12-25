#pragma once

#include <filesystem>
#include <nlohmann/json_fwd.hpp>
#include <string>

namespace gravity {

enum class FrameFormat { Png, Jpeg, Tga, Tiff, Hdr, Exr };
enum class VideoFormat { None, Mp4, WebM, Mov };
inline constexpr const char* kFrameFormatNames[] = {"PNG", "JPEG", "TGA", "TIFF", "Radiance HDR", "OpenEXR"};
inline constexpr const char* kFrameExtensions[] = {".png", ".jpg", ".tga", ".tif", ".hdr", ".exr"};
inline constexpr const char* kVideoFormatNames[] = {"Frames only", "MP4 (H.264)", "WebM (VP9)", "MOV (ProRes)"};
inline constexpr const char* kVideoExtensions[] = {"", ".mp4", ".webm", ".mov"};
struct AspectRatio { const char* name; int width, height; };
inline constexpr AspectRatio kAspectRatios[] = {{"16:9", 16, 9}, {"21:9", 21, 9}, {"4:3", 4, 3}, {"1:1", 1, 1}};
constexpr bool IsHdr(FrameFormat format) { return format >= FrameFormat::Hdr; }

struct RenderSettings {
    static constexpr int kMaxSize = 8192;

    int width = 1920, height = 1080, fps = 30;
    FrameFormat format = FrameFormat::Png;
    VideoFormat video = VideoFormat::Mp4;
    int jpegQuality = 92;
    int msaaSamples = 4;
    float supersampling = 1.0f;  // side length of what is drawn, compared with the picture
    int textureQuality = 2;      // 0 to 2
    bool shadows = true, bloom = true, lensing = true, grid = false, trails = true, stars = true;
    bool depthOfField = true;    // where a camera has an aperture
    int motionBlurSamples = 1;   // 1 for none
    float shutter = 0.5f;        // share of a frame during which light is gathered
    bool keepFrames = true;      // after the video is made
    std::filesystem::path folder;  // empty for the Videos folder of the user
    std::string name = "Render";
};

int AspectOf(const RenderSettings& settings);  // index into kAspectRatios, -1 for any other shape
void SetPictureSize(RenderSettings& settings, int height, double aspect);  // smaller if the width would pass kMaxSize

nlohmann::json ToJson(const RenderSettings& settings);
// Missing or invalid values keep their standard.
RenderSettings RenderSettingsFrom(const nlohmann::json& json);

std::string SafeFileName(std::string name);  // without anything Windows or ffmpeg would misread
std::filesystem::path OutputFolder(const RenderSettings& settings);
std::string FrameFileName(const std::string& name, int number, FrameFormat format);  // number counts from 1

}
