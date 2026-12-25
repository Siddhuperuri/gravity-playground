#pragma once

#include <filesystem>
#include <glm/vec4.hpp>
#include <memory>
#include <optional>
#include <vector>

#include "export/Gltf.hpp"
#include "rendering/GlHandle.hpp"

namespace gravity {

// Attribute locations: 0 position (vec3), 1 normal (vec3), 2 texture coordinate (vec2), interleaved.
struct MeshPrimitive {
    GlHandle<GlObject::VertexArray> vao;
    GlHandle<GlObject::Buffer> vbo, ebo;
    int indexCount = 0;
    unsigned indexType = 0;     // GLenum
    unsigned baseColorTex = 0;  // owned by the Model3D; 1x1 white if the file has none
    glm::vec4 baseColorFactor{1.0f};
    float metallicFactor = 0.0f;
    float roughnessFactor = 1.0f;
    bool doubleSided = false;
    AlphaMode alphaMode = AlphaMode::Opaque;  // Opaque means the texture's alpha must be ignored
    float alphaCutoff = 0.5f;                 // for Mask
};

// A static mesh centred on the origin and scaled so its farthest vertex is at distance 1.
// Move-only; the handles release every GL object.
class Model3D {
public:
    Model3D(Model3D&&) noexcept = default;
    Model3D& operator=(Model3D&&) noexcept = default;

    // Reading and decoding take most of the time and need no OpenGL, so they can run on another thread.
    // Logs the reason to stderr and returns nullptr if the file is missing, corrupt or unsupported.
    struct Decoded;
    static std::shared_ptr<Decoded> Decode(const std::filesystem::path& path);
    static std::optional<Model3D> Upload(Decoded& decoded);

    // Both steps. nullopt if either fails.
    static std::optional<Model3D> LoadFromGLB(const std::filesystem::path& path);

    const std::vector<MeshPrimitive>& primitives() const { return primitives_; }

private:
    Model3D() = default;
    std::vector<MeshPrimitive> primitives_;
    std::vector<GlHandle<GlObject::Texture>> textures_;
};

}
