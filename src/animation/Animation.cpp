#include "animation/Animation.hpp"

#include <algorithm>
#include <cmath>

#include "physics/Constants.hpp"

namespace gravity {
namespace {

constexpr double kFar = 1.0e30;
constexpr ChannelInfo kChannels[] = {
    {"positionX", "Position X (m)", -kFar, kFar},    {"positionY", "Position Y (m)", -kFar, kFar},
    {"positionZ", "Position Z (m)", -kFar, kFar},
    {"axialTilt", "Axial tilt (deg)", -3.6e4, 3.6e4}, {"poleDirection", "Pole direction (deg)", -3.6e4, 3.6e4},
    {"spin", "Spin angle (deg)", -1.0e9, 1.0e9},
    {"size", "Drawn size (x real)", 1.0e-3, 1.0e6},
    {"stretchX", "Model stretch X", 0.01, 100.0},     {"stretchY", "Model stretch Y", 0.01, 100.0},
    {"stretchZ", "Model stretch Z", 0.01, 100.0},     {"red", "Red", 0.0, 100.0},
    {"green", "Green", 0.0, 100.0},                   {"blue", "Blue", 0.0, 100.0},
    {"glow", "Glow", 0.0, 1000.0},                    {"tint", "Model tint (0 to 1)", 0.0, 1.0},
    {"emission", "Model emission", 0.0, 100.0},       {"lightIntensity", "Starlight (x normal)", 0.0, 100.0},
    {"cameraX", "Camera X (m)", -kFar, kFar},
    {"cameraY", "Camera Y (m)", -kFar, kFar},         {"cameraZ", "Camera Z (m)", -kFar, kFar},
    {"cameraRotation", "Camera rotation (deg)", -1.0e6, 1.0e6}, {"cameraElevation", "Camera elevation (deg)", -90.0, 90.0},
    // Zooming by equal factors looks even, so this one is animated as a logarithm.
    {"cameraHeight", "View height (log10 m)", -3.0, 30.0}, {"focalLength", "Focal length (mm)", 1.0, 5000.0},
    {"aperture", "Aperture (f-number, 0 is sharp)", 0.0, 128.0}, {"cameraTarget", "Followed body", 0.0, 9007199254740992.0},
    // Not 0: at a standstill the timeline, which follows simulated time, would never reach the next key.
    {"playbackSpeed", "Playback speed (x)", 0.01, 100.0}, {"particleSize", "Particle size (x)", 0.0, 50.0},
    {"particleGlow", "Particle glow (x)", 0.0, 100.0}};
static_assert(sizeof(kChannels) / sizeof(kChannels[0]) == static_cast<std::size_t>(Channel::Count), "one per channel");

// Where along a Bezier curve its frame coordinate reaches x. The handles never fold back, so there is one answer.
double solveBezier(double p1, double p2, double x) {
    double low = 0.0, high = 1.0;
    for (int i = 0; i < 60; ++i) {
        const double t = 0.5 * (low + high), u = 1.0 - t;
        (3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t < x ? low : high) = t;
    }
    return 0.5 * (low + high);
}

double between(const Keyframe& a, const Keyframe& b, double frame) {
    const double span = b.frame - a.frame, t = (frame - a.frame) / span, rise = b.value - a.value;
    switch (a.interpolation) {
        case Interpolation::Constant: return a.value;
        case Interpolation::Linear: return a.value + t * rise;
        case Interpolation::EaseIn: return a.value + t * t * t * rise;
        case Interpolation::EaseOut: return a.value + (1.0 - std::pow(1.0 - t, 3.0)) * rise;
        case Interpolation::EaseInOut: return a.value + (t < 0.5 ? 4.0 * t * t * t : 1.0 - 0.5 * std::pow(2.0 - 2.0 * t, 3.0)) * rise;
        case Interpolation::Bezier: break;
    }
    // Handles longer than the gap would make the curve turn back in time.
    const double p1 = std::clamp(a.out.x / span, 0.0, 1.0), p2 = 1.0 - std::clamp(-b.in.x / span, 0.0, 1.0);
    const double s = solveBezier(p1, p2, t), u = 1.0 - s;
    // Relative to the first value, which keeps small moves far from the origin exact.
    return a.value + 3.0 * u * u * s * a.out.y + 3.0 * u * s * s * (rise + b.in.y) + s * s * s * rise;
}

template <class T>
void sortByFrame(std::vector<T>& list) {
    std::stable_sort(list.begin(), list.end(), [](const T& a, const T& b) { return a.frame < b.frame; });
}

void apply(Channel channel, double value, Body* body, CelestialVisuals& v) {
    const ChannelInfo& info = InfoOf(channel);
    value = std::clamp(value, info.min, info.max);
    const float f = static_cast<float>(value);
    switch (channel) {
        case Channel::PositionX: if (body) body->position.x = value; break;
        case Channel::PositionY: if (body) body->position.y = value; break;
        case Channel::PositionZ: if (body) body->position.z = value; break;
        case Channel::AxialTilt: v.axialTiltDeg = f; break;
        case Channel::PoleDirection: v.poleAzimuthDeg = f; break;
        case Channel::Spin: v.spinAngleRad = static_cast<float>(std::fmod(value, 360.0) * PI / 180.0); break;
        case Channel::Size: v.visualScale = f; break;
        case Channel::StretchX: v.stretch.x = f; break;
        case Channel::StretchY: v.stretch.y = f; break;
        case Channel::StretchZ: v.stretch.z = f; break;
        case Channel::Red: v.color.r = f; break;
        case Channel::Green: v.color.g = f; break;
        case Channel::Blue: v.color.b = f; break;
        case Channel::Glow: v.glowIntensity = f; break;
        case Channel::Tint: v.tint = f; break;
        case Channel::Emission: v.emission = f; break;
        case Channel::LightIntensity: v.lightIntensity = f; break;
        default: break;
    }
}

}

const ChannelInfo& InfoOf(Channel channel) { return kChannels[static_cast<std::size_t>(channel)]; }

bool Keyframe::operator==(const Keyframe& o) const {
    return frame == o.frame && value == o.value && interpolation == o.interpolation && in == o.in && out == o.out && autoHandles == o.autoHandles;
}
bool SceneCamera::operator==(const SceneCamera& o) const {
    return id == o.id && name == o.name && position == o.position && heightM == o.heightM && rotationDeg == o.rotationDeg && elevationDeg == o.elevationDeg && perspective == o.perspective &&
           focalLengthMm == o.focalLengthMm && aperture == o.aperture && trackedBody == o.trackedBody;
}
bool AnimationClip::operator==(const AnimationClip& o) const {
    return startFrame == o.startFrame && endFrame == o.endFrame && fps == o.fps && tracks == o.tracks && markers == o.markers &&
           cameras == o.cameras && cuts == o.cuts && bookmarks == o.bookmarks && activeCamera == o.activeCamera && nextCameraId == o.nextCameraId;
}

double AnimationTrack::Evaluate(double frame) const {
    if (keys.empty()) return 0.0;
    const auto next = std::upper_bound(keys.begin(), keys.end(), frame, [](double f, const Keyframe& k) { return f < k.frame; });
    if (next == keys.begin()) return keys.front().value;
    if (next == keys.end()) return keys.back().value;
    return between(*(next - 1), *next, frame);
}

std::size_t AnimationTrack::Insert(double frame, double value, Interpolation interpolation) {
    auto it = std::lower_bound(keys.begin(), keys.end(), frame, [](const Keyframe& k, double f) { return k.frame < f; });
    if (it == keys.end() || it->frame != frame) it = keys.insert(it, Keyframe{});
    const std::size_t index = static_cast<std::size_t>(it - keys.begin());
    it->frame = frame;
    it->value = value;
    it->interpolation = interpolation;
    Smooth();
    return index;
}

void AnimationTrack::Smooth() {
    sortByFrame(keys);
    for (std::size_t i = 0; i < keys.size(); ++i) {
        Keyframe& k = keys[i];
        if (!k.autoHandles) continue;
        const Keyframe *before = i > 0 ? &keys[i - 1] : nullptr, *after = i + 1 < keys.size() ? &keys[i + 1] : nullptr;
        double slope = 0.0;
        // Flat at the ends and at peaks, so that a curve never overshoots its keys.
        if (before && after && (k.value - before->value) * (after->value - k.value) > 0.0) {
            slope = (after->value - before->value) / (after->frame - before->frame);
            const double steepest = 3.0 * std::min(std::abs((k.value - before->value) / (k.frame - before->frame)),
                                                   std::abs((after->value - k.value) / (after->frame - k.frame)));
            slope = std::clamp(slope, -steepest, steepest);
        }
        const double left = before ? (k.frame - before->frame) / 3.0 : 1.0, right = after ? (after->frame - k.frame) / 3.0 : 1.0;
        k.in = {-left, -left * slope};
        k.out = {right, right * slope};
    }
}

const AnimationTrack* AnimationClip::Find(uint64_t target, Channel channel) const {
    for (const AnimationTrack& t : tracks) if (t.target == target && t.channel == channel) return &t;
    return nullptr;
}
AnimationTrack* AnimationClip::Find(uint64_t target, Channel channel) {
    return const_cast<AnimationTrack*>(static_cast<const AnimationClip*>(this)->Find(target, channel));
}

void AnimationClip::SetKey(uint64_t target, Channel channel, double frame, double value, Interpolation interpolation) {
    AnimationTrack* track = Find(target, channel);
    if (!track) {
        // Tracks of one target stay together, in the order of the channels.
        const auto after = [&](const AnimationTrack& t) {
            const bool camera = IsCameraChannel(channel), other = IsCameraChannel(t.channel);
            return other != camera ? other : t.target != target ? t.target > target : t.channel > channel;
        };
        track = &*tracks.insert(std::find_if(tracks.begin(), tracks.end(), after), AnimationTrack{target, channel, {}});
    }
    const ChannelInfo& info = InfoOf(channel);
    track->Insert(frame, std::clamp(value, info.min, info.max), interpolation);
}

void AnimationClip::RemoveTarget(uint64_t target, bool camera) {
    tracks.erase(std::remove_if(tracks.begin(), tracks.end(),
                                [&](const AnimationTrack& t) { return t.target == target && IsCameraChannel(t.channel) == camera; }), tracks.end());
    if (!camera) return;
    cameras.erase(std::remove_if(cameras.begin(), cameras.end(), [&](const SceneCamera& c) { return c.id == target; }), cameras.end());
    cuts.erase(std::remove_if(cuts.begin(), cuts.end(), [&](const CameraCut& c) { return c.camera == target; }), cuts.end());
    if (activeCamera == target) activeCamera = 0;
}

bool AnimationClip::DrivesPosition(uint64_t body) const { return Find(body, Channel::PositionX) || Find(body, Channel::PositionY) || Find(body, Channel::PositionZ); }

const SceneCamera* AnimationClip::FindCamera(uint64_t id) const {
    for (const SceneCamera& c : cameras) if (c.id == id) return &c;
    return nullptr;
}
SceneCamera* AnimationClip::FindCamera(uint64_t id) {
    return const_cast<SceneCamera*>(static_cast<const AnimationClip*>(this)->FindCamera(id));
}

uint64_t AnimationClip::AddCamera(SceneCamera camera) {
    camera.id = nextCameraId++;
    if (camera.name.empty()) camera.name = "Camera " + std::to_string(camera.id);
    cameras.push_back(std::move(camera));
    return cameras.back().id;
}

void AnimationClip::SetCut(int frame, uint64_t camera) {
    for (CameraCut& cut : cuts) {
        if (cut.frame != frame) continue;
        cut.camera = camera;
        return;
    }
    cuts.push_back({frame, camera});
    sortByFrame(cuts);
}

uint64_t AnimationClip::CameraAt(double frame) const {
    uint64_t camera = activeCamera;
    for (const CameraCut& cut : cuts) if (cut.frame <= frame) camera = cut.camera;
    return camera;
}

std::optional<SceneCamera> AnimationClip::EvaluateCamera(uint64_t id, double frame, const PhysicsWorld& world) const {
    const SceneCamera* found = FindCamera(id);
    if (!found) return std::nullopt;
    SceneCamera c = *found;
    const auto place = [&](double target) {
        for (const Body& body : world.bodies) if (target != 0.0 && static_cast<double>(body.id) == target) return body.position;
        return glm::dvec3(0.0);
    };
    glm::dvec3 followed = place(static_cast<double>(c.trackedBody));
    for (const AnimationTrack& t : tracks) {
        if (t.target != id || !IsCameraChannel(t.channel) || t.keys.empty()) continue;
        if (t.channel == Channel::CameraTarget) {
            const auto next = std::upper_bound(t.keys.begin(), t.keys.end(), frame, [](double f, const Keyframe& k) { return f < k.frame; });
            Keyframe from = next == t.keys.begin() ? *next : *(next - 1), to = next == t.keys.end() ? from : *next;
            const double a = from.value, b = to.value;
            double share = 0.0;
            if (to.frame > from.frame) {
                from.value = 0.0, to.value = 1.0;
                if (from.interpolation == Interpolation::Bezier) from.interpolation = Interpolation::EaseInOut;  // handles between ids mean nothing
                share = between(from, to, frame);
            }
            c.trackedBody = static_cast<uint64_t>(share < 0.5 ? a : b);
            followed = place(a) + share * (place(b) - place(a));
            continue;
        }
        const ChannelInfo& info = InfoOf(t.channel);
        const double value = std::clamp(t.Evaluate(frame), info.min, info.max);
        switch (t.channel) {
            case Channel::CameraX: c.position.x = value; break;
            case Channel::CameraY: c.position.y = value; break;
            case Channel::CameraZ: c.position.z = value; break;
            case Channel::CameraRotation: c.rotationDeg = value; break;
            case Channel::CameraElevation: c.elevationDeg = value; break;
            case Channel::CameraHeight: c.heightM = std::pow(10.0, value); break;
            case Channel::CameraFocalLength: c.focalLengthMm = value; break;
            case Channel::CameraAperture: c.aperture = value; break;
            default: break;
        }
    }
    c.position += followed;
    return c;
}

void AnimationClip::DeleteKeys(const std::vector<KeyRef>& refs) {
    for (AnimationTrack& t : tracks) {
        t.keys.erase(std::remove_if(t.keys.begin(), t.keys.end(), [&](const Keyframe& k) {
            return std::find(refs.begin(), refs.end(), KeyRef{t.target, t.channel, k.frame}) != refs.end();
        }), t.keys.end());
        t.Smooth();
    }
    tracks.erase(std::remove_if(tracks.begin(), tracks.end(), [](const AnimationTrack& t) { return t.keys.empty(); }), tracks.end());
}

namespace {

void placeKeys(AnimationClip& clip, std::vector<KeyRef>& refs, int frames, bool keepOriginals) {
    if (frames == 0 || refs.empty()) return;
    double first = refs[0].frame, last = refs[0].frame;
    for (const KeyRef& r : refs) first = std::min(first, r.frame), last = std::max(last, r.frame);
    // The whole selection stops at the limits, so that its keys keep their distances.
    frames = static_cast<int>(std::clamp<double>(frames, 0.0 - first, AnimationClip::kMaxFrame - last));
    for (AnimationTrack& t : clip.tracks) {
        std::vector<Keyframe> moving, staying;
        for (const Keyframe& k : t.keys) {
            const bool selected = std::find(refs.begin(), refs.end(), KeyRef{t.target, t.channel, k.frame}) != refs.end();
            if (selected) moving.push_back(k);
            if (!selected || keepOriginals) staying.push_back(k);
        }
        if (moving.empty()) continue;
        for (Keyframe& k : moving) {
            k.frame += frames;
            staying.erase(std::remove_if(staying.begin(), staying.end(), [&](const Keyframe& s) { return s.frame == k.frame; }), staying.end());
        }
        staying.insert(staying.end(), moving.begin(), moving.end());
        t.keys = std::move(staying);
        t.Smooth();
    }
    for (KeyRef& r : refs) r.frame += frames;
}

}

void AnimationClip::MoveKeys(std::vector<KeyRef>& refs, int frames) { placeKeys(*this, refs, frames, false); }
void AnimationClip::DuplicateKeys(std::vector<KeyRef>& refs, int frames) { placeKeys(*this, refs, frames, true); }

void ApplyAnimation(const AnimationClip& clip, double frame, PhysicsWorld& world, VisualsMap& visuals) {
    Body* body = nullptr;
    for (const AnimationTrack& t : clip.tracks) {
        if (IsCameraChannel(t.channel) || t.keys.empty()) continue;
        const auto v = visuals.find(t.target);
        if (v == visuals.end()) continue;  // swallowed in a collision, or deleted
        if (!body || body->id != t.target) body = world.FindBody(t.target);
        apply(t.channel, t.Evaluate(frame), body, v->second);
    }
}

void DriveBodies(const AnimationClip& clip, double frame, double secondsPerFrame, PhysicsWorld& world) {
    for (const AnimationTrack& t : clip.tracks) {
        if (!IsPositionChannel(t.channel) || t.keys.empty()) continue;
        Body* body = world.FindBody(t.target);
        if (!body) continue;
        const int axis = static_cast<int>(t.channel) - static_cast<int>(Channel::PositionX);
        body->position[axis] = t.Evaluate(frame);
        body->velocity[axis] = (t.Evaluate(frame + 0.01) - t.Evaluate(frame - 0.01)) / (0.02 * secondsPerFrame);
        world.accelerationsStale = true;
    }
}

double SceneValue(const AnimationClip& clip, Channel channel, double frame) {
    const AnimationTrack* t = clip.Find(0, channel);
    return t && !t->keys.empty() ? std::clamp(t->Evaluate(frame), InfoOf(channel).min, InfoOf(channel).max) : 1.0;
}

double ValueOf(Channel channel, const Body& body, const CelestialVisuals& v) {
    switch (channel) {
        case Channel::PositionX: return body.position.x;
        case Channel::PositionY: return body.position.y;
        case Channel::PositionZ: return body.position.z;
        case Channel::AxialTilt: return v.axialTiltDeg;
        case Channel::PoleDirection: return v.poleAzimuthDeg;
        case Channel::Spin: return v.spinAngleRad * 180.0 / PI;
        case Channel::Size: return v.visualScale;
        case Channel::StretchX: return v.stretch.x;
        case Channel::StretchY: return v.stretch.y;
        case Channel::StretchZ: return v.stretch.z;
        case Channel::Red: return v.color.r;
        case Channel::Green: return v.color.g;
        case Channel::Blue: return v.color.b;
        case Channel::Glow: return v.glowIntensity;
        case Channel::Tint: return v.tint;
        case Channel::Emission: return v.emission;
        case Channel::LightIntensity: return v.lightIntensity;
        default: return 0.0;
    }
}

double ValueOf(Channel channel, const SceneCamera& c) {
    switch (channel) {
        case Channel::CameraX: return c.position.x;
        case Channel::CameraY: return c.position.y;
        case Channel::CameraZ: return c.position.z;
        case Channel::CameraRotation: return c.rotationDeg;
        case Channel::CameraElevation: return c.elevationDeg;
        case Channel::CameraHeight: return std::log10(c.heightM);
        case Channel::CameraFocalLength: return c.focalLengthMm;
        case Channel::CameraAperture: return c.aperture;
        case Channel::CameraTarget: return static_cast<double>(c.trackedBody);
        default: return 0.0;
    }
}

void MakeCameraPath(AnimationClip& clip, uint64_t id, CameraPath path, int startFrame, int endFrame, double amount) {
    SceneCamera* camera = clip.FindCamera(id);
    if (!camera || endFrame <= startFrame) return;
    const bool needsDepth = path == CameraPath::Flythrough || path == CameraPath::Pan || path == CameraPath::Tilt || path == CameraPath::CinematicApproach;
    camera->perspective |= needsDepth;
    const SceneCamera c = *camera;
    for (AnimationTrack& t : clip.tracks) {
        if (t.target != id || !IsCameraChannel(t.channel) || t.channel == Channel::CameraTarget) continue;
        t.keys.erase(std::remove_if(t.keys.begin(), t.keys.end(), [&](const Keyframe& k) { return k.frame >= startFrame && k.frame <= endFrame; }), t.keys.end());
    }
    const auto key = [&](Channel channel, double share, double value, Interpolation how) {
        clip.SetKey(id, channel, std::round(startFrame + share * (endFrame - startFrame)), value, how);
    };
    const auto go = [&](Channel channel, double from, double to, Interpolation how) {
        key(channel, 0.0, from, how);
        key(channel, 1.0, to, how);
    };
    static constexpr Interpolation kSteady = Interpolation::Linear, kSoft = Interpolation::EaseInOut;
    const double height = std::log10(c.heightM), third = amount * std::log10(3.0), turn = c.rotationDeg * PI / 180.0;
    // From straight above, going round an object would only turn the picture.
    const double tilted = std::abs(c.elevationDeg) > 60.0 ? 25.0 : c.elevationDeg;
    const glm::dvec3 right(std::cos(turn), std::sin(turn), 0.0), ahead(-std::sin(turn), std::cos(turn), 0.0);
    const auto move = [&](glm::dvec3 by, Interpolation how) {
        for (int i = 0; i < 3; ++i) {
            const Channel channel = static_cast<Channel>(static_cast<int>(Channel::CameraX) + i);
            if (by[i] != 0.0) go(channel, c.position[i] - by[i], c.position[i] + by[i], how);
            else key(channel, 0.0, c.position[i], how);
        }
    };
    // The camera stays where it is and looks elsewhere, so what it looks at swings around it.
    const auto look = [&](double turnBy, double upBy) {
        const double distance = c.heightM * 50.0 / 24.0;
        const auto toward = [&](double rotationDeg, double elevationDeg) {
            const double r = rotationDeg * PI / 180.0, e = elevationDeg * PI / 180.0;
            return glm::dvec3(std::sin(r) * std::cos(e), -std::cos(r) * std::cos(e), std::sin(e));
        };
        const glm::dvec3 eye = c.position + distance * toward(c.rotationDeg, tilted);
        static constexpr int kKeys = 24;
        for (int i = 0; i <= kKeys; ++i) {
            const double share = static_cast<double>(i) / kKeys, eased = share * share * (3.0 - 2.0 * share) - 0.5;
            const double rotation = c.rotationDeg + eased * turnBy, elevation = std::clamp(tilted + eased * upBy, -89.0, 89.0);
            const glm::dvec3 at = eye - distance * toward(rotation, elevation);
            key(Channel::CameraX, share, at.x, kSteady);
            key(Channel::CameraY, share, at.y, kSteady);
            key(Channel::CameraZ, share, at.z, kSteady);
            key(Channel::CameraRotation, share, rotation, kSteady);
            key(Channel::CameraElevation, share, elevation, kSteady);
        }
    };
    switch (path) {
        case CameraPath::Orbit:
            move(glm::dvec3(0.0), kSteady);
            go(Channel::CameraRotation, c.rotationDeg, c.rotationDeg + 360.0 * amount, kSteady);
            key(Channel::CameraElevation, 0.0, tilted, kSteady);
            break;
        case CameraPath::DollyIn:
        case CameraPath::DollyOut: {
            move(glm::dvec3(0.0), kSoft);
            const double sign = path == CameraPath::DollyIn ? 1.0 : -1.0;
            go(Channel::CameraHeight, height + sign * third, height - sign * third, kSoft);
            break;
        }
        case CameraPath::Flythrough:
            move(amount * c.heightM * ahead, kSteady);
            key(Channel::CameraHeight, 0.0, height - std::log10(3.0), kSteady);
            key(Channel::CameraElevation, 0.0, 12.0, kSteady);
            key(Channel::CameraRotation, 0.0, c.rotationDeg, kSteady);
            break;
        case CameraPath::TrackingShot:  // the followed body gives the motion; this only drifts past it and closer
            move(0.15 * amount * c.heightM * right, kSoft);
            go(Channel::CameraHeight, height, height - 0.2 * amount, kSoft);
            break;
        case CameraPath::Pan: look(60.0 * amount, 0.0); break;
        case CameraPath::Tilt: look(0.0, -40.0 * amount); break;
        case CameraPath::SpiralOrbit:
            move(glm::dvec3(0.0), kSteady);
            go(Channel::CameraRotation, c.rotationDeg, c.rotationDeg + 720.0 * amount, kSteady);
            go(Channel::CameraElevation, 70.0, 15.0, kSoft);
            go(Channel::CameraHeight, height + third, height - third, kSoft);
            break;
        case CameraPath::CinematicApproach:
            move(glm::dvec3(0.0), kSoft);
            go(Channel::CameraRotation, c.rotationDeg - 45.0 * amount, c.rotationDeg, kSoft);
            go(Channel::CameraElevation, 55.0, 12.0, kSoft);
            go(Channel::CameraHeight, height + amount, height - third, kSoft);
            break;
    }
}

}
