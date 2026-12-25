#include "export/Gltf.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>

#include "core/FileIO.hpp"
#include "export/ExportScene.hpp"

// Reuse the project's json. Images stay encoded: the renderer decodes the ones it draws.
#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_NO_INCLUDE_JSON
#define TINYGLTF_NO_STB_IMAGE
#define TINYGLTF_NO_STB_IMAGE_WRITE
#define TINYGLTF_ENABLE_DRACO  // BP Tauri.glb is Draco-compressed
#include <tiny_gltf.h>

namespace gravity {
namespace {

constexpr const char* kSpecularGlossiness = "KHR_materials_pbrSpecularGlossiness";

using EncodedImages = std::vector<std::vector<unsigned char>>;

[[noreturn]] void fail(const std::string& reason) { throw std::runtime_error(reason); }

// Every index in the file is untrusted.
template <class T>
const T& at(const std::vector<T>& items, int index, const char* what) {
    if (index < 0 || static_cast<std::size_t>(index) >= items.size()) fail(std::string("bad ") + what + " index");
    return items[static_cast<std::size_t>(index)];
}

// Calls read(elementIndex, pointer) for each element after checking that all of them are in bounds.
template <class Read>
void forEachElement(const tinygltf::Model& model, const tinygltf::Accessor& accessor, Read&& read) {
    if (accessor.sparse.isSparse) fail("sparse accessors are not supported");
    const auto& view = at(model.bufferViews, accessor.bufferView, "buffer view");
    const auto& data = at(model.buffers, view.buffer, "buffer").data;
    const int stride = accessor.ByteStride(view);
    const std::size_t elementSize =
        static_cast<std::size_t>(tinygltf::GetComponentSizeInBytes(static_cast<uint32_t>(accessor.componentType))) *
        static_cast<std::size_t>(tinygltf::GetNumComponentsInType(static_cast<uint32_t>(accessor.type)));
    const std::size_t start = view.byteOffset + accessor.byteOffset;
    if (stride <= 0 || accessor.count == 0 || start > data.size() || elementSize > data.size() - start ||
        accessor.count - 1 > (data.size() - start - elementSize) / static_cast<std::size_t>(stride)) {
        fail("accessor is out of bounds");
    }
    for (std::size_t i = 0; i < accessor.count; ++i) read(i, data.data() + start + i * static_cast<std::size_t>(stride));
}

glm::vec3 readVec3(const unsigned char* p) {
    glm::vec3 v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

void requireType(const tinygltf::Accessor& accessor, int type, const char* what) {
    if (accessor.type != type) fail(std::string("unexpected type for ") + what);
}

glm::dmat4 localTransform(const tinygltf::Node& node) {
    if (node.matrix.size() == 16) return glm::make_mat4(node.matrix.data());
    glm::dmat4 m(1.0);
    if (node.translation.size() == 3) m = glm::translate(m, glm::make_vec3(node.translation.data()));
    if (node.rotation.size() == 4) {
        const auto& r = node.rotation;  // x, y, z, w
        m *= glm::mat4_cast(glm::dquat(r[3], r[0], r[1], r[2]));
    }
    if (node.scale.size() == 3) m = glm::scale(m, glm::make_vec3(node.scale.data()));
    return m;
}

ModelPart bakePrimitive(const tinygltf::Model& model, const tinygltf::Primitive& source, const glm::dmat4& world) {
    ModelPart out;
    out.material = source.material + 1;

    const auto position = source.attributes.find("POSITION");
    if (position == source.attributes.end()) fail("primitive has no positions");
    const auto& positions = at(model.accessors, position->second, "accessor");
    requireType(positions, TINYGLTF_TYPE_VEC3, "positions");
    if (positions.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT) fail("positions are not floats");
    std::vector<ModelVertex>& vertices = out.vertices;
    forEachElement(model, positions, [&](std::size_t, const unsigned char* p) {
        ModelVertex v{};
        v.position = glm::vec3(world * glm::dvec4(readVec3(p), 1.0));
        vertices.push_back(v);  // grows only with elements known to be in the file
    });

    const auto normal = source.attributes.find("NORMAL");
    if (normal != source.attributes.end()) {
        const auto& normals = at(model.accessors, normal->second, "accessor");
        requireType(normals, TINYGLTF_TYPE_VEC3, "normals");
        if (normals.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT) fail("normals are not floats");
        if (normals.count != vertices.size()) fail("normal count differs from position count");
        const glm::dmat3 normalMatrix = glm::inverseTranspose(glm::dmat3(world));
        forEachElement(model, normals, [&](std::size_t i, const unsigned char* p) {
            vertices[i].normal = glm::vec3(glm::normalize(normalMatrix * glm::dvec3(readVec3(p))));
        });
    }

    const auto uv = source.attributes.find("TEXCOORD_0");
    if (uv != source.attributes.end()) {
        const auto& uvs = at(model.accessors, uv->second, "accessor");
        requireType(uvs, TINYGLTF_TYPE_VEC2, "texture coordinates");
        if (uvs.count != vertices.size()) fail("texture coordinate count differs from position count");
        forEachElement(model, uvs, [&](std::size_t i, const unsigned char* p) {
            if (uvs.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
                std::memcpy(&vertices[i].uv, p, sizeof(glm::vec2));
            } else if (uvs.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
                uint16_t raw[2];
                std::memcpy(raw, p, sizeof(raw));
                vertices[i].uv = glm::vec2(raw[0], raw[1]) / 65535.0f;
            } else if (uvs.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
                vertices[i].uv = glm::vec2(p[0], p[1]) / 255.0f;
            } else {
                fail("unsupported texture coordinate format");
            }
        });
    }

    std::vector<uint32_t>& indices = out.indices;
    if (source.indices >= 0) {
        const auto& accessor = at(model.accessors, source.indices, "accessor");
        requireType(accessor, TINYGLTF_TYPE_SCALAR, "indices");
        forEachElement(model, accessor, [&](std::size_t, const unsigned char* p) {
            uint32_t index = 0;  // glTF data and every target of this app are little-endian
            switch (accessor.componentType) {
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: index = *p; break;
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: std::memcpy(&index, p, 2); break;
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT: std::memcpy(&index, p, 4); break;
                default: fail("unsupported index format");
            }
            if (index >= vertices.size()) fail("index points past the last vertex");
            indices.push_back(index);
        });
    } else {
        for (uint32_t i = 0; i < vertices.size(); ++i) indices.push_back(i);
    }
    indices.resize(indices.size() / 3 * 3);

    // A mirrored transform reverses the winding, which would make back-face culling hide the front.
    if (glm::determinant(glm::dmat3(world)) < 0.0) {
        for (std::size_t i = 0; i < indices.size(); i += 3) std::swap(indices[i + 1], indices[i + 2]);
    }
    return out;
}

std::vector<ModelPart> bakeScene(const tinygltf::Model& model) {
    const auto& scene = at(model.scenes, std::max(model.defaultScene, 0), "scene");
    struct Pending {
        int node;
        glm::dmat4 parent;
    };
    std::vector<Pending> pending;
    for (const int root : scene.nodes) pending.push_back({root, glm::dmat4(1.0)});

    std::vector<ModelPart> primitives;
    std::vector<char> visited(model.nodes.size(), 0);
    while (!pending.empty()) {
        const Pending item = pending.back();
        pending.pop_back();
        const auto& node = at(model.nodes, item.node, "node");
        // glTF nodes form a tree, so a repeat means a corrupt file and possibly an endless loop.
        if (visited[static_cast<std::size_t>(item.node)]++) fail("node hierarchy is not a tree");
        const glm::dmat4 world = item.parent * localTransform(node);
        for (const int child : node.children) pending.push_back({child, world});
        if (node.mesh < 0) continue;
        for (const auto& primitive : at(model.meshes, node.mesh, "mesh").primitives) {
            if (primitive.mode != TINYGLTF_MODE_TRIANGLES && primitive.mode != -1) continue;  // -1 is the default
            ModelPart baked = bakePrimitive(model, primitive, world);
            if (!baked.indices.empty()) primitives.push_back(std::move(baked));
        }
    }
    if (primitives.empty()) fail("no triangles in the scene");
    return primitives;
}

void normalizeToUnitSphere(std::vector<ModelPart>& primitives) {
    glm::vec3 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
    for (const auto& p : primitives) {
        for (const ModelVertex& v : p.vertices) {
            lo = glm::min(lo, v.position);
            hi = glm::max(hi, v.position);
        }
    }
    const glm::vec3 center = (lo + hi) * 0.5f;
    float maxRadius = 0.0f;
    for (const auto& p : primitives) {
        for (const ModelVertex& v : p.vertices) maxRadius = std::max(maxRadius, glm::length(v.position - center));
    }
    if (!std::isfinite(maxRadius) || !(maxRadius > 0.0f)) fail("model has no usable size");

    for (auto& p : primitives) {
        for (ModelVertex& v : p.vertices) {
            v.position = (v.position - center) / maxRadius;
            // Missing or degenerate normals: pointing outward is right for a body that is roughly round.
            const float length = glm::length(v.normal);
            if (!(length > 0.5f && length < 2.0f)) {
                const float distance = glm::length(v.position);
                v.normal = distance > 0.0f ? v.position / distance : glm::vec3(0.0f, 1.0f, 0.0f);
            }
        }
    }
}

struct MaterialColor {
    int texture = -1;
    glm::vec4 factor{1.0f};
};

MaterialColor resolveColor(const tinygltf::Material& material) {
    MaterialColor color;
    // The black hole uses this older extension, which replaces the usual base colour.
    const auto extension = material.extensions.find(kSpecularGlossiness);
    if (extension != material.extensions.end()) {
        const tinygltf::Value& diffuse = extension->second.Get("diffuseTexture");
        const tinygltf::Value texture = diffuse.Has("index") ? diffuse.Get("index") : tinygltf::Value();
        if (texture.IsNumber()) color.texture = texture.GetNumberAsInt();
        const tinygltf::Value& factor = extension->second.Get("diffuseFactor");
        for (int i = 0; i < 4 && factor.IsArray() && factor.ArrayLen() == 4; ++i) {
            color.factor[i] = static_cast<float>(factor.Get(i).GetNumberAsDouble());
        }
        return color;
    }

    const auto& pbr = material.pbrMetallicRoughness;
    color.texture = pbr.baseColorTexture.index;
    if (pbr.baseColorFactor.size() == 4) color.factor = glm::vec4(glm::make_vec4(pbr.baseColorFactor.data()));
    // The Sun is a black surface that only emits, so its emission is its colour.
    const bool black = color.factor.r == 0.0f && color.factor.g == 0.0f && color.factor.b == 0.0f;
    if (color.texture < 0 && black && material.emissiveTexture.index >= 0 && material.emissiveFactor.size() == 3) {
        color.texture = material.emissiveTexture.index;
        color.factor = glm::vec4(glm::vec3(glm::make_vec3(material.emissiveFactor.data())), color.factor.a);
    }
    return color;
}

void parseFile(const std::filesystem::path& path, tinygltf::Model& model, EncodedImages& images) {
    if (!std::filesystem::is_regular_file(path)) fail("file not found");
    tinygltf::TinyGLTF loader;
    loader.SetImageLoader(
        [](tinygltf::Image*, const int index, std::string*, std::string*, int, int, const unsigned char* bytes,
           int size, void* user) {
            auto& stored = *static_cast<EncodedImages*>(user);
            if (index < 0 || size <= 0) return false;
            if (stored.size() <= static_cast<std::size_t>(index)) stored.resize(static_cast<std::size_t>(index) + 1);
            stored[static_cast<std::size_t>(index)].assign(bytes, bytes + size);
            return true;
        },
        &images);
    std::string error, warning;
    if (!loader.LoadBinaryFromFile(&model, &error, &warning, path.u8string())) {
        fail(error.empty() ? "not a valid .glb file" : error);
    }
    for (const std::string& extension : model.extensionsRequired) {
        if (extension != "KHR_draco_mesh_compression" && extension != kSpecularGlossiness) {
            fail("unsupported glTF extension " + extension);
        }
    }
}

}

ModelData LoadModelData(const std::filesystem::path& path) {
    tinygltf::Model source;
    EncodedImages images;
    parseFile(path, source, images);
    ModelData data;
    data.parts = bakeScene(source);
    normalizeToUnitSphere(data.parts);

    // Material 0 is glTF's default, for parts that name none.
    std::map<int, int> textures;
    data.materials.emplace_back();
    for (const auto& material : source.materials) {
        const MaterialColor color = resolveColor(material);
        ModelMaterial m;
        m.color = color.factor;
        m.metallic = material.extensions.count(kSpecularGlossiness) ? 0.0f : static_cast<float>(material.pbrMetallicRoughness.metallicFactor);
        m.roughness = static_cast<float>(material.pbrMetallicRoughness.roughnessFactor);
        m.doubleSided = material.doubleSided;
        m.alphaCutoff = static_cast<float>(material.alphaCutoff);
        if (material.alphaMode == "MASK") m.alphaMode = AlphaMode::Mask;
        if (material.alphaMode == "BLEND") m.alphaMode = AlphaMode::Blend;
        if (color.texture >= 0) {
            const auto [known, added] = textures.emplace(color.texture, static_cast<int>(data.textures.size()));
            if (added) {
                const auto& texture = at(source.textures, color.texture, "texture");
                ModelTexture t;
                t.encoded = at(images, texture.source, "image");
                if (texture.sampler >= 0) {
                    t.wrapS = at(source.samplers, texture.sampler, "sampler").wrapS;
                    t.wrapT = at(source.samplers, texture.sampler, "sampler").wrapT;
                }
                data.textures.push_back(std::move(t));
            }
            m.texture = known->second;
        }
        data.materials.push_back(m);
    }
    for (const ModelPart& part : data.parts) at(data.materials, part.material, "material");
    return data;
}

const char* ImageExtension(const std::vector<unsigned char>& encoded) {
    return encoded.size() > 1 && encoded[0] == 0x89 && encoded[1] == 'P' ? ".png" : ".jpg";  // all that glTF allows
}

ModelData MakeSphere(int around, int down) {
    ModelData sphere;
    sphere.materials.emplace_back();
    ModelPart part;
    for (int j = 0; j <= down; ++j) {
        for (int i = 0; i <= around; ++i) {
            const double u = static_cast<double>(i) / around, v = static_cast<double>(j) / down;
            const double longitude = 2.0 * PI * u, polar = PI * v;
            ModelVertex p;
            p.position = {-std::cos(longitude) * std::sin(polar), std::cos(polar), std::sin(longitude) * std::sin(polar)};
            p.normal = p.position;
            p.uv = {u, v};
            part.vertices.push_back(p);
        }
    }
    const auto at = [&](int i, int j) { return static_cast<uint32_t>(j * (around + 1) + i); };
    for (int j = 0; j < down; ++j) {
        for (int i = 0; i < around; ++i) {
            if (j > 0) part.indices.insert(part.indices.end(), {at(i, j), at(i + 1, j + 1), at(i + 1, j)});
            if (j < down - 1) part.indices.insert(part.indices.end(), {at(i, j), at(i, j + 1), at(i + 1, j + 1)});
        }
    }
    sphere.parts.push_back(std::move(part));
    return sphere;
}

namespace {

std::vector<double> list(const glm::dvec3& v) { return {v.x, v.y, v.z}; }

class Writer {
public:
    Writer() {
        model.asset.version = "2.0";
        model.asset.generator = "Gravity Playground";
        model.buffers.emplace_back();
        model.scenes.emplace_back();
        model.defaultScene = 0;
    }

