#include "serialization/SceneSerializer.hpp"

#define JSON_DIAGNOSTICS 1  // error messages then say where, such as /bodies/3/mass
#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "core/FileIO.hpp"

namespace gravity::SceneSerializer {
namespace {

using json = nlohmann::ordered_json;  // keeps the header at the top of the file
constexpr double kHuge = std::numeric_limits<double>::max();

// In the order of the enums. These names are the file format: never rename one.
constexpr const char* kIntegrators[] = {"VelocityVerlet", "SymplecticEuler", "RK4", "Leapfrog"};
constexpr const char* kSolvers[] = {"Direct", "BarnesHut"};
constexpr const char* kCollisions[] = {"None", "ElasticBounce", "InelasticBounce", "Merge", "Fragment"};
constexpr const char* kKinds[] = {"Physical", "Approximate", "ProceduralVisual"};
constexpr const char* kPhenomena[] = {"Supernova", "Hypernova", "GammaRayBurst", "GravitationalWave"};
template <class Enum, std::size_t N>
const char* nameOf(Enum value, const char* const (&names)[N]) { return names[static_cast<std::size_t>(value)]; }

template <class Enum, std::size_t N>
Enum enumAt(const json& object, const char* key, const char* const (&names)[N]) {
    const auto& text = object.at(key).get_ref<const std::string&>();
    const auto it = std::find(std::begin(names), std::end(names), text);
    if (it == std::end(names)) throw std::runtime_error(std::string(key) + " \"" + text.substr(0, 40) + "\" is unknown.");
    return static_cast<Enum>(it - std::begin(names));
}

double checked(double value, const char* key, double min, double max) {
    if (std::isfinite(value) && value >= min && value <= max) return value;
    char text[160];
    std::snprintf(text, sizeof(text), "%s is %g, which is out of range.", key, value);
    throw std::runtime_error(text);
}
double number(const json& object, const char* key, double min = -kHuge, double max = kHuge) {
    return checked(object.at(key).get<double>(), key, min, max);
}
double numberOr(const json& object, const char* key, double fallback, double min = -kHuge, double max = kHuge) {
    return object.contains(key) ? number(object, key, min, max) : fallback;
}
float floatOr(const json& object, const char* key, float fallback, double min = -1.0e30, double max = 1.0e30) {
    return static_cast<float>(numberOr(object, key, fallback, min, max));
}

glm::dvec3 vectorAt(const json& object, const char* key) {
    const json& v = object.at(key);
    // Version 1 was flat: two numbers lie in the plane z = 0.
    if (!v.is_array() || v.size() < 2 || v.size() > 3) throw std::runtime_error(std::string(key) + " must be a list of three numbers.");
    glm::dvec3 result(0.0);
    for (std::size_t i = 0; i < v.size(); ++i) result[static_cast<int>(i)] = checked(v[i].get<double>(), key, -kHuge, kHuge);
    return result;
}
json toJson(glm::dvec3 v) { return json::array({v.x, v.y, v.z}); }
json toJson(glm::dvec2 v) { return json::array({v.x, v.y}); }

constexpr double kTiny = std::numeric_limits<double>::min();  // for values that must be above 0

json visualsToJson(const CelestialVisuals& v) {
    return {{"name", v.name}, {"type", nameOf(v.type, kCelestialTypeIds)}, {"modelingKind", nameOf(v.modelingKind, kKinds)},
            {"color", json::array({v.color.r, v.color.g, v.color.b, v.color.a})}, {"glowIntensity", v.glowIntensity},
            {"temperatureK", v.temperatureK}, {"modelPath", v.modelPath}, {"axialTiltDeg", v.axialTiltDeg}, {"poleAzimuthDeg", v.poleAzimuthDeg},
            {"spinRateRadPerSec", v.spinRateRadPerSec}, {"spinAngleRad", v.spinAngleRad}, {"hasRings", v.hasRings},
            {"modelBodyFraction", v.modelBodyFraction}, {"isParticle", v.isParticle}, {"hidden", v.hidden},
            {"locked", v.locked}, {"group", v.group}, {"parentId", v.parentId}, {"visualScale", v.visualScale},
            {"stretch", toJson(glm::dvec3(v.stretch))}, {"tint", v.tint}, {"emission", v.emission}, {"lightIntensity", v.lightIntensity}};
}

CelestialVisuals visualsFromJson(const json& j, uint64_t id) {
    CelestialVisuals v;
    v.bodyId = id;
    v.name = j.at("name").get<std::string>();
    v.type = enumAt<CelestialType>(j, "type", kCelestialTypeIds);
    v.modelingKind = enumAt<ModelingKind>(j, "modelingKind", kKinds);
    const json& color = j.at("color");
    if (!color.is_array() || color.size() != 4) throw std::runtime_error("color must be a list of four numbers.");
    for (int i = 0; i < 4; ++i) v.color[i] = static_cast<float>(checked(color[i].get<double>(), "color", 0.0, 100.0));
    v.glowIntensity = floatOr(j, "glowIntensity", v.glowIntensity, 0.0, 1000.0);
    v.temperatureK = numberOr(j, "temperatureK", v.temperatureK, 0.0);
    v.modelPath = j.value("modelPath", std::string());
    // Only names inside assets/models: a path could make Windows contact a stranger's server.
    if (v.modelPath.find_first_of("/\\:") != std::string::npos) throw std::runtime_error("modelPath must be a file name without a folder.");
    v.axialTiltDeg = floatOr(j, "axialTiltDeg", v.axialTiltDeg);
    v.poleAzimuthDeg = floatOr(j, "poleAzimuthDeg", v.poleAzimuthDeg);
    v.spinRateRadPerSec = floatOr(j, "spinRateRadPerSec", v.spinRateRadPerSec);
    v.spinAngleRad = floatOr(j, "spinAngleRad", v.spinAngleRad);
    v.hasRings = j.value("hasRings", false);
    v.modelBodyFraction = floatOr(j, "modelBodyFraction", v.modelBodyFraction, 1.0e-3, 1.0);
    v.isParticle = j.value("isParticle", false);
    v.hidden = j.value("hidden", false);
    v.locked = j.value("locked", false);
    v.group = j.value("group", std::string());
    v.parentId = j.value("parentId", uint64_t{0});
    v.visualScale = floatOr(j, "visualScale", 1.0f, 1.0e-6, 1.0e6);
    if (j.contains("stretch")) {
        const glm::dvec3 stretch = vectorAt(j, "stretch");
        for (int i = 0; i < 3; ++i) v.stretch[i] = static_cast<float>(checked(stretch[i], "stretch", 0.01, 100.0));
    }
    v.tint = floatOr(j, "tint", 0.0f, 0.0, 1.0);
    v.emission = floatOr(j, "emission", 0.0f, 0.0, 100.0);
    v.lightIntensity = floatOr(j, "lightIntensity", 1.0f, 0.0, 100.0);
    return v;
}

constexpr const char* kInterpolations[] = {"Constant", "Linear", "Bezier", "EaseIn", "EaseOut", "EaseInOut"};

json animationToJson(const AnimationClip& a) {
    json j = {{"startFrame", a.startFrame}, {"endFrame", a.endFrame}, {"fps", a.fps}, {"activeCamera", a.activeCamera}};
    j["tracks"] = json::array();
    for (const AnimationTrack& t : a.tracks) {
        json keys = json::array();
        for (const Keyframe& k : t.keys) {
            json key = {{"frame", k.frame}, {"value", k.value}, {"interpolation", nameOf(k.interpolation, kInterpolations)}};
            if (!k.autoHandles) key["in"] = toJson(k.in), key["out"] = toJson(k.out);
            keys.push_back(std::move(key));
        }
        j["tracks"].push_back({{"target", t.target}, {"channel", InfoOf(t.channel).id}, {"keys", std::move(keys)}});
    }
    j["markers"] = json::array();
    for (const Marker& m : a.markers) j["markers"].push_back({{"frame", m.frame}, {"name", m.name}});
    j["cameras"] = json::array();
    for (const SceneCamera& c : a.cameras) {
        j["cameras"].push_back({{"id", c.id}, {"name", c.name}, {"position", toJson(c.position)}, {"height", c.heightM},
                                {"rotationDeg", c.rotationDeg}, {"elevationDeg", c.elevationDeg}, {"perspective", c.perspective}, {"focalLengthMm", c.focalLengthMm}, {"aperture", c.aperture},
                                {"trackedBody", c.trackedBody}});
    }
    j["cuts"] = json::array();
    for (const CameraCut& c : a.cuts) j["cuts"].push_back({{"frame", c.frame}, {"camera", c.camera}});
    j["bookmarks"] = json::array();
    for (const ViewBookmark& b : a.bookmarks) {
        j["bookmarks"].push_back({{"name", b.name}, {"position", toJson(b.position)}, {"height", b.heightM}, {"rotationDeg", b.rotationDeg}, {"elevationDeg", b.elevationDeg}, {"perspective", b.perspective}});
    }
    return j;
}

int frameAt(const json& j, const char* key) { return static_cast<int>(number(j, key, 0.0, AnimationClip::kMaxFrame)); }

AnimationClip animationFromJson(const json& j) {
    AnimationClip a;
    a.startFrame = frameAt(j, "startFrame");
    a.endFrame = frameAt(j, "endFrame");
    if (a.endFrame <= a.startFrame) throw std::runtime_error("The animation must end after it starts.");
    a.fps = static_cast<int>(number(j, "fps", 1.0, 240.0));
    for (const json& t : j.at("tracks")) {
        AnimationTrack track;
        track.target = t.at("target").get<uint64_t>();
        const std::string channel = t.at("channel").get<std::string>();
        int index = 0;
        while (index < static_cast<int>(Channel::Count) && channel != InfoOf(static_cast<Channel>(index)).id) ++index;
        if (index == static_cast<int>(Channel::Count)) throw std::runtime_error("channel \"" + channel.substr(0, 40) + "\" is unknown.");
        track.channel = static_cast<Channel>(index);
        if (a.Find(track.target, track.channel)) throw std::runtime_error("two tracks animate the same thing.");
        for (const json& k : t.at("keys")) {
            Keyframe key;
            key.frame = frameAt(k, "frame");
            key.value = number(k, "value", InfoOf(track.channel).min, InfoOf(track.channel).max);
            key.interpolation = enumAt<Interpolation>(k, "interpolation", kInterpolations);
            key.autoHandles = !k.contains("in") || !k.contains("out");
            if (!key.autoHandles) {
                key.in = glm::dvec2(vectorAt(k, "in"));
                key.out = glm::dvec2(vectorAt(k, "out"));
                if (key.in.x > 0.0 || key.out.x < 0.0) throw std::runtime_error("a handle points the wrong way.");
            }
            track.keys.push_back(key);
        }
        track.Smooth();
        for (std::size_t i = 1; i < track.keys.size(); ++i) {
            if (track.keys[i].frame == track.keys[i - 1].frame) throw std::runtime_error("a track has two keys at one frame.");
        }
        if (!track.keys.empty()) a.tracks.push_back(std::move(track));
    }
    for (const json& m : j.at("markers")) a.markers.push_back({frameAt(m, "frame"), m.at("name").get<std::string>()});
    for (const json& c : j.at("cameras")) {
        SceneCamera camera;
        camera.id = c.at("id").get<uint64_t>();
        if (camera.id == 0 || camera.id > (1ull << 53) || a.FindCamera(camera.id)) throw std::runtime_error("a camera has a bad id.");
        camera.name = c.at("name").get<std::string>();
        camera.position = vectorAt(c, "position");
        camera.heightM = number(c, "height", 1.0e-3, 1.0e30);
        camera.rotationDeg = number(c, "rotationDeg", -1.0e6, 1.0e6);
        camera.elevationDeg = numberOr(c, "elevationDeg", 90.0, -90.0, 90.0);
        camera.perspective = c.value("perspective", false);
        camera.focalLengthMm = number(c, "focalLengthMm", 1.0, 5000.0);
        camera.aperture = number(c, "aperture", 0.0, 128.0);
        camera.trackedBody = c.at("trackedBody").get<uint64_t>();
        a.nextCameraId = std::max(a.nextCameraId, camera.id + 1);
        a.cameras.push_back(std::move(camera));
    }
    for (const json& c : j.at("cuts")) a.SetCut(frameAt(c, "frame"), c.at("camera").get<uint64_t>());
    a.activeCamera = j.at("activeCamera").get<uint64_t>();
    for (const json& b : j.at("bookmarks")) {
        a.bookmarks.push_back({b.at("name").get<std::string>(), vectorAt(b, "position"), number(b, "height", 1.0e-3, 1.0e30), number(b, "rotationDeg", -1.0e6, 1.0e6),
                               numberOr(b, "elevationDeg", 90.0, -90.0, 90.0), b.value("perspective", false)});
    }
    return a;
}

void readBody(const json& j, SceneState& s, std::unordered_set<uint64_t>& ids) {
    Body b;
    if (!j.at("id").is_number_unsigned()) throw std::runtime_error("id must be a whole number above 0.");
    b.id = j.at("id").get<uint64_t>();
    // Beyond 2^53 other JSON programs round, and two bodies could end up with one id.
    if (b.id == 0 || b.id > (1ull << 53)) throw std::runtime_error("id is out of range.");
    if (!ids.insert(b.id).second) throw std::runtime_error("another body has the same id.");
    b.position = vectorAt(j, "position");
    b.velocity = vectorAt(j, "velocity");
    b.mass = number(j, "mass", kTiny);
    b.density = number(j, "density", kTiny);
    b.radius = number(j, "radius", kTiny);
    b.isStatic = j.at("isStatic").get<bool>();
    b.affectsGravity = j.at("affectsGravity").get<bool>();
    b.haloMass = numberOr(j, "haloMass", 0.0, 0.0);
    b.haloRadius = numberOr(j, "haloRadius", 0.0, 0.0);
    CelestialType type = CelestialType::Custom;
    if (j.contains("visuals")) {
        const CelestialVisuals& v = s.visuals[b.id] = visualsFromJson(j.at("visuals"), b.id);
        type = v.type;
    }
    b.isBlackHole = j.value("isBlackHole", type == CelestialType::BlackHole);
    b.collides = j.value("collides", type != CelestialType::Nebula);
    s.world.bodies.push_back(b);
    s.world.nextId = std::max(s.world.nextId, b.id + 1);
}

SceneState read(const json& root) {
    if (!root.is_object() || root.value("app", json()) != "GravityPlayground") throw std::runtime_error("This is not a Gravity Playground scene.");
    const json& version = root.at("schemaVersion");
    if (version != 1 && version != kSchemaVersion) {
        throw std::runtime_error("The scene has format version " + version.dump().substr(0, 20) + ", but this program reads versions 1 to " +
                                 std::to_string(kSchemaVersion) + ".");
    }
    SceneState s;
    const json& sim = root.at("simulation");
    s.time.elapsedSimTime = number(sim, "elapsedTime", 0.0);
    s.time.fixedDt = number(sim, "fixedDt", kTiny);
    s.time.timeScale = number(sim, "timeScale", kTiny);
    s.time.accumulator = numberOr(sim, "accumulator", 0.0, 0.0);
    s.time.paused = sim.value("paused", false);
    if (sim.contains("startDay")) s.time.startDay = number(sim, "startDay", -1.0e9, 1.0e9);
    s.world.softeningLength = number(sim, "softeningLength", 0.0);
    s.world.gravityScale = number(sim, "gravityScale", 0.0);
    s.world.solver = enumAt<SolverType>(sim, "solver", kSolvers);
    s.world.barnesHutTheta = number(sim, "barnesHutTheta", 0.0, 1.4);
    PhysicsOptions& p = s.physics;
    p.integrator = enumAt<IntegratorType>(sim, "integrator", kIntegrators);
    p.collisions.mode = enumAt<CollisionMode>(sim, "collisionMode", kCollisions);
    p.collisions.restitution = number(sim, "restitution", 0.0, 1.0);
    p.collisions.fragmentSpeedThreshold = numberOr(sim, "fragmentSpeedThreshold", p.collisions.fragmentSpeedThreshold, 0.0);
    p.collisions.fragmentCount = static_cast<int>(numberOr(sim, "fragmentCount", p.collisions.fragmentCount, 0.0, 64.0));
    p.collisions.minFragmentMass = numberOr(sim, "minFragmentMass", p.collisions.minFragmentMass, kTiny);
    p.autoSolver = sim.value("autoSolver", true);
    p.autoStep = sim.value("autoStep", true);
    p.fixedStep = numberOr(sim, "manualStep", s.time.fixedDt, kTiny);
    p.inspiral = sim.value("inspiral", true);
    p.tidalDisruption = sim.value("tidalDisruption", true);
    p.blastPushes = sim.value("blastPushes", true);

    const json& camera = root.at("camera");
    s.cameraPosition = vectorAt(camera, "position");
    s.cameraZoom = number(camera, "zoom", kTiny);
    s.cameraAngles = {numberOr(camera, "rotationDeg", 0.0, -1.0e6, 1.0e6), numberOr(camera, "elevationDeg", 90.0, -90.0, 90.0), camera.value("perspective", false)};
    s.backgroundStars = root.value("backgroundStars", true);

    const json& bodies = root.at("bodies");
    if (!bodies.is_array()) throw std::runtime_error("bodies must be a list.");
    std::unordered_set<uint64_t> ids;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        try {
            readBody(bodies[i], s, ids);
        } catch (const std::runtime_error& e) {
            throw std::runtime_error("Body " + std::to_string(i + 1) + ": " + e.what());
        }
    }
    if (root.contains("phenomena")) {
        for (const json& j : root.at("phenomena")) {
            PhenomenonInstance e;
            e.type = enumAt<PhenomenonType>(j, "type", kPhenomena);
            e.originM = vectorAt(j, "origin");
            e.elapsedS = number(j, "elapsed", 0.0);
            e.durationS = number(j, "duration", kTiny);
            e.maxRadiusM = number(j, "maxRadius", kTiny);
            e.jetAngleRad = number(j, "jetAngle");
            s.phenomena.push_back(e);
        }
    }
    if (root.contains("animation")) {
        try {
            s.animation = animationFromJson(root.at("animation"));
        } catch (const std::runtime_error& e) {
            throw std::runtime_error(std::string("Animation: ") + e.what());
        }
    }
    return s;
}

// The library's messages start with a code, such as "[json.exception.type_error.302] ".
std::string readable(const std::string& what) {
    const auto end = what.rfind("[json.exception", 0) == 0 ? what.find("] ") : std::string::npos;
    return end == std::string::npos ? what : what.substr(end + 2);
}

std::string csvText(std::string text) {
    // A spreadsheet would run a name that starts like a formula.
    if (!text.empty() && std::string("=+-@\t\r").find(text[0]) != std::string::npos) text.insert(0, 1, '\'');
    std::string quoted = "\"";
    for (const char ch : text) quoted += ch == '"' ? "\"\"" : std::string(1, ch);
    return quoted + "\"";
}

}

