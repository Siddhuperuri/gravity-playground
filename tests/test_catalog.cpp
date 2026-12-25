#include <gtest/gtest.h>

#include "astronomy/SceneCatalog.hpp"

#include "core/AssetManifest.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

#include "astronomy/ObjectCatalog.hpp"
#include "core/AssetPaths.hpp"
#include "physics/CollisionSystem.hpp"
#include "physics/Constants.hpp"

using namespace gravity;

TEST(Catalog, EveryPresetHasPositiveFiniteValues) {
    ASSERT_FALSE(ObjectCatalog::All().empty());
    for (const ObjectPreset& p : ObjectCatalog::All()) {
        SCOPED_TRACE(p.name);
        for (const double value : {p.massKg, p.densityKgM3, p.temperatureK}) {
            EXPECT_TRUE(std::isfinite(value));
            EXPECT_GT(value, 0.0);
        }
        const Body body = ObjectCatalog::MakeBody(p);
        EXPECT_TRUE(std::isfinite(body.radius));
        EXPECT_GT(body.radius, 0.0);
        EXPECT_EQ(body.radius, ComputeRadiusFromMassDensity(p.massKg, p.densityKgM3));
        EXPECT_EQ(body.mass, p.massKg);
        EXPECT_FALSE(p.name.empty());
        EXPECT_FALSE(p.category.empty());
        EXPECT_GE(p.glowIntensity, 0.0f);
    }
}

TEST(Catalog, DerivedRadiiMatchPublishedValues) {
    const std::map<std::string, double> published = {
        {"Sun", 6.957e8},      {"Mercury", 2.4397e6}, {"Venus", 6.0518e6},  {"Earth", 6.371e6},
        {"Mars", 3.3895e6},    {"Jupiter", 6.9911e7}, {"Saturn", 5.8232e7}, {"Uranus", 2.5362e7},
        {"Neptune", 2.4622e7}, {"Moon", 1.7374e6},    {"Pluto", 1.1883e6},  {"Ceres", 4.697e5},
        {"Vesta", 2.627e5},    {"Bennu", 245.0},      {"Comet 67P", 1.65e3},
    };
    for (const auto& [name, radius] : published) {
        const ObjectPreset* p = ObjectCatalog::Find(name);
        ASSERT_NE(p, nullptr) << name;
        EXPECT_NEAR(ObjectCatalog::MakeBody(*p).radius / radius, 1.0, 0.01) << name;
    }
    for (const char* name : {"Stellar Black Hole", "Sagittarius A*"}) {
        const Body hole = ObjectCatalog::MakeBody(*ObjectCatalog::Find(name));
        EXPECT_NEAR(hole.radius / (2.0 * G * hole.mass / (c * c)), 1.0, 1e-9) << name;
    }
}

TEST(Catalog, CoversEveryTypeWithUniqueNames) {
    std::set<CelestialType> types;
    std::set<std::string> names;
    for (const ObjectPreset& p : ObjectCatalog::All()) {
        types.insert(p.type);
        EXPECT_TRUE(names.insert(p.name).second) << p.name;
    }
    EXPECT_EQ(types.size(), 17u);
    EXPECT_EQ(types.count(CelestialType::Custom), 0u);
    EXPECT_EQ(ObjectCatalog::Find("Nibiru"), nullptr);
}

TEST(Catalog, KeepsLegacyValues) {
    const ObjectPreset *earth = ObjectCatalog::Find("Earth"), *moon = ObjectCatalog::Find("Moon");
    EXPECT_EQ(earth->massKg, 5.97219e24);
    EXPECT_EQ(earth->densityKgM3, 5515.0);
    EXPECT_EQ(moon->massKg, 7.34767309e22);
    EXPECT_EQ(moon->densityKgM3, 3344.0);
    EXPECT_EQ(ObjectCatalog::Find("Sun")->massKg, 1.989e30);
}

TEST(Catalog, ModelPathsMatchTheShippedFiles) {
    std::set<std::string> used, shipped;
    for (const ObjectPreset& p : ObjectCatalog::All()) {
        if (!p.modelPath.empty()) used.insert(p.modelPath);
    }
    for (const auto& entry : std::filesystem::directory_iterator(std::string(GRAVITY_ASSET_DIR) + "/models")) {
        shipped.insert(entry.path().filename().string());
    }
    EXPECT_EQ(shipped.erase("BP Tauri.glb"), 1u);  // no preset uses it, on purpose: it does not look like a star
    EXPECT_EQ(used, shipped);
    for (const char* name : {"24881_Mars_1_6792.glb", "Bennu_1_1.glb", "EarthClouds_1_12756.glb",
                             "esa_rosetta_-_comet_67p_3d_printable.glb", "Jupiter_1_142984.glb", "Mercury_1_4878.glb",
                             "Moon_NASA_LRO_15k_Grid_Small.glb", "Neptune_1_49528.glb", "Saturn_1_120536.glb",
                             "Sun_1_1391000.glb", "Uranus_1_51118.glb", "Venus_1_12103.glb", "Vesta_1_100.glb"}) {
        EXPECT_EQ(used.count(name), 1u) << name;
    }
}

