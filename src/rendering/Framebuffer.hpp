#pragma once

#include "rendering/GlHandle.hpp"

namespace gravity {

// Offscreen HDR target: RGBA16F colour, plus an optional depth/stencil buffer.
class Framebuffer {
public:
    explicit Framebuffer(bool withDepthStencil) : withDepthStencil_(withDepthStencil) {}
    // Reallocates only on change; throws std::runtime_error. With samples the colour cannot be read as a texture:
    // use ResolveTo. The driver may allow fewer samples.
    void Resize(int width, int height, int samples = 0);
    void ResolveTo(const Framebuffer& target) const;  // of the same size; leaves target bound
    void Bind() const;                   // also sets the viewport
    unsigned id() const { return fbo_.id(); }
    unsigned colorTexture() const { return color_.id(); }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    bool withDepthStencil_;
    int width_ = 0, height_ = 0, samples_ = 0;
    GlHandle<GlObject::Framebuffer> fbo_;
    GlHandle<GlObject::Texture> color_;
    GlHandle<GlObject::Renderbuffer> multisampledColor_, depthStencil_;
};

}
