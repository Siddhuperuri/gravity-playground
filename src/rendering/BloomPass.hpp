#pragma once

#include "rendering/Framebuffer.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

// Bright-pass, Gaussian blur at half resolution, then a tone-mapped composite.
class BloomPass {
public:
    float threshold = 1.0f;  // brightness above which a pixel blooms
    float strength = 1.0f;   // 0 disables the glow but still tone-maps

    int passes = 3;          // each one reaches further
    bool toneMap = true;     // off keeps brightness above 1

    BloomPass();
    // targetFbo 0 is the window. Leaves targetFbo bound with a width x height viewport.
    void Render(const Framebuffer& scene, unsigned targetFbo, int width, int height);

private:
    Shader bright_, blur_, composite_;
    Framebuffer ping_{false}, pong_{false};
    GlHandle<GlObject::VertexArray> emptyVao_;  // core profile needs one bound to draw
};

}
