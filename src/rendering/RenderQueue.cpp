#include "rendering/RenderQueue.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <system_error>

#include "core/FileIO.hpp"
#include "export/VideoEncoder.hpp"
#include "rendering/GlCheck.hpp"

namespace gravity {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

struct RenderQueue::Work {
    int job = 0;
    std::string name;  // of the files
    fs::path folder;   // of the frames
    std::atomic<float> progress{0.0f};
    std::atomic<bool> cancel{false};
    std::string bakeError;
    std::future<fs::path> baking;
    std::optional<SimulationBake> bake;
    std::unique_ptr<TrailRenderer> trails;
    std::deque<std::future<std::string>> writes;  // each gives its error, or nothing
    std::optional<ChildProcess> encoder;
    std::string printed;
    fs::path video, unfinished;
    ~Work() {
        cancel = true;  // the destructor of baking waits for it
        encoder.reset();
        std::error_code ignored;
        if (!unfinished.empty()) fs::remove(unfinished, ignored);
    }
};

namespace {

double ms(Clock::time_point since) { return std::chrono::duration<double, std::milli>(Clock::now() - since).count(); }

// Two renders with the same key give the same frames.
std::string keyOf(const RenderRequest& r) {
    SceneState scene = r.scene;
    if (scene.physics.autoStep) scene.time.fixedDt = 1.0;
    scene.time.paused = true;
    ApplyAnimation(scene.animation, scene.animation.startFrame, scene.world, scene.visuals);
    scene.cameraPosition = glm::dvec3(0.0);
    scene.cameraZoom = 1.0;
    nlohmann::json s = ToJson(r.settings);
    for (const char* key : {"folder", "name", "video", "keepFrames"}) s.erase(key);
    const SceneCamera& v = r.view;
    s["view"] = {v.position.x, v.position.y, v.position.z, v.heightM, v.rotationDeg, v.trackedBody, r.bake.sampleInterval, r.bake.eventRadiusM};
    const std::string text = SceneSerializer::SerializeToJsonString(scene) + s.dump();
    char key[24];
    std::snprintf(key, sizeof(key), "%016llx", static_cast<unsigned long long>(HashText(text)));
    return key;
}

fs::path unusedFile(const fs::path& folder, const std::string& name, const std::string& extension) {
    fs::path file = folder / fs::u8path(name + extension);
    std::error_code ignored;
    for (int i = 2; fs::exists(file, ignored) && i < 100000; ++i) file = folder / fs::u8path(name + " " + std::to_string(i) + extension);
    return file;
}

}

int OutputFrameCount(const AnimationClip& clip, int fps) {
    const double seconds = static_cast<double>(clip.endFrame - clip.startFrame + 1) / clip.fps;
    return std::max(static_cast<int>(std::lround(seconds * fps)), 1);
}

double ClipFrameAt(const AnimationClip& clip, int fps, int index) {
    return std::min(clip.startFrame + static_cast<double>(index) * clip.fps / fps, static_cast<double>(clip.endFrame));
}

RenderQueue::RenderQueue(std::shared_ptr<ModelRenderer> models) : models_(std::move(models)) {}
RenderQueue::~RenderQueue() = default;

bool RenderQueue::busy() const {
    return std::any_of(jobs_.begin(), jobs_.end(), [](const RenderJob& j) { return !j.finished() && !j.paused; });
}

bool RenderQueue::Add(RenderRequest r, bool replace, std::string& outError) {
    outError.clear();
    RenderJob job;
    const RenderSettings& s = r.settings;
    const std::string name = SafeFileName(s.name);
    if (r.kind != RenderKind::Preview) {
        std::error_code error;
        fs::create_directories(OutputFolder(s), error);
        if (error) outError = "Cannot use the folder " + OutputFolder(s).u8string() + ". Choose another one.";
    }
    if (r.kind == RenderKind::Animation && outError.empty()) {
        if (s.video != VideoFormat::None && IsHdr(s.format)) outError = "Videos need ordinary frames, such as PNG. HDR frames can be rendered without a video.";
        else if (s.video != VideoFormat::None && r.ffmpeg.empty()) outError = "Making a video needs ffmpeg.";
        job.total = OutputFrameCount(r.scene.animation, s.fps);
        const fs::path folder = OutputFolder(s) / fs::u8path(name), note = folder / "render.json";
        for (const RenderJob& other : jobs_) {
            if (!other.finished() && other.request.kind == RenderKind::Animation &&
                OutputFolder(other.request.settings) / fs::u8path(SafeFileName(other.request.settings.name)) == folder) outError = "A render with this name is already in the queue.";
        }
        const std::string key = keyOf(r);
        std::error_code error;
        const std::optional<std::string> old = ReadWholeFile(note);
        const auto known = old ? nlohmann::json::parse(*old, nullptr, false) : nlohmann::json();
        const bool same = known.is_object() && known.value("key", nlohmann::json()) == key;
        const bool used = fs::exists(folder, error) && !fs::is_empty(folder, error);
        if (outError.empty() && used && !same) {
            if (!old) {
                outError = "The folder " + folder.u8string() + " already holds other files. Choose another name.";
            } else if (!replace) {
                outError = "\"" + name + "\" holds a render of another version of this scene. Choose another name, or tick Replace.";
            } else {  // only the frames that a render made
                for (const auto& entry : fs::directory_iterator(folder, error)) {
                    const std::string file = entry.path().filename().u8string();
                    const std::string extension = entry.path().extension().u8string();
                    if (file.size() == name.size() + 7 + extension.size() && file.compare(0, name.size() + 1, name + "_") == 0 &&
                        std::find(std::begin(kFrameExtensions), std::end(kFrameExtensions), extension) != std::end(kFrameExtensions) &&
                        file.find_first_not_of("0123456789", name.size() + 1) == name.size() + 7) fs::remove(entry.path(), error);
                }
            }
        }
        if (outError.empty()) {
            fs::create_directories(folder, error);
            const nlohmann::json contents = {{"app", "GravityPlayground"}, {"key", key}, {"frames", job.total}, {"settings", ToJson(s)}};
            WriteFileSafely(note, contents.dump(2), outError);
        }
        job.output = folder;
    }
    if (!outError.empty()) return false;
    job.id = nextId_++;
    if (r.kind == RenderKind::Preview) {
        // Only the newest one matters.
        for (auto it = jobs_.begin(); it != jobs_.end();) {
            const bool old = it->request.kind == RenderKind::Preview;
            if (old && work_ && work_->job == it->id) work_.reset(), subframe_ = 0;
            it = old ? jobs_.erase(it) : std::next(it);
        }
    }
    job.request = std::move(r);
    jobs_.push_back(std::move(job));
    return true;
}

void RenderQueue::finish(RenderJob& job, RenderState state) {
    job.state = state;
    job.progress = state == RenderState::Done ? 1.0f : job.progress;
    if (state == RenderState::Done) {  // the rest needs its copy of the scene for another try
        job.request.scene = {};
        job.request.trails.reset();
    }
    if (work_ && work_->job == job.id) {
        if (state == RenderState::Done && work_->bake) work_->bake->Close();
        work_.reset();
        subframe_ = 0;
    }
}

void RenderQueue::fail(RenderJob& job, std::string why) {
    job.log.push_back(std::move(why));
    finish(job, RenderState::Failed);
}

void RenderQueue::Cancel(RenderJob& job) {
    if (!job.finished()) finish(job, RenderState::Cancelled);
}

void RenderQueue::Retry(RenderJob& job) {
    if (job.state != RenderState::Failed && job.state != RenderState::Cancelled) return;
    job.state = RenderState::Waiting;
    job.paused = false;
    job.done = job.skipped = 0;
    job.seconds = 0.0;
}

void RenderQueue::RemoveFinished() {
    jobs_.erase(std::remove_if(jobs_.begin(), jobs_.end(), [](const RenderJob& j) { return j.finished(); }), jobs_.end());
}

void RenderQueue::start(RenderJob& job) {
    if (!renderer_) {
        renderer_ = std::make_unique<SceneRenderer>(models_);
        accumulate_ = Shader::LoadFromFiles("fullscreen.vert", "accumulate.frag");
        emptyVao_ = GlHandle<GlObject::VertexArray>::Create();
    }
    work_ = std::make_unique<Work>();
    subframe_ = 0;
    Work& w = *work_;
    w.job = job.id;
    w.name = SafeFileName(job.request.settings.name);
    w.folder = OutputFolder(job.request.settings);
    if (job.request.kind != RenderKind::Animation) {
        w.trails = std::move(job.request.trails);
        job.state = RenderState::Rendering;
        return;
    }
    w.folder /= fs::u8path(w.name);
    w.trails = std::make_unique<TrailRenderer>();
    job.state = RenderState::Baking;
    w.baking = std::async(std::launch::async, [&w, scene = job.request.scene, bake = job.request.bake, folder = job.request.bakeFolder] {
        return FindOrRecordBake(scene, bake, folder, &w.progress, &w.cancel, w.bakeError);
    });
}

bool RenderQueue::drawSubframe(RenderJob& job, double frame, int width, int height) {
    const RenderRequest& r = job.request;
    const RenderSettings& s = r.settings;
    const AnimationClip& clip = r.scene.animation;
    const int samples = std::max(s.motionBlurSamples, 1);
    const double ahead = samples > 1 ? s.shutter * subframe_ / samples : 0.0, at = frame + ahead;

    PhysicsWorld world;
    VisualsMap visuals = r.scene.visuals;
    std::vector<PhenomenonInstance> phenomena;
    if (work_->bake) {
        const BakedFrame* baked = work_->bake->At(at);
        if (!baked) throw std::runtime_error("The bake can no longer be read.");
        world.bodies = baked->bodies;
        phenomena = baked->phenomena;
        for (std::size_t i = 0; i < baked->bodies.size(); ++i) {
            const uint64_t id = baked->bodies[i].id;
            if (visuals.count(id) == 0) {  // born in the recording
                const auto look = work_->bake->visuals().find(id);
                if (look != work_->bake->visuals().end()) visuals[id] = look->second;
            }
            const auto v = visuals.find(id);
            if (v != visuals.end()) v->second.spinAngleRad = baked->spin[i];
        }
    } else {  // a single picture has no other frames, but its bodies have velocities
        world.bodies = r.scene.world.bodies;
        phenomena = r.scene.phenomena;
        const double seconds = ahead * SecondsPerFrame(r.scene) * SceneValue(clip, Channel::PlaybackSpeed, at);
        for (Body& b : world.bodies) if (!b.isStatic) b.position += seconds * b.velocity;
        for (PhenomenonInstance& e : phenomena) e.elapsedS += seconds;
    }
    if (work_->bake || !clip.tracks.empty()) ApplyAnimation(clip, at, world, visuals);

    SceneCamera camera = r.view;
    if (const Body* tracked = camera.trackedBody ? world.FindBody(camera.trackedBody) : nullptr) camera.position += tracked->position;
    if (r.useCameras) {
        // The cut belongs to the frame, or a blurred picture would show two cameras.
        if (const auto found = clip.EvaluateCamera(clip.CameraAt(frame), at, world)) camera = *found;
    }
    // Lines, dots and the sizes at which models appear are meant for a window of ordinary height.
    static constexpr int kViewHeight = 1080;
    const Camera3D view = ViewOf(camera, std::max(static_cast<int>(std::lround(static_cast<double>(kViewHeight) * width / height)), 1), kViewHeight);

    RenderOptions o;
    o.measure = false;
    o.grid = s.grid;
    o.trails = s.trails;
    o.stars = s.stars;
    o.lensing = s.lensing;
    o.shadows = s.shadows;
    o.renderScale = s.supersampling;
    o.msaaSamples = s.msaaSamples;
    o.bloomPasses = s.bloom ? 4 : 0;
    SetParticles(clip, at, o);
    o.toneMap = !IsHdr(s.format);
    o.textureBias = static_cast<float>(2 - s.textureQuality);
    if (s.depthOfField) SetFocus(camera, view, o);
    drawn_.Resize(width, height);
    renderer_->Render(world.bodies, visuals, phenomena, view, o, work_->trails.get(), drawn_);

    sum_.Resize(width, height);
    sum_.Bind();
    if (subframe_ == 0) {
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glBlendFunc(GL_ONE, GL_ONE);
    accumulate_->Use();
    accumulate_->SetInt("uImage", 0);
    accumulate_->SetFloat("uWeight", 1.0f / static_cast<float>(samples));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, drawn_.colorTexture());
    glBindVertexArray(emptyVao_.id());
    GL_DRAW(glDrawArrays(GL_TRIANGLES, 0, 3));
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (glGetError() == GL_OUT_OF_MEMORY) throw std::runtime_error("The graphics card has too little memory. Lower the resolution, anti-aliasing or supersampling.");
    if (++subframe_ < samples) return false;
    subframe_ = 0;
    return true;
}

Picture RenderQueue::readPicture(bool hdr) const {
    Picture p;
    p.width = sum_.width();
    p.height = sum_.height();
    const std::size_t row = 3 * static_cast<std::size_t>(p.width), rows = static_cast<std::size_t>(p.height);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sum_.id());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    const auto read = [&](auto& values, GLenum type) {
        values.resize(row * rows);
        glReadPixels(0, 0, p.width, p.height, GL_RGB, type, values.data());
        for (std::size_t y = 0; y < rows / 2; ++y) {  // OpenGL starts at the bottom
            std::swap_ranges(values.begin() + static_cast<std::ptrdiff_t>(y * row), values.begin() + static_cast<std::ptrdiff_t>((y + 1) * row),
                             values.begin() + static_cast<std::ptrdiff_t>((rows - 1 - y) * row));
        }
    };
    if (hdr) read(p.light, GL_FLOAT);
    else read(p.bytes, GL_UNSIGNED_BYTE);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    return p;
}

