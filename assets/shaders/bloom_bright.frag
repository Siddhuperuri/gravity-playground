#version 330 core
in vec2 vUv;
uniform sampler2D uScene;
uniform float uThreshold;
out vec4 FragColor;

void main() {
    vec3 color = min(texture(uScene, vUv).rgb, vec3(1000.0));  // an overflow to inf would spread in the blur
    float brightness = max(color.r, max(color.g, color.b));
    FragColor = vec4(color * max(brightness - uThreshold, 0.0) / max(brightness, 1e-4), 1.0);
}
