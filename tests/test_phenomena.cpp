#include <gtest/gtest.h>

#include <cmath>
#include <glm/geometric.hpp>

#include "astronomy/PhenomenaManager.hpp"
#include "physics/Constants.hpp"

using namespace gravity;

TEST(Phenomena, AllTypesExpire) {
    PhenomenaManager manager;
    for (const PhenomenonType type : {PhenomenonType::Supernova, PhenomenonType::Hypernova, PhenomenonType::GammaRayBurst,
                                      PhenomenonType::GravitationalWave}) {
        EXPECT_NE(manager.TriggerPhenomenon(type, {0.0, 0.0, 0.0}, 10.0, 1.0e9), 0u);
    }
    EXPECT_EQ(manager.GetActiveCount(), 4u);
    for (const PhenomenonInstance& p : manager.active()) EXPECT_EQ(p.modelingKind, ModelingKind::ProceduralVisual);
    manager.Update(4.0);
    EXPECT_EQ(manager.GetActiveCount(), 4u);
    EXPECT_EQ(manager.active()[0].elapsedS, 4.0);
    manager.Update(6.5);
    EXPECT_EQ(manager.GetActiveCount(), 0u);
}

TEST(Phenomena, BadInputIsRejectedAndMemoryIsBounded) {
    PhenomenaManager manager;
    for (const double bad : {0.0, -1.0, std::nan(""), HUGE_VAL}) {
        EXPECT_EQ(manager.TriggerPhenomenon(PhenomenonType::Supernova, {0.0, 0.0, 0.0}, bad, 1.0), 0u);
        EXPECT_EQ(manager.TriggerPhenomenon(PhenomenonType::Supernova, {0.0, 0.0, 0.0}, 1.0, bad), 0u);
    }
    for (int i = 0; i < 1000; ++i) manager.TriggerPhenomenon(PhenomenonType::Supernova, {0.0, 0.0, 0.0}, 1.0, 1.0);
    EXPECT_EQ(manager.GetActiveCount(), PhenomenaManager::kMaxActive);
}

TEST(Phenomena, MergersOfCompactObjects) {
    const CollisionEvent event{1, 2, {5.0, 6.0, 0.0}, 1.0e7, 1.0e31};
    const auto count = [&event](CelestialType a, CelestialType b) {
        PhenomenaManager manager;
        manager.OnMerger(event, a, b, 1.0, 1.0);
        return manager.GetActiveCount();
    };
    EXPECT_EQ(count(CelestialType::BlackHole, CelestialType::BlackHole), 1u);
    EXPECT_EQ(count(CelestialType::BlackHole, CelestialType::NeutronStar), 1u);
    EXPECT_EQ(count(CelestialType::Pulsar, CelestialType::NeutronStar), 2u);
    EXPECT_EQ(count(CelestialType::BlackHole, CelestialType::Star), 0u);
}

TEST(Phenomena, BlastPushesLightBodiesOutwardOnly) {
    PhysicsWorld world;
    Body rock, star, distant, source;
    rock.position = {AU, 0.0, 0.0};
    rock.radius = 1.0e3;
    rock.mass = 1.0e13;
    star.position = {0.0, AU, 0.0};
    star.radius = 7.0e8;
    star.mass = SOLAR_MASS;
    distant.position = {9.0 * AU, 0.0, 0.0};
    source.radius = 1.0e6;
    for (const Body& b : {rock, star, distant, source}) world.AddBody(b);
    ApplyBlast(world, PhenomenonType::GravitationalWave, {0.0, 0.0, 0.0}, 2.0 * AU);
    EXPECT_EQ(world.bodies[0].velocity.x, 0.0);
    ApplyBlast(world, PhenomenonType::Supernova, {0.0, 0.0, 0.0}, 2.0 * AU);
    EXPECT_GT(world.bodies[0].velocity.x, 1.0e6);
    EXPECT_LE(world.bodies[0].velocity.x, 1.0e7);
    EXPECT_GT(world.bodies[1].velocity.y, 0.0);
    EXPECT_LT(world.bodies[1].velocity.y, 1.0e3);
    EXPECT_EQ(glm::length(world.bodies[2].velocity), 0.0);
    EXPECT_EQ(glm::length(world.bodies[3].velocity), 0.0);
}