TEST(Catalog, AssigningAModelBringsItsProportions) {
    CelestialVisuals v = ObjectCatalog::MakeVisuals(*ObjectCatalog::Find("Earth"), 1);
    ObjectCatalog::AssignModel(v, "Saturn_1_120536.glb");
    EXPECT_EQ(v.modelBodyFraction, ObjectCatalog::Find("Saturn")->modelBodyFraction);
    EXPECT_TRUE(v.hasRings);
    ObjectCatalog::AssignModel(v, "");
    EXPECT_TRUE(v.modelPath.empty());
    EXPECT_EQ(v.modelBodyFraction, 1.0f);
    EXPECT_FALSE(v.hasRings);
}

TEST(AssetPaths, FindsAssetsFromTheWorkingDirectoryToo) {
    namespace fs = std::filesystem;
    const fs::path before = fs::current_path(), folder = fs::temp_directory_path() / "gravity_asset_test";
    fs::create_directories(folder / "assets" / "models");
    for (const char* name : {"b c.glb", "a.glb", "notes.txt"}) std::ofstream(folder / "assets" / "models" / name) << "x";
    fs::current_path(folder);
    EXPECT_EQ(fs::canonical(ResolveAssetPath("models/a.glb")), fs::canonical(folder / "assets/models/a.glb"));
    EXPECT_EQ(ResolveAssetPath("models/none.glb"), GetExecutableDir() / "assets" / "models/none.glb");
    fs::current_path(before);
    fs::remove_all(folder);
}

TEST(Catalog, NebulaIsDecorationOnly) {
    for (const ObjectPreset& p : ObjectCatalog::All()) {
        const bool nebula = p.type == CelestialType::Nebula;
        EXPECT_EQ(p.modelingKind == ModelingKind::ProceduralVisual, nebula) << p.name;
        EXPECT_EQ(p.affectsGravity, !nebula) << p.name;
    }
    PhysicsWorld world;  // a star inside the nebula must not be absorbed by it
    world.AddBody(ObjectCatalog::MakeBody(*ObjectCatalog::Find("Orion-style Nebula")));
    world.AddBody(ObjectCatalog::MakeBody(*ObjectCatalog::Find("Sun")));
    EXPECT_TRUE(CollisionSystem::ResolveCollisions(world, {}).empty());
    world.ComputeAccelerations();
    EXPECT_EQ(world.bodies[1].acceleration, glm::dvec3(0.0));
}

TEST(Catalog, VisualsCarryPresetData) {
    const ObjectPreset& saturn = *ObjectCatalog::Find("Saturn");
    const CelestialVisuals v = ObjectCatalog::MakeVisuals(saturn, 42);
    EXPECT_EQ(v.bodyId, 42u);
    EXPECT_EQ(v.name, "Saturn");
    EXPECT_EQ(v.type, CelestialType::GasGiant);
    EXPECT_EQ(v.modelPath, saturn.modelPath);
    EXPECT_TRUE(v.hasRings);
}

TEST(Spin, FollowsTheRealRateUntilTheDisplayCap) {
    CelestialVisuals v;
    v.spinRateRadPerSec = 0.5f;
    AdvanceSpin(v, 1.0, 1.0);
    EXPECT_NEAR(v.spinAngleRad, 0.5f, 1e-6f);
    AdvanceSpin(v, 0.0, 1.0);  // paused
    EXPECT_NEAR(v.spinAngleRad, 0.5f, 1e-6f);
    AdvanceSpin(v, 1.0e9, 0.1);
    EXPECT_NEAR(v.spinAngleRad, 0.65f, 1e-6f);
}

