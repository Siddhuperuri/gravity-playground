// Draws the Library's pictures with the program's own renderer. Run it after adding a preset or scene:
//   cmake --build build --config Release --target make_thumbnails
//   build/Release/make_thumbnails assets/thumbnails
#include <GL/glew.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>

#include "astronomy/ObjectCatalog.hpp"
#include "astronomy/SceneCatalog.hpp"
#include "astronomy/Simulation.hpp"
#include "core/AssetManifest.hpp"
#include "core/Window.hpp"
#include "export/ImageWriter.hpp"
#include "rendering/SceneRenderer.hpp"

using namespace gravity;

namespace {

constexpr int kSize = 128, kDrawn = 4 * kSize;

void save(const Framebuffer& target, const std::filesystem::path& folder, const char* name) {
    std::vector<uint8_t> large(kDrawn * kDrawn * 3);
    glBindFramebuffer(GL_FRAMEBUFFER, target.id());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, kDrawn, kDrawn, GL_RGB, GL_UNSIGNED_BYTE, large.data());
    Picture picture{kSize, kSize, std::vector<uint8_t>(kSize * kSize * 3), {}};
    static constexpr int kStep = kDrawn / kSize;
    for (int y = 0; y < kSize; ++y) for (int x = 0; x < kSize; ++x) for (int c = 0; c < 3; ++c) {
        int sum = 0;
        for (int j = 0; j < kStep; ++j) for (int i = 0; i < kStep; ++i) sum += large[static_cast<std::size_t>(((kSize - 1 - y) * kStep + j) * kDrawn + x * kStep + i) * 3 + c];
        picture.bytes[static_cast<std::size_t>(y * kSize + x) * 3 + c] = static_cast<uint8_t>(sum / (kStep * kStep));
    }
    std::string error;
    const std::filesystem::path file = folder / std::filesystem::path(ThumbnailPath(name)).filename();
    if (!WritePicture(file, picture, FrameFormat::Png, 90, error)) throw std::runtime_error(error);
}

}

int main(int argc, char** argv) try {
    if (argc != 2) return std::puts("Usage: make_thumbnails <folder>"), 1;
    const std::filesystem::path folder = std::filesystem::u8path(argv[1]);
    if (!glfwInit()) return std::puts("GLFW is unavailable"), 1;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    Window window(256, 256, "thumbnails");
    SceneRenderer renderer(std::make_shared<ModelRenderer>());
    Framebuffer target(false);
    target.Resize(kDrawn, kDrawn);
    RenderOptions options;
    options.grid = options.measure = false;
    options.msaaSamples = 4;
    Camera3D camera;
    camera.viewportWidth = camera.viewportHeight = kDrawn;

    for (const ObjectPreset& p : ObjectCatalog::All()) {
        const Body body = [&] { Body b = ObjectCatalog::MakeBody(p); b.id = 1; return b; }();
        VisualsMap visuals{{1, ObjectCatalog::MakeVisuals(p, 1)}};
        std::vector<Body> bodies{body};
        const bool lit = p.category != "Stars" && p.category != "Compact Objects" && p.category != "Nebulae";
        if (lit) {  // by a Sun beside the viewer
            Body sun = ObjectCatalog::MakeBody(*ObjectCatalog::Find("Sun"), AU * glm::dvec3(-0.6, -1.0, 0.5));
            sun.id = 2;
            bodies.push_back(sun);
            visuals[2] = ObjectCatalog::MakeVisuals(*ObjectCatalog::Find("Sun"), 2);
        }
        double share = 0.36 * p.modelBodyFraction;  // of the picture, for the body's radius
        if (p.type == CelestialType::Pulsar || p.type == CelestialType::Magnetar) share = 0.045;
        if (p.type == CelestialType::Comet && p.modelPath.empty()) share = 0.06;
        if (p.type == CelestialType::Star && !p.modelPath.empty()) share = 0.3;
        if (p.glowIntensity > 0.0f && p.modelPath.empty() && share > 0.2) share = 0.14;  // the colour shows in the glow
        camera.zoom = share * kDrawn / body.radius;
        camera.elevation = 0.25;
        renderer.Render(bodies, visuals, {}, camera, options, nullptr, target);
        save(target, folder, p.name.c_str());
    }
    camera.viewportWidth = camera.viewportHeight = 160;  // for bolder dots and lines
    for (const Scene& scene : SceneCatalog::All()) {
        PhysicsWorld world;
        VisualsMap visuals;
        TrailRenderer trails;
        PhenomenaManager phenomena;
        PhysicsOptions physics;
        camera.zoom = 0.5 * camera.viewportWidth / scene.viewRadius;
        camera.elevation = scene.isStructure ? 1.1 : 0.95;
        if (scene.isStructure) {
            StructureGenParams params;
            params.bodyCount = 3000;
            GenerateStructure(static_cast<StructurePresetType>(scene.type), params, world, visuals);
        } else {
            GenerateSystem(static_cast<SystemPresetType>(scene.type), {}, world, visuals);
            const std::string name = scene.name;
            const double seconds = name == "Planetary collision" ? 11.0 : name == "Asteroid approach" ? 14.0 : name == "Merging black holes" ? 8.0 : 20.0;
            for (double t = 0.0; t < seconds * scene.timeScale;) {
                const double dt = Simulation::NextStep(world, physics, scene.timeScale);
                Simulation::Step(world, visuals, phenomena, physics, dt, 1.0, 1.0);
                trails.Record(world.bodies, 3.0 / camera.zoom);
                t += dt;
            }
        }
        options.stars = !scene.isStructure;
        renderer.Render(world.bodies, visuals, {}, camera, options, &trails, target);
        save(target, folder, scene.name);
    }
    if (const GLenum error = glGetError()) return std::printf("OpenGL error %u\n", error), 1;
    return 0;
} catch (const std::exception& e) {
    return std::fprintf(stderr, "%s\n", e.what()), 1;
}