    template <class T>
    int accessor(const std::vector<T>& values, int type, int component, int target, bool bounds = false) {
        tinygltf::Accessor a;
        a.bufferView = view(values.data(), values.size() * sizeof(T), target);
        a.componentType = component;
        a.count = values.size();
        a.type = type;
        if (bounds) {
            const std::size_t n = sizeof(T) / sizeof(float);
            const float* p = reinterpret_cast<const float*>(values.data());
            a.minValues.assign(p, p + n);
            a.maxValues = a.minValues;
            for (std::size_t i = 0; i < values.size() * n; ++i) {
                a.minValues[i % n] = std::min(a.minValues[i % n], static_cast<double>(p[i]));
                a.maxValues[i % n] = std::max(a.maxValues[i % n], static_cast<double>(p[i]));
            }
        }
        model.accessors.push_back(std::move(a));
        return static_cast<int>(model.accessors.size()) - 1;
    }

    // Puts the geometry and pictures into the file. Meshes made from it share them.
    struct Stored { std::vector<tinygltf::Primitive> parts; std::vector<int> textures; const ModelData* data; };
    Stored store(const ModelData& data) {
        Stored out;
        out.data = &data;
        for (const ModelTexture& t : data.textures) {
            tinygltf::Image image;
            image.mimeType = ImageExtension(t.encoded) == std::string(".png") ? "image/png" : "image/jpeg";
            image.bufferView = view(t.encoded.data(), t.encoded.size(), 0);
            model.images.push_back(std::move(image));
            tinygltf::Sampler sampler;
            sampler.wrapS = t.wrapS;
            sampler.wrapT = t.wrapT;
            model.samplers.push_back(sampler);
            tinygltf::Texture texture;
            texture.source = static_cast<int>(model.images.size()) - 1;
            texture.sampler = static_cast<int>(model.samplers.size()) - 1;
            model.textures.push_back(texture);
            out.textures.push_back(static_cast<int>(model.textures.size()) - 1);
        }
        for (const ModelPart& part : data.parts) {
            std::vector<glm::vec3> positions, normals;
            std::vector<glm::vec2> uvs;
            for (const ModelVertex& v : part.vertices) {
                positions.push_back(v.position);
                normals.push_back(v.normal);
                uvs.push_back(v.uv);
            }
            tinygltf::Primitive p;
            p.mode = TINYGLTF_MODE_TRIANGLES;
            p.attributes["POSITION"] = accessor(positions, TINYGLTF_TYPE_VEC3, TINYGLTF_COMPONENT_TYPE_FLOAT, TINYGLTF_TARGET_ARRAY_BUFFER, true);
            p.attributes["NORMAL"] = accessor(normals, TINYGLTF_TYPE_VEC3, TINYGLTF_COMPONENT_TYPE_FLOAT, TINYGLTF_TARGET_ARRAY_BUFFER);
            p.attributes["TEXCOORD_0"] = accessor(uvs, TINYGLTF_TYPE_VEC2, TINYGLTF_COMPONENT_TYPE_FLOAT, TINYGLTF_TARGET_ARRAY_BUFFER);
            p.indices = accessor(part.indices, TINYGLTF_TYPE_SCALAR, TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT, TINYGLTF_TARGET_ELEMENT_ARRAY_BUFFER);
            out.parts.push_back(std::move(p));
        }
        return out;
    }

