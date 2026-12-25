uniform mat4 uProjection;  // pixels from the centre of the screen to NDC
uniform float uEyePx;      // from the viewer to the pivot; 0 without perspective

// Logarithmic, so that a moon beside the viewer and a galaxy behind it both sort correctly. Camera3D::Depth is the same.
float viewDepth(float z) {
    if (uEyePx > 0.0) return min((log2(max((uEyePx - z) / uEyePx, 1e-7)) + 24.0) / 42.0 - 1.0, 0.9999);
    return clamp(-sign(z) * log2(1.0 + abs(z)) / 84.0, -0.9999, 0.9999);
}

// From view pixels. What is behind the viewer gets a negative w, which clips it.
vec4 project(vec3 view) {
    float w = uEyePx > 0.0 ? (uEyePx - view.z) / uEyePx : 1.0;
    return vec4((uProjection * vec4(view.xy, 0.0, 1.0)).xy, viewDepth(view.z) * w, w);
}

// For lines, which would flicker in the surfaces they touch: a little further away than they are.
float lineDepth(float z) {
    float w = uEyePx > 0.0 ? (uEyePx - z) / uEyePx : 1.0;
    return 0.5 + 0.5 * viewDepth(z - 12.0 * w);
}
