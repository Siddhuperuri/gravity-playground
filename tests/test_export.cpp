#include <gtest/gtest.h>
#include <stb_image_write.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <sstream>
#include <thread>

#include "astronomy/SceneCatalog.hpp"
#include "core/AssetPaths.hpp"
#include "core/FileIO.hpp"
#include "export/BlenderExporter.hpp"
#include "export/ChildProcess.hpp"
#include "export/ImageWriter.hpp"
#include "export/VideoEncoder.hpp"

using namespace gravity;
namespace fs = std::filesystem;

namespace {

struct Export : testing::Test {
    fs::path folder = fs::temp_directory_path() / ("gravity export " + std::string(testing::UnitTest::GetInstance()->current_test_info()->name()));
    std::string error;
    void SetUp() override {
        fs::remove_all(folder);
        fs::create_directories(folder);
    }
    void TearDown() override { fs::remove_all(folder); }

    static Picture picture(int width, int height, int shift = 0) {
        Picture p;
        p.width = width;
        p.height = height;
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) for (int c = 0; c < 3; ++c) {
            p.bytes.push_back(static_cast<uint8_t>((x + shift) * 4 + y * c));
            p.light.push_back(0.01f * static_cast<float>(x) + static_cast<float>(c) * 3.0f);
        }
        return p;
    }
    std::string wait(ChildProcess& child, int& code) {
        std::string text;
        const auto began = std::chrono::steady_clock::now();
        std::optional<int> done;
        while (!done && std::chrono::steady_clock::now() - began < std::chrono::seconds(30)) {
            done = child.ExitCode();
            text += child.Read();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        code = done.value_or(-1);
        return text;
    }
};

TEST_F(Export, EveryPictureFormatHasItsSignature) {
    const std::string signatures[] = {"\x89PNG", "\xFF\xD8\xFF", std::string("\0\0\x0A", 3), "II*", "#?RADIANCE", "\x76\x2F\x31\x01"};
    for (int i = 0; i < 6; ++i) {
        const auto format = static_cast<FrameFormat>(i);
        const fs::path file = folder / FrameFileName("shot", 7, format);
        ASSERT_TRUE(WritePicture(file, picture(37, 21), format, 90, error)) << error;
        EXPECT_EQ(ReadWholeFile(file)->substr(0, signatures[i].size()), signatures[i]) << kFrameFormatNames[i];
    }
    EXPECT_FALSE(WritePicture(folder / "none.png", {}, FrameFormat::Png, 90, error));
    EXPECT_FALSE(WritePicture(folder / "missing" / "a.png", picture(4, 4), FrameFormat::Png, 90, error));
}

TEST_F(Export, NamesAreSafeForWindowsAndFfmpeg) {
    EXPECT_EQ(SafeFileName("a/b:c%06d?"), "a_b_c_06d_");
    EXPECT_EQ(SafeFileName("  ..  "), "Render");
    EXPECT_EQ(SafeFileName("nul.txt"), "_nul.txt");
    EXPECT_EQ(SafeFileName("-y"), "y");
    EXPECT_EQ(SafeFileName("Föhn"), "Föhn");
    EXPECT_EQ(SafeFileName(std::string(119, 'a') + "ö").size(), 119u);
    EXPECT_EQ(FrameFileName("x", 12, FrameFormat::Jpeg), "x_000012.jpg");
}

TEST_F(Export, ReadsFfmpegProgress) {
    EXPECT_FALSE(FfmpegProgress("nothing"));
    EXPECT_EQ(FfmpegProgress("frame=12\nfps=3\nframe=48\nfps=9\n"), 48);
    EXPECT_EQ(FfmpegProgress("frame=12\nfps=3\nframe=4"), 12);  // cut off
    EXPECT_FALSE(FfmpegProgress("frame=4"));
}

TEST_F(Export, ChildProcessGetsArgumentsUnchanged) {
    const char* root = std::getenv("SystemRoot");
    ASSERT_TRUE(root);
    auto child = ChildProcess::Start(fs::path(root) / "System32" / "WindowsPowerShell" / "v1.0" / "powershell.exe",
                                     {"-NoProfile", "-Command", "Write-Output 'a b & c'; exit 3"}, folder, error);
    ASSERT_TRUE(child) << error;
    int code = 0;
    EXPECT_NE(wait(*child, code).find("a b & c"), std::string::npos);
    EXPECT_EQ(code, 3);
    EXPECT_FALSE(ChildProcess::Start(folder / "missing.exe", {}, folder, error));
    EXPECT_FALSE(error.empty());
}

TEST_F(Export, ChildProcessDoesNotHoldOurOpenFiles) {
    const fs::path file = folder / "open.txt";
    std::ofstream out(file);
    out << "x";
    auto child = ChildProcess::Start(fs::path(std::getenv("SystemRoot")) / "System32" / "WindowsPowerShell" / "v1.0" / "powershell.exe",
                                     {"-NoProfile", "-Command", "Start-Sleep 20"}, {}, error);
    ASSERT_TRUE(child) << error;
    out.close();
    std::error_code failed;
    fs::rename(file, folder / "moved.txt", failed);
    EXPECT_FALSE(failed) << failed.message();
    EXPECT_FALSE(child->ExitCode());  // it was still running
}

TEST_F(Export, FfmpegMakesEveryVideo) {
    const fs::path ffmpeg = FindFfmpeg({});
    if (ffmpeg.empty()) GTEST_SKIP() << "ffmpeg is not installed";
    RenderSettings s;
    for (int i = 1; i <= 10; ++i) ASSERT_TRUE(WritePicture(folder / fs::u8path(FrameFileName("Ünï test", i, s.format)), picture(65, 33, i), s.format, 90, error));
    for (const VideoFormat video : {VideoFormat::Mp4, VideoFormat::WebM, VideoFormat::Mov}) {
        s.video = video;
        const fs::path file = folder / (std::string("out") + kVideoExtensions[static_cast<int>(video)] + ".part");
        auto child = ChildProcess::Start(ffmpeg, FfmpegArguments(s, "Ünï test", file.u8string()), folder, error);
        ASSERT_TRUE(child) << error;
        int code = -1;
        const std::string text = wait(*child, code);
        EXPECT_EQ(code, 0) << text;
        EXPECT_EQ(FfmpegProgress(text), 10);
        EXPECT_GT(fs::file_size(file), 500u);
    }
}

// A star, a planet with a real model, its moon on a tilted orbit, and a body that falls into the star.
ExportRequest smallScene(const fs::path& folder, ExportFormat format) {
    ExportRequest r;
    r.settings.format = format;
    r.title = "Test \"scene\"";
    r.file = folder / (std::string("out") + InfoOf(format).extension);
    r.bakeFolder = folder;
    r.modelFolder = fs::path(GRAVITY_ASSET_DIR) / "models";
    SceneState& s = r.scene;
    const auto add = [&](const char* name, CelestialType type, double mass, double density, glm::dvec3 at, glm::dvec3 speed) {
        Body b;
        b.mass = mass;
        b.density = density;
        b.radius = ComputeRadiusFromMassDensity(mass, density);
        b.position = at;
        b.velocity = speed;
        const uint64_t id = s.world.AddBody(b);
        CelestialVisuals v;
        v.bodyId = id;
        v.name = name;
        v.type = type;
        s.visuals[id] = v;
        return id;
    };
    const uint64_t star = add("Sun", CelestialType::Star, SOLAR_MASS, 1410.0, {0, 0, 0.0}, {0, 0, 0.0});
    const uint64_t planet = add("=Planet, \"one\"", CelestialType::TerrestrialPlanet, EARTH_MASS, 5515.0, {AU, 0, 0.0}, {0, 29785.0, 0.0});
    const uint64_t moon = add("Moon", CelestialType::Moon, 7.34767309e22, 3344.0, {AU, 0.0, 3.844e8}, {-1022.0, 29785.0, 0.0});
    add("Doomed", CelestialType::Asteroid, 1.0e15, 2000.0, {2.0e9, 0, 0.0}, {-3.0e5, 0, 0.0});
    s.visuals[planet].modelPath = "Vesta_1_100.glb";
    s.visuals[planet].parentId = star;
    s.visuals[moon].parentId = planet;
    s.physics.collisions.mode = CollisionMode::Merge;
    s.time.timeScale = 86400.0;
    s.animation.endFrame = 40;
    SceneCamera camera;
    camera.name = "Close-up";
    camera.heightM = AU;
    camera.trackedBody = planet;
    camera.aperture = 2.8;
    const uint64_t id = s.animation.AddCamera(camera);
    s.animation.SetKey(id, Channel::CameraFocalLength, 1, 50.0);
    s.animation.SetKey(id, Channel::CameraFocalLength, 40, 85.0);
    s.visuals[planet].stretch = {1.0f, 1.0f, 0.5f};
    s.animation.SetKey(moon, Channel::Glow, 1, 0.0);
    s.animation.SetKey(moon, Channel::Glow, 40, 3.0);
    s.animation.SetCut(20, id);
    r.view.heightM = 3.0 * AU;
    return r;
}

nlohmann::json glbHeader(const fs::path& file) {
    const std::string bytes = ReadWholeFile(file).value_or("");
    uint32_t head[5] = {};
    if (bytes.size() < sizeof(head)) return {};
    std::memcpy(head, bytes.data(), sizeof(head));
    EXPECT_EQ(head[0], 0x46546C67u);
    EXPECT_EQ(head[2], bytes.size());
    return nlohmann::json::parse(bytes.substr(20, head[3]));
}

TEST_F(Export, GlbHoldsBodiesMotionAndPhysicalData) {
    const ExportRequest r = smallScene(folder, ExportFormat::Glb);
    ExportProgress progress;
    const ExportResult result = RunExport(r, progress);
    ASSERT_TRUE(result.ok) << result.error;
    const auto j = glbHeader(r.file);
    const auto node = [&](const std::string& name) {
        for (const auto& n : j["nodes"]) if (n.value("name", "") == name) return n;
        return nlohmann::json();
    };
    const auto planet = node("=Planet, \"one\"");
    EXPECT_EQ(planet["extras"]["mass_kg"], EARTH_MASS);
    EXPECT_EQ(planet["extras"]["celestial_type"], "TerrestrialPlanet");
    EXPECT_NEAR(planet["translation"][0].get<double>(), 20.0 / 3.0, 1e-3);  // 1 AU where 20 units show 3 AU
    EXPECT_NEAR(planet["scale"][1].get<double>() / planet["scale"][0].get<double>(), 0.5, 1e-6);  // y is the pole
    EXPECT_EQ(j["cameras"].size(), 2u);
    EXPECT_EQ(j["animations"].size(), 1u);
    EXPECT_GE(j["animations"][0]["channels"].size(), 4u);
    for (const auto& a : j["accessors"]) EXPECT_GT(a["count"].get<int>(), 0);
    // It is a valid model for our own reader too.
    EXPECT_GE(LoadModelData(r.file).parts.size(), 3u);
}

TEST_F(Export, GltfOfOneMomentHasNoMotion) {
    ExportRequest r = smallScene(folder, ExportFormat::Gltf);
    r.settings.animation = false;
    ExportProgress progress;
    ASSERT_TRUE(RunExport(r, progress).ok);
    const auto j = nlohmann::json::parse(*ReadWholeFile(r.file));
    EXPECT_FALSE(j.contains("animations"));
    EXPECT_EQ(j["buffers"][0]["uri"].get<std::string>().substr(0, 5), "data:");
}

TEST_F(Export, TiltedOrbitsLeaveThePlaneAndSizesStayVisible) {
    ExportProgress progress;
    ExportRequest r = smallScene(folder, ExportFormat::Glb);
    r.settings.animation = false;
    ExportScene s = CollectScene(r, progress);
    const glm::dvec3 planet = s.Place(1, 0), moon = s.Place(2, 0);
    EXPECT_NEAR(planet.z, 0.0, 1e-12);
    EXPECT_NEAR((moon.z - planet.z) * s.metresPerUnit, 3.844e8, 1.0);
    EXPECT_NEAR((moon.y - planet.y) * s.metresPerUnit, 0.0, 1.0);
    EXPECT_GT(s.DrawnRadius(2, 0) * s.metresPerUnit, s.bodies[2].first.radius);
    r.settings.enlargeBodies = false;
    s = CollectScene(r, progress);
    EXPECT_NEAR(s.DrawnRadius(2, 0) * s.metresPerUnit, s.bodies[2].first.radius, 1e-3);
}

TEST_F(Export, TablesHoldTheMotionUntilABodyIsGone) {
    ExportProgress progress;
    const ExportRequest csv = smallScene(folder, ExportFormat::Csv), json = smallScene(folder, ExportFormat::Json);
    ASSERT_TRUE(RunExport(csv, progress).ok);
    ASSERT_TRUE(RunExport(json, progress).ok);
    const auto j = nlohmann::json::parse(*ReadWholeFile(json.file));
    ASSERT_EQ(j["frame"].size(), 40u);
    ASSERT_EQ(j["bodies"].size(), 4u);
    std::size_t samples = 0;
    for (const auto& b : j["bodies"]) samples += b["x_m"].size();
    EXPECT_EQ(j["bodies"][1]["x_m"].size(), 40u);
    EXPECT_LT(j["bodies"][3]["x_m"].size(), 40u);  // merged with the star
    EXPECT_EQ(j["bodies"][1]["mass_kg"][0], EARTH_MASS);

    std::istringstream table(*ReadWholeFile(csv.file));
    std::string line;
    std::size_t rows = 0;
    std::getline(table, line);
    EXPECT_EQ(line, "frame,time_s,id,name,type,x_m,y_m,z_m,vx_m_s,vy_m_s,vz_m_s,mass_kg,radius_m");
    while (std::getline(table, line)) ++rows;
    EXPECT_EQ(rows, samples);
    EXPECT_NE(ReadWholeFile(csv.file)->find("\"'=Planet, \"\"one\"\"\""), std::string::npos);  // never a formula
}

TEST_F(Export, ObjPointsOnlyAtVerticesAndFilesThatExist) {
    const ExportRequest r = smallScene(folder, ExportFormat::Obj);
    ExportProgress progress;
    const ExportResult result = RunExport(r, progress);
    ASSERT_TRUE(result.ok) << result.error;
    std::istringstream obj(*ReadWholeFile(r.file));
    std::string line;
    long vertices = 0, highest = 0;
    while (std::getline(obj, line)) {
        if (line.rfind("v ", 0) == 0) ++vertices;
        if (line.rfind("f ", 0) != 0) continue;
        std::istringstream corners(line.substr(2));
        std::string corner;
        while (corners >> corner) highest = std::max(highest, std::stol(corner));
    }
    EXPECT_GT(vertices, 1000);
    EXPECT_EQ(highest, vertices);
    std::istringstream materials(*ReadWholeFile(folder / "out.mtl"));
    while (std::getline(materials, line)) if (line.rfind("map_Kd ", 0) == 0) EXPECT_TRUE(fs::exists(folder / fs::u8path(line.substr(7)))) << line;
}

TEST_F(Export, WithoutBlenderTheUserGetsAScriptAndInstructions) {
    const ExportRequest r = smallScene(folder, ExportFormat::Blend);
    ExportProgress progress;
    const ExportResult result = RunExport(r, progress);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_NE(result.note.find("Blender was not found"), std::string::npos);
    EXPECT_FALSE(fs::exists(r.file));
    const fs::path package = result.file;
    EXPECT_TRUE(fs::exists(package / "README.txt"));
    const std::string script = *ReadWholeFile(package / "export_to_blender.py");
    for (const char* part : {"import bpy", "BSDF_PRINCIPLED", "Emission Strength", "import_scene.gltf", "collections.new", "sensor_height", "aperture_fstop",
                             "frame_start", "frame_end", "render.fps", "mass_kg", "density_kg_m3", "radius_m", "celestial_type", "save_as_mainfile", "alembic_export", "usd_export", "export_scene.fbx"}) {
        EXPECT_NE(script.find(part), std::string::npos) << part;
    }
    EXPECT_EQ(script.find('\t'), std::string::npos);
    const auto j = nlohmann::json::parse(*ReadWholeFile(package / "scene_data.json"));
    EXPECT_EQ(j["frame_end"], 40);
    EXPECT_EQ(j["camera_cuts"][1]["camera"], 1);
    for (const auto& b : j["bodies"]) {
        // Everything the script reads.
        for (const char* key : {"name", "id", "type", "group", "mass_kg", "density_kg_m3", "radius_m", "temperature_k", "luminous", "particle", "model", "model_scale",
                                "color", "glow", "first_frame", "last_frame", "x", "y", "z", "radius", "spin", "tilt_deg", "azimuth_deg"}) EXPECT_TRUE(b.contains(key)) << key;
        for (const char* key : {"x", "y", "z", "radius", "spin", "tilt_deg", "azimuth_deg"}) EXPECT_TRUE(b[key].size() == 1 || b[key].size() == 40) << key;
        if (!b["model"].is_null()) EXPECT_TRUE(fs::exists(package / fs::u8path(b["model"].get<std::string>())));
    }
}

// Success means that Blender has opened the result again and found every body, camera and the motion.
void blenderMakes(const fs::path& folder, ExportFormat format) {
    ExportRequest r = smallScene(folder, format);
    r.blender = FindBlender({});
    if (r.blender.empty()) GTEST_SKIP() << "Blender is not installed";
    ExportProgress progress;
    const ExportResult result = RunExport(r, progress);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_FALSE(result.checked.empty());
    EXPECT_GT(fs::file_size(r.file), 50000u);
}
TEST_F(Export, BlenderBuildsTheProject) { blenderMakes(folder, ExportFormat::Blend); }
TEST_F(Export, BlenderBuildsUsd) { blenderMakes(folder, ExportFormat::Usd); }
TEST_F(Export, BlenderBuildsAlembic) { blenderMakes(folder, ExportFormat::Alembic); }
TEST_F(Export, BlenderBuildsFbx) { blenderMakes(folder, ExportFormat::Fbx); }

TEST_F(Export, ReportsWhatEachFormatKeepsAndLosesOfThisScene) {
    ExportProgress progress;
    const auto has = [](const std::vector<std::string>& list, const char* text) {
        return std::any_of(list.begin(), list.end(), [&](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    for (std::size_t i = 0; i < std::size(kExportFormats); ++i) {
        const auto format = static_cast<ExportFormat>(i);
        const ExportRequest r = smallScene(folder, format);
        ExportResult out;
        DescribeExport(r, CollectScene(r, progress), out);
        EXPECT_FALSE(out.preserved.empty()) << InfoOf(format).name;
        EXPECT_FALSE(out.omitted.empty()) << InfoOf(format).name;
        const bool data = format == ExportFormat::Csv || format == ExportFormat::Json;
        EXPECT_EQ(has(out.preserved, "focal length"), InfoOf(format).needsBlender) << InfoOf(format).name;
        EXPECT_EQ(has(out.preserved, "Camera cuts"), format == ExportFormat::Blend) << InfoOf(format).name;
        EXPECT_EQ(has(out.approximated, "larger than in reality"), !data) << InfoOf(format).name;
    }
    // A scene without them is not told about them.
    ExportRequest plain = smallScene(folder, ExportFormat::Glb);
    plain.scene.animation = {};
    plain.settings.animation = false;
    ExportResult out;
    DescribeExport(plain, CollectScene(plain, progress), out);
    EXPECT_FALSE(has(out.omitted, "focal length") || has(out.omitted, "cuts") || has(out.omitted, "glow"));
}

TEST_F(Export, DamagedFilesDoNotPassTheCheck) {
    ExportProgress progress;
    for (const ExportFormat format : {ExportFormat::Csv, ExportFormat::Json, ExportFormat::Obj, ExportFormat::Glb, ExportFormat::Gltf}) {
        const ExportRequest r = smallScene(folder, format);
        const ExportResult result = RunExport(r, progress);
        ASSERT_TRUE(result.ok) << result.error;
        EXPECT_FALSE(result.checked.empty());
        const ExportScene scene = CollectScene(r, progress);
        EXPECT_EQ(CheckExport(r, scene), "") << InfoOf(format).name;
        fs::resize_file(r.file, fs::file_size(r.file) * 2 / 3);
        EXPECT_NE(CheckExport(r, scene), "") << InfoOf(format).name;
    }
}

TEST_F(Export, PictureShapesKeepTheHeightAndEvenSides) {
    RenderSettings s;
    EXPECT_EQ(AspectOf(s), 0);
    for (int i = 0; i < static_cast<int>(std::size(kAspectRatios)); ++i) {
        const double aspect = static_cast<double>(kAspectRatios[i].width) / kAspectRatios[i].height;
        for (const int height : {480, 720, 1080, 2160, 8192}) {
            SetPictureSize(s, height, aspect);
            EXPECT_EQ(AspectOf(s), i) << height;
            EXPECT_EQ(s.width % 2, 0);
            EXPECT_LE(s.width, RenderSettings::kMaxSize);
            if (height <= 2160) EXPECT_EQ(s.height, height);
        }
    }
    SetPictureSize(s, 1080, 21.0 / 9.0);
    EXPECT_EQ(s.width, 2520);
    s.width = 1000;
    EXPECT_EQ(AspectOf(s), -1);
}

TEST_F(Export, CancellingLeavesNoFile) {
    const ExportRequest r = smallScene(folder, ExportFormat::Csv);
    ExportProgress progress;
    progress.cancel = true;
    const ExportResult result = RunExport(r, progress);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.empty()) << result.error;
    EXPECT_TRUE(fs::is_empty(folder));
}

}
