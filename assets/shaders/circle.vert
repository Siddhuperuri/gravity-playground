#version 330 core
layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec2 iRelPosPx;
layout(location = 2) in float iRadiusPx;
layout(location = 3) in vec4 iColor;
layout(location = 4) in float iGlow;
layout(location = 5) in float iDepth;

uniform mat4 uProjection;

out vec2 vLocalPos;  // 1.0 is the circle's edge
flat out vec4 vColor;
flat out float vGlow;

void main() {
    // One extra pixel on each side leaves room for the anti-aliased edge.
    float paddedPx = iRadiusPx + 1.0;
    vLocalPos = aCorner * (paddedPx / iRadiusPx);
    vColor = iColor;
    vGlow = iGlow;
    gl_Position = uProjection * vec4(iRelPosPx + aCorner * paddedPx, 0.0, 1.0);
    gl_Position.z = iDepth;
}
