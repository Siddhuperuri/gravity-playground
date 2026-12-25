#include "physics/SimulationBake.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <system_error>
#include <type_traits>

#include "animation/Animation.hpp"
#include "astronomy/Simulation.hpp"

namespace gravity {
namespace {

// The file: Header, then one block per sample, then the footer: every body as scene JSON, and where the blocks are.
constexpr char kMagic[8] = {'G', 'P', 'B', 'A', 'K', 'E', '0', '2'};
struct Header {
    char magic[8];
    int32_t startFrame, interval;
    double secondsPerFrame;
    uint64_t hash, footer, samples, jsonBytes;  // footer is 0 until the recording is complete
};
struct Block { double elapsed; uint32_t bodies, phenomena; };
struct BodySample { uint64_t id; double x, y, z, vx, vy, vz, mass, radius; float spin, padding; };
struct EventSample { double x, y, z, elapsed, duration, radius, jet; float color[4]; float intensity; int32_t type; };
static_assert(std::is_trivially_copyable<Header>::value && sizeof(BodySample) == 80, "written as they are");

constexpr uint64_t kMaxSamples = AnimationClip::kMaxFrame, kMaxBodies = 1u << 22;

template <class T>
void put(std::ostream& out, const T* data, std::size_t count) {
    out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(count * sizeof(T)));
}
template <class T>
bool get(std::istream& in, T* data, std::size_t count) {
    return static_cast<bool>(in.read(reinterpret_cast<char*>(data), static_cast<std::streamsize>(count * sizeof(T))));
}

struct Hasher {
    uint64_t value = 1469598103934665603ull;  // FNV-1a
    template <class T>
    void add(T data) {
        static_assert(std::is_arithmetic<T>::value || std::is_enum<T>::value, "no padding bytes");
        unsigned char bytes[sizeof(T)];
        std::memcpy(bytes, &data, sizeof(T));
        for (const unsigned char b : bytes) value = (value ^ b) * 1099511628211ull;
    }
};

void writeSample(std::ostream& out, const PhysicsWorld& world, const VisualsMap& visuals, const std::vector<PhenomenonInstance>& events, double elapsed) {
    std::vector<BodySample> bodies;
    bodies.reserve(world.bodies.size());
    for (const Body& b : world.bodies) {
        const auto v = visuals.find(b.id);
        bodies.push_back({b.id, b.position.x, b.position.y, b.position.z, b.velocity.x, b.velocity.y, b.velocity.z, b.mass, b.radius, v != visuals.end() ? v->second.spinAngleRad : 0.0f, 0.0f});
    }
    std::sort(bodies.begin(), bodies.end(), [](const BodySample& a, const BodySample& b) { return a.id < b.id; });
    const Block block{elapsed, static_cast<uint32_t>(bodies.size()), static_cast<uint32_t>(events.size())};
    put(out, &block, 1);
    put(out, bodies.data(), bodies.size());
    for (const PhenomenonInstance& e : events) {
        const EventSample s{e.originM.x, e.originM.y, e.originM.z, e.elapsedS, e.durationS, e.maxRadiusM, e.jetAngleRad,
                            {e.color.r, e.color.g, e.color.b, e.color.a}, e.intensity, static_cast<int32_t>(e.type)};
        put(out, &s, 1);
    }
}

}

uint64_t BakeHash(const SceneState& s, const BakeSettings& settings) {
    Hasher h;
    const PhysicsOptions& p = s.physics;
    h.add(3);  // raise this when the physics changes, so that old recordings are not reused
    h.add(settings.sampleInterval);
    h.add(s.animation.startFrame), h.add(s.animation.endFrame), h.add(s.animation.fps);
    h.add(s.time.timeScale), h.add(s.time.elapsedSimTime);
    h.add(p.integrator), h.add(p.collisions.mode), h.add(p.collisions.restitution), h.add(p.collisions.fragmentSpeedThreshold);
    h.add(p.collisions.fragmentCount), h.add(p.collisions.minFragmentMass);
    h.add(p.autoStep), h.add(p.autoStep ? 0.0 : p.fixedStep), h.add(p.autoSolver), h.add(p.inspiral), h.add(p.tidalDisruption);
    h.add(s.world.softeningLength), h.add(s.world.gravityScale), h.add(s.world.barnesHutTheta);
    if (!p.autoSolver) h.add(s.world.solver);
    std::vector<const Body*> bodies;
    for (const Body& b : s.world.bodies) bodies.push_back(&b);
    std::sort(bodies.begin(), bodies.end(), [](const Body* a, const Body* b) { return a->id < b->id; });
    for (const Body* b : bodies) {
        h.add(b->id);
        for (const double v : {b->position.x, b->position.y, b->position.z, b->velocity.x, b->velocity.y, b->velocity.z, b->mass, b->density, b->radius, b->haloMass, b->haloRadius}) h.add(v);
        h.add(b->isStatic), h.add(b->affectsGravity), h.add(b->isBlackHole), h.add(b->collides);
        const auto v = s.visuals.find(b->id);
        if (v != s.visuals.end()) h.add(v->second.type), h.add(v->second.spinRateRadPerSec);
    }
    for (const PhenomenonInstance& e : s.phenomena) h.add(e.type), h.add(e.originM.x), h.add(e.originM.y), h.add(e.originM.z), h.add(e.elapsedS);
    for (const AnimationTrack& t : s.animation.tracks) {
        if (!IsPositionChannel(t.channel) && t.channel != Channel::PlaybackSpeed) continue;
        h.add(t.target), h.add(t.channel);
        for (const Keyframe& k : t.keys) {
            h.add(k.frame), h.add(k.value), h.add(k.interpolation);
            for (const double v : {k.in.x, k.in.y, k.out.x, k.out.y}) h.add(v);
        }
    }
    return h.value;
}

