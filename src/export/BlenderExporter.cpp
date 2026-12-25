#include "export/BlenderExporter.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <nlohmann/json.hpp>
#include <thread>

#include "core/AssetPaths.hpp"
#include "core/FileIO.hpp"
#include "export/ChildProcess.hpp"

namespace gravity {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

// Seven digits are all that Blender keeps, and make the file much smaller.
double brief(double v) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.7g", v);
    return std::strtod(text, nullptr);
}

// One number if it never changes, otherwise one per frame.
template <class Of>
json track(std::size_t count, Of&& of) {
    json all = json::array();
    bool changes = false;
    for (std::size_t k = 0; k < count; ++k) {
        all.push_back(brief(of(k)));
        changes |= all.back() != all.front();
    }
    return changes ? all : json::array({all.front()});
}

constexpr const char* kReadme =
    "This folder holds a scene from Gravity Playground for Blender 4.2 or newer.\n\n"
    "To open it:\n"
    "1. Start Blender and go to the Scripting workspace.\n"
    "2. Open export_to_blender.py there and press Run Script. The scene appears as a new scene beside yours.\n"
    "3. Save it as a .blend file.\n\n"
    "Or without opening Blender, in a command window in this folder:\n"
    "    blender -b --factory-startup --python-exit-code 1 --python export_to_blender.py -- --output scene.blend\n"
    "The output can also end in .usdc, .abc or .fbx.\n\n"
    "Each body carries its physical data under Object Properties, Custom Properties.\n"
    "Bodies may be drawn larger than they are; radius_m has the true radius.\n"
    "Keep the files of this folder together.\n";

}

bool WriteBlenderPackage(const fs::path& folder, const ExportScene& scene, std::string& outError) {
    std::error_code error;
    fs::create_directories(folder / "models", error);
    if (error) {
        outError = "Cannot create the folder " + folder.u8string() + ".";
        return false;
    }
    const std::size_t count = scene.frames.size();
    json bodies = json::array();
    for (std::size_t b = 0; b < scene.bodies.size(); ++b) {
        const ExportBody& body = scene.bodies[b];
        const CelestialVisuals& v = body.look;
        std::size_t first = 0, last = count - 1;
        while (first < last && !body.samples[first].present) ++first;
        while (last > first && !body.samples[last].present) --last;
        const bool modelled = scene.models.count(v.modelPath) > 0;
        json j = {
            {"name", v.name}, {"id", body.first.id}, {"type", CelestialTypeId(v.type)}, {"group", v.group},
            {"mass_kg", body.first.mass}, {"density_kg_m3", body.first.density}, {"radius_m", body.first.radius},
            {"temperature_k", v.temperatureK}, {"luminous", IsLuminousStar(v.type)}, {"particle", v.isParticle},
            {"model", modelled ? json("models/" + v.modelPath) : json()}, {"model_scale", 1.0 / v.modelBodyFraction},
            {"color", {v.color.r, v.color.g, v.color.b}}, {"glow", v.glowIntensity},
            {"first_frame", scene.frames[first]}, {"last_frame", last == count - 1 ? json() : json(scene.frames[last])},
            {"x", track(count, [&](std::size_t k) { return scene.Place(b, k).x; })},
            {"y", track(count, [&](std::size_t k) { return scene.Place(b, k).y; })},
            {"z", track(count, [&](std::size_t k) { return scene.Place(b, k).z; })},
            {"radius", track(count, [&](std::size_t k) { return scene.DrawnRadius(b, k); })},
            {"size_x", track(count, [&](std::size_t k) { return scene.DrawnRadius(b, k) * body.samples[k].stretch.x; })},
            {"size_y", track(count, [&](std::size_t k) { return scene.DrawnRadius(b, k) * body.samples[k].stretch.y; })},
            {"size_z", track(count, [&](std::size_t k) { return scene.DrawnRadius(b, k) * body.samples[k].stretch.z; })},
            {"light", track(count, [&](std::size_t k) { return static_cast<double>(body.samples[k].light); })},
            {"spin", track(count, [&](std::size_t k) { return static_cast<double>(body.samples[k].spin); })},
            {"azimuth_deg", track(count, [&](std::size_t k) { return static_cast<double>(body.samples[k].azimuthDeg); })},
            {"tilt_deg", track(count, [&](std::size_t k) { return static_cast<double>(body.samples[k].tiltDeg); })}};
        if (!body.colors.empty()) {
            static constexpr const char* names[] = {"red", "green", "blue", "glow_track"};
            for (int i = 0; i < 4; ++i) j[names[i]] = track(count, [&](std::size_t k) { return static_cast<double>(body.colors[k][i]); });
        }
        bodies.push_back(std::move(j));
    }
    json cameras = json::array();
    for (const ExportCamera& c : scene.cameras) {
        const auto of = [&](auto get) { return track(count, [&](std::size_t k) { return get(c.samples[k]); }); };
        cameras.push_back({{"name", c.camera.name},
                           {"x", of([&](const SceneCamera& s) { return scene.CameraPlace(s).x; })},
                           {"y", of([&](const SceneCamera& s) { return scene.CameraPlace(s).y; })},
                           {"z", of([&](const SceneCamera& s) { return scene.CameraPlace(s).z; })},
                           {"rotation_deg", of([](const SceneCamera& s) { return s.rotationDeg; })},
                           {"elevation_deg", of([](const SceneCamera& s) { return s.elevationDeg; })},
                           {"distance", of([&](const SceneCamera& s) { return scene.CameraDistance(s); })},
                           {"focal_length_mm", of([](const SceneCamera& s) { return s.focalLengthMm; })},
                           {"f_stop", of([](const SceneCamera& s) { return s.aperture; })}});
    }
    json markers = json::array(), cuts = json::array();
    for (const Marker& m : scene.markers) markers.push_back({{"frame", m.frame}, {"name", m.name}});
    for (const CameraCut& c : scene.cuts) cuts.push_back({{"frame", c.frame}, {"camera", c.camera}});
    const json root = {{"app", "GravityPlayground"}, {"version", 1}, {"title", scene.title}, {"fps", scene.fps},
                       {"frame_start", scene.startFrame}, {"frame_end", scene.endFrame}, {"frames", scene.frames},
                       {"metres_per_unit", scene.metresPerUnit}, {"origin_m", {scene.origin.x, scene.origin.y, scene.origin.z}},
                       {"seconds_per_frame", scene.secondsPerFrame}, {"bodies", std::move(bodies)},
                       {"cameras", std::move(cameras)}, {"camera_cuts", std::move(cuts)}, {"markers", std::move(markers)}};
    for (const auto& [name, model] : scene.models) {
        if (!WriteModelGlb(folder / "models" / fs::u8path(name), model, name, outError)) return false;
    }
    // Names from old files may not be valid UTF-8.
    return WriteFileSafely(folder / "scene_data.json", root.dump(-1, ' ', false, json::error_handler_t::replace), outError) &&
           WriteFileSafely(folder / "export_to_blender.py", FindEmbeddedAsset("blender/export_to_blender.py").value(), outError) &&
           WriteFileSafely(folder / "README.txt", kReadme, outError);
}

