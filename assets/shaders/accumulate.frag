#version 330 core
in vec2 vUv;
uniform sampler2D uImage;
uniform float uWeight;
out vec4 FragColor;

void main() { FragColor = vec4(uWeight * texture(uImage, vUv).rgb, uWeight); }
