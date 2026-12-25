#include <gtest/gtest.h>

#include <glm/geometric.hpp>

#include <cmath>

#include "animation/Animation.hpp"
#include "physics/Constants.hpp"
#include "serialization/SceneSerializer.hpp"

using namespace gravity;

namespace {

double middle(Interpolation how, double frame) {
    AnimationTrack t;
    t.Insert(10.0, 100.0, how);
    t.Insert(20.0, 200.0, how);
    return t.Evaluate(frame);
}

TEST(Animation, InterpolatesAsNamed) {
    for (const Interpolation how : {Interpolation::Constant, Interpolation::Linear, Interpolation::Bezier, Interpolation::EaseIn,
                                    Interpolation::EaseOut, Interpolation::EaseInOut}) {
        EXPECT_DOUBLE_EQ(middle(how, 10.0), 100.0);
        EXPECT_DOUBLE_EQ(middle(how, 20.0), 200.0);
        EXPECT_DOUBLE_EQ(middle(how, 0.0), 100.0);  // held outside
        EXPECT_DOUBLE_EQ(middle(how, 99.0), 200.0);
        double last = 100.0;
        for (double f = 10.0; f < 20.0; f += 0.1) {
            EXPECT_GE(middle(how, f), last - 1e-9);
            last = middle(how, f);
        }
    }
    EXPECT_DOUBLE_EQ(middle(Interpolation::Constant, 19.99), 100.0);
    EXPECT_DOUBLE_EQ(middle(Interpolation::Linear, 13.0), 130.0);
    EXPECT_DOUBLE_EQ(middle(Interpolation::EaseIn, 15.0), 112.5);
    EXPECT_DOUBLE_EQ(middle(Interpolation::EaseOut, 15.0), 187.5);
    EXPECT_DOUBLE_EQ(middle(Interpolation::EaseInOut, 12.5), 106.25);
    EXPECT_NEAR(middle(Interpolation::Bezier, 15.0), 150.0, 1e-9);
    EXPECT_NEAR(middle(Interpolation::Bezier, 12.5), 100.0 + 100.0 * 0.15625, 1e-6);  // flat ends: 3t^2 - 2t^3
}

TEST(Animation, BezierHandlesShapeTheCurveButNeverFoldIt) {
    AnimationTrack t;
    t.Insert(0.0, 0.0);
    t.Insert(10.0, 1.0);
    t.keys[0].autoHandles = t.keys[1].autoHandles = false;
    t.keys[0].out = {10.0 / 3.0, 1.0 / 3.0};
    t.keys[1].in = {-10.0 / 3.0, -1.0 / 3.0};
    EXPECT_NEAR(t.Evaluate(2.5), 0.25, 1e-9);  // handles on the line give the line
    t.keys[0].out = {500.0, 0.0};
    t.keys[1].in = {-500.0, 0.0};
    double last = 0.0;
    for (double f = 0.0; f <= 10.0; f += 0.25) {
        EXPECT_GE(t.Evaluate(f), last - 1e-9);
        last = t.Evaluate(f);
    }
}

TEST(Animation, AutomaticHandlesDoNotOvershootAndStayExactFarOut) {
    AnimationTrack t;
    const double far = 1.0e13;
    for (const auto& [frame, value] : {std::pair{0.0, 0.0}, {10.0, 1.0}, {20.0, 100.0}, {30.0, 100.0}, {40.0, 5.0}}) t.Insert(frame, far + value);
    for (double f = 0.0; f <= 40.0; f += 0.5) {
        EXPECT_GE(t.Evaluate(f), far - 0.01);
        EXPECT_LE(t.Evaluate(f), far + 100.01);
    }
}

TEST(Animation, KeysMoveDuplicateAndDelete) {
    AnimationClip clip;
    for (const double f : {10.0, 20.0, 30.0}) clip.SetKey(1, Channel::Size, f, f);
    std::vector<KeyRef> picked = {{1, Channel::Size, 10.0}, {1, Channel::Size, 20.0}};
    clip.MoveKeys(picked, 10);  // onto the third, which gives way
    ASSERT_EQ(clip.tracks[0].keys.size(), 2u);
    EXPECT_DOUBLE_EQ(clip.tracks[0].keys[1].value, 20.0);
    clip.DuplicateKeys(picked, 50);
    ASSERT_EQ(clip.tracks[0].keys.size(), 4u);
    EXPECT_DOUBLE_EQ(picked[0].frame, 70.0);
    clip.MoveKeys(picked, -5000);  // stops at frame 0 with the distance kept
    EXPECT_DOUBLE_EQ(picked[0].frame, 0.0);
    EXPECT_DOUBLE_EQ(picked[1].frame, 10.0);
    clip.DeleteKeys(picked);
    EXPECT_EQ(clip.tracks[0].keys.size(), 2u);
    clip.DeleteKeys({{1, Channel::Size, 20.0}, {1, Channel::Size, 30.0}});
    EXPECT_TRUE(clip.tracks.empty());
}

TEST(Animation, CamerasCutTrackAndZoomEvenly) {
    PhysicsWorld world;
    Body b;
    b.position = {500.0, 0.0, 0.0};
    const uint64_t body = world.AddBody(b);
    AnimationClip clip;
    SceneCamera camera;
    camera.position = {0.0, 3.0, 0.0};
    camera.trackedBody = body;
    const uint64_t first = clip.AddCamera(camera), second = clip.AddCamera({});
    clip.activeCamera = first;
    clip.SetCut(100, second);
    EXPECT_EQ(clip.CameraAt(99.0), first);
    EXPECT_EQ(clip.CameraAt(100.0), second);
    clip.SetKey(first, Channel::CameraHeight, 0.0, 10.0, Interpolation::Linear);
    clip.SetKey(first, Channel::CameraHeight, 10.0, 12.0, Interpolation::Linear);
    const auto c = clip.EvaluateCamera(first, 5.0, world);
    ASSERT_TRUE(c);
    EXPECT_NEAR(c->heightM, 1.0e11, 1.0);
    EXPECT_DOUBLE_EQ(c->position.x, 500.0);
    EXPECT_DOUBLE_EQ(c->position.y, 3.0);
    clip.RemoveTarget(second, true);
    EXPECT_EQ(clip.CameraAt(100.0), first);
}

TEST(Animation, EveryCameraPathStaysInItsFramesAndKeepsOtherKeys) {
    for (int path = 0; path < 9; ++path) {
        AnimationClip clip;
        const uint64_t id = clip.AddCamera({});
        clip.SetKey(id, Channel::CameraX, 500.0, 7.0);
        MakeCameraPath(clip, id, static_cast<CameraPath>(path), 10, 110);
        bool moves = false;
        for (const AnimationTrack& t : clip.tracks) {
            for (const Keyframe& k : t.keys) EXPECT_TRUE((k.frame >= 10.0 && k.frame <= 110.0) || k.frame == 500.0);
            moves |= std::abs(t.Evaluate(60.0) - t.Evaluate(10.0)) > 0.0 || std::abs(t.Evaluate(110.0) - t.Evaluate(10.0)) > 0.0;
        }
        EXPECT_TRUE(moves) << kCameraPathNames[path];
        EXPECT_DOUBLE_EQ(clip.Find(id, Channel::CameraX)->keys.back().value, 7.0);
    }
}

TEST(Animation, EveryBodyChannelReachesItsBodyAndReadsBack) {
    PhysicsWorld world;
    Body b;
    b.mass = 5.0;
    b.radius = 7.0;
    const uint64_t id = world.AddBody(b);
    VisualsMap visuals;
    visuals[id].name = "x";
    AnimationClip clip;
    for (int i = 0; i < static_cast<int>(Channel::CameraX); ++i) clip.SetKey(id, static_cast<Channel>(i), 1.0, 0.01 * (i + 1));
    ApplyAnimation(clip, 1.0, world, visuals);
    for (int i = 0; i < static_cast<int>(Channel::CameraX); ++i) {
        EXPECT_NEAR(ValueOf(static_cast<Channel>(i), world.bodies[0], visuals[id]), 0.01 * (i + 1), 1.0e-6) << InfoOf(static_cast<Channel>(i)).id;
    }
    EXPECT_EQ(world.bodies[0].mass, 5.0);
    EXPECT_EQ(world.bodies[0].radius, 7.0);
    clip.SetKey(id, Channel::PositionZ, 11.0, 100.03, Interpolation::Linear);
    clip.Find(id, Channel::PositionZ)->keys[0].interpolation = Interpolation::Linear;
    DriveBodies(clip, 6.0, 2.0, world);
    EXPECT_NEAR(world.bodies[0].position.z, 50.03, 1.0e-9);
    EXPECT_NEAR(world.bodies[0].velocity.z, 5.0, 1.0e-6);  // 10 m a frame, 2 s a frame
}

TEST(Animation, TheCameraGlidesFromOneTargetToTheNext) {
    PhysicsWorld world;
    Body b;
    b.position = {100.0, 0.0, 0.0};
    const uint64_t first = world.AddBody(b);
    b.position = {0.0, 0.0, 300.0};
    const uint64_t second = world.AddBody(b);
    AnimationClip clip;
    const uint64_t id = clip.AddCamera({});
    clip.SetKey(id, Channel::CameraZ, 1.0, 5.0);
    clip.SetKey(id, Channel::CameraElevation, 1.0, 30.0);
    clip.SetKey(id, Channel::CameraTarget, 1.0, static_cast<double>(first));
    clip.SetKey(id, Channel::CameraTarget, 11.0, static_cast<double>(second));
    EXPECT_EQ(clip.EvaluateCamera(id, 1.0, world)->position, glm::dvec3(100.0, 0.0, 5.0));
    const auto middle = clip.EvaluateCamera(id, 6.0, world);
    EXPECT_NEAR(middle->position.x, 50.0, 1.0e-9);
    EXPECT_NEAR(middle->position.z, 155.0, 1.0e-9);
    EXPECT_EQ(middle->elevationDeg, 30.0);
    EXPECT_EQ(clip.EvaluateCamera(id, 90.0, world)->position, glm::dvec3(0.0, 0.0, 305.0));
    EXPECT_EQ(clip.EvaluateCamera(id, 90.0, world)->trackedBody, second);
}

TEST(Animation, PanAndTiltKeepTheCameraInPlace) {
    for (const CameraPath path : {CameraPath::Pan, CameraPath::Tilt}) {
        AnimationClip clip;
        SceneCamera camera;
        camera.elevationDeg = 20.0;
        const uint64_t id = clip.AddCamera(camera);
        MakeCameraPath(clip, id, path, 1, 101);
        const auto eye = [&](double frame) {
            const SceneCamera c = *clip.EvaluateCamera(id, frame, {});
            const double r = c.rotationDeg * PI / 180.0, e = c.elevationDeg * PI / 180.0;
            return c.position + c.heightM * 50.0 / 24.0 * glm::dvec3(std::sin(r) * std::cos(e), -std::cos(r) * std::cos(e), std::sin(e));
        };
        EXPECT_TRUE(clip.FindCamera(id)->perspective);
        for (const double frame : {13.0, 50.5, 101.0}) EXPECT_LT(glm::length(eye(frame) - eye(1.0)), 2.0e-3 * camera.heightM) << frame;
    }
}

TEST(Animation, SavesAndLoads) {
    SceneState s;
    AnimationClip& a = s.animation;
    a.startFrame = 5;
    a.endFrame = 99;
    a.fps = 24;
    a.SetKey(3, Channel::PositionX, 5.0, 1.0e11);
    a.SetKey(3, Channel::PositionX, 50.0, 2.0e11, Interpolation::EaseIn);
    a.tracks[0].keys[0].autoHandles = false;
    a.tracks[0].keys[0].out = {4.0, 1.0e9};
    a.markers = {{7, "Start \"here\""}};
    a.SetKey(3, Channel::StretchZ, 9.0, 2.0);
    a.SetKey(0, Channel::PlaybackSpeed, 9.0, 0.25);
    const uint64_t id = a.AddCamera({});
    a.SetKey(id, Channel::CameraTarget, 9.0, 3.0);
    a.SetKey(id, Channel::CameraAperture, 9.0, 2.8);
    a.SetCut(20, id);
    a.bookmarks = {{"Home", {1.0, 2.0, 0.0}, 3.0, 4.0}};
    a.activeCamera = id;
    std::string error;
    const std::string text = SceneSerializer::SerializeToJsonString(s);
    const auto back = SceneSerializer::DeserializeFromJsonString(text, error);
    ASSERT_TRUE(back) << error;
    EXPECT_TRUE(back->animation == a);

    std::string bad = text;
    bad.replace(bad.find("\"positionX\""), 11, "\"nonsense!\"");
    EXPECT_FALSE(SceneSerializer::DeserializeFromJsonString(bad, error));
    EXPECT_NE(error.find("Animation"), std::string::npos);
}

}
