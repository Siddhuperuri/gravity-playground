// Loads every shipped model on the real GPU driver. Skipped where OpenGL 3.3 is unavailable.
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
#include <iterator>
#include <memory>
#include <type_traits>

#include "core/Window.hpp"
#include "rendering/ModelManager.hpp"

using namespace gravity;
namespace fs = std::filesystem;

static_assert(!std::is_copy_constructible_v<Model3D> && std::is_nothrow_move_constructible_v<Model3D>);

namespace {

const fs::path kModels = fs::path(GRAVITY_ASSET_DIR) / "models";

class ModelTest : public testing::Test {
protected:
    void SetUp() override {
        if (!glfwInit()) GTEST_SKIP() << "GLFW is unavailable";
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        try {
            window_ = std::make_unique<Window>(64, 64, "test");
        } catch (const std::exception& e) {
            GTEST_SKIP() << e.what();
        }
    }
    void TearDown() override {
        if (window_) EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    }
    std::unique_ptr<Window> window_;
};

class ShippedModel : public ModelTest, public testing::WithParamInterface<const char*> {};

struct Vertex {
    glm::vec3 position, normal;
    glm::vec2 uv;
};

}

TEST_P(ShippedModel, LoadsNormalized) {
    const auto model = Model3D::LoadFromGLB(kModels / GetParam());
    ASSERT_TRUE(model.has_value());
    ASSERT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    ASSERT_FALSE(model->primitives().empty());

    float maxRadius = 0.0f;
    glm::vec3 lo(2.0f), hi(-2.0f);
    for (const MeshPrimitive& mesh : model->primitives()) {
        EXPECT_GT(mesh.indexCount, 0);
        EXPECT_EQ(mesh.indexCount % 3, 0);

        // Read the data back from the GPU, so the upload is checked too.
        GLint bytes = 0;
        glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo.id());
        glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bytes);
        std::vector<Vertex> vertices(static_cast<std::size_t>(bytes) / sizeof(Vertex));
        glGetBufferSubData(GL_ARRAY_BUFFER, 0, bytes, vertices.data());
        std::vector<uint32_t> indices(static_cast<std::size_t>(mesh.indexCount));
        glBindBuffer(GL_ARRAY_BUFFER, mesh.ebo.id());
        glGetBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(indices.size() * 4), indices.data());

        ASSERT_FALSE(vertices.empty());
        EXPECT_LT(*std::max_element(indices.begin(), indices.end()), vertices.size());
        std::size_t badNormals = 0;
        for (const Vertex& v : vertices) {
            maxRadius = std::max(maxRadius, glm::length(v.position));
            lo = glm::min(lo, v.position);
            hi = glm::max(hi, v.position);
            if (!(std::abs(glm::length(v.normal) - 1.0f) < 1e-3f)) ++badNormals;
        }
        EXPECT_EQ(badNormals, 0u);

        ASSERT_TRUE(glIsTexture(mesh.baseColorTex));
        GLint width = 0, mipWidth = 0;
        glBindTexture(GL_TEXTURE_2D, mesh.baseColorTex);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
        EXPECT_GT(width, 0);
        EXPECT_LE(width, 8192);
        if (width > 1) {
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 1, GL_TEXTURE_WIDTH, &mipWidth);
            EXPECT_EQ(mipWidth, width / 2);
        }
    }
    EXPECT_LE(maxRadius, 1.001f);
    EXPECT_GE(maxRadius, 0.999f);
    EXPECT_LT(glm::length(lo + hi), 1e-3f);  // centred
}

INSTANTIATE_TEST_SUITE_P(
    All, ShippedModel,
    testing::Values("24881_Mars_1_6792.glb", "BP Tauri.glb", "Bennu_1_1.glb", "EarthClouds_1_12756.glb",
                    "Jupiter_1_142984.glb", "Mercury_1_4878.glb", "Moon_NASA_LRO_15k_Grid_Small.glb",
                    "Neptune_1_49528.glb", "Saturn_1_120536.glb", "Sun_1_1391000.glb", "Uranus_1_51118.glb",
                    "Venus_1_12103.glb", "Vesta_1_100.glb", "black_hole.glb",
                    "esa_rosetta_-_comet_67p_3d_printable.glb"),
    [](const testing::TestParamInfo<const char*>& info) {
        std::string name = fs::path(info.param).stem().string();
        std::replace_if(name.begin(), name.end(), [](unsigned char ch) { return !std::isalnum(ch); }, '_');
        return name;
    });

