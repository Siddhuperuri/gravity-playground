#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <nlohmann/json.hpp>

#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/SystemGenerator.hpp"
#include "serialization/SceneSerializer.hpp"

using namespace gravity;
namespace fs = std::filesystem;

namespace {

SceneState sample() {
    SceneState s;
    for (const char* name : {"Sun", "Saturn", "Comet 67P", "Stellar Black Hole", "Orion-style Nebula"}) {
        const ObjectPreset& preset = *ObjectCatalog::Find(name);
        const double n = static_cast<double>(s.world.bodies.size());
        const uint64_t id = s.world.AddBody(ObjectCatalog::MakeBody(preset, {1.0e11 / 3.0 * n, -7.0e10 * n, 1.0e9 / 7.0 * n}, {n / 7.0, 1.0e4 / 3.0, -n / 3.0}));
        s.visuals[id] = ObjectCatalog::MakeVisuals(preset, id);
    }
    s.world.AddBody(Body{});  // debris: no visuals
    Body& saturn = s.world.bodies[1];
    saturn.isStatic = true;
    saturn.affectsGravity = false;
    saturn.haloMass = 1.0 / 3.0;
    saturn.haloRadius = 2.0 / 3.0;
    CelestialVisuals& v = s.visuals[saturn.id];
    v.name = "Satürn \"ringed\"\n, 土星";
    v.spinAngleRad = 1.1f;
    v.isParticle = true;
    v.color = {0.1f, 0.2f, 0.3f, 0.7f};
    s.world.RemoveBody(s.world.bodies[2].id);  // leaves a gap in the ids
    s.world.softeningLength = 1234.5;
    s.world.gravityScale = 1.7;
    s.world.solver = SolverType::BarnesHut;
    s.world.barnesHutTheta = 0.8;
    s.time.elapsedSimTime = 1.0e9 / 3.0;
    s.time.fixedDt = 0.1;
    s.time.timeScale = 12345.6;
    s.time.accumulator = 0.07;
    s.time.paused = true;
    s.physics.integrator = IntegratorType::Leapfrog;
    s.physics.collisions.mode = CollisionMode::Fragment;
    s.physics.collisions.restitution = 0.3;
    s.physics.collisions.fragmentCount = 9;
    s.physics.autoSolver = s.physics.autoStep = s.physics.inspiral = s.physics.blastPushes = false;
    s.physics.fixedStep = 77.7;
    s.cameraPosition = {-1.0e11 / 7.0, 3.3e10, 1.0e10 / 3.0};
    s.cameraZoom = 1.0e-9 / 3.0;
    s.cameraAngles = {33.5, -12.25, true};
    s.backgroundStars = false;
    PhenomenonInstance e;
    e.type = PhenomenonType::GammaRayBurst;
    e.originM = {1.0, 2.0, 3.0};
    e.elapsedS = 3.3;
    e.durationS = 10.0;
    e.maxRadiusM = 5.0e10;
    e.jetAngleRad = 0.35;
    s.phenomena.push_back(e);
    return s;
}

// Exact on purpose: doubles and floats must survive the trip through text.
void expectSame(const SceneState& a, const SceneState& b) {
    ASSERT_EQ(a.world.bodies.size(), b.world.bodies.size());
    for (std::size_t i = 0; i < a.world.bodies.size(); ++i) {
        const Body &p = a.world.bodies[i], &q = b.world.bodies[i];
        EXPECT_EQ(p.id, q.id);
        EXPECT_EQ(p.position, q.position);
        EXPECT_EQ(p.velocity, q.velocity);
        EXPECT_EQ(p.mass, q.mass);
        EXPECT_EQ(p.density, q.density);
        EXPECT_EQ(p.radius, q.radius);
        EXPECT_EQ(p.isStatic, q.isStatic);
        EXPECT_EQ(p.affectsGravity, q.affectsGravity);
        EXPECT_EQ(p.isBlackHole, q.isBlackHole);
        EXPECT_EQ(p.collides, q.collides);
        EXPECT_EQ(p.haloMass, q.haloMass);
        EXPECT_EQ(p.haloRadius, q.haloRadius);
        ASSERT_EQ(a.visuals.count(p.id), b.visuals.count(p.id));
        if (!a.visuals.count(p.id)) continue;
        const CelestialVisuals &v = a.visuals.at(p.id), &w = b.visuals.at(p.id);
        EXPECT_EQ(v.bodyId, w.bodyId);
        EXPECT_EQ(v.name, w.name);
        EXPECT_EQ(v.type, w.type);
        EXPECT_EQ(v.modelingKind, w.modelingKind);
        EXPECT_EQ(v.color, w.color);
        EXPECT_EQ(v.glowIntensity, w.glowIntensity);
        EXPECT_EQ(v.temperatureK, w.temperatureK);
        EXPECT_EQ(v.modelPath, w.modelPath);
        EXPECT_EQ(v.axialTiltDeg, w.axialTiltDeg);
        EXPECT_EQ(v.poleAzimuthDeg, w.poleAzimuthDeg);
        EXPECT_EQ(v.spinRateRadPerSec, w.spinRateRadPerSec);
        EXPECT_EQ(v.spinAngleRad, w.spinAngleRad);
        EXPECT_EQ(v.hasRings, w.hasRings);
        EXPECT_EQ(v.modelBodyFraction, w.modelBodyFraction);
        EXPECT_EQ(v.isParticle, w.isParticle);
    }
    EXPECT_EQ(a.world.softeningLength, b.world.softeningLength);
    EXPECT_EQ(a.world.gravityScale, b.world.gravityScale);
    EXPECT_EQ(a.world.solver, b.world.solver);
    EXPECT_EQ(a.world.barnesHutTheta, b.world.barnesHutTheta);
    EXPECT_EQ(a.time.elapsedSimTime, b.time.elapsedSimTime);
    EXPECT_EQ(a.time.fixedDt, b.time.fixedDt);
    EXPECT_EQ(a.time.timeScale, b.time.timeScale);
    EXPECT_EQ(a.time.accumulator, b.time.accumulator);
    EXPECT_EQ(a.time.paused, b.time.paused);
    EXPECT_EQ(a.physics.integrator, b.physics.integrator);
    EXPECT_EQ(a.physics.collisions.mode, b.physics.collisions.mode);
    EXPECT_EQ(a.physics.collisions.restitution, b.physics.collisions.restitution);
    EXPECT_EQ(a.physics.collisions.fragmentCount, b.physics.collisions.fragmentCount);
    EXPECT_EQ(a.physics.collisions.fragmentSpeedThreshold, b.physics.collisions.fragmentSpeedThreshold);
    EXPECT_EQ(a.physics.collisions.minFragmentMass, b.physics.collisions.minFragmentMass);
    EXPECT_EQ(a.physics.autoSolver, b.physics.autoSolver);
    EXPECT_EQ(a.physics.autoStep, b.physics.autoStep);
    EXPECT_EQ(a.physics.fixedStep, b.physics.fixedStep);
    EXPECT_EQ(a.physics.inspiral, b.physics.inspiral);
    EXPECT_EQ(a.physics.tidalDisruption, b.physics.tidalDisruption);
    EXPECT_EQ(a.physics.blastPushes, b.physics.blastPushes);
    EXPECT_EQ(a.cameraPosition, b.cameraPosition);
    EXPECT_EQ(a.cameraZoom, b.cameraZoom);
    EXPECT_EQ(a.cameraAngles.rotationDeg, b.cameraAngles.rotationDeg);
    EXPECT_EQ(a.cameraAngles.elevationDeg, b.cameraAngles.elevationDeg);
    EXPECT_EQ(a.cameraAngles.perspective, b.cameraAngles.perspective);
    EXPECT_EQ(a.backgroundStars, b.backgroundStars);
    ASSERT_EQ(a.phenomena.size(), b.phenomena.size());
    for (std::size_t i = 0; i < a.phenomena.size(); ++i) {
        EXPECT_EQ(a.phenomena[i].type, b.phenomena[i].type);
        EXPECT_EQ(a.phenomena[i].originM, b.phenomena[i].originM);
        EXPECT_EQ(a.phenomena[i].elapsedS, b.phenomena[i].elapsedS);
        EXPECT_EQ(a.phenomena[i].durationS, b.phenomena[i].durationS);
        EXPECT_EQ(a.phenomena[i].maxRadiusM, b.phenomena[i].maxRadiusM);
        EXPECT_EQ(a.phenomena[i].jetAngleRad, b.phenomena[i].jetAngleRad);
    }
}

class Files : public testing::Test {
protected:
    void SetUp() override {
        // Tests run at the same time, so each needs its own folder. The name checks Unicode paths.
        folder_ = fs::temp_directory_path() / fs::u8path(std::string("gravity_tëst_") + testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::create_directories(folder_);
    }
    void TearDown() override { fs::remove_all(folder_); }
    static std::string contents(const fs::path& path) {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), {}};
    }
    fs::path folder_;
};

}