bool SimulationBake::Record(const SceneState& start, const BakeSettings& settings, const std::filesystem::path& file,
                            std::atomic<float>* progress, const std::atomic<bool>* cancel, std::string& outError) {
    outError.clear();
    const AnimationClip& clip = start.animation;
    const double perFrame = SecondsPerFrame(start);
    const int interval = std::max(settings.sampleInterval, 1);
    const std::size_t samples = 1 + static_cast<std::size_t>((std::max(clip.endFrame - clip.startFrame, 0) + interval - 1) / interval);
    static std::atomic<int> count{0};  // two threads may record the same scene
    std::filesystem::path part = file;
    part += "." + std::to_string(++count) + ".part";
    std::error_code ignored;
    std::ofstream out;
    const auto fail = [&](std::string why) {
        outError = std::move(why);
        out.close();  // Windows does not delete open files
        std::filesystem::remove(part, ignored);
        return false;
    };
    const auto space = std::filesystem::space(file.parent_path(), ignored);
    const double needed = static_cast<double>(samples) * static_cast<double>(start.world.bodies.size()) * sizeof(BodySample);
    if (!ignored && needed > 0.95 * static_cast<double>(space.available)) {
        return fail("The bake needs about " + std::to_string(static_cast<long long>(needed / 1.0e6)) + " MB, more than the disk has free.");
    }
    out.open(part, std::ios::binary | std::ios::trunc);
    if (!out) return fail("Cannot write " + part.u8string() + ".");

    PhysicsWorld world = start.world;
    VisualsMap visuals = start.visuals;
    PhenomenaManager phenomena;
    for (const PhenomenonInstance& e : start.phenomena) phenomena.Restore(e);
    world.accelerationsStale = true;
    double elapsed = start.time.elapsedSimTime;
    ApplyAnimation(clip, clip.startFrame, world, visuals);
    DriveBodies(clip, clip.startFrame, perFrame * SceneValue(clip, Channel::PlaybackSpeed, clip.startFrame), world);

    std::map<uint64_t, Body> known;
    VisualsMap looks;
    const auto notice = [&] {
        for (const Body& b : world.bodies) {
            if (!known.emplace(b.id, b).second) continue;
            const auto v = visuals.find(b.id);
            if (v != visuals.end()) looks[b.id] = v->second;
        }
    };
    Header header{};
    header.startFrame = clip.startFrame;
    header.interval = interval;
    header.secondsPerFrame = perFrame;
    header.hash = BakeHash(start, settings);
    header.samples = samples;
    put(out, &header, 1);
    std::vector<uint64_t> offsets;
    const auto store = [&] {
        notice();
        offsets.push_back(static_cast<uint64_t>(out.tellp()));
        writeSample(out, world, visuals, phenomena.active(), elapsed);
    };
    store();
    double framesPlayed = 0.0;  // each counted by its speed
    const double eventDuration = 5.0 * start.time.timeScale;
    for (std::size_t i = 1; i < samples; ++i) {
        for (int f = 0; f < interval; ++f) {
            const double from = clip.startFrame + static_cast<double>((i - 1) * static_cast<std::size_t>(interval) + static_cast<std::size_t>(f));
            const double speed = SceneValue(clip, Channel::PlaybackSpeed, from + 0.5), length = perFrame * speed;
            Simulation::ChooseSolver(world, start.physics);
            double done = 0.0;
            // Steps are halvings of one length that divides the frame, so that every frame ends on a step.
            const double wanted = start.physics.autoStep ? speed * start.time.timeScale / (Integrator::IsCrowded(world) ? 60.0 : 120.0) : start.physics.fixedStep;
            const double longest = length / std::ceil(length / wanted - 1.0e-9);
            while (length - done > 1.0e-9 * length) {
                if (cancel && *cancel) return fail("");
                const double dt = std::min(start.physics.autoStep ? Integrator::StableStep(world, longest) : longest, length - done);
                Simulation::Step(world, visuals, phenomena, start.physics, dt, eventDuration, settings.eventRadiusM);
                done += dt;
                DriveBodies(clip, from + done / length, length, world);
                phenomena.Update(dt);
            }
            for (auto& v : visuals) AdvanceSpin(v.second, length, 1.0 / clip.fps);
            framesPlayed += speed;
            elapsed = start.time.elapsedSimTime + framesPlayed * perFrame;  // no rounding builds up
        }
        store();
        if (progress) *progress = static_cast<float>(i) / static_cast<float>(samples - 1);
        if (!out) return fail("The bake could not be written. Is the disk full?");
    }

    SceneState all = start;
    all.animation = {};
    all.phenomena.clear();
    all.world.bodies.clear();
    for (const auto& entry : known) all.world.bodies.push_back(entry.second);
    all.visuals = looks;
    const std::string json = SceneSerializer::SerializeToJsonString(all);
    header.footer = static_cast<uint64_t>(out.tellp());
    header.jsonBytes = json.size();
    std::memcpy(header.magic, kMagic, sizeof(kMagic));  // only now it is a recording
    put(out, json.data(), json.size());
    put(out, offsets.data(), offsets.size());
    out.seekp(0);
    put(out, &header, 1);
    out.close();
    if (!out) return fail("The bake could not be written. Is the disk full?");
    std::error_code error;
    std::filesystem::rename(part, file, error);
    return error ? fail("Cannot write " + file.u8string() + ".") : true;
}

