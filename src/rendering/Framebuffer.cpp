#include "rendering/Framebuffer.hpp"

#include <GL/glew.h>

#include <algorithm>
#include <stdexcept>

namespace gravity {

void Framebuffer::Resize(int width, int height, int samples) {
    width = std::max(width, 1);
    height = std::max(height, 1);
    if (fbo_.id() && width == width_ && height == height_ && samples == samples_) return;
    GLint most = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &most);
    const int allowed = std::min(samples, static_cast<int>(most));

    GlHandle<GlObject::Renderbuffer> multisampledColor;
    if (allowed > 0) {
        multisampledColor = GlHandle<GlObject::Renderbuffer>::Create();
        glBindRenderbuffer(GL_RENDERBUFFER, multisampledColor.id());
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, allowed, GL_RGBA16F, width, height);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
    }
    GlHandle<GlObject::Texture> color;
    if (allowed == 0) {
        color = GlHandle<GlObject::Texture>::Create();
        glBindTexture(GL_TEXTURE_2D, color.id());
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    auto fbo = GlHandle<GlObject::Framebuffer>::Create();
    glBindFramebuffer(GL_FRAMEBUFFER, fbo.id());
    if (allowed > 0) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, multisampledColor.id());
    else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color.id(), 0);

    GlHandle<GlObject::Renderbuffer> depthStencil;
    if (withDepthStencil_) {
        depthStencil = GlHandle<GlObject::Renderbuffer>::Create();
        glBindRenderbuffer(GL_RENDERBUFFER, depthStencil.id());
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, allowed, GL_DEPTH24_STENCIL8, width, height);  // 0 is the ordinary kind
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthStencil.id());
    }
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!complete) throw std::runtime_error("HDR framebuffer is incomplete");

    fbo_ = std::move(fbo);
    color_ = std::move(color);
    multisampledColor_ = std::move(multisampledColor);
    samples_ = samples;
    depthStencil_ = std::move(depthStencil);
    width_ = width;
    height_ = height;
}

void Framebuffer::ResolveTo(const Framebuffer& target) const {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_.id());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.id());
    glBlitFramebuffer(0, 0, width_, height_, 0, 0, target.width_, target.height_, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    target.Bind();
}

void Framebuffer::Bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_.id());
    glViewport(0, 0, width_, height_);
}

}