TEST(Serialization, RestoresEverythingExactly) {
    const SceneState before = sample();
    std::string error;
    const auto after = SceneSerializer::DeserializeFromJsonString(SceneSerializer::SerializeToJsonString(before), error);
    ASSERT_TRUE(after.has_value()) << error;
    EXPECT_TRUE(error.empty());
    expectSame(before, *after);
    EXPECT_GE(after->world.nextId, before.world.bodies.back().id + 1);  // new bodies get unused ids
}

TEST(Serialization, KeepsTheDateIfThereIsOne) {
    SceneState s = sample();
    std::string error;
    EXPECT_FALSE(SceneSerializer::DeserializeFromJsonString(SceneSerializer::SerializeToJsonString(s), error)->time.startDay);
    s.time.startDay = -8199.25;
    EXPECT_EQ(SceneSerializer::DeserializeFromJsonString(SceneSerializer::SerializeToJsonString(s), error)->time.startDay, s.time.startDay);
}

TEST(Serialization, ReopenedScenesRunIdentically) {
    SceneState a;
    GenerateSystem(SystemPresetType::SolarSystem, {}, a.world, a.visuals);
    for (int i = 0; i < 50; ++i) Integrator::Step(a.world, 3600.0);
    std::string error;
    auto b = SceneSerializer::DeserializeFromJsonString(SceneSerializer::SerializeToJsonString(a), error);
    ASSERT_TRUE(b.has_value()) << error;
    for (int i = 0; i < 200; ++i) {
        Integrator::Step(a.world, 3600.0);
        Integrator::Step(b->world, 3600.0);
    }
    for (std::size_t i = 0; i < a.world.bodies.size(); ++i) ASSERT_EQ(a.world.bodies[i].position, b->world.bodies[i].position) << i;
}

