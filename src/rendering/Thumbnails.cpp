#include "rendering/Thumbnails.hpp"

#include <GL/glew.h>
#include <stb_image.h>

#include <memory>

#include "core/AssetPaths.hpp"
#include "core/FileIO.hpp"

namespace gravity {

unsigned Thumbnails::Get(const std::string& path) {
    const auto [it, isNew] = textures_.try_emplace(path);
    if (!isNew) return it->second.id();
    const std::optional<std::string> bytes = ReadWholeFile(ResolveAssetPath(path));
    if (!bytes) return 0;
    int width = 0, height = 0, channels = 0;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes->data()), static_cast<int>(bytes->size()), &width, &height, &channels, 4), &stbi_image_free);
    if (!pixels) return 0;
    it->second = GlHandle<GlObject::Texture>::Create();
    glBindTexture(GL_TEXTURE_2D, it->second.id());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return it->second.id();
}

}
