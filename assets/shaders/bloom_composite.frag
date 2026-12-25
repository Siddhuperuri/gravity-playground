#version 330 core
in vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform float uStrength;
uniform bool uToneMap;
out vec4 FragColor;

// Colours up to SHOULDER pass through unchanged; brighter ones roll off smoothly towards 1.
const float SHOULDER = 0.6;
vec3 toneMap(vec3 x) {
    vec3 rolled = SHOULDER + (1.0 - SHOULDER) * (1.0 - exp(-(x - SHOULDER) / (1.0 - SHOULDER)));
    return mix(x, rolled, step(SHOULDER, x));
}

void main() {
    vec3 color = texture(uScene, vUv).rgb + uStrength * texture(uBloom, vUv).rgb;
    FragColor = vec4(uToneMap ? toneMap(color) : color, 1.0);
}