void RenderQueue::drawOne(RenderJob& job) {
    Work& w = *work_;
    const RenderSettings& s = job.request.settings;
    const auto write = [&](const fs::path& file) {
        w.writes.push_back(std::async(std::launch::async, [file, picture = readPicture(IsHdr(s.format)), format = s.format, quality = s.jpegQuality] {
            std::string error;
            WritePicture(file, picture, format, quality, error);
            return error;
        }));
    };
    if (job.request.kind != RenderKind::Animation) {
        int width = s.width, height = s.height;
        const bool preview = job.request.kind == RenderKind::Preview;
        if (preview) {
            const double shrink = std::min(1.0, 960.0 / std::max(width, height));
            width = std::max(static_cast<int>(std::lround(width * shrink)), 1);
            height = std::max(static_cast<int>(std::lround(height * shrink)), 1);
        }
        const bool complete = drawSubframe(job, job.request.frame, width, height);
        job.progress = complete ? 1.0f : static_cast<float>(subframe_) / static_cast<float>(s.motionBlurSamples);
        if (!complete) return;
        if (preview) {
            preview_.Resize(width, height);
            sum_.ResolveTo(preview_);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            hasPreview_ = true;
            return finish(job, RenderState::Done);
        }
        job.output = unusedFile(w.folder, w.name, kFrameExtensions[static_cast<int>(s.format)]);
        write(job.output);
        job.done = 1;
        return;
    }
    const double frame = ClipFrameAt(job.request.scene.animation, s.fps, job.done), step = static_cast<double>(job.request.scene.animation.fps) / s.fps;
    if (subframe_ == 0 && s.trails) {
        // Also for frames that exist already, because later ones show the path.
        for (int k = 3; k >= 0; --k) {
            if (job.done == 0 && k > 0) continue;
            const BakedFrame* baked = w.bake->At(frame - 0.25 * k * step);
            if (baked && !Integrator::IsCrowded(job.request.scene.world)) w.trails->Record(baked->bodies, 0.0);
        }
    }
    const fs::path file = w.folder / fs::u8path(FrameFileName(w.name, job.done + 1, s.format));
    std::error_code error;
    if (subframe_ == 0 && fs::file_size(file, error) > 0 && !error) {
        ++job.skipped;
    } else {
        if (!drawSubframe(job, frame, s.width, s.height)) return;
        write(file);
    }
    ++job.done;
    job.progress = static_cast<float>(job.done) / static_cast<float>(job.total);
}

