#pragma once

#include <atomic>
#include <deque>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "export/ChildProcess.hpp"
#include "export/ImageWriter.hpp"
#include "export/RenderSettings.hpp"
#include "physics/SimulationBake.hpp"
#include "rendering/SceneRenderer.hpp"

namespace gravity {

enum class RenderKind { Preview, Still, Animation };
enum class RenderState { Waiting, Baking, Rendering, Encoding, Done, Failed, Cancelled };
inline constexpr const char* kRenderStateNames[] = {"Waiting", "Baking the simulation", "Rendering", "Making the video", "Done", "Failed", "Cancelled"};

// What to render. The queue works on its own copy, so the project can be edited or closed meanwhile.
struct RenderRequest {
    RenderKind kind = RenderKind::Still;
    std::string title;
    SceneState scene;          // for an animation as it was when time began, otherwise as it is on screen
    SceneCamera view;          // used where the scene has no camera
    bool useCameras = true;
    double frame = 1.0;        // for a single picture
    std::unique_ptr<TrailRenderer> trails;  // for a single picture
    RenderSettings settings;
    BakeSettings bake;
    std::filesystem::path bakeFolder, ffmpeg;
};

struct RenderJob {
    RenderRequest request;
    RenderState state = RenderState::Waiting;
    bool paused = false;
    int id = 0, done = 0, total = 1, skipped = 0;  // frames; skipped ones were there already
    double seconds = 0.0;                          // spent on the frames that were drawn
    float progress = 0.0f;                         // of the present state
    std::vector<std::string> log;
    std::filesystem::path output;                  // what was made: a file or a folder

    bool finished() const { return state >= RenderState::Done; }
};

// Renders to files a little at a time between the frames of the program, on the thread that owns OpenGL.
class RenderQueue {
public:
    explicit RenderQueue(std::shared_ptr<ModelRenderer> models);
    ~RenderQueue();

    // False with the reason if it cannot start, for example because its folder holds another render.
    bool Add(RenderRequest request, bool replace, std::string& outError);
    void Update(double budgetMs);
    void Cancel(RenderJob& job);
    void Retry(RenderJob& job);  // goes on after the frames that exist
    void RemoveFinished();
    bool busy() const;           // something is running or waiting, and not paused

    std::deque<RenderJob>& jobs() { return jobs_; }
    const Framebuffer* preview() const { return hasPreview_ ? &preview_ : nullptr; }

private:
    struct Work;  // of the job that is running
    void start(RenderJob& job);
    void drawOne(RenderJob& job);
    bool drawSubframe(RenderJob& job, double frame, int width, int height);  // true once the picture is complete
    Picture readPicture(bool hdr) const;
    void encode(RenderJob& job);
    void fail(RenderJob& job, std::string why);
    void finish(RenderJob& job, RenderState state);

    std::shared_ptr<ModelRenderer> models_;
    std::unique_ptr<SceneRenderer> renderer_;  // made with the first job
    std::optional<Shader> accumulate_;
    GlHandle<GlObject::VertexArray> emptyVao_;
    Framebuffer drawn_{false}, sum_{false}, preview_{false};
    bool hasPreview_ = false;
    int subframe_ = 0;
    std::deque<RenderJob> jobs_;  // references stay valid while others are added
    std::unique_ptr<Work> work_;
    int nextId_ = 1;
};

int OutputFrameCount(const AnimationClip& clip, int fps);
double ClipFrameAt(const AnimationClip& clip, int fps, int index);

}
