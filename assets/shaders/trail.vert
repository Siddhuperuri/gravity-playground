#version 330 core
layout(location = 0) in vec3 aViewPos;
layout(location = 1) in vec4 aColor;
#include "project.glsl"

out vec4 vColor;
out float vZ;

void main() {
    vColor = aColor;
    vZ = aViewPos.z;
    gl_Position = project(aViewPos);
    gl_Position.z = 0.0;  // the fragment shader sets the depth, which is not linear along a line
}