TEST(BlackHoles, SwallowStarsAndKeepTheirHorizonSize) {
    // Fragment mode at high speed must not shatter anything against a horizon either.
    for (const CollisionMode mode : {CollisionMode::Merge, CollisionMode::Fragment}) {
        for (const char* victim : {"Sun", "Betelgeuse", "Stellar Black Hole"}) {  // lighter, heavier, another hole
            for (const bool holeFirst : {true, false}) {
                SCOPED_TRACE(victim);
                Body hole = ObjectCatalog::MakeBody(*ObjectCatalog::Find("Stellar Black Hole"));
                Body star = ObjectCatalog::MakeBody(*ObjectCatalog::Find(victim), {1.0e4, 0.0, 0.0}, {-2.0e4, 5.0e3, 0.0});
                star.mass *= 0.9;  // so that the original hole is the heavier of two
                PhysicsWorld world;
                const uint64_t first = world.AddBody(holeFirst ? hole : star);
                const uint64_t second = world.AddBody(holeFirst ? star : hole);
                const glm::dvec3 momentum = world.ComputeTotalMomentum();
                CollisionConfig config;
                config.mode = mode;

                const auto events = CollisionSystem::ResolveCollisions(world, config);
                ASSERT_EQ(events.size(), 1u);
                ASSERT_EQ(world.bodies.size(), 1u);
                const Body& result = world.bodies[0];
                EXPECT_EQ(result.id, holeFirst ? first : second);
                EXPECT_EQ(events[0].bodyA, result.id);
                EXPECT_TRUE(result.isBlackHole);
                EXPECT_DOUBLE_EQ(result.mass, hole.mass + star.mass);
                EXPECT_DOUBLE_EQ(result.radius, SchwarzschildRadius(result.mass));
                EXPECT_NEAR(ComputeRadiusFromMassDensity(result.mass, result.density) / result.radius, 1.0, 1e-12);
                EXPECT_NEAR(world.ComputeTotalMomentum().x / momentum.x, 1.0, 1e-12);
            }
        }
    }
}

TEST(BlackHoles, SwallowingAPinnedStarStaysPinned) {
    PhysicsWorld world;
    Body sun = ObjectCatalog::MakeBody(*ObjectCatalog::Find("Sun"), {5.0, 6.0, 0.0});
    sun.isStatic = true;
    world.AddBody(sun);
    const uint64_t hole = world.AddBody(
        ObjectCatalog::MakeBody(*ObjectCatalog::Find("Stellar Black Hole"), {1.0e6, 0.0, 0.0}, {-1.0e5, 0.0, 0.0}));
    CollisionSystem::ResolveCollisions(world, {});
    ASSERT_EQ(world.bodies.size(), 1u);
    EXPECT_EQ(world.bodies[0].id, hole);
    EXPECT_TRUE(world.bodies[0].isStatic);
    EXPECT_EQ(world.bodies[0].position, glm::dvec3(5.0, 6.0, 0.0));
    EXPECT_EQ(world.bodies[0].velocity, glm::dvec3(0.0));
}

TEST(AssetManifest, CreditsEveryModelAndHasEveryThumbnail) {
    const std::filesystem::path assets = GRAVITY_ASSET_DIR;
    std::ifstream file(assets.parent_path() / "ATTRIBUTION.md", std::ios::binary);
    const std::string credits{std::istreambuf_iterator<char>(file), {}};
    std::size_t models = 0;
    for (const auto& entry : std::filesystem::directory_iterator(assets / "models")) {
        const AssetInfo* a = FindAsset(entry.path().filename().u8string());
        ASSERT_NE(a, nullptr) << entry.path();
        for (const std::string& text : {a->file, a->title, a->author, a->source, a->licence, a->licenceUrl}) {
            EXPECT_FALSE(text.empty()) << a->file;
            EXPECT_NE(credits.find(text), std::string::npos) << text;
        }
        ++models;
    }
    EXPECT_EQ(AssetManifest().size(), models);
    EXPECT_EQ(FindAsset("mine.glb"), nullptr);
    EXPECT_FALSE(FindAsset("esa_rosetta_-_comet_67p_3d_printable.glb")->commercialUse);

    EXPECT_EQ(ThumbnailPath("Halley's Comet"), "thumbnails/halley_s_comet.png");
    std::set<std::string> pictures;  // run make_thumbnails if one is missing
    for (const ObjectPreset& p : ObjectCatalog::All()) pictures.insert(ThumbnailPath(p.name));
    for (const Scene& s : SceneCatalog::All()) pictures.insert(ThumbnailPath(s.name));
    EXPECT_EQ(pictures.size(), ObjectCatalog::All().size() + SceneCatalog::All().size());
    for (const std::string& picture : pictures) EXPECT_TRUE(std::filesystem::exists(assets / picture)) << picture;
}

TEST(EmbeddedAssets, MatchTheFiles) {
    int files = 0;
    for (const char* folder : {"shaders", "presets"}) {
        for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(GRAVITY_ASSET_DIR) / folder)) {
            std::ifstream file(entry.path(), std::ios::binary);
            const std::string expected{std::istreambuf_iterator<char>(file), {}};
            const auto embedded = FindEmbeddedAsset(folder + ("/" + entry.path().filename().string()));
            ASSERT_TRUE(embedded) << entry.path();
            EXPECT_TRUE(*embedded == expected) << entry.path();
            ++files;
        }
    }
    EXPECT_GE(files, 22);
    EXPECT_FALSE(FindEmbeddedAsset("shaders/no_such.vert"));
    ASSERT_EQ(EmbeddedPresetNames().size(), 3u);
    EXPECT_EQ(SampleTitle(EmbeddedPresetNames()[0]), "Figure eight");
}
