#include <gtest/gtest.h>

#include <memory>

#include "astronomy/ObjectCatalog.hpp"
#include "core/CommandHistory.hpp"

using namespace gravity;

namespace {

struct History : testing::Test {
    PhysicsWorld world;
    VisualsMap visuals;
    CommandHistory history;
    BodyEditRecorder recorder;

    uint64_t add(const char* name) {
        const ObjectPreset& p = *ObjectCatalog::Find(name);
        const uint64_t id = world.AddBody(ObjectCatalog::MakeBody(p));
        visuals[id] = ObjectCatalog::MakeVisuals(p, id);
        return id;
    }
    template <class F>
    void edit(const char* label, uint64_t id, F&& f) {
        recorder.Begin(world);
        recorder.Touch(world, visuals, id);
        f();
        auto changes = recorder.End(world, visuals);
        if (!changes.empty()) history.Push(std::make_unique<BodyEditCommand>(label, world, visuals, std::move(changes)));
    }
};

TEST_F(History, CreationDeletionAndEditsRoundTrip) {
    uint64_t earth = 0;
    edit("add", 0, [&] { earth = add("Earth"); });
    ASSERT_EQ(history.size(), 1u);
    const double mass = world.FindBody(earth)->mass;
    history.Seal();
    edit("edit", earth, [&] { SetMass(*world.FindBody(earth), 2.0 * mass); visuals[earth].name = "Twin"; });
    history.Seal();
    edit("delete", earth, [&] { world.RemoveBody(earth); visuals.erase(earth); });
    EXPECT_TRUE(world.bodies.empty());

    EXPECT_TRUE(history.Undo());
    ASSERT_NE(world.FindBody(earth), nullptr);  // under its old id
    EXPECT_EQ(visuals[earth].name, "Twin");
    EXPECT_TRUE(history.Undo());
    EXPECT_DOUBLE_EQ(world.FindBody(earth)->mass, mass);
    EXPECT_EQ(visuals[earth].name, "Earth");
    EXPECT_TRUE(history.Undo());
    EXPECT_TRUE(world.bodies.empty());
    EXPECT_FALSE(history.Undo());

    while (history.canRedo()) history.Redo();
    EXPECT_TRUE(world.bodies.empty());
    history.Undo();
    EXPECT_DOUBLE_EQ(world.FindBody(earth)->mass, 2.0 * mass);
    EXPECT_GT(world.AddBody({}), earth);  // ids are never used twice
}

TEST_F(History, UndoingAnEditLeavesTheMotionAlone) {
    const uint64_t earth = add("Earth");
    const double mass = world.FindBody(earth)->mass;
    const std::size_t saved = history.state();
    edit("edit", earth, [&] { world.FindBody(earth)->mass = 1.0; });
    world.FindBody(earth)->position = {5.0, 6.0, 0.0};  // time went on
    EXPECT_NE(history.state(), saved);
    history.Undo();
    EXPECT_EQ(history.state(), saved);  // nothing to save again
    EXPECT_DOUBLE_EQ(world.FindBody(earth)->mass, mass);
    EXPECT_DOUBLE_EQ(world.FindBody(earth)->position.x, 5.0);
}

TEST_F(History, ADragIsOneStep) {
    const uint64_t earth = add("Earth");
    for (int i = 1; i <= 10; ++i) edit("move", earth, [&] { world.FindBody(earth)->position.x = i; });
    EXPECT_EQ(history.size(), 1u);
    history.Seal();
    edit("move", earth, [&] { world.FindBody(earth)->position.x = 50.0; });
    EXPECT_EQ(history.size(), 2u);
    history.Undo();
    EXPECT_DOUBLE_EQ(world.FindBody(earth)->position.x, 10.0);
    history.Undo();
    EXPECT_DOUBLE_EQ(world.FindBody(earth)->position.x, 0.0);
    history.Redo();
    EXPECT_DOUBLE_EQ(world.FindBody(earth)->position.x, 10.0);
}

TEST_F(History, ANewCommandForgetsWhatWasUndoneAndOldOnesAreDropped) {
    int value = 0;
    const auto step = [&] {
        ++value;
        history.Push(std::make_unique<FunctionCommand>("step", [&] { --value; }, [&] { ++value; }));
        history.Seal();
    };
    step();
    step();
    history.Undo();
    step();
    EXPECT_FALSE(history.canRedo());
    EXPECT_EQ(history.size(), 2u);
    for (int i = 0; i < 300; ++i) step();
    EXPECT_EQ(history.size(), CommandHistory::kMaxCommands);
    history.Push(std::make_unique<FunctionCommand>("huge", [] {}, [] {}, 2 * CommandHistory::kMaxBytes));
    EXPECT_EQ(history.size(), 1u);
}

TEST_F(History, UndoingAnEditOfALostBodyDoesNothing) {
    const uint64_t earth = add("Earth");
    edit("edit", earth, [&] { world.FindBody(earth)->mass = 1.0; });
    world.RemoveBody(earth);
    EXPECT_TRUE(history.Undo());
    EXPECT_TRUE(world.bodies.empty());
}

}