    int mesh(const Stored& stored, const std::string& name, const glm::vec4& tint, bool glows) {
        tinygltf::Mesh mesh;
        mesh.name = name;
        const int first = static_cast<int>(model.materials.size());
        for (const ModelMaterial& m : stored.data->materials) {
            tinygltf::Material out;
            out.name = name;
            const glm::vec4 color = m.color * tint;
            out.pbrMetallicRoughness.baseColorFactor = {color.r, color.g, color.b, color.a};
            out.pbrMetallicRoughness.metallicFactor = m.metallic;
            out.pbrMetallicRoughness.roughnessFactor = m.roughness;
            const int texture = m.texture >= 0 ? stored.textures[static_cast<std::size_t>(m.texture)] : -1;
            out.pbrMetallicRoughness.baseColorTexture.index = texture;
            if (glows) {
                out.emissiveFactor = {std::min(color.r, 1.0f), std::min(color.g, 1.0f), std::min(color.b, 1.0f)};
                out.emissiveTexture.index = texture;
            }
            out.doubleSided = m.doubleSided;
            out.alphaMode = m.alphaMode == AlphaMode::Mask ? "MASK" : m.alphaMode == AlphaMode::Blend ? "BLEND" : "OPAQUE";
            if (m.alphaMode == AlphaMode::Mask) out.alphaCutoff = m.alphaCutoff;
            model.materials.push_back(std::move(out));
        }
        for (std::size_t i = 0; i < stored.parts.size(); ++i) {
            mesh.primitives.push_back(stored.parts[i]);
            mesh.primitives.back().material = first + stored.data->parts[i].material;
        }
        model.meshes.push_back(std::move(mesh));
        return static_cast<int>(model.meshes.size()) - 1;
    }

