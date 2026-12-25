#pragma once

#include <array>
#include <memory>
#include <vector>

#include "animation/Animation.hpp"
#include "astronomy/CelestialTypes.hpp"
#include "astronomy/PhenomenaManager.hpp"
#include "physics/Body.hpp"
#include "rendering/BloomPass.hpp"
#include "rendering/Camera3D.hpp"
#include "rendering/CelestialOverlayRenderer.hpp"
#include "rendering/Framebuffer.hpp"
#include "rendering/GridRenderer.hpp"
#include "rendering/InstancedCircleRenderer.hpp"
#include "rendering/LensingPass.hpp"
#include "rendering/ModelRenderer.hpp"
#include "rendering/PhenomenaRenderer.hpp"
#include "rendering/StarfieldRenderer.hpp"
#include "rendering/TrailRenderer.hpp"

namespace gravity {

struct RenderOptions {
    bool grid = true, warpGrid = false, trails = true, stars = true, lensing = true, shadows = true;
    float renderScale = 1.0f;  // of the target's size; below 1 is faster, above 1 is smoother
    int msaaSamples = 0;
    int bloomPasses = 3;       // 0 for no bloom
    float minModelRadiusPx = ModelRenderer::kMinModelRadiusPx;
    // Depth of field. The scene is flat, so blur grows with the distance from the focus point in the picture.
    float blurPx = 0.0f;       // at the far edge of the view; 0 for a sharp picture
    glm::dvec3 focus{0.0, 0.0, 0.0};  // m
    float particleSize = 1.0f, particleGlow = 1.0f;  // of belts, clusters and galaxies
    float textureBias = 0.0f;  // steps of half the size at which textures are read
    bool measure = true;       // the time on the graphics card; for steady use, since some drivers stall on stale timers
    bool toneMap = true;       // off for HDR files, which keep brightness above 1
};

// What a scene camera shows in a picture of this size.
Camera3D ViewOf(const SceneCamera& camera, int width, int height);
void SetFocus(const SceneCamera& camera, const Camera3D& view, RenderOptions& options);  // depth of field
void SetParticles(const AnimationClip& clip, double frame, RenderOptions& options);

// Draws one picture of a scene, for the viewport or for a file.
class SceneRenderer {
public:
    // Models are large, so every renderer of a program shares them.
    explicit SceneRenderer(std::shared_ptr<ModelRenderer> models) : models_(std::move(models)) {}

    // Fills target, whose size must have been set. The camera's viewport may differ from it in size, not in shape.
    void Render(const std::vector<Body>& bodies, const VisualsMap& visuals, const std::vector<PhenomenonInstance>& phenomena,
                const Camera3D& camera, const RenderOptions& options, TrailRenderer* trails, const Framebuffer& target);

    double gpuMs() const { return gpuMs_; }  // of a recent picture; 0 until the first measurement arrives

private:
    const Framebuffer& blur(const Framebuffer& scene, const Camera3D& camera, const RenderOptions& options);

    std::shared_ptr<ModelRenderer> models_;
    Framebuffer multisampled_{true}, scene_{true}, blurred_{false};
    std::vector<CircleInstance> instances_;
    StarfieldRenderer stars_;
    GridRenderer grid_;
    CelestialOverlayRenderer overlays_;
    InstancedCircleRenderer circles_;
    PhenomenaRenderer phenomena_;
    LensingPass lensing_;
    BloomPass bloom_;
    Shader blurShader_{Shader::LoadFromFiles("fullscreen.vert", "dof.frag")};
    GlHandle<GlObject::VertexArray> emptyVao_{GlHandle<GlObject::VertexArray>::Create()};
    // Results arrive a few frames late; asking earlier would make the processor wait.
    std::array<GlHandle<GlObject::Query>, 4> timers_{
        GlHandle<GlObject::Query>::Create(), GlHandle<GlObject::Query>::Create(),
        GlHandle<GlObject::Query>::Create(), GlHandle<GlObject::Query>::Create()};
    std::size_t started_ = 0, read_ = 0;
    double gpuMs_ = 0.0;
};

}