std::optional<SimulationBake> SimulationBake::Open(const std::filesystem::path& file, std::string& outError) {
    SimulationBake b;
    outError = "The bake " + file.filename().u8string() + " is damaged. Bake again.";
    std::error_code error;
    b.bytes_ = std::filesystem::file_size(file, error);
    b.file_ = file;
    b.stream_.open(file, std::ios::binary);
    Header h{};
    if (error || !get(b.stream_, &h, 1) || std::memcmp(h.magic, kMagic, sizeof(kMagic)) != 0) return std::nullopt;
    // Sizes come from the file, so they are checked before anything is allocated.
    if (h.samples == 0 || h.samples > kMaxSamples || h.interval < 1 || h.interval > AnimationClip::kMaxFrame || h.startFrame < 0 ||
        h.startFrame > AnimationClip::kMaxFrame || !(h.secondsPerFrame > 0.0) || h.footer > b.bytes_ || h.jsonBytes > b.bytes_ - h.footer ||
        h.samples * sizeof(uint64_t) != b.bytes_ - h.footer - h.jsonBytes) return std::nullopt;
    std::string json(h.jsonBytes, '\0');
    b.offsets_.resize(h.samples);
    b.stream_.seekg(static_cast<std::streamoff>(h.footer));
    if (!get(b.stream_, &json[0], json.size()) || !get(b.stream_, b.offsets_.data(), b.offsets_.size())) return std::nullopt;
    std::string why;
    const std::optional<SceneState> all = SceneSerializer::DeserializeFromJsonString(json, why);
    if (!all) return std::nullopt;
    b.known_ = all->world.bodies;
    std::sort(b.known_.begin(), b.known_.end(), [](const Body& x, const Body& y) { return x.id < y.id; });
    b.visuals_ = all->visuals;
    b.startFrame_ = h.startFrame;
    b.interval_ = h.interval;
    b.secondsPerFrame_ = h.secondsPerFrame;
    b.hash_ = h.hash;
    outError.clear();
    return b;
}