void RenderQueue::encode(RenderJob& job) {
    Work& w = *work_;
    const RenderSettings& s = job.request.settings;
    if (!w.encoder) {
        w.video = unusedFile(OutputFolder(s), w.name, kVideoExtensions[static_cast<int>(s.video)]);
        w.unfinished = w.video;
        w.unfinished += ".part";
        std::string error;
        w.encoder = ChildProcess::Start(job.request.ffmpeg, FfmpegArguments(s, w.name, w.unfinished.u8string()), w.folder, error);
        if (!w.encoder) return fail(job, error);
        job.state = RenderState::Encoding;
        job.progress = 0.0f;
        return;
    }
    const std::optional<int> code = w.encoder->ExitCode();
    w.printed += w.encoder->Read();
    if (w.printed.size() > 65536) w.printed.erase(0, w.printed.size() - 65536);
    if (const auto at = FfmpegProgress(w.printed)) job.progress = std::min(static_cast<float>(*at) / static_cast<float>(job.total), 1.0f);
    if (!code) return;
    w.encoder.reset();
    if (*code != 0) {
        // What is left without the progress lines is the complaint.
        std::string complaint;
        for (std::size_t from = 0; from < w.printed.size();) {
            const std::size_t end = std::min(w.printed.find('\n', from), w.printed.size());
            const std::string line = w.printed.substr(from, end - from);
            const std::size_t equals = line.find('=');
            if (!line.empty() && line != "\r" && (equals == std::string::npos || line.find(' ') < equals)) complaint += line + "\n";
            from = end + 1;
        }
        return fail(job, "ffmpeg could not make the video. The frames are kept.\n" + complaint);
    }
    std::error_code error;
    fs::rename(w.unfinished, w.video, error);
    if (error) return fail(job, "Cannot write " + w.video.u8string() + ".");
    w.unfinished.clear();
    job.output = w.video;
    if (!s.keepFrames) {
        for (int i = 1; i <= job.total; ++i) fs::remove(w.folder / fs::u8path(FrameFileName(w.name, i, s.format)), error);
        fs::remove(w.folder / "render.json", error);
        fs::remove(w.folder, error);  // only if nothing else is in it
    }
    finish(job, RenderState::Done);
}