    int node(tinygltf::Node n, int parent) {
        model.nodes.push_back(std::move(n));
        const int index = static_cast<int>(model.nodes.size()) - 1;
        (parent < 0 ? model.scenes[0].nodes : model.nodes[static_cast<std::size_t>(parent)].children).push_back(index);
        return index;
    }

    template <class T>
    void animate(int node, const char* path, int times, const std::vector<T>& values) {
        if (std::all_of(values.begin(), values.end(), [&](const T& v) { return v == values.front(); })) return;
        if (model.animations.empty()) {
            model.animations.emplace_back();
            model.animations[0].name = "Simulation";
        }
        tinygltf::Animation& all = model.animations[0];
        tinygltf::AnimationSampler sampler;
        sampler.input = times;
        sampler.interpolation = "LINEAR";
        sampler.output = accessor(values, sizeof(T) == sizeof(glm::vec4) ? TINYGLTF_TYPE_VEC4 : TINYGLTF_TYPE_VEC3, TINYGLTF_COMPONENT_TYPE_FLOAT, 0);
        all.samplers.push_back(sampler);
        tinygltf::AnimationChannel channel;
        channel.sampler = static_cast<int>(all.samplers.size()) - 1;
        channel.target_node = node;
        channel.target_path = path;
        all.channels.push_back(channel);
    }

