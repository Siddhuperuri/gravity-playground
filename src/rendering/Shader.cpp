#include "rendering/Shader.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <utility>

#include "core/AssetPaths.hpp"

namespace gravity {
namespace {

std::string readShaderFile(const std::string& name);

// GLSL has no includes. One level is enough here.
std::string withIncludes(std::string source) {
    const std::string start = "#include \"";
    for (std::size_t at; (at = source.find(start)) != std::string::npos;) {
        const std::size_t from = at + start.size(), end = source.find('"', from);
        if (end == std::string::npos) throw std::runtime_error("A shader has a broken #include");
        const std::string name = source.substr(from, end - from);
        source.replace(at, end + 1 - at, readShaderFile(name));
    }
    return source;
}

std::string readShaderFile(const std::string& name) {
    // A file beside the program wins, so a shader can be tried out without building.
    std::ifstream file(GetExecutableDir() / "assets" / "shaders" / name, std::ios::binary);
    if (file) return {std::istreambuf_iterator<char>(file), {}};
    if (const auto embedded = FindEmbeddedAsset("shaders/" + name)) return std::string(*embedded);
    throw std::runtime_error("There is no shader " + name);
}

GlHandle<GlObject::Shader> compile(GLenum stage, const char* stageName, const std::string& source) {
    GlHandle<GlObject::Shader> shader(glCreateShader(stage));
    const char* text = source.c_str();
    glShaderSource(shader.id(), 1, &text, nullptr);
    glCompileShader(shader.id());

    GLint success = GL_FALSE;
    glGetShaderiv(shader.id(), GL_COMPILE_STATUS, &success);
    if (!success) {
        GLint length = 0;
        glGetShaderiv(shader.id(), GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
        glGetShaderInfoLog(shader.id(), static_cast<GLsizei>(log.size()), nullptr, log.data());
        std::cerr << stageName << " shader compilation failed: " << log.c_str() << std::endl;
        throw std::runtime_error(std::string(stageName) + " shader compilation failed");
    }
    return shader;
}

}

namespace {
std::map<std::pair<std::string, std::string>, Shader>& prepared() {
    static std::map<std::pair<std::string, std::string>, Shader> shaders;
    return shaders;
}
}

void Shader::Prepare(const std::string& vertexFile, const std::string& fragmentFile) {
    const auto key = std::make_pair(vertexFile, fragmentFile);
    if (!prepared().count(key)) prepared().emplace(key, LoadFromFiles(vertexFile, fragmentFile));
}

void Shader::ForgetPrepared() { prepared().clear(); }

Shader Shader::LoadFromFiles(const std::string& vertexFile, const std::string& fragmentFile) {
    if (const auto ready = prepared().find({vertexFile, fragmentFile}); ready != prepared().end()) {
        Shader shader = std::move(ready->second);
        prepared().erase(ready);
        return shader;
    }
    try {
        return LoadFromSource(withIncludes(readShaderFile(vertexFile)), withIncludes(readShaderFile(fragmentFile)));
    } catch (const std::runtime_error& e) {
        throw std::runtime_error(std::string(e.what()) + " (" + vertexFile + ", " + fragmentFile + ")");
    }
}

Shader Shader::LoadFromSource(const std::string& vertexSource, const std::string& fragmentSource) {
    const auto vertex = compile(GL_VERTEX_SHADER, "Vertex", vertexSource);
    const auto fragment = compile(GL_FRAGMENT_SHADER, "Fragment", fragmentSource);

    Shader shader;
    shader.program_ = GlHandle<GlObject::Program>::Create();
    const GLuint program = shader.program_.id();
    glAttachShader(program, vertex.id());
    glAttachShader(program, fragment.id());
    glLinkProgram(program);
    glDetachShader(program, vertex.id());
    glDetachShader(program, fragment.id());

    GLint success = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (!success) {
        GLint length = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
        glGetProgramInfoLog(program, static_cast<GLsizei>(log.size()), nullptr, log.data());
        std::cerr << "Shader program linking failed: " << log.c_str() << std::endl;
        throw std::runtime_error("Shader program linking failed");
    }
    return shader;
}

void Shader::Use() const { glUseProgram(program_.id()); }

int Shader::location(const char* name) const { return glGetUniformLocation(program_.id(), name); }

void Shader::SetMat4(const char* name, const glm::mat4& v) const {
    glUniformMatrix4fv(location(name), 1, GL_FALSE, glm::value_ptr(v));
}
void Shader::SetVec4(const char* name, const glm::vec4& v) const { SetVec4Array(name, &v, 1); }
void Shader::SetVec4Array(const char* name, const glm::vec4* values, int count) const {
    glUniform4fv(location(name), count, glm::value_ptr(*values));
}
void Shader::SetVec3(const char* name, const glm::vec3& v) const { glUniform3f(location(name), v.x, v.y, v.z); }
void Shader::SetVec2(const char* name, const glm::vec2& v) const { glUniform2f(location(name), v.x, v.y); }
void Shader::SetFloat(const char* name, float v) const { glUniform1f(location(name), v); }
void Shader::SetInt(const char* name, int v) const { glUniform1i(location(name), v); }
void Shader::SetBool(const char* name, bool v) const { glUniform1i(location(name), v ? 1 : 0); }

}
