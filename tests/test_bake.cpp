#include <gtest/gtest.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <glm/geometric.hpp>

#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/SystemGenerator.hpp"
#include "core/FileIO.hpp"
#include "physics/SimulationBake.hpp"

using namespace gravity;
namespace fs = std::filesystem;

namespace {

struct Bake : testing::Test {
    fs::path folder = fs::temp_directory_path() / ("gravity_bake_" + std::string(testing::UnitTest::GetInstance()->current_test_info()->name()));
    std::string error;
    void SetUp() override {
        fs::remove_all(folder);
        fs::create_directories(folder);
    }
    void TearDown() override { fs::remove_all(folder); }

    static SceneState solarSystem(int frames = 60) {
        SceneState s;
        SystemGenParams params;
        params.includeAsteroidBelt = false;
        GenerateSystem(SystemPresetType::SolarSystem, params, s.world, s.visuals);
        s.time.timeScale = 30.0 * 86400.0;
        s.animation.endFrame = s.animation.startFrame + frames;
        return s;
    }
    std::optional<SimulationBake> bake(const SceneState& s, const char* name, BakeSettings settings = {}) {
        EXPECT_TRUE(SimulationBake::Record(s, settings, folder / name, nullptr, nullptr, error)) << error;
        return SimulationBake::Open(folder / name, error);
    }
};

TEST_F(Bake, IsDeterministicAndReloadsExactly) {
    const SceneState s = solarSystem();
    auto first = bake(s, "a"), second = bake(s, "b");
    ASSERT_TRUE(first && second) << error;
    EXPECT_EQ(*ReadWholeFile(folder / "a"), *ReadWholeFile(folder / "b"));  // to the last bit
    EXPECT_EQ(first->endFrame(), s.animation.endFrame);
    const BakedFrame* start = first->At(s.animation.startFrame);
    ASSERT_TRUE(start);
    ASSERT_EQ(start->bodies.size(), s.world.bodies.size());
    EXPECT_EQ(start->bodies[3].position, s.world.bodies[3].position);
    EXPECT_NEAR(first->At(61.0)->elapsedSimTime / (60.0 * 86400.0), 1.0, 1e-9);
    EXPECT_EQ(first->visuals().size(), s.visuals.size());
}

TEST_F(Bake, ScrubbingInAnyOrderGivesTheSameFrames) {
    auto b = bake(solarSystem(), "a");
    ASSERT_TRUE(b);
    const glm::dvec3 at30 = b->At(30.0)->bodies[1].position;
    b->At(1.0);
    b->At(55.5);
    b->At(29.25);
    EXPECT_EQ(b->At(30.0)->bodies[1].position, at30);
    EXPECT_EQ(b->At(-1.0e9)->elapsedSimTime, 0.0);
    EXPECT_NE(b->At(1.0e9), nullptr);
}

TEST_F(Bake, InBetweensFollowTheOrbit) {
    BakeSettings sparse;
    sparse.sampleInterval = 5;
    auto all = bake(solarSystem(), "a"), some = bake(solarSystem(), "b", sparse);
    ASSERT_TRUE(all && some);
    EXPECT_LT(some->bytes(), all->bytes() / 2);
    for (const double f : {3.0, 18.0, 44.0}) {
        const glm::dvec3 truth = all->At(f)->bodies[3].position, guess = some->At(f)->bodies[3].position;  // the Earth
        EXPECT_LT(glm::length(guess - truth), 1.0e-3 * glm::length(truth)) << f;
    }
}

TEST_F(Bake, KeyedBodiesFollowTheirKeys) {
    SceneState s = solarSystem();
    const uint64_t id = s.world.bodies[1].id;
    s.animation.SetKey(id, Channel::PositionX, 1.0, 1.0e11, Interpolation::Linear);
    s.animation.SetKey(id, Channel::PositionX, 61.0, 7.0e11, Interpolation::Linear);
    s.animation.SetKey(id, Channel::PositionY, 1.0, 5.0e11, Interpolation::Linear);
    auto b = bake(s, "a");
    ASSERT_TRUE(b);
    EXPECT_NEAR(b->At(31.0)->bodies[1].position.x, 4.0e11, 1.0e3);
    EXPECT_NEAR(b->At(31.0)->bodies[1].position.y, 5.0e11, 1.0e3);
}

TEST_F(Bake, PlaybackSpeedStretchesTimeButNotOrbits) {
    const SceneState normal = solarSystem();
    SceneState slow = normal;
    slow.animation.SetKey(0, Channel::PlaybackSpeed, 1.0, 0.5);
    EXPECT_NE(BakeHash(slow, {}), BakeHash(normal, {}));
    auto a = bake(normal, "a"), b = bake(slow, "b");
    ASSERT_TRUE(a && b);
    EXPECT_NEAR(b->At(41.0)->elapsedSimTime / a->At(21.0)->elapsedSimTime, 1.0, 1.0e-12);
    const glm::dvec3 there = a->At(21.0)->bodies[3].position;
    EXPECT_LT(glm::length(b->At(41.0)->bodies[3].position - there), 1.0e-5 * glm::length(there));
}

TEST_F(Bake, MergersAndDebrisAreRecorded) {
    SceneState s;
    s.animation.endFrame = 31;
    for (const double x : {-1.0e8, 1.0e8}) {
        const ObjectPreset& p = *ObjectCatalog::Find("Earth");
        const uint64_t id = s.world.AddBody(ObjectCatalog::MakeBody(p, {x, 0.0, 0.0}, {-x * 1.0e-3, 0.0, 0.0}));
        s.visuals[id] = ObjectCatalog::MakeVisuals(p, id);
    }
    s.time.timeScale = 3600.0;
    s.physics.collisions.mode = CollisionMode::Merge;
    auto b = bake(s, "a");
    ASSERT_TRUE(b);
    EXPECT_EQ(b->At(1.0)->bodies.size(), 2u);
    ASSERT_EQ(b->At(31.0)->bodies.size(), 1u);
    EXPECT_NEAR(b->At(31.0)->bodies[0].mass / (2.0 * 5.97219e24), 1.0, 1e-9);
    EXPECT_EQ(b->At(1.0)->bodies.size(), 2u);  // and back
}

TEST_F(Bake, HashFollowsPhysicsButNotLooks) {
    const SceneState s = solarSystem();
    const uint64_t hash = BakeHash(s, {});
    SceneState looks = s;
    looks.visuals[s.world.bodies[2].id].color = {1.0f, 0.0f, 0.0f, 1.0f};
    looks.animation.SetKey(s.world.bodies[2].id, Channel::Glow, 3.0, 2.0);
    looks.time.fixedDt = 12.0;
    EXPECT_EQ(BakeHash(looks, {}), hash);
    SceneState mass = s;
    mass.world.bodies[2].mass *= 1.0000001;
    EXPECT_NE(BakeHash(mass, {}), hash);
    SceneState speed = s;
    speed.time.timeScale *= 2.0;
    EXPECT_NE(BakeHash(speed, {}), hash);
}

TEST_F(Bake, CancellingAndDamageLeaveNothingUsable) {
    std::atomic<bool> cancel{true};
    EXPECT_FALSE(SimulationBake::Record(solarSystem(), {}, folder / "a", nullptr, &cancel, error));
    EXPECT_TRUE(error.empty());
    EXPECT_TRUE(fs::is_empty(folder));

    ASSERT_TRUE(bake(solarSystem(5), "b"));
    std::string bytes = *ReadWholeFile(folder / "b");
    std::ofstream(folder / "short", std::ios::binary) << bytes.substr(0, bytes.size() - 9);
    EXPECT_FALSE(SimulationBake::Open(folder / "short", error));
    EXPECT_FALSE(error.empty());
    for (std::size_t i = 0; i < 64; ++i) {  // no header value may crash it
        std::string broken = bytes;
        broken[i] = static_cast<char>(broken[i] ^ 0xFF);
        std::ofstream(folder / "broken", std::ios::binary) << broken;
        if (auto b = SimulationBake::Open(folder / "broken", error)) b->At(3.0);
    }
}

}
