#version 330 core
in vec2 vUv;
uniform sampler2D uScene;
uniform vec2 uFocus;     // (0, 0) is bottom-left
uniform float uAspect;
uniform float uMaxBlur;  // fraction of the view's height
out vec4 FragColor;

// A disc of samples, spread evenly by the golden angle.
void main() {
    float distance = length((vUv - uFocus) * vec2(uAspect, 1.0));
    float radius = uMaxBlur * smoothstep(0.08, 0.7, distance);
    vec3 sum = texture(uScene, vUv).rgb;
    const int SAMPLES = 40;
    for (int i = 0; i < SAMPLES; ++i) {
        float r = radius * sqrt((float(i) + 0.5) / float(SAMPLES)), a = 2.39996323 * float(i);
        sum += texture(uScene, vUv + r * vec2(cos(a) / uAspect, sin(a))).rgb;
    }
    FragColor = vec4(sum / float(SAMPLES + 1), 1.0);
}
