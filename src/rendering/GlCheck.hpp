#pragma once

namespace gravity {

// Prints every pending OpenGL error with the place that found it, and returns how many there were.
int ReportGlErrors(const char* call, const char* file, int line);

int& DrawCallCount();  // since the program started

}

// Makes the call, then reports any error raised by it or by anything since the last check.
// Release builds only make the call, because asking for errors can stall the driver.
#ifdef NDEBUG
#define GL_CHECK(call) call
#else
#define GL_CHECK(call)                                            \
    do {                                                          \
        call;                                                     \
        ::gravity::ReportGlErrors(#call, __FILE__, __LINE__);     \
    } while (false)
#endif

// For calls that draw something.
#define GL_DRAW(call)                     \
    do {                                  \
        ++::gravity::DrawCallCount();     \
        GL_CHECK(call);                   \
    } while (false)
