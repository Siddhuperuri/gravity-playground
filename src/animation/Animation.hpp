#pragma once

#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

#include "astronomy/CelestialTypes.hpp"
#include "physics/PhysicsWorld.hpp"

namespace gravity {

enum class Interpolation { Constant, Linear, Bezier, EaseIn, EaseOut, EaseInOut };
inline constexpr const char* kInterpolationNames[] = {"Constant", "Linear", "Bezier", "Ease in", "Ease out", "Ease in and out"};

// What a track drives: bodies, then cameras, then the whole scene, whose target is 0.
enum class Channel {
    PositionX, PositionY, PositionZ, AxialTilt, PoleDirection, Spin, Size, StretchX, StretchY, StretchZ,
    Red, Green, Blue, Glow, Tint, Emission, LightIntensity,
    CameraX, CameraY, CameraZ, CameraRotation, CameraElevation, CameraHeight, CameraFocalLength, CameraAperture,
    CameraTarget,  // a body id, or 0; between two keys the camera glides from one to the other
    PlaybackSpeed, ParticleSize, ParticleGlow,
    Count
};
struct ChannelInfo {
    const char* id;    // in files: never rename
    const char* name;  // with its unit
    double min, max;
};
const ChannelInfo& InfoOf(Channel channel);
constexpr bool IsCameraChannel(Channel channel) { return channel >= Channel::CameraX && channel <= Channel::CameraTarget; }
constexpr bool IsPositionChannel(Channel channel) { return channel <= Channel::PositionZ; }

struct Keyframe {
    double frame = 0.0;
    double value = 0.0;
    Interpolation interpolation = Interpolation::Bezier;  // from here to the next key
    // Bezier handles, as offsets from the key. inFrame <= 0 <= outFrame.
    glm::dvec2 in{0.0, 0.0}, out{0.0, 0.0};
    bool autoHandles = true;  // kept smooth by the neighbours until the user moves one
    bool operator==(const Keyframe& o) const;
};

struct AnimationTrack {
    uint64_t target = 0;  // body or camera id
    Channel channel = Channel::PositionX;
    std::vector<Keyframe> keys;  // by frame, no two at one frame

    double Evaluate(double frame) const;  // holds the first and last value outside the keys
    // Replaces a key at the same frame. Returns its index.
    std::size_t Insert(double frame, double value, Interpolation interpolation = Interpolation::Bezier);
    void Smooth();  // sorts the keys and lays out the automatic handles; call after changing keys by hand
    bool operator==(const AnimationTrack& o) const { return target == o.target && channel == o.channel && keys == o.keys; }
};

struct Marker {
    int frame = 1;
    std::string name;
    bool operator==(const Marker& o) const { return frame == o.frame && name == o.name; }
};

struct SceneCamera {
    uint64_t id = 0;
    std::string name;
    glm::dvec3 position{0.0, 0.0, 0.0};  // m; from the tracked body if there is one
    double heightM = 1.0e12;        // what the picture's height shows with a 50 mm lens
    double rotationDeg = 0.0;       // around z
    double elevationDeg = 90.0;     // above the xy plane; 90 looks straight down
    bool perspective = false;
    double focalLengthMm = 50.0;    // twice as long is twice as close
    double aperture = 0.0;          // f-number; 0 keeps everything sharp
    uint64_t trackedBody = 0;       // stays in the middle; 0 for none
    bool operator==(const SceneCamera& o) const;
};

struct CameraCut {
    int frame = 1;
    uint64_t camera = 0;
    bool operator==(const CameraCut& o) const { return frame == o.frame && camera == o.camera; }
};

struct ViewBookmark {
    std::string name;
    glm::dvec3 position{0.0, 0.0, 0.0};
    double heightM = 1.0e12, rotationDeg = 0.0, elevationDeg = 90.0;
    bool perspective = false;
    bool operator==(const ViewBookmark& o) const {
        return name == o.name && position == o.position && heightM == o.heightM && rotationDeg == o.rotationDeg &&
               elevationDeg == o.elevationDeg && perspective == o.perspective;
    }
};

// Names a key, so that a selection survives edits elsewhere.
struct KeyRef {
    uint64_t target;
    Channel channel;
    double frame;
    bool operator==(const KeyRef& o) const { return target == o.target && channel == o.channel && frame == o.frame; }
};

struct AnimationClip {
    static constexpr int kMaxFrame = 1000000;
    int startFrame = 1, endFrame = 250, fps = 30;
    std::vector<AnimationTrack> tracks;  // each target and channel once
    std::vector<Marker> markers;         // by frame
    std::vector<SceneCamera> cameras;
    std::vector<CameraCut> cuts;         // by frame
    std::vector<ViewBookmark> bookmarks;
    uint64_t activeCamera = 0;  // before the first cut; 0 for the free view
    uint64_t nextCameraId = 1;

    bool operator==(const AnimationClip& o) const;
    bool operator!=(const AnimationClip& o) const { return !(*this == o); }

    const AnimationTrack* Find(uint64_t target, Channel channel) const;
    AnimationTrack* Find(uint64_t target, Channel channel);
    void SetKey(uint64_t target, Channel channel, double frame, double value, Interpolation interpolation = Interpolation::Bezier);
    void RemoveTarget(uint64_t target, bool camera);
    bool DrivesPosition(uint64_t body) const;

    SceneCamera* FindCamera(uint64_t id);
    const SceneCamera* FindCamera(uint64_t id) const;
    uint64_t AddCamera(SceneCamera camera);  // gives it an id, and a name if it has none
    void SetCut(int frame, uint64_t camera);
    uint64_t CameraAt(double frame) const;   // 0 for the free view
    // The camera with its tracks applied and its tracked body added. Nothing if there is no such camera.
    std::optional<SceneCamera> EvaluateCamera(uint64_t id, double frame, const PhysicsWorld& world) const;

    // Selected keys. Moving onto another key replaces it. The refs follow the keys.
    void DeleteKeys(const std::vector<KeyRef>& refs);
    void MoveKeys(std::vector<KeyRef>& refs, int frames);
    void DuplicateKeys(std::vector<KeyRef>& refs, int frames);
};

// Sets everything the tracks drive on the bodies. A body with position keys follows them instead of gravity.
void ApplyAnimation(const AnimationClip& clip, double frame, PhysicsWorld& world, VisualsMap& visuals);
// Only positions and velocities, for use between physics steps.
void DriveBodies(const AnimationClip& clip, double frame, double secondsPerFrame, PhysicsWorld& world);

// Of a channel for the whole scene; 1 without keys.
double SceneValue(const AnimationClip& clip, Channel channel, double frame);

double ValueOf(Channel channel, const Body& body, const CelestialVisuals& visuals);
double ValueOf(Channel channel, const SceneCamera& camera);

enum class CameraPath { Orbit, DollyIn, DollyOut, Flythrough, TrackingShot, Pan, Tilt, SpiralOrbit, CinematicApproach };
inline constexpr const char* kCameraPathNames[] = {"Orbit around object", "Dolly in", "Dolly out", "Fly through", "Tracking shot", "Pan", "Tilt", "Spiral orbit", "Cinematic approach"};

// Replaces the camera's keys between the frames with a ready-made move built around how the camera is set up. The keys are
// ordinary ones. Amount scales how far it goes. Moves that need depth switch the camera to perspective.
void MakeCameraPath(AnimationClip& clip, uint64_t camera, CameraPath path, int startFrame, int endFrame, double amount = 1.0);

}