std::string SerializeToJsonString(const SceneState& s) {
    const PhysicsOptions& p = s.physics;
    json root;
    root["app"] = "GravityPlayground";
    root["schemaVersion"] = kSchemaVersion;
    root["simulation"] = {
        {"elapsedTime", s.time.elapsedSimTime}, {"fixedDt", s.time.fixedDt}, {"timeScale", s.time.timeScale},
        {"accumulator", s.time.accumulator}, {"paused", s.time.paused}, {"softeningLength", s.world.softeningLength},
        {"gravityScale", s.world.gravityScale}, {"integrator", nameOf(p.integrator, kIntegrators)},
        {"solver", nameOf(s.world.solver, kSolvers)}, {"barnesHutTheta", s.world.barnesHutTheta},
        {"collisionMode", nameOf(p.collisions.mode, kCollisions)}, {"restitution", p.collisions.restitution},
        {"fragmentSpeedThreshold", p.collisions.fragmentSpeedThreshold}, {"fragmentCount", p.collisions.fragmentCount},
        {"minFragmentMass", p.collisions.minFragmentMass}, {"autoSolver", p.autoSolver}, {"autoStep", p.autoStep},
        {"manualStep", p.fixedStep}, {"inspiral", p.inspiral}, {"tidalDisruption", p.tidalDisruption},
        {"blastPushes", p.blastPushes}};
    if (s.time.startDay) root["simulation"]["startDay"] = *s.time.startDay;
    root["camera"] = {{"position", toJson(s.cameraPosition)}, {"zoom", s.cameraZoom}, {"rotationDeg", s.cameraAngles.rotationDeg},
                      {"elevationDeg", s.cameraAngles.elevationDeg}, {"perspective", s.cameraAngles.perspective}};
    root["backgroundStars"] = s.backgroundStars;
    root["animation"] = animationToJson(s.animation);
    root["phenomena"] = json::array();
    for (const PhenomenonInstance& e : s.phenomena) {
        root["phenomena"].push_back({{"type", nameOf(e.type, kPhenomena)}, {"origin", toJson(e.originM)}, {"elapsed", e.elapsedS},
                                     {"duration", e.durationS}, {"maxRadius", e.maxRadiusM}, {"jetAngle", e.jetAngleRad}});
    }
    root["bodies"] = json::array();
    for (const Body& b : s.world.bodies) {
        json j = {{"id", b.id}, {"position", toJson(b.position)}, {"velocity", toJson(b.velocity)}, {"mass", b.mass},
                  {"density", b.density}, {"radius", b.radius}, {"isStatic", b.isStatic}, {"affectsGravity", b.affectsGravity},
                  {"isBlackHole", b.isBlackHole}, {"collides", b.collides}, {"haloMass", b.haloMass}, {"haloRadius", b.haloRadius}};
        const auto it = s.visuals.find(b.id);
        if (it != s.visuals.end()) j["visuals"] = visualsToJson(it->second);
        root["bodies"].push_back(std::move(j));
    }
    return root.dump(1, ' ', false, json::error_handler_t::replace) + "\n";
}

