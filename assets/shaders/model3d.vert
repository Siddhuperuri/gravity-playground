#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aTexCoord;
#include "project.glsl"

uniform mat4 uModel;
uniform vec3 uStretch;  // that uModel contains
// Bodies drawn larger than they are must not cover what lies beside them: centre, real size as a share, setback.
uniform vec3 uDepthFit;

out vec3 vWorldPos;  // view pixels; z points at the viewer
out vec3 vNormal;
out vec2 vTexCoord;

void main() {
    vWorldPos = (uModel * vec4(aPos, 1.0)).xyz;
    vNormal = mat3(uModel) * (aNormal / (uStretch * uStretch));  // keeps normals at right angles to a stretched surface
    vTexCoord = aTexCoord;
    gl_Position = project(vWorldPos);
    gl_Position.z = viewDepth(uDepthFit.x + (vWorldPos.z - uDepthFit.x) * uDepthFit.y - uDepthFit.z) * gl_Position.w;
}