TEST(Serialization, RejectsBadFilesWithAReason) {
    using nlohmann::json;
    const std::string good = SceneSerializer::SerializeToJsonString(sample());
    const auto refuses = [](const std::string& text, const char* reason) {
        std::string error;
        EXPECT_FALSE(SceneSerializer::DeserializeFromJsonString(text, error).has_value()) << reason;
        EXPECT_NE(error.find(reason), std::string::npos) << error;
        EXPECT_EQ(error.find("json.exception"), std::string::npos) << error;
    };
    for (const std::string& text : {std::string(), std::string("{"), std::string("hello"), good.substr(0, good.size() / 2)}) refuses(text, "damaged");
    for (const char* text : {"{}", "[]", "null", "3", R"({"app": 5})", R"({"app": "Other", "schemaVersion": 1})"}) refuses(text, "not a Gravity Playground");

    const struct { std::function<void(json&)> change; const char* reason; } cases[] = {
        {[](json& j) { j["schemaVersion"] = 3; }, "version 3"},
        {[](json& j) { j["schemaVersion"] = "1"; }, "version"},
        {[](json& j) { j.erase("schemaVersion"); }, "schemaVersion"},
        {[](json& j) { j.erase("simulation"); }, "simulation"},
        {[](json& j) { j.erase("camera"); }, "camera"},
        {[](json& j) { j["camera"]["zoom"] = 0; }, "zoom"},
        {[](json& j) { j["simulation"]["integrator"] = "Magic"; }, "Magic"},
        {[](json& j) { j["simulation"]["fixedDt"] = -1; }, "fixedDt"},
        {[](json& j) { j["simulation"]["restitution"] = 1.5; }, "restitution"},
        {[](json& j) { j["bodies"] = 7; }, "bodies"},
        {[](json& j) { j["bodies"][1] = nullptr; }, "/bodies/1"},
        {[](json& j) { j["bodies"][1].erase("mass"); }, "mass"},
        {[](json& j) { j["bodies"][1]["mass"] = "heavy"; }, "/bodies/1/mass"},
        {[](json& j) { j["bodies"][1]["mass"] = 0; }, "Body 2: mass"},
        {[](json& j) { j["bodies"][1]["radius"] = nullptr; }, "radius"},
        {[](json& j) { j["bodies"][1]["position"] = json::array({1}); }, "position"},
        {[](json& j) { j["bodies"][1]["position"] = json::array({1, "x"}); }, "position"},
        {[](json& j) { j["bodies"][1]["id"] = j["bodies"][0]["id"]; }, "same id"},
        {[](json& j) { j["bodies"][1]["id"] = -4; }, "id"},
        {[](json& j) { j["bodies"][1]["id"] = 18446744073709551615ull; }, "id"},
        {[](json& j) { j["bodies"][1]["visuals"]["type"] = "Teapot"; }, "Teapot"},
        {[](json& j) { j["bodies"][1]["visuals"]["color"] = "red"; }, "color"},
        {[](json& j) { j["bodies"][1]["visuals"]["modelPath"] = "\\\\server\\share\\x.glb"; }, "modelPath"},
        {[](json& j) { j["bodies"][1]["visuals"]["modelPath"] = "../../x.glb"; }, "modelPath"},
        {[](json& j) { j["phenomena"][0]["duration"] = 0; }, "duration"},
    };
    for (const auto& c : cases) {
        json j = json::parse(good);
        c.change(j);
        refuses(j.dump(), c.reason);
    }
    std::string huge = good;
    huge.replace(huge.find("\"zoom\": ") + 8, 1, "1e999, \"x\": 1");
    refuses(huge, "");
}

