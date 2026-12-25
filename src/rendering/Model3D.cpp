#include "rendering/Model3D.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>

#include <stb_image.h>  // compiled in ImageWriter.cpp

#include "export/Gltf.hpp"

namespace gravity {
namespace {

constexpr int kMaxTextureSize = 8192;  // the 15000 px Moon map would need 600 MB of video memory

struct Pixels {
    int width = 0, height = 0;
    std::vector<unsigned char> rgba;
};

[[noreturn]] void fail(const std::string& reason) { throw std::runtime_error(reason); }

Pixels decodeImage(const std::vector<unsigned char>& encoded) {
    Pixels out;
    int channels = 0;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> decoded(
        stbi_load_from_memory(encoded.data(), static_cast<int>(encoded.size()), &out.width, &out.height, &channels, 4),
        &stbi_image_free);
    if (!decoded) fail(std::string("cannot decode texture: ") + stbi_failure_reason());
    out.rgba.assign(decoded.get(), decoded.get() + static_cast<std::size_t>(out.width) * out.height * 4);
    return out;
}

// Averages 2x2 blocks in place; an odd last row or column is dropped.
void halve(Pixels& image) {
    const int width = std::max(image.width / 2, 1), height = std::max(image.height / 2, 1);
    const int dx = image.width > 1 ? 1 : 0, dy = image.height > 1 ? 1 : 0;
    const auto source = [&](int x, int y, int c) -> int {
        return image.rgba[(static_cast<std::size_t>(y) * image.width + x) * 4 + c];
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            for (int c = 0; c < 4; ++c) {
                const int sx = x * 2, sy = y * 2;
                const int sum = source(sx, sy, c) + source(sx + dx, sy, c) + source(sx, sy + dy, c) +
                                source(sx + dx, sy + dy, c);
                image.rgba[(static_cast<std::size_t>(y) * width + x) * 4 + c] =
                    static_cast<unsigned char>((sum + 2) / 4);
            }
        }
    }
    image.width = width;
    image.height = height;
    image.rgba.resize(static_cast<std::size_t>(width) * height * 4);
}

GlHandle<GlObject::Texture> uploadTexture(const Pixels& image, int wrapS, int wrapT) {
    auto texture = GlHandle<GlObject::Texture>::Create();
    glBindTexture(GL_TEXTURE_2D, texture.id());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 image.rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapS);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapT);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    return texture;
}

MeshPrimitive uploadPrimitive(const ModelPart& source) {
    MeshPrimitive mesh;
    mesh.vao = GlHandle<GlObject::VertexArray>::Create();
    mesh.vbo = GlHandle<GlObject::Buffer>::Create();
    mesh.ebo = GlHandle<GlObject::Buffer>::Create();
    mesh.indexCount = static_cast<int>(source.indices.size());
    mesh.indexType = GL_UNSIGNED_INT;

    glBindVertexArray(mesh.vao.id());
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo.id());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(source.vertices.size() * sizeof(ModelVertex)),
                 source.vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo.id());
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(source.indices.size() * sizeof(uint32_t)),
                 source.indices.data(), GL_STATIC_DRAW);
    const GLint components[] = {3, 3, 2};
    const std::size_t offsets[] = {offsetof(ModelVertex, position), offsetof(ModelVertex, normal), offsetof(ModelVertex, uv)};
    for (GLuint i = 0; i < 3; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, components[i], GL_FLOAT, GL_FALSE, sizeof(ModelVertex),
                              reinterpret_cast<const void*>(offsets[i]));
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return mesh;
}

}

struct Model3D::Decoded {
    std::filesystem::path path;
    ModelData source;
    std::map<int, Pixels> pixels;  // by index in the file
};

std::shared_ptr<Model3D::Decoded> Model3D::Decode(const std::filesystem::path& path) {
    try {
        auto decoded = std::make_shared<Decoded>();
        decoded->path = path;
        decoded->source = LoadModelData(path);
        for (const ModelPart& part : decoded->source.parts) {
            const int index = decoded->source.materials[static_cast<std::size_t>(part.material)].texture;
            if (index < 0 || decoded->pixels.count(index)) continue;
            Pixels& pixels = decoded->pixels[index] = decodeImage(decoded->source.textures[static_cast<std::size_t>(index)].encoded);
            while (std::max(pixels.width, pixels.height) > kMaxTextureSize) halve(pixels);
        }
        return decoded;
    } catch (const std::exception& e) {
        std::cerr << "Cannot load model " << path << ": " << e.what() << std::endl;
        return nullptr;
    }
}

std::optional<Model3D> Model3D::LoadFromGLB(const std::filesystem::path& path) {
    const std::shared_ptr<Decoded> decoded = Decode(path);
    return decoded ? Upload(*decoded) : std::nullopt;
}

std::optional<Model3D> Model3D::Upload(Decoded& decoded) {
    const ModelData& source = decoded.source;
    try {
        GLint driverLimit = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &driverLimit);
        const int sizeLimit = std::min(driverLimit, kMaxTextureSize);

        // Everything below owns its GL objects, so a throw releases what was already uploaded.
        Model3D model;
        std::map<int, unsigned> uploaded;  // index in the file to GL texture; -1 is plain white
        const auto textureFor = [&](int index) {
            const auto found = uploaded.find(index);
            if (found != uploaded.end()) return found->second;
            Pixels pixels{1, 1, {255, 255, 255, 255}};
            int wrapS = GL_REPEAT, wrapT = GL_REPEAT;
            if (index >= 0) {
                const ModelTexture& texture = source.textures[static_cast<std::size_t>(index)];
                pixels = std::move(decoded.pixels.at(index));  // each is uploaded once
                while (std::max(pixels.width, pixels.height) > sizeLimit) halve(pixels);
                wrapS = texture.wrapS;  // glTF stores the GL constants
                wrapT = texture.wrapT;
            }
            model.textures_.push_back(uploadTexture(pixels, wrapS, wrapT));
            return uploaded[index] = model.textures_.back().id();
        };

        for (const ModelPart& part : source.parts) {
            MeshPrimitive mesh = uploadPrimitive(part);
            const ModelMaterial& material = source.materials[static_cast<std::size_t>(part.material)];
            mesh.metallicFactor = material.metallic;
            mesh.roughnessFactor = material.roughness;
            mesh.doubleSided = material.doubleSided;
            mesh.alphaCutoff = material.alphaCutoff;
            mesh.alphaMode = material.alphaMode;
            mesh.baseColorFactor = material.color;
            mesh.baseColorTex = textureFor(material.texture);
            model.primitives_.push_back(std::move(mesh));
        }
        if (const GLenum error = glGetError(); error != GL_NO_ERROR) {
            fail("OpenGL error " + std::to_string(error) + " during upload");
        }
        return model;
    } catch (const std::exception& e) {
        std::cerr << "Cannot load model " << decoded.path << ": " << e.what() << std::endl;
        return std::nullopt;
    }
}

}
