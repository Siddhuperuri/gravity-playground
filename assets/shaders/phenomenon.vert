#version 330 core
uniform mat4 uProjection;
uniform vec2 uCenterPx;
uniform float uHalfSizePx;
uniform float uAngle;
uniform float uDepth;
out vec2 vUnit;  // -1 to 1; the jets point along x

void main() {
    vUnit = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
    float c = cos(uAngle), s = sin(uAngle);
    vec2 rotated = mat2(c, s, -s, c) * vUnit * uHalfSizePx;
    gl_Position = uProjection * vec4(uCenterPx + rotated, 0.0, 1.0);
    gl_Position.z = uDepth;
}