void RenderQueue::Update(double budgetMs) {
    const auto began = Clock::now();
    do {
        RenderJob* job = nullptr;
        const auto pick = [&](auto wanted) {
            for (RenderJob& j : jobs_) if (!job && !j.finished() && !j.paused && wanted(j)) job = &j;
        };
        if (work_) pick([&](const RenderJob& j) { return j.id == work_->job; });
        if (!work_) {
            pick([](const RenderJob& j) { return j.request.kind == RenderKind::Preview; });
            pick([](const RenderJob&) { return true; });
        }
        if (!job) return;
        try {
            if (!work_) start(*job);
            Work& w = *work_;
            if (job->state == RenderState::Baking) {
                job->progress = w.progress;
                if (w.baking.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
                const fs::path file = w.baking.get();
                std::string error = w.bakeError;
                if (!file.empty()) w.bake = SimulationBake::Open(file, error);
                if (!w.bake) {
                    fail(*job, error);
                    continue;
                }
                job->state = RenderState::Rendering;
            }
            if (job->state == RenderState::Encoding) {
                encode(*job);
                if (work_) return;  // ffmpeg needs its time
                continue;
            }
            while (!w.writes.empty() && w.writes.front().wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                const std::string error = w.writes.front().get();
                w.writes.pop_front();
                if (!error.empty()) throw std::runtime_error(error);
            }
            if (job->done < job->total) {
                if (w.writes.size() >= 4) return;  // compressing is slower than drawing
                const auto drawing = Clock::now();
                const int skipped = job->skipped;
                drawOne(*job);
                if (job->skipped == skipped) job->seconds += ms(drawing) / 1000.0;
            } else if (!w.writes.empty()) {
                return;
            } else if (job->request.kind == RenderKind::Animation && job->request.settings.video != VideoFormat::None) {
                encode(*job);
            } else {
                finish(*job, RenderState::Done);
            }
        } catch (const std::exception& e) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            fail(*job, e.what());
        }
    } while (ms(began) < budgetMs);
}

}
