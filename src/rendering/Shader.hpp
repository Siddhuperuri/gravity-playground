#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <string>

#include "rendering/GlHandle.hpp"

namespace gravity {

class Shader {
public:
    // Both log the driver's message to stderr and throw std::runtime_error on failure.
    // File names are relative to assets/shaders, which is built into the program.
    static Shader LoadFromFiles(const std::string& vertexFile, const std::string& fragmentFile);
    // Compiles now what LoadFromFiles will be asked for later: the next call with these names takes it.
    static void Prepare(const std::string& vertexFile, const std::string& fragmentFile);
    static void ForgetPrepared();  // while the OpenGL context still exists
    static Shader LoadFromSource(const std::string& vertexSource, const std::string& fragmentSource);

    // The setters act on the bound program, so call Use() first.
    void Use() const;
    void SetMat4(const char* name, const glm::mat4& value) const;
    void SetVec4(const char* name, const glm::vec4& value) const;
    void SetVec4Array(const char* name, const glm::vec4* values, int count) const;
    void SetVec3(const char* name, const glm::vec3& value) const;
    void SetVec2(const char* name, const glm::vec2& value) const;
    void SetFloat(const char* name, float value) const;
    void SetInt(const char* name, int value) const;
    void SetBool(const char* name, bool value) const;

private:
    int location(const char* name) const;
    GlHandle<GlObject::Program> program_;
};

}