std::optional<SceneState> DeserializeFromJsonString(const std::string& text, std::string& outError) {
    outError.clear();
    try {
        return read(json::parse(text));
    } catch (const json::parse_error& e) {
        outError = "The file is damaged or is not JSON: " + readable(e.what());
    } catch (const std::exception& e) {
        outError = readable(e.what());
    }
    return std::nullopt;
}

bool SaveToFile(const std::filesystem::path& path, const SceneState& state, std::string& outError) {
    const std::string text = SerializeToJsonString(state);
    // A simulation that blew up can hold values that no file could bring back. Better to say so now.
    if (!DeserializeFromJsonString(text, outError)) {
        outError = "This scene cannot be saved. " + outError;
        return false;
    }
    return WriteFileSafely(path, text, outError);
}

std::optional<SceneState> LoadFromFile(const std::filesystem::path& path, std::string& outError) {
    const std::optional<std::string> text = ReadWholeFile(path);
    if (!text) {
        outError = "Cannot read " + path.u8string() + ".";
        return std::nullopt;
    }
    return DeserializeFromJsonString(*text, outError);
}

bool ExportToCSV(const std::filesystem::path& path, const PhysicsWorld& world, const VisualsMap& visuals, std::string& outError) {
    outError.clear();
    std::string text = "id,name,type,mass_kg,density_kg_m3,radius_m,x_m,y_m,z_m,vx_m_s,vy_m_s,vz_m_s,is_static,affects_gravity\n";
    for (const Body& b : world.bodies) {
        const auto it = visuals.find(b.id);
        text += std::to_string(b.id) + "," + csvText(it != visuals.end() ? it->second.name : "Debris") + "," +
                (it != visuals.end() ? nameOf(it->second.type, kCelestialTypeIds) : "Custom");
        for (const double value : {b.mass, b.density, b.radius, b.position.x, b.position.y, b.position.z, b.velocity.x, b.velocity.y, b.velocity.z}) {
            char digits[40];
            text += ',';
            text.append(digits, std::to_chars(digits, digits + sizeof(digits), value).ptr);  // shortest exact form
        }
        text += std::string(b.isStatic ? ",true" : ",false") + (b.affectsGravity ? ",true\n" : ",false\n");
    }
    return WriteFileSafely(path, text, outError);
}

}