TEST_F(ModelTest, EveryModelInTheFolderIsTested) {
    const auto count = std::count_if(fs::directory_iterator(kModels), fs::directory_iterator{},
                                     [](const fs::directory_entry& e) { return e.path().extension() == ".glb"; });
    EXPECT_EQ(count, 15);  // add new files to the list above
}

TEST_F(ModelTest, SunKeepsItsEmissiveColour) {
    const auto sun = Model3D::LoadFromGLB(kModels / "Sun_1_1391000.glb");
    ASSERT_TRUE(sun);
    EXPECT_EQ(sun->primitives()[0].baseColorFactor, glm::vec4(1.0f));
}

TEST_F(ModelTest, MissingAndCorruptFilesReturnNullopt) {
    EXPECT_FALSE(Model3D::LoadFromGLB(kModels / "no such file.glb"));
    EXPECT_FALSE(Model3D::LoadFromGLB(kModels));  // a folder

    std::ifstream in(kModels / "Venus_1_12103.glb", std::ios::binary);
    const std::string good((std::istreambuf_iterator<char>(in)), {});
    ASSERT_GT(good.size(), 1000u);
    std::string badIndex = good;  // the declared vertex count no longer fits the file
    const auto position = badIndex.find("\"count\":3062");
    if (position != std::string::npos) badIndex.replace(position, 12, "\"count\":9999");
    std::string badImage = good;
    const auto png = badImage.find("\x89PNG");
    ASSERT_NE(png, std::string::npos);
    std::fill(badImage.begin() + static_cast<std::ptrdiff_t>(png), badImage.begin() + static_cast<std::ptrdiff_t>(png) + 64, '\0');

    const fs::path file = fs::path(testing::TempDir()) / "gravity corrupt test.glb";
    for (const std::string& content :
         {std::string(), std::string("not a model"), good.substr(0, 10), good.substr(0, good.size() / 2), badImage}) {
        std::ofstream(file, std::ios::binary) << content;
        EXPECT_FALSE(Model3D::LoadFromGLB(file)) << content.size() << " bytes";
    }
    if (position != std::string::npos) {
        std::ofstream(file, std::ios::binary) << badIndex;
        EXPECT_FALSE(Model3D::LoadFromGLB(file));
    }
    fs::remove(file);
}

TEST_F(ModelTest, DestructorReleasesGlObjects) {
    unsigned vao = 0, vbo = 0, ebo = 0, texture = 0;
    {
        auto model = Model3D::LoadFromGLB(kModels / "Venus_1_12103.glb");
        ASSERT_TRUE(model);
        const Model3D moved = std::move(*model);
        const MeshPrimitive& mesh = moved.primitives()[0];
        vao = mesh.vao.id(), vbo = mesh.vbo.id(), ebo = mesh.ebo.id(), texture = mesh.baseColorTex;
        EXPECT_TRUE(glIsVertexArray(vao) && glIsBuffer(vbo) && glIsBuffer(ebo) && glIsTexture(texture));
    }
    EXPECT_FALSE(glIsVertexArray(vao) || glIsBuffer(vbo) || glIsBuffer(ebo) || glIsTexture(texture));
}

TEST_F(ModelTest, ManagerSharesOneModelPerFile) {
    ModelManager manager;
    const auto first = manager.GetOrLoad(kModels / "Neptune_1_49528.glb");
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(manager.GetOrLoad(kModels / ".." / "models" / "NEPTUNE_1_49528.glb"), first);
    EXPECT_NE(manager.GetOrLoad(kModels / "Uranus_1_51118.glb"), first);
    EXPECT_EQ(manager.GetOrLoad(kModels / "missing.glb"), nullptr);
}
