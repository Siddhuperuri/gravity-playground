#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "serialization/SceneSerializer.hpp"

namespace gravity {

struct BakeSettings {
    int sampleInterval = 1;       // frames between stored samples; what lies between is interpolated
    double eventRadiusM = 1.0e12; // of a burst from a merger
};

// What a frame of the timeline lasts in the simulation. The clip's length and frame rate set it, never the display.
inline double SecondsPerFrame(const SceneState& state) { return state.time.timeScale / state.animation.fps; }

// Changes with everything that affects the motion, and with nothing else. Used to notice a bake that is out of date.
uint64_t BakeHash(const SceneState& state, const BakeSettings& settings);

struct BakedFrame {
    double elapsedSimTime = 0.0;  // s
    std::vector<Body> bodies;     // by id
    std::vector<float> spin;      // rad, one per body
    std::vector<PhenomenonInstance> phenomena;
};

// A recorded simulation on disk (*.gplaybake). Frames are read when they are needed, so its length does not matter.
class SimulationBake {
public:
    // Simulates from the state's present to the end of its clip. Runs well on another thread: progress (0 to 1) and
    // cancel may be null. On failure or cancellation no file is left behind; outError is empty after a cancellation.
    static bool Record(const SceneState& start, const BakeSettings& settings, const std::filesystem::path& file,
                       std::atomic<float>* progress, const std::atomic<bool>* cancel, std::string& outError);
    static std::optional<SimulationBake> Open(const std::filesystem::path& file, std::string& outError);

    // The state at a frame of the timeline, also between whole frames. Outside the recording it holds the end.
    // The reference stays valid until the next call. Nothing if the file can no longer be read.
    const BakedFrame* At(double frame);

    int startFrame() const { return startFrame_; }
    int endFrame() const { return startFrame_ + (static_cast<int>(offsets_.size()) - 1) * interval_; }
    int sampleInterval() const { return interval_; }
    uint64_t hash() const { return hash_; }
    uint64_t bytes() const { return bytes_; }
    const std::filesystem::path& file() const { return file_; }
    const VisualsMap& visuals() const { return visuals_; }  // of every body that appears at some time
    void Close() { stream_.close(); }                       // so that the file can be deleted

private:
    const BakedFrame* sample(std::size_t index);

    std::filesystem::path file_;
    std::ifstream stream_;
    int startFrame_ = 1, interval_ = 1;
    double secondsPerFrame_ = 1.0;
    uint64_t hash_ = 0, bytes_ = 0;
    std::vector<uint64_t> offsets_;  // of each sample in the file
    std::vector<Body> known_;        // every body as it first appeared, by id
    VisualsMap visuals_;
    struct Cached { std::size_t index; BakedFrame frame; };
    std::optional<Cached> cache_[2];
    int oldest_ = 0;
    BakedFrame between_;
};

// The recording of this scene in the folder, made now if there is none. Earlier ones stay for coming back to their
// scenes, up to 4 GB. Empty on failure or cancellation, as with Record.
std::filesystem::path FindOrRecordBake(const SceneState& start, const BakeSettings& settings, const std::filesystem::path& folder,
                                       std::atomic<float>* progress, const std::atomic<bool>* cancel, std::string& outError);

}
