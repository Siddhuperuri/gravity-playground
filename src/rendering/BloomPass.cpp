#include "rendering/BloomPass.hpp"

#include <GL/glew.h>

#include "rendering/GlCheck.hpp"

namespace gravity {
namespace {

void bindTexture(int unit, unsigned texture) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, texture);
}

void drawFullscreen() { GL_DRAW(glDrawArrays(GL_TRIANGLES, 0, 3)); }

}

BloomPass::BloomPass()
    : bright_(Shader::LoadFromFiles("fullscreen.vert", "bloom_bright.frag")),
      blur_(Shader::LoadFromFiles("fullscreen.vert", "bloom_blur.frag")),
      composite_(Shader::LoadFromFiles("fullscreen.vert", "bloom_composite.frag")),
      emptyVao_(GlHandle<GlObject::VertexArray>::Create()) {}

void BloomPass::Render(const Framebuffer& scene, unsigned targetFbo, int width, int height) {
    ping_.Resize(scene.width() / 2, scene.height() / 2);
    pong_.Resize(scene.width() / 2, scene.height() / 2);

    glDisable(GL_BLEND);
    glBindVertexArray(emptyVao_.id());

    ping_.Bind();
    bright_.Use();
    bright_.SetInt("uScene", 0);
    bright_.SetFloat("uThreshold", threshold);
    bindTexture(0, scene.colorTexture());
    drawFullscreen();

    blur_.Use();
    blur_.SetInt("uImage", 0);
    const glm::vec2 texel(1.0f / ping_.width(), 1.0f / ping_.height());
    for (int spacing = 1; spacing <= passes; ++spacing) {  // widening taps reach further for the same cost
        pong_.Bind();
        blur_.SetVec2("uStep", {spacing * texel.x, 0.0f});
        bindTexture(0, ping_.colorTexture());
        drawFullscreen();
        ping_.Bind();
        blur_.SetVec2("uStep", {0.0f, spacing * texel.y});
        bindTexture(0, pong_.colorTexture());
        drawFullscreen();
    }

    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    glViewport(0, 0, width, height);
    composite_.Use();
    composite_.SetInt("uScene", 0);
    composite_.SetInt("uBloom", 1);
    composite_.SetFloat("uStrength", strength);
    composite_.SetBool("uToneMap", toneMap);
    bindTexture(1, ping_.colorTexture());
    bindTexture(0, scene.colorTexture());
    drawFullscreen();

    bindTexture(1, 0);
    bindTexture(0, 0);
    glBindVertexArray(0);
    glEnable(GL_BLEND);
}

}
