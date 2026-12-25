#version 330 core
// Approximate: bends the finished 2D picture. This is not relativistic ray tracing.
in vec2 vUv;
uniform sampler2D uScene;
uniform float uAspect;
uniform int uLensCount;
uniform vec4 uLenses[8];  // centre (UV), Einstein radius, Schwarzschild radius (fractions of the height)
out vec4 FragColor;

void main() {
    vec2 bend = vec2(0.0);
    float light = 1.0, ring = 0.0;
    float pixel = fwidth(vUv.y);
    for (int i = 0; i < uLensCount; ++i) {
        vec2 offset = (vUv - uLenses[i].xy) * vec2(uAspect, 1.0);
        float r = length(offset), horizon = uLenses[i].w;
        bend += uLenses[i].z * uLenses[i].z / max(r * r, horizon * horizon) * offset;
        light *= smoothstep(horizon - pixel, horizon + pixel, r);
        float x = (r - 1.5 * horizon) / max(0.12 * horizon, pixel);  // the photon sphere
        ring += exp(-x * x);
    }
    vec3 color = texture(uScene, vUv - bend / vec2(uAspect, 1.0)).rgb;
    FragColor = vec4((color + 0.5 * ring * vec3(1.0, 0.85, 0.65)) * light, 1.0);
}
