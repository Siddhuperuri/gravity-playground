#include "rendering/GlHandle.hpp"

#include <GL/glew.h>

namespace gravity {

unsigned CreateGlObject(GlObject type) {
    GLuint id = 0;
    switch (type) {
        case GlObject::Buffer: glGenBuffers(1, &id); break;
        case GlObject::VertexArray: glGenVertexArrays(1, &id); break;
        case GlObject::Texture: glGenTextures(1, &id); break;
        case GlObject::Framebuffer: glGenFramebuffers(1, &id); break;
        case GlObject::Renderbuffer: glGenRenderbuffers(1, &id); break;
        case GlObject::Query: glGenQueries(1, &id); break;
        case GlObject::Program: id = glCreateProgram(); break;
        case GlObject::Shader: break;
    }
    return id;
}

void DeleteGlObject(GlObject type, unsigned id) {
    switch (type) {
        case GlObject::Buffer: glDeleteBuffers(1, &id); break;
        case GlObject::VertexArray: glDeleteVertexArrays(1, &id); break;
        case GlObject::Texture: glDeleteTextures(1, &id); break;
        case GlObject::Framebuffer: glDeleteFramebuffers(1, &id); break;
        case GlObject::Renderbuffer: glDeleteRenderbuffers(1, &id); break;
        case GlObject::Query: glDeleteQueries(1, &id); break;
        case GlObject::Program: glDeleteProgram(id); break;
        case GlObject::Shader: glDeleteShader(id); break;
    }
}

}