const BakedFrame* SimulationBake::sample(std::size_t index) {
    for (const auto& c : cache_) if (c && c->index == index) return &c->frame;
    stream_.clear();
    stream_.seekg(static_cast<std::streamoff>(offsets_[index]));
    Block block{};
    if (!get(stream_, &block, 1) || block.bodies > kMaxBodies || block.phenomena > PhenomenaManager::kMaxActive ||
        block.bodies * sizeof(BodySample) > bytes_ - offsets_[index]) return nullptr;
    std::vector<BodySample> bodies(block.bodies);
    std::vector<EventSample> events(block.phenomena);
    if (!get(stream_, bodies.data(), bodies.size()) || !get(stream_, events.data(), events.size())) return nullptr;

    std::optional<Cached>& slot = cache_[oldest_];
    oldest_ = 1 - oldest_;
    slot = Cached{index, {}};
    BakedFrame& f = slot->frame;
    f.elapsedSimTime = block.elapsed;
    f.bodies.reserve(bodies.size());
    f.spin.reserve(bodies.size());
    auto known = known_.begin();
    for (const BodySample& s : bodies) {
        while (known != known_.end() && known->id < s.id) ++known;
        if (known == known_.end() || known->id != s.id) continue;
        Body b = *known;
        if (s.radius != b.radius || s.mass != b.mass) b.density = 3.0 * s.mass / (4.0 * PI * s.radius * s.radius * s.radius);
        b.position = {s.x, s.y, s.z};
        b.velocity = {s.vx, s.vy, s.vz};
        b.mass = s.mass;
        b.radius = s.radius;
        b.acceleration = glm::dvec3(0.0);
        f.bodies.push_back(b);
        f.spin.push_back(s.spin);
    }
    for (const EventSample& s : events) {
        if (s.type < 0 || s.type > static_cast<int>(PhenomenonType::GravitationalWave)) continue;
        PhenomenonInstance e;
        e.type = static_cast<PhenomenonType>(s.type);
        e.originM = {s.x, s.y, s.z};
        e.elapsedS = s.elapsed;
        e.durationS = s.duration;
        e.maxRadiusM = s.radius;
        e.jetAngleRad = s.jet;
        e.color = {s.color[0], s.color[1], s.color[2], s.color[3]};
        e.intensity = s.intensity;
        e.id = f.phenomena.size() + 1;
        f.phenomena.push_back(e);
    }
    return &f;
}

const BakedFrame* SimulationBake::At(double frame) {
    const double last = static_cast<double>(offsets_.size() - 1);
    const double at = std::isfinite(frame) ? std::clamp((frame - startFrame_) / interval_, 0.0, last) : 0.0;
    const std::size_t index = static_cast<std::size_t>(at);
    const double t = at - static_cast<double>(index);
    const BakedFrame* a = sample(index);
    if (!a || t < 1.0e-9) return a;
    const BakedFrame* b = sample(index + 1);
    a = sample(index);
    if (!a || !b) return nullptr;
    between_ = *a;
    between_.elapsedSimTime = a->elapsedSimTime + t * (b->elapsedSimTime - a->elapsedSimTime);
    const double span = b->elapsedSimTime - a->elapsedSimTime, t2 = t * t, t3 = t2 * t;
    std::size_t j = 0;
    for (std::size_t i = 0; i < between_.bodies.size(); ++i) {
        Body& body = between_.bodies[i];
        while (j < b->bodies.size() && b->bodies[j].id < body.id) ++j;
        if (j == b->bodies.size() || b->bodies[j].id != body.id) {  // gone by the next sample
            body.position += t * span * body.velocity;
            continue;
        }
        // A cubic through both positions with both velocities: orbits stay round between samples.
        const Body& next = b->bodies[j];
        const glm::dvec3 rise = next.position - body.position;
        body.position += (3.0 * t2 - 2.0 * t3) * rise + (t3 - 2.0 * t2 + t) * span * body.velocity + (t3 - t2) * span * next.velocity;
        body.velocity += t * (next.velocity - body.velocity);
        const double turn = std::remainder(static_cast<double>(b->spin[j]) - between_.spin[i], 2.0 * PI);
        between_.spin[i] += static_cast<float>(t * turn);
    }
    for (PhenomenonInstance& e : between_.phenomena) e.elapsedS += t * span;
    return &between_;
}

std::filesystem::path FindOrRecordBake(const SceneState& start, const BakeSettings& settings, const std::filesystem::path& folder,
                                       std::atomic<float>* progress, const std::atomic<bool>* cancel, std::string& outError) {
    char name[40];
    std::snprintf(name, sizeof(name), "%016llx.gplaybake", static_cast<unsigned long long>(BakeHash(start, settings)));
    const std::filesystem::path file = folder / name;
    std::string ignored;
    outError.clear();
    if (SimulationBake::Open(file, ignored)) return file;

    std::error_code error;
    std::vector<std::filesystem::directory_entry> files;
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        if (entry.path().extension() == ".gplaybake") files.push_back(entry);
    }
    std::sort(files.begin(), files.end(), [&](const auto& x, const auto& y) { return x.last_write_time(error) > y.last_write_time(error); });
    uint64_t total = 0;
    for (const auto& entry : files) {
        total += entry.file_size(error);
        if (total > (4ull << 30)) std::filesystem::remove(entry.path(), error);
    }
    if (SimulationBake::Record(start, settings, file, progress, cancel, outError)) return file;
    if (!outError.empty() && SimulationBake::Open(file, ignored)) {  // another thread was faster
        outError.clear();
        return file;
    }
    return {};
}

}
