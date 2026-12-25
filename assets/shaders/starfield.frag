#version 330 core
uniform float uScale;    // framebuffer pixels per pixel of the view
uniform vec2 uViewSize;  // pixels
uniform float uEyePx;    // from the viewer to the picture
uniform mat4 uAxes;      // of the camera: right, up and towards the viewer
out vec4 FragColor;

// Integer hash: the same stars on every graphics card.
vec4 random(uvec2 cell, uint layer) {
    uvec4 v = uvec4(cell, layer, cell.x ^ (cell.y << 16)) * 1664525u + 1013904223u;
    v += v.yzxw * v.wxyz;
    v ^= v >> 16u;
    v += v.wxyz * v.zwxy;
    v ^= v >> 16u;
    return vec4(v & 0xffffu) / 65535.0;
}

vec3 onFace(int face, vec2 at) {
    float side = (face & 1) == 0 ? 1.0 : -1.0;
    if (face < 2) return vec3(side, at);
    if (face < 4) return vec3(at.x, side, at.y);
    return vec3(at, side);
}

// The sky is a cube. At most one star per square cell, kept away from the edges so none is cut off.
vec4 layer(vec3 direction, int face, vec2 at, float cellPx, uint index, float brightness) {
    float cells = 1000.0 / cellPx;  // about the distance in pixels to an ordinary view
    vec2 p = (at + 1.0) * cells;
    uvec2 cell = uvec2(p);
    vec4 r = random(cell, index + 64u * uint(face)), s = random(cell, index + 17u + 64u * uint(face));
    if (s.x > 0.6) return vec4(0.0);
    vec2 star = (vec2(cell) + mix(vec2(0.15), vec2(0.85), r.xy)) / cells - 1.0;
    float offset = distance(direction, normalize(onFace(face, star))) * uEyePx / mix(0.6, 1.1, s.y);
    vec3 tint = mix(vec3(1.0, 0.82, 0.65), vec3(0.7, 0.82, 1.0), r.z);
    return vec4(tint, brightness * mix(0.35, 1.0, r.w * r.w) * exp(-offset * offset));
}

void main() {
    vec3 ray = normalize(mat3(uAxes) * vec3(gl_FragCoord.xy / uScale - 0.5 * uViewSize, -uEyePx));
    vec3 size = abs(ray);
    int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
    int face = 2 * axis + (ray[axis] > 0.0 ? 0 : 1);
    vec2 at = (axis == 0 ? ray.yz : axis == 1 ? ray.xz : ray.xy) / size[axis];
    vec4 best = vec4(0.0);  // dim enough never to bloom or pass for a body
    vec4 layers[3] = vec4[](layer(ray, face, at, 29.0, 1u, 0.45), layer(ray, face, at, 67.0, 2u, 0.7), layer(ray, face, at, 151.0, 3u, 0.95));
    for (int i = 0; i < 3; ++i) if (layers[i].a > best.a) best = layers[i];
    FragColor = best;
}
