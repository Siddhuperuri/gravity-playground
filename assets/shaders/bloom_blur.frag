#version 330 core
in vec2 vUv;
uniform sampler2D uImage;
uniform vec2 uStep;  // one tap along the blur axis, in UV units
out vec4 FragColor;

const float WEIGHTS[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);

void main() {
    vec3 sum = texture(uImage, vUv).rgb * WEIGHTS[0];
    for (int i = 1; i < 5; ++i) {
        sum += texture(uImage, vUv + float(i) * uStep).rgb * WEIGHTS[i];
        sum += texture(uImage, vUv - float(i) * uStep).rgb * WEIGHTS[i];
    }
    FragColor = vec4(sum, 1.0);
}