TEST(Serialization, AcceptsAMinimalHandWrittenScene) {
    std::string error;
    const auto s = SceneSerializer::DeserializeFromJsonString(R"({"app": "GravityPlayground", "schemaVersion": 1,
        "simulation": {"elapsedTime": 0, "fixedDt": 60, "timeScale": 3600, "softeningLength": 0, "gravityScale": 1,
            "integrator": "RK4", "solver": "Direct", "barnesHutTheta": 0.5, "collisionMode": "None", "restitution": 1},
        "camera": {"position": [0, 0], "zoom": 1e-9},
        "bodies": [{"id": 5, "position": [0, 0], "velocity": [0, 0], "mass": 1e31, "density": 1e18, "radius": 14850,
            "isStatic": false, "affectsGravity": true,
            "visuals": {"name": "Hole", "type": "BlackHole", "modelingKind": "Approximate", "color": [1, 1, 1, 1]}}]})", error);
    ASSERT_TRUE(s.has_value()) << error;
    EXPECT_TRUE(s->world.bodies[0].isBlackHole);
    EXPECT_EQ(s->world.nextId, 6u);
}

TEST_F(Files, SaveReplacesAndLoads) {
    const fs::path path = folder_ / fs::u8path("tëst 宇宙.gplay.json");
    std::string error;
    ASSERT_TRUE(SceneSerializer::SaveToFile(path, SceneState{}, error)) << error;
    ASSERT_TRUE(SceneSerializer::SaveToFile(path, sample(), error)) << error;
    const auto loaded = SceneSerializer::LoadFromFile(path, error);
    ASSERT_TRUE(loaded.has_value()) << error;
    expectSame(sample(), *loaded);
    EXPECT_EQ(std::distance(fs::directory_iterator(folder_), fs::directory_iterator()), 1);  // no temporary file left
}