bool RunBlender(const fs::path& blender, const fs::path& folder, const fs::path& output, ExportProgress& progress, std::string& outError) {
    fs::path unfinished = output;
    unfinished.replace_filename(fs::u8path("unfinished ") += output.filename());  // the extension has to stay
    const std::string script = (folder / "export_to_blender.py").u8string();
    // Factory settings, so that the user's add-ons cannot get in the way.
    auto child = ChildProcess::Start(blender, {"-b", "--factory-startup", "--python-exit-code", "1", "--python", script, "--", "--output", unfinished.u8string()}, folder, outError);
    if (!child) return false;
    std::string printed;
    std::optional<int> code;
    while (!code && !progress.cancel) {
        code = child->ExitCode();
        printed += child->Read();
        const std::size_t at = printed.rfind("PROGRESS ");
        if (at != std::string::npos && printed.find('\n', at) != std::string::npos) progress.part = std::strtof(printed.c_str() + at + 9, nullptr);
        if (printed.size() > 65536) printed.erase(0, printed.size() - 65536);
        if (!code) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    child.reset();  // ends Blender after a cancellation
    std::error_code error;
    if (code == 0 && fs::exists(unfinished, error)) {
        fs::rename(unfinished, output, error);
        if (!error) return true;
        outError = "Cannot write " + output.u8string() + ". Close it in other programs and try again.";
    } else if (code) {
        // The last lines name the reason.
        std::size_t from = printed.size();
        for (int lines = 0; from > 0 && lines < 7; --from) lines += printed[from - 1] == '\n';
        outError = "Blender could not make the file. The folder " + folder.u8string() + " has everything to try it by hand.\n" + printed.substr(from);
    }
    fs::remove(unfinished, error);
    return false;
}

}
