#version 330 core
layout(location = 0) in vec2 iFrom;
layout(location = 1) in vec2 iTo;
layout(location = 2) in float iAlpha;

const int MAX_WELLS = 16;  // kMaxGravityWells in GridRenderer.hpp

#include "project.glsl"
uniform int uSegments;
uniform int uWellCount;
uniform vec4 uWells[MAX_WELLS];  // xy: position, z: pull, w: Schwarzschild radius, all in pixels
uniform float uFalloffPx;
uniform vec3 uOrigin;  // of the grid, in view pixels
uniform mat4 uAxes;    // of the camera: right, up and towards the viewer

flat out float vAlpha;
out vec2 vAt;
out float vZ;

// Flamm-inspired: the pull grows as sqrt(r - rs), then fades with distance so far space stays flat.
vec2 wellDisplacement(vec2 p, vec4 well) {
    vec2 toBody = well.xy - p;
    float r = max(length(toBody), 1e-3);  // no division by zero at the body's centre
    float pull = sqrt(well.z * max(r - well.w, 0.0)) * exp(-r / uFalloffPx);
    return toBody / r * min(pull, 0.85 * r);  // never drag a point past the body
}

void main() {
    vec2 p = mix(iFrom, iTo, float(gl_VertexID) / float(uSegments));
    vec2 displaced = p;
    for (int i = 0; i < uWellCount; ++i) displaced += wellDisplacement(p, uWells[i]);
    vAlpha = iAlpha;
    vAt = p;
    vec3 view = uOrigin + vec3(displaced, 0.0) * mat3(uAxes);
    vZ = view.z;
    gl_Position = project(view);
    gl_Position.z = 0.0;  // the fragment shader sets the depth, which is not linear along a line
}