TEST_F(Files, FailedSavesKeepTheOldFile) {
    const fs::path path = folder_ / "a.gplay.json";
    std::string error;
    ASSERT_TRUE(SceneSerializer::SaveToFile(path, sample(), error));
    const std::string before = contents(path);
    SceneState broken = sample();
    broken.world.bodies[0].position.x = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(SceneSerializer::SaveToFile(path, broken, error));
    EXPECT_NE(error.find("cannot be saved"), std::string::npos) << error;
    EXPECT_EQ(contents(path), before);

    EXPECT_FALSE(SceneSerializer::SaveToFile(folder_ / "missing" / "a.gplay.json", sample(), error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(SceneSerializer::LoadFromFile(folder_ / "none.gplay.json", error).has_value());
    EXPECT_NE(error.find("Cannot read"), std::string::npos);
    EXPECT_FALSE(SceneSerializer::LoadFromFile(folder_, error).has_value());  // a folder
    EXPECT_FALSE(error.empty());
}

TEST_F(Files, CsvHasOneRowPerBodyAndSafeNames) {
    SceneState s = sample();
    s.visuals[s.world.bodies[0].id].name = "=1+1,\"x\"";
    std::string error;
    ASSERT_TRUE(SceneSerializer::ExportToCSV(folder_ / "t.csv", s.world, s.visuals, error)) << error;
    const std::string text = contents(folder_ / "t.csv");
    EXPECT_EQ(text.rfind("id,name,type,mass_kg,", 0), 0u);
    EXPECT_NE(text.find("1,\"'=1+1,\"\"x\"\"\",Star,1.989e+30,1408,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"Debris\",Custom,1"), std::string::npos) << text;
    EXPECT_EQ(std::count(text.begin(), text.end(), '\n'), 1 + 5 + 1);  // header, bodies, and one inside Saturn's name
}

TEST(SampleScenes, AllOpen) {
    int count = 0;
    for (const auto& entry : fs::directory_iterator(fs::path(GRAVITY_ASSET_DIR) / "presets")) {
        std::string error;
        const auto s = SceneSerializer::LoadFromFile(entry.path(), error);
        ASSERT_TRUE(s.has_value()) << entry.path().filename() << ": " << error;
        EXPECT_GE(s->world.bodies.size(), 2u);
        ++count;
    }
    EXPECT_GE(count, 3);
}

TEST(Serialization, FlatScenesOfVersionOneOpenInThePlane) {
    nlohmann::json j = nlohmann::json::parse(SceneSerializer::SerializeToJsonString(sample()));
    j["schemaVersion"] = 1;
    const auto flatten = [](nlohmann::json& v) { v.erase(2); };
    flatten(j["camera"]["position"]);
    for (auto& b : j["bodies"]) flatten(b["position"]), flatten(b["velocity"]);
    for (auto& e : j["phenomena"]) flatten(e["origin"]);
    std::string error;
    const auto s = SceneSerializer::DeserializeFromJsonString(j.dump(), error);
    ASSERT_TRUE(s.has_value()) << error;
    const SceneState original = sample();
    ASSERT_EQ(s->world.bodies.size(), original.world.bodies.size());
    for (std::size_t i = 0; i < s->world.bodies.size(); ++i) {
        const glm::dvec3 p = original.world.bodies[i].position, v = original.world.bodies[i].velocity;
        EXPECT_EQ(s->world.bodies[i].position, glm::dvec3(p.x, p.y, 0.0));
        EXPECT_EQ(s->world.bodies[i].velocity, glm::dvec3(v.x, v.y, 0.0));
    }
    EXPECT_EQ(s->phenomena[0].originM, glm::dvec3(1.0, 2.0, 0.0));
}