    bool save(const std::filesystem::path& path, bool binary, std::string& outError) {
        if (model.buffers[0].data.size() > 0xF0000000u) {
            outError = "The scene is too large for a glTF file. Export fewer frames or bodies.";
            return false;
        }
        std::ostringstream out(std::ios::binary);
        tinygltf::TinyGLTF writer;
        if (!writer.WriteGltfSceneToStream(&model, out, false, binary)) {
            outError = "Could not put the scene into glTF form.";
            return false;
        }
        return WriteFileSafely(path, out.str(), outError);
    }

    tinygltf::Model model;

private:
    int view(const void* bytes, std::size_t size, int target) {
        auto& data = model.buffers[0].data;
        data.resize((data.size() + 3) / 4 * 4);
        tinygltf::BufferView v;
        v.buffer = 0;
        v.byteOffset = data.size();
        v.byteLength = size;
        v.target = target;
        const auto* p = static_cast<const unsigned char*>(bytes);
        data.insert(data.end(), p, p + size);
        model.bufferViews.push_back(std::move(v));
        return static_cast<int>(model.bufferViews.size()) - 1;
    }
};

}

bool WriteModelGlb(const std::filesystem::path& path, const ModelData& data, const std::string& name, std::string& outError) {
    Writer w;
    tinygltf::Node n;
    n.name = name;
    n.mesh = w.mesh(w.store(data), name, glm::vec4(1.0f), false);
    w.node(n, -1);
    return w.save(path, true, outError);
}

bool WriteSceneGltf(const std::filesystem::path& path, const ExportScene& scene, bool binary, std::string& outError) {
    Writer w;
    tinygltf::Node top;
    top.name = scene.title;
    tinygltf::Value::Object facts;
    facts["metres_per_unit"] = tinygltf::Value(scene.metresPerUnit);
    facts["seconds_per_frame"] = tinygltf::Value(scene.secondsPerFrame);
    top.extras = tinygltf::Value(facts);
    const int root = w.node(top, -1);

    std::vector<float> seconds;
    for (const int frame : scene.frames) seconds.push_back(static_cast<float>(frame - scene.startFrame) / static_cast<float>(scene.fps));
    const int times = w.accessor(seconds, TINYGLTF_TYPE_SCALAR, TINYGLTF_COMPONENT_TYPE_FLOAT, 0, true);

    const ModelData sphere = MakeSphere(48, 24), dot = MakeSphere(8, 6);
    std::map<std::string, Writer::Stored> stored;
    std::map<std::string, int> meshes;
    int light = -1;
    for (std::size_t b = 0; b < scene.bodies.size(); ++b) {
        const ExportBody& body = scene.bodies[b];
        const auto model = scene.models.find(body.look.modelPath);
        const bool modelled = model != scene.models.end(), star = IsLuminousStar(body.look.type);
        const std::string shape = modelled ? body.look.modelPath : body.look.isParticle ? "dot" : "sphere";
        auto kept = stored.find(shape);
        if (kept == stored.end()) kept = stored.emplace(shape, w.store(modelled ? model->second : body.look.isParticle ? dot : sphere)).first;
        const glm::vec4 tint = modelled ? glm::vec4(1.0f) : body.look.color;
        std::ostringstream key;
        key << shape << star << tint.r << ' ' << tint.g << ' ' << tint.b << ' ' << tint.a;
        auto mesh = meshes.find(key.str());
        if (mesh == meshes.end()) mesh = meshes.emplace(key.str(), w.mesh(kept->second, modelled ? body.look.name : shape, tint, star)).first;

        tinygltf::Node n;
        n.name = body.look.name;
        n.mesh = mesh->second;
        std::vector<glm::vec3> places, sizes;
        std::vector<glm::vec4> turns;
        for (std::size_t k = 0; k < scene.frames.size(); ++k) {
            const BodySample& s = body.samples[k];
            places.push_back(glm::vec3(scene.Place(b, k)));
            glm::quat q = BodyTurn(s);
            if (!turns.empty() && glm::dot(turns.back(), glm::vec4(q.x, q.y, q.z, q.w)) < 0.0f) q = -q;  // the short way round
            turns.push_back({q.x, q.y, q.z, q.w});
            // glTF cannot hide things, so a body that is not there has no size.
            sizes.push_back((s.present ? static_cast<float>(scene.DrawnRadius(b, k)) / body.look.modelBodyFraction : 0.0f) * glm::vec3(s.stretch.x, s.stretch.z, s.stretch.y));
        }
        n.translation = list(places[0]);
        n.rotation = {turns[0].x, turns[0].y, turns[0].z, turns[0].w};
        n.scale = list(sizes[0]);
        tinygltf::Value::Object extras;
        extras["mass_kg"] = tinygltf::Value(body.first.mass);
        extras["density_kg_m3"] = tinygltf::Value(body.first.density);
        extras["radius_m"] = tinygltf::Value(body.first.radius);
        extras["celestial_type"] = tinygltf::Value(std::string(CelestialTypeId(body.look.type)));
        n.extras = tinygltf::Value(extras);
        const int node = w.node(n, root);
        if (star && light < 0) {
            tinygltf::Light l;
            l.name = "Starlight";
            l.type = "point";
            l.color = {body.look.color.r, body.look.color.g, body.look.color.b};
            l.intensity = 1.0e3;
            w.model.lights.push_back(l);
            light = 0;
        }
        if (star) w.model.nodes[static_cast<std::size_t>(node)].light = light;
        if (scene.frames.size() > 1) {
            w.animate(node, "translation", times, places);
            w.animate(node, "rotation", times, turns);
            w.animate(node, "scale", times, sizes);
        }
    }
    for (const ExportCamera& camera : scene.cameras) {
        tinygltf::Camera c;
        c.type = "perspective";
        c.name = camera.camera.name;
        // shortcut: glTF has no animated lens, so a changing focal length keeps its first value; .blend has it.
        c.perspective.yfov = 2.0 * std::atan(12.0 / camera.samples[0].focalLengthMm);
        c.perspective.znear = 0.01;
        w.model.cameras.push_back(c);
        tinygltf::Node n;
        n.name = camera.camera.name;
        n.camera = static_cast<int>(w.model.cameras.size()) - 1;
        std::vector<glm::vec3> places;
        std::vector<glm::vec4> turns;
        for (const SceneCamera& s : camera.samples) {
            places.push_back(glm::vec3(scene.CameraPlace(s)));
            const glm::quat q = glm::angleAxis(static_cast<float>(s.rotationDeg * PI / 180.0), glm::vec3(0.0f, 0.0f, 1.0f)) *
                                glm::angleAxis(static_cast<float>((90.0 - s.elevationDeg) * PI / 180.0), glm::vec3(1.0f, 0.0f, 0.0f));
            turns.push_back({q.x, q.y, q.z, q.w});
        }
        n.translation = list(places[0]);
        n.rotation = {turns[0].x, turns[0].y, turns[0].z, turns[0].w};
        const int node = w.node(n, root);
        if (scene.frames.size() > 1) {
            w.animate(node, "translation", times, places);
            w.animate(node, "rotation", times, turns);
        }
    }
    return w.save(path, binary, outError);
}

std::string CheckSceneGltf(const std::filesystem::path& path, const ExportScene& scene, bool binary) {
    tinygltf::TinyGLTF loader;
    loader.SetImageLoader([](tinygltf::Image*, const int, std::string*, std::string*, int, int, const unsigned char*, int size, void*) { return size > 0; }, nullptr);
    tinygltf::Model m;
    std::string error, warning;
    if (!(binary ? loader.LoadBinaryFromFile(&m, &error, &warning, path.u8string()) : loader.LoadASCIIFromFile(&m, &error, &warning, path.u8string()))) return "it cannot be read. " + error;
    if (m.nodes.size() != scene.bodies.size() + scene.cameras.size() + 1) return "bodies or cameras are missing.";
    if (m.cameras.size() != scene.cameras.size()) return "cameras are missing.";
    if (m.animations.empty() != (scene.frames.size() < 2)) return "the motion is missing.";
    for (const tinygltf::BufferView& v : m.bufferViews) {
        if (v.buffer < 0 || static_cast<std::size_t>(v.buffer) >= m.buffers.size() || v.byteOffset + v.byteLength > m.buffers[static_cast<std::size_t>(v.buffer)].data.size()) return "it is cut off.";
    }
    return {};
}

}
