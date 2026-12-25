#pragma once

#include <utility>

namespace gravity {

enum class GlObject { Buffer, VertexArray, Texture, Framebuffer, Renderbuffer, Query, Shader, Program };

// Free functions keep GLEW out of this header.
unsigned CreateGlObject(GlObject type);  // not for shaders, whose creation needs a stage
void DeleteGlObject(GlObject type, unsigned id);

// Move-only owner of one OpenGL object. Classes built from handles need no destructor of their own.
template <GlObject Type>
class GlHandle {
public:
    GlHandle() = default;
    explicit GlHandle(unsigned id) : id_(id) {}
    static GlHandle Create() { return GlHandle(CreateGlObject(Type)); }
    ~GlHandle() { reset(); }
    GlHandle(GlHandle&& other) noexcept : id_(std::exchange(other.id_, 0u)) {}
    GlHandle& operator=(GlHandle&& other) noexcept {
        if (this != &other) {
            reset();
            id_ = std::exchange(other.id_, 0u);
        }
        return *this;
    }
    unsigned id() const { return id_; }

private:
    void reset() {
        if (id_) DeleteGlObject(Type, id_);
        id_ = 0;
    }
    unsigned id_ = 0;
};

}
