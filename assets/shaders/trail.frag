#version 330 core
#include "project.glsl"
in vec4 vColor;
in float vZ;
out vec4 FragColor;

void main() {
    FragColor = vColor;
    gl_FragDepth = lineDepth(vZ);
}
