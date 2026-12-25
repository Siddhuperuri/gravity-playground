#pragma once

#include <cstdint>
#include <filesystem>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <string>
#include <vector>

namespace gravity {

struct ExportScene;

enum class AlphaMode { Opaque, Mask, Blend };  // the numbers match model3d.frag

struct ModelVertex {
    glm::vec3 position{0.0f}, normal{0.0f};
    glm::vec2 uv{0.0f};
};
struct ModelMaterial {
    glm::vec4 color{1.0f};
    int texture = -1;  // in ModelData::textures
    float metallic = 0.0f, roughness = 1.0f, alphaCutoff = 0.5f;
    AlphaMode alphaMode = AlphaMode::Opaque;
    bool doubleSided = false;
};
struct ModelTexture {
    std::vector<unsigned char> encoded;  // PNG or JPEG
    int wrapS = 10497, wrapT = 10497;    // glTF uses the numbers of OpenGL; this is GL_REPEAT
};
struct ModelPart {
    std::vector<ModelVertex> vertices;
    std::vector<uint32_t> indices;  // triangles
    int material = 0;
};
// A model in memory, centred at the origin and with radius 1. Its axis is +y.
struct ModelData {
    std::vector<ModelPart> parts;
    std::vector<ModelMaterial> materials;
    std::vector<ModelTexture> textures;
};

ModelData LoadModelData(const std::filesystem::path& path);  // throws std::runtime_error with the reason
ModelData MakeSphere(int around, int down);
const char* ImageExtension(const std::vector<unsigned char>& encoded);

bool WriteModelGlb(const std::filesystem::path& path, const ModelData& data, const std::string& name, std::string& outError);
// Bodies, cameras and starlight with their motion. Not binary: one .gltf text file with everything inside.
bool WriteSceneGltf(const std::filesystem::path& path, const ExportScene& scene, bool binary, std::string& outError);
// Reads the file back with a glTF loader. Empty if everything is there, otherwise what is wrong.
std::string CheckSceneGltf(const std::filesystem::path& path, const ExportScene& scene, bool binary);

}
