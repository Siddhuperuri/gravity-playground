#include "export/ExportManager.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <glm/mat3x3.hpp>
#include <optional>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <system_error>
#include <unordered_map>

#include "core/FileIO.hpp"
#include "export/BlenderExporter.hpp"
#include "export/RenderSettings.hpp"

namespace gravity {

namespace fs = std::filesystem;

namespace {

constexpr double kViewUnits = 20.0;          // height of the view in the 3D program
constexpr std::size_t kMaxSamples = 300000;  // for the 3D formats; more makes other programs very slow

struct Cancelled {};

bool isData(ExportFormat f) { return f == ExportFormat::Csv || f == ExportFormat::Json; }

void append(std::string& text, double value) {
    char digits[40];
    text.append(digits, std::to_chars(digits, digits + sizeof(digits), value).ptr);  // shortest exact form
}

std::string csvText(const std::string& text) {
    // A leading sign would make a spreadsheet run the name as a formula.
    std::string out = "\"";
    if (!text.empty() && std::string("=+-@\t\r").find(text[0]) != std::string::npos) out += '\'';
    for (const char c : text) {
        if (c == '"') out += '"';
        out += c;
    }
    return out + "\"";
}

// Too large to build in memory first, so it goes to the disk piece by piece and gets its name at the end.
void stream(const fs::path& file, ExportProgress& progress, std::size_t steps, const std::function<void(std::size_t, std::string&)>& step) {
    fs::path part = file;
    part += ".part";
    std::error_code error;
    try {
        std::ofstream out(part, std::ios::binary);
        std::string text;
        for (std::size_t i = 0; i < steps && out; ++i) {
            if (progress.cancel) throw Cancelled{};
            step(i, text);
            if (text.size() > (1u << 20) || i + 1 == steps) {
                out << text;
                text.clear();
            }
            progress.part = static_cast<float>(i + 1) / static_cast<float>(steps);
        }
        out.close();
        if (!out) throw std::runtime_error("Cannot write " + file.u8string() + ". Is the disk full, or the folder protected?");
        fs::rename(part, file, error);
        if (error) throw std::runtime_error("Cannot replace " + file.u8string() + ". Close it in other programs and try again.");
    } catch (...) {
        fs::remove(part, error);
        throw;
    }
}

void writeCsv(const ExportScene& s, const fs::path& file, ExportProgress& progress) {
    stream(file, progress, s.frames.size(), [&](std::size_t k, std::string& text) {
        if (k == 0) text = "frame,time_s,id,name,type,x_m,y_m,z_m,vx_m_s,vy_m_s,vz_m_s,mass_kg,radius_m\n";
        for (const ExportBody& b : s.bodies) {
            const BodySample& p = b.samples[k];
            if (!p.present) continue;
            text += std::to_string(s.frames[k]) + ',';
            append(text, s.elapsed[k]);
            text += ',' + std::to_string(b.first.id) + ',' + csvText(b.look.name) + ',' + CelestialTypeId(b.look.type);
            for (const double v : {p.position.x, p.position.y, p.position.z, p.velocity.x, p.velocity.y, p.velocity.z, p.mass, p.radius}) {
                text += ',';
                append(text, v);
            }
            text += '\n';
        }
    });
}

void writeJson(const ExportScene& s, const fs::path& file, ExportProgress& progress) {
    stream(file, progress, s.bodies.size() + 2, [&](std::size_t i, std::string& text) {
        const auto list = [&](const char* name, auto of) {
            text += std::string(",\"") + name + "\":[";
            for (std::size_t k = 0, n = 0; k < s.frames.size(); ++k) {
                if (!s.bodies[i - 1].samples[k].present) continue;
                if (n++) text += ',';
                append(text, of(k));
            }
            text += ']';
        };
        if (i == 0) {
            const nlohmann::json head = {{"app", "GravityPlayground"}, {"title", s.title}, {"fps", s.fps}, {"units", "SI: m, kg, s"},
                                         {"frame", s.frames}, {"time_s", s.elapsed}};
            text = head.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            text.pop_back();
            text += ",\"bodies\":[\n";
            return;
        }
        if (i > s.bodies.size()) {
            text += "]}\n";
            return;
        }
        const ExportBody& b = s.bodies[i - 1];
        std::size_t first = 0;
        while (first + 1 < s.frames.size() && !b.samples[first].present) ++first;
        const nlohmann::json facts = {{"id", b.first.id}, {"name", b.look.name}, {"type", CelestialTypeId(b.look.type)},
                                      {"density_kg_m3", b.first.density}, {"first_index", first}};  // into frame and time_s
        text += (i > 1 ? ",\n" : "") + facts.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        text.pop_back();
        list("x_m", [&](std::size_t k) { return b.samples[k].position.x; });
        list("y_m", [&](std::size_t k) { return b.samples[k].position.y; });
        list("z_m", [&](std::size_t k) { return b.samples[k].position.z; });
        list("vx_m_s", [&](std::size_t k) { return b.samples[k].velocity.x; });
        list("vy_m_s", [&](std::size_t k) { return b.samples[k].velocity.y; });
        list("vz_m_s", [&](std::size_t k) { return b.samples[k].velocity.z; });
        list("mass_kg", [&](std::size_t k) { return b.samples[k].mass; });
        list("radius_m", [&](std::size_t k) { return b.samples[k].radius; });
        text += '}';
    });
}

void writeObj(const ExportScene& s, const fs::path& file, ExportProgress& progress) {
    const std::string name = file.stem().u8string();
    std::string materials, error;
    std::map<std::string, std::vector<std::string>> pictures;  // of each model
    for (const auto& [model, data] : s.models) {
        for (std::size_t t = 0; t < data.textures.size(); ++t) {
            const auto& bytes = data.textures[t].encoded;
            const std::string picture = name + "_" + SafeFileName(fs::u8path(model).stem().u8string()) + "_" + std::to_string(t) + ImageExtension(bytes);
            if (!WriteFileSafely(file.parent_path() / fs::u8path(picture), {reinterpret_cast<const char*>(bytes.data()), bytes.size()}, error)) throw std::runtime_error(error);
            pictures[model].push_back(picture);
        }
    }
    const ModelData sphere = MakeSphere(48, 24), dot = MakeSphere(8, 6);
    std::size_t vertices = 1;
    stream(file, progress, s.bodies.size(), [&](std::size_t b, std::string& text) {
        const auto row = [](std::string& out, const char* key, std::initializer_list<float> values) {
            out += key;
            for (const float v : values) {
                out += ' ';
                char digits[24];
                out.append(digits, std::to_chars(digits, digits + sizeof(digits), v).ptr);
            }
            out += '\n';
        };
        if (b == 0) text = "# Gravity Playground, " + std::to_string(s.metresPerUnit) + " metres per unit\nmtllib " + name + ".mtl\n";
        const ExportBody& body = s.bodies[b];
        const auto model = s.models.find(body.look.modelPath);
        const bool modelled = model != s.models.end();
        const ModelData& shape = modelled ? model->second : body.look.isParticle ? dot : sphere;
        const glm::mat3 turn = glm::mat3_cast(BodyTurn(body.samples[0]));
        const glm::vec3 place(s.Place(b, 0));
        const glm::vec3 stretch(body.samples[0].stretch.x, body.samples[0].stretch.z, body.samples[0].stretch.y);  // y is the pole here
        const glm::vec3 size = static_cast<float>(s.DrawnRadius(b, 0)) / body.look.modelBodyFraction * stretch;
        std::string label = body.look.name + "_" + std::to_string(body.first.id);
        for (char& c : label) if (static_cast<unsigned char>(c) <= ' ') c = '_';
        text += "o " + label + "\n";
        for (std::size_t m = 0; m < shape.materials.size(); ++m) {
            const ModelMaterial& from = shape.materials[m];
            const glm::vec4 color = modelled ? from.color : body.look.color;
            materials += "newmtl " + label + "_" + std::to_string(m) + "\n";
            row(materials, "Kd", {color.r, color.g, color.b});
            if (IsLuminousStar(body.look.type)) row(materials, "Ke", {color.r, color.g, color.b});
            row(materials, "d", {color.a});
            if (from.texture >= 0) materials += "map_Kd " + pictures[model->first][static_cast<std::size_t>(from.texture)] + "\n";
        }
        for (const ModelPart& part : shape.parts) {
            for (const ModelVertex& v : part.vertices) {
                const glm::vec3 p = place + turn * (size * v.position), n = glm::normalize(turn * (v.normal / stretch));
                row(text, "v", {p.x, p.y, p.z});
                row(text, "vt", {v.uv.x, 1.0f - v.uv.y});  // OBJ counts from the bottom
                row(text, "vn", {n.x, n.y, n.z});
            }
            text += "usemtl " + label + "_" + std::to_string(part.material) + "\n";
            for (std::size_t i = 0; i < part.indices.size(); i += 3) {
                text += 'f';
                for (std::size_t c = 0; c < 3; ++c) {
                    const std::string index = std::to_string(vertices + part.indices[i + c]);
                    text += ' ' + index + '/' + index + '/' + index;
                }
                text += '\n';
            }
            vertices += part.vertices.size();
        }
    });
    if (!WriteFileSafely(file.parent_path() / fs::u8path(name + ".mtl"), materials, error)) throw std::runtime_error(error);
}

}

glm::dvec3 ExportScene::Place(std::size_t index, std::size_t k) const {
    return (bodies[index].samples[k].position - origin) / metresPerUnit;
}

glm::dvec3 ExportScene::CameraPlace(const SceneCamera& c) const {
    // A 50 mm lens on a 24 mm high sensor shows heightM from here.
    const double turn = c.rotationDeg * PI / 180.0, up = c.elevationDeg * PI / 180.0;
    const glm::dvec3 toward(std::sin(turn) * std::cos(up), -std::cos(turn) * std::cos(up), std::sin(up));
    return (c.position - origin) / metresPerUnit + CameraDistance(c) * toward;
}

double ExportScene::CameraDistance(const SceneCamera& c) const { return c.heightM * 50.0 / 24.0 / metresPerUnit; }

double ExportScene::DrawnRadius(std::size_t index, std::size_t k) const {
    const ExportBody& body = bodies[index];
    const BodySample& s = body.samples[k];
    const double least = metresPerPixel * (body.look.isParticle ? 1.2 : MinPixelRadius(body.look.type));
    return std::max(s.radius * s.scale, least) / metresPerUnit;
}

glm::quat BodyTurn(const BodySample& s) {
    return glm::angleAxis(static_cast<float>(s.azimuthDeg * PI / 180.0), glm::vec3(0.0f, 0.0f, 1.0f)) *
           glm::angleAxis(static_cast<float>((s.tiltDeg + 90.0) * PI / 180.0), glm::vec3(1.0f, 0.0f, 0.0f)) *
           glm::angleAxis(static_cast<float>(std::remainder(s.spin, 2.0 * PI)), glm::vec3(0.0f, 1.0f, 0.0f));
}

ExportScene CollectScene(const ExportRequest& r, ExportProgress& progress) {
    const AnimationClip& clip = r.scene.animation;
    const ExportSettings& settings = r.settings;
    const bool data = isData(settings.format), moves = settings.animation && InfoOf(settings.format).animates;
    ExportScene s;
    s.title = r.title.empty() ? "Gravity Playground" : r.title;
    s.fps = clip.fps;
    s.secondsPerFrame = SecondsPerFrame(r.scene);
    s.markers = clip.markers;

    std::optional<SimulationBake> bake;
    if (moves) {
        progress.stage = ExportStage::Simulating;
        std::string error;
        const fs::path file = FindOrRecordBake(r.scene, r.bake, r.bakeFolder, &progress.part, &progress.cancel, error);
        if (!file.empty()) bake = SimulationBake::Open(file, error);
        if (!bake) {
            if (progress.cancel) throw Cancelled{};
            throw std::runtime_error(error);
        }
    }
    progress.stage = ExportStage::Writing;
    progress.part = 0.0f;
    const VisualsMap& looks = r.scene.visuals;
    const auto lookOf = [&](uint64_t id) -> CelestialVisuals {
        auto it = looks.find(id);
        if (it != looks.end()) return it->second;
        if (bake) {
            it = bake->visuals().find(id);
            if (it != bake->visuals().end()) return it->second;
        }
        CelestialVisuals debris;
        debris.name = "Debris";
        debris.color = {0.6f, 0.6f, 0.6f, 1.0f};
        debris.glowIntensity = 0.0f;
        return debris;
    };

    s.startFrame = moves ? clip.startFrame : static_cast<int>(std::lround(r.frame));
    s.endFrame = moves ? clip.endFrame : s.startFrame;
    const std::size_t length = static_cast<std::size_t>(s.endFrame - s.startFrame + 1), bodies = std::max<std::size_t>(r.scene.world.bodies.size(), 1);
    std::size_t step = static_cast<std::size_t>(std::max(settings.step, 1));
    if (settings.step == 0 && !data) step = std::max<std::size_t>((length * bodies + kMaxSamples - 1) / kMaxSamples, 1);
    for (std::size_t f = 0; f < length; f += step) s.frames.push_back(s.startFrame + static_cast<int>(f));
    if (s.frames.back() != s.endFrame) s.frames.push_back(s.endFrame);
    const std::size_t count = s.frames.size();

    std::set<uint64_t> recolored;
    for (const AnimationTrack& t : clip.tracks) if (t.channel >= Channel::Red && t.channel <= Channel::Glow) recolored.insert(t.target);
    std::unordered_map<uint64_t, std::size_t> indexOf;
    s.cameras.push_back({r.view, {}});
    s.cameras[0].camera.name = "View";
    for (const SceneCamera& c : clip.cameras) s.cameras.push_back({c, {}});
    const auto cameraIndex = [&](uint64_t id) {
        for (std::size_t i = 1; i < s.cameras.size(); ++i) if (s.cameras[i].camera.id == id) return static_cast<uint64_t>(i);
        return uint64_t{0};
    };

    for (std::size_t k = 0; k < count; ++k) {
        if (progress.cancel) throw Cancelled{};
        const double frame = moves ? s.frames[k] : r.frame;
        PhysicsWorld world;
        std::vector<float> spin;
        s.elapsed.push_back(r.scene.time.elapsedSimTime);
        if (bake) {
            const BakedFrame* baked = bake->At(frame);
            if (!baked) throw std::runtime_error("The recording of the simulation can no longer be read.");
            world.bodies = baked->bodies;
            spin = baked->spin;
            s.elapsed.back() = baked->elapsedSimTime;
        } else {
            world.bodies = r.scene.world.bodies;
        }
        VisualsMap visuals;
        for (std::size_t i = 0; i < world.bodies.size(); ++i) {
            CelestialVisuals& v = visuals[world.bodies[i].id] = lookOf(world.bodies[i].id);
            if (!spin.empty()) v.spinAngleRad = spin[i];
        }
        ApplyAnimation(clip, frame, world, visuals);
        for (const Body& b : world.bodies) {
            const CelestialVisuals& v = visuals.at(b.id);
            if (!data && (v.hidden || v.type == CelestialType::Nebula)) continue;
            auto known = indexOf.find(b.id);
            if (known == indexOf.end()) {
                known = indexOf.emplace(b.id, s.bodies.size()).first;
                ExportBody body;
                body.first = b;
                body.look = v;
                body.samples.resize(count);
                if (recolored.count(b.id)) body.colors.assign(count, glm::vec4(v.color.r, v.color.g, v.color.b, v.glowIntensity));
                s.bodies.push_back(std::move(body));
            }
            ExportBody& body = s.bodies[known->second];
            body.samples[k] = {b.position, b.velocity, b.mass, b.radius, v.spinAngleRad, v.axialTiltDeg, v.poleAzimuthDeg, v.visualScale, v.lightIntensity,
                               v.modelPath.empty() ? glm::vec3(1.0f) : v.stretch, true};
            if (!body.colors.empty()) body.colors[k] = glm::vec4(v.color.r, v.color.g, v.color.b, v.glowIntensity);
        }
        SceneCamera view = r.view;
        if (const Body* tracked = view.trackedBody ? world.FindBody(view.trackedBody) : nullptr) view.position += tracked->position;
        s.cameras[0].samples.push_back(view);
        for (std::size_t i = 1; i < s.cameras.size(); ++i) s.cameras[i].samples.push_back(clip.EvaluateCamera(s.cameras[i].camera.id, frame, world).value_or(s.cameras[i].camera));
        if (!data) progress.part = 0.5f * static_cast<float>(k + 1) / static_cast<float>(count);
    }
    if (s.bodies.empty()) throw std::runtime_error("There is nothing to export. Hidden bodies and nebulae are left out.");
    // A body that is not there waits where it appears, or stays where it was last.
    for (ExportBody& b : s.bodies) {
        std::size_t first = 0;
        while (!b.samples[first].present) ++first;
        for (std::size_t k = 0; k < count; ++k) {
            if (b.samples[k].present) continue;
            b.samples[k] = b.samples[k < first ? first : k - 1];
            b.samples[k].present = false;
        }
    }
    if (moves) {
        s.cuts.push_back({s.startFrame, cameraIndex(clip.CameraAt(s.startFrame))});
        for (const CameraCut& cut : clip.cuts) if (cut.frame > s.startFrame && cut.frame <= s.endFrame) s.cuts.push_back({cut.frame, cameraIndex(cut.camera)});
    }
    const SceneCamera& view = s.cameras[0].samples[0];
    s.origin = view.position;
    s.metresPerUnit = view.heightM / kViewUnits;
    s.metresPerPixel = settings.enlargeBodies ? view.heightM / 1080.0 : 0.0;

    if (data) return s;
    for (const ExportBody& b : s.bodies) {
        const std::string& name = b.look.modelPath;
        if (name.empty() || s.models.count(name)) continue;
        if (progress.cancel) throw Cancelled{};
        try {
            s.models.emplace(name, LoadModelData(r.modelFolder / fs::u8path(name)));
        } catch (const std::exception& e) {
            std::cerr << "Exporting a sphere instead of " << name << ": " << e.what() << std::endl;
        }
    }
    return s;
}

void DescribeExport(const ExportRequest& r, const ExportScene& s, ExportResult& out) {
    const ExportFormat format = r.settings.format;
    const auto is = [&](std::initializer_list<ExportFormat> list) { return std::find(list.begin(), list.end(), format) != list.end(); };
    const auto keep = [&](std::string text) { out.preserved.push_back(std::move(text)); };
    const auto change = [&](std::string text) { out.approximated.push_back(std::move(text)); };
    const auto drop = [&](std::string text) { out.omitted.push_back(std::move(text)); };
    const std::size_t count = s.frames.size();
    const std::string bodies = std::to_string(s.bodies.size()) + (s.bodies.size() == 1 ? " body" : " bodies");
    const std::string when = count > 1 ? " in " + std::to_string(count) + " frames" : " at this moment";
    const auto keyed = [&](std::initializer_list<Channel> list) {
        return std::any_of(r.scene.animation.tracks.begin(), r.scene.animation.tracks.end(), [&](const AnimationTrack& t) { return std::find(list.begin(), list.end(), t.channel) != list.end(); });
    };
    const auto anyBody = [&](auto test) { return std::any_of(s.bodies.begin(), s.bodies.end(), test); };
    const auto anyCamera = [&](auto test) {
        return std::any_of(s.cameras.begin(), s.cameras.end(), [&](const ExportCamera& c) { return std::any_of(c.samples.begin(), c.samples.end(), [&](const SceneCamera& now) { return test(c.samples[0], now); }); });
    };
    if (count > 1 && s.frames[1] - s.frames[0] > 1) change("Motion has a sample every " + std::to_string(s.frames[1] - s.frames[0]) + " frames, with straight lines between them.");
    if (isData(format)) {
        keep("Position, velocity, mass and radius of " + bodies + when + ", with every digit.");
        keep("Names and types.");
        if (format == ExportFormat::Json) keep("Density.");
        else drop("Density. It follows from mass and radius.");
        drop("Colours, models, light, cameras and markers.");
        return;
    }
    const bool moving = count > 1;
    keep("Shape, place, size and turn of " + bodies + when + ".");
    change("Positions have about 7 digits. CSV and JSON have them all.");
    if (s.metresPerPixel > 0.0 && anyBody([&](const ExportBody& b) { return s.DrawnRadius(static_cast<std::size_t>(&b - s.bodies.data()), 0) * s.metresPerUnit > 1.01 * b.samples[0].radius * b.samples[0].scale; })) {
        change("Small bodies are larger than in reality, so that they can be seen.");
    }
    if (is({ExportFormat::Alembic})) drop("Materials, colours and textures.");
    else keep("Materials, colours and textures.");
    if (is({ExportFormat::Obj, ExportFormat::Alembic})) drop("Physical data such as mass.");
    else keep("Mass, density, radius and type of each body, as custom data.");
    std::set<std::string> missing;
    for (const ExportBody& b : s.bodies) if (!b.look.modelPath.empty() && !s.models.count(b.look.modelPath)) missing.insert(b.look.modelPath);
    for (const std::string& name : missing) change("A sphere stands in for the model " + name + ", which could not be read.");

    const auto stars = std::count_if(s.bodies.begin(), s.bodies.end(), [](const ExportBody& b) { return IsLuminousStar(b.look.type) && !b.look.isParticle; });
    const bool lightChanges = anyBody([](const ExportBody& b) { return b.samples[0].light != 1.0f || std::any_of(b.samples.begin(), b.samples.end(), [&](const BodySample& p) { return p.light != b.samples[0].light; }); });
    if (stars > 0) {
        if (is({ExportFormat::Obj, ExportFormat::Alembic})) drop("The light that stars give.");
        else change(is({ExportFormat::Glb, ExportFormat::Gltf}) ? "Stars are lamps of one fixed brightness." : stars > 8 ? "Only the first 8 stars are lamps." : "Starlight comes from lamps that fade with distance, so far bodies look darker.");
    }
    if (lightChanges && is({ExportFormat::Glb, ExportFormat::Gltf, ExportFormat::Usd, ExportFormat::Fbx})) drop("Changes to how strongly a star shines.");

    if (format == ExportFormat::Obj) {
        drop("Cameras and motion.");
    } else {
        keep(std::to_string(s.cameras.size()) + (s.cameras.size() == 1 ? " camera." : " cameras."));
        if (anyCamera([](const SceneCamera& first, const SceneCamera& now) { return first.focalLengthMm != now.focalLengthMm; })) {
            if (is({ExportFormat::Glb, ExportFormat::Gltf})) drop("The changing focal length. Cameras keep their first one.");
            else keep("The changing focal length.");
        }
        if (anyCamera([](const SceneCamera&, const SceneCamera& now) { return now.aperture > 0.0; })) {
            if (is({ExportFormat::Blend, ExportFormat::Usd})) keep("Depth of field.");
            else if (format == ExportFormat::Fbx) change("Depth of field keeps its distance but not the aperture.");
            else drop("Depth of field.");
        }
        if (anyCamera([](const SceneCamera&, const SceneCamera& now) { return !now.perspective; })) change("Flat views become perspective cameras that show the same area.");
    }
    if (s.cuts.size() > 1 || !s.markers.empty()) {
        if (format == ExportFormat::Blend) keep("Camera cuts and markers.");
        else drop("Camera cuts and markers.");
    }
    if (moving) {
        if (anyBody([](const ExportBody& b) { return !b.colors.empty(); })) {
            if (format == ExportFormat::Blend) keep("Changing colours and glow.");
            else if (format != ExportFormat::Alembic) drop("Changes of colour and glow. Bodies keep their first look.");
        }
        if (anyBody([](const ExportBody& b) { return std::any_of(b.samples.begin(), b.samples.end(), [](const BodySample& p) { return !p.present; }); })) {
            if (is({ExportFormat::Glb, ExportFormat::Gltf})) change("Bodies that merge or appear later shrink to nothing while they are gone.");
            else if (format == ExportFormat::Fbx) drop("The moment at which bodies merge or appear. They stay visible.");
            else keep("The moment at which bodies merge or appear.");
        }
    }
    if (keyed({Channel::Tint, Channel::Emission, Channel::ParticleSize, Channel::ParticleGlow}) ||
        anyBody([](const ExportBody& b) { return !b.look.modelPath.empty() && (b.look.tint > 0.0f || b.look.emission > 0.0f); })) {
        drop("Tint and self-emission of models, and changes to all particles.");
    }
    const auto hidden = std::count_if(r.scene.world.bodies.begin(), r.scene.world.bodies.end(), [&](const Body& b) {
        const auto it = r.scene.visuals.find(b.id);
        return it != r.scene.visuals.end() && (it->second.hidden || it->second.type == CelestialType::Nebula);
    });
    if (hidden > 0) drop(std::to_string(hidden) + (hidden == 1 ? " hidden body or nebula." : " hidden bodies and nebulae."));
    drop("Trails, overlays, background stars, lensing and events such as supernovae.");
}

std::string CheckExport(const ExportRequest& r, const ExportScene& s) {
    const auto missing = [](const char* what) { return std::string(what) + " are missing."; };
    std::ifstream in(r.file, std::ios::binary);
    if (!in) return "it cannot be opened.";
    switch (r.settings.format) {
        case ExportFormat::Csv: {
            std::size_t expected = 1, rows = 0, commas = 0;
            for (const ExportBody& b : s.bodies) for (const BodySample& p : b.samples) expected += p.present;
            bool quoted = false;
            std::string part(1u << 20, '\0');
            while (in.read(part.data(), static_cast<std::streamsize>(part.size())), in.gcount() > 0) {
                for (std::streamsize i = 0; i < in.gcount(); ++i) {
                    const char c = part[static_cast<std::size_t>(i)];
                    if (c == '"') quoted = !quoted;
                    else if (!quoted && c == ',') ++commas;
                    else if (!quoted && c == '\n') {
                        if (commas != 12) return "row " + std::to_string(rows + 1) + " is damaged.";
                        ++rows;
                        commas = 0;
                    }
                }
            }
            return rows == expected && commas == 0 ? "" : missing("rows");
        }
        case ExportFormat::Json: return nlohmann::json::accept(in) ? "" : "it is not valid JSON.";
        case ExportFormat::Obj: {
            std::size_t vertices = 0, objects = 0;
            std::string line;
            while (std::getline(in, line)) {
                if (line.compare(0, 2, "o ") == 0) ++objects;
                else if (line.compare(0, 2, "v ") == 0) ++vertices;
                else if (line.compare(0, 2, "f ") == 0) {
                    // Every face names vertices above it.
                    int corners = 0;
                    for (std::size_t at = line.find(' '); at != std::string::npos; at = line.find(' ', at + 1), ++corners) {
                        const std::size_t index = std::strtoull(line.c_str() + at + 1, nullptr, 10);
                        if (index == 0 || index > vertices) return "a face names a point that is not there.";
                    }
                    if (corners != 3) return "a face is damaged.";
                }
            }
            if (objects != s.bodies.size()) return missing("bodies");
            fs::path materials = r.file;
            std::ifstream list(materials.replace_extension(".mtl"));
            if (!list) return missing("the materials");
            std::error_code error;
            while (std::getline(list, line)) {
                if (line.compare(0, 7, "map_Kd ") == 0 && !fs::exists(r.file.parent_path() / fs::u8path(line.substr(7)), error)) return missing("textures");
            }
            return {};
        }
        case ExportFormat::Glb:
        case ExportFormat::Gltf: return CheckSceneGltf(r.file, s, r.settings.format == ExportFormat::Glb);
        default: return {};
    }
}

ExportResult RunExport(const ExportRequest& r, ExportProgress& progress) {
    ExportResult result;
    result.file = r.file;
    try {
        const ExportScene scene = CollectScene(r, progress);
        const ExportFormatInfo& info = InfoOf(r.settings.format);
        switch (r.settings.format) {
            case ExportFormat::Csv: writeCsv(scene, r.file, progress); break;
            case ExportFormat::Json: writeJson(scene, r.file, progress); break;
            case ExportFormat::Obj: writeObj(scene, r.file, progress); break;
            case ExportFormat::Glb:
            case ExportFormat::Gltf:
                if (!WriteSceneGltf(r.file, scene, r.settings.format == ExportFormat::Glb, result.error)) return result;
                break;
            default: {
                const fs::path folder = r.file.parent_path() / (fs::u8path(r.file.stem().u8string() + " for Blender"));
                if (!WriteBlenderPackage(folder, scene, result.error)) return result;
                if (r.blender.empty()) {
                    result.file = folder;
                    result.note = std::string("Blender was not found, so the ") + info.name + " file is not made yet. The folder has a script that makes it, and a README that says how.";
                    break;
                }
                progress.stage = ExportStage::Blender;
                progress.part = 0.0f;
                if (!RunBlender(r.blender, folder, r.file, progress, result.error)) return result;
            }
        }
        if (progress.cancel) return result;
        progress.stage = ExportStage::Checking;
        progress.part = 0.0f;
        if (!info.needsBlender) {
            const std::string wrong = CheckExport(r, scene);
            if (!wrong.empty()) {
                result.error = "The file was written, but " + wrong + " Try again, or choose another folder.";
                return result;
            }
            result.checked = "The file was read back and is complete.";
        } else if (!r.blender.empty()) {
            result.checked = "Blender opened the file again and found every body and camera.";
        }
        DescribeExport(r, scene, result);
        result.ok = true;
    } catch (const Cancelled&) {
    } catch (const std::exception& e) {
        result.error = e.what();
    }
    return result;
}

}
