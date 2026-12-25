#version 330 core
layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec2 iRelPosPx;
layout(location = 2) in float iHalfSizePx;
layout(location = 3) in float iRadiusPx;
layout(location = 4) in float iAngle;
layout(location = 5) in float iKind;
layout(location = 6) in vec4 iColor;
layout(location = 7) in float iParam;
layout(location = 8) in float iDepth;

uniform mat4 uProjection;

out vec2 vUnit;  // -1 to 1 across the quad, in the overlay's rotated frame
flat out float vHalfSizePx;
flat out float vRadiusPx;
flat out int vKind;
flat out vec4 vColor;
flat out float vParam;

void main() {
    vUnit = aCorner;
    vHalfSizePx = iHalfSizePx;
    vRadiusPx = iRadiusPx;
    vKind = int(iKind + 0.5);
    vColor = iColor;
    vParam = iParam;
    vec2 local = aCorner * iHalfSizePx;
    float c = cos(iAngle), s = sin(iAngle);
    vec2 rotated = vec2(c * local.x - s * local.y, s * local.x + c * local.y);
    gl_Position = uProjection * vec4(iRelPosPx + rotated, 0.0, 1.0);
    gl_Position.z = iDepth;
}
