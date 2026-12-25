#version 330 core
#include "project.glsl"
flat in float vAlpha;
in vec2 vAt;
in float vZ;
uniform vec4 uColor;
uniform float uFadePx;  // where a tilted grid has faded out; 0 for no fading
out vec4 FragColor;

void main() {
    float fade = uFadePx > 0.0 ? 1.0 - smoothstep(0.35, 1.0, length(vAt) / uFadePx) : 1.0;
    FragColor = vec4(uColor.rgb, uColor.a * vAlpha * fade);
    gl_FragDepth = lineDepth(vZ);
}
