#include "rendering/GlCheck.hpp"

#include <GL/glew.h>

#include <cstdio>

namespace gravity {

int ReportGlErrors(const char* call, const char* file, int line) {
    int count = 0;
    // Bounded, because some drivers repeat the same error forever once the context is lost.
    for (GLenum error; count < 16 && (error = glGetError()) != GL_NO_ERROR; ++count) {
        std::fprintf(stderr, "OpenGL error 0x%04X at %s:%d: %s\n", error, file, line, call);
    }
    return count;
}

int& DrawCallCount() {
    static int count = 0;
    return count;
}

}
