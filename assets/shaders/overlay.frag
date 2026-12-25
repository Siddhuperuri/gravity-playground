#version 330 core
in vec2 vUnit;
flat in float vHalfSizePx;
flat in float vRadiusPx;
flat in int vKind;
flat in vec4 vColor;
flat in float vParam;
uniform sampler2D uNoise;  // random values, repeating
out vec4 FragColor;  // premultiplied: alpha 0 adds light, alpha 1 replaces what is behind

float gaussian(float x) { return exp(-x * x); }

float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return texture(uNoise, (i + u + 0.5) / vec2(textureSize(uNoise, 0))).r;  // blends the four nearest values
}

float cloud(vec2 p) {
    float sum = 0.0, weight = 0.5;
    int octaves = vHalfSizePx < 120.0 ? 3 : 5;  // on small clouds the finer ones are about a pixel wide
    for (int i = 0; i < octaves; ++i) {
        sum += weight * noise(p);
        p = p * 2.03 + 17.0;
        weight *= 0.5;
    }
    return sum + 0.5 * (2.0 * weight - 0.03125);  // the average of what was left out, to keep the brightness
}

vec4 nebula() {
    if (dot(vUnit, vUnit) >= 1.0) return vec4(0.0);
    float falloff = pow(max(1.0 - length(vUnit), 0.0), 1.5);
    vec2 p = vUnit * 2.5 + vParam;
    vec2 warp = vec2(cloud(p + 3.1), cloud(p + 9.7));
    float hydrogen = smoothstep(0.35, 0.85, cloud(p + 1.8 * warp));          // the preset's colour
    float oxygen = smoothstep(0.4, 0.9, cloud(p * 1.3 - 1.5 * warp + 30.0));  // blue-green
    float dust = smoothstep(0.45, 0.75, cloud(p * 1.9 + warp + 60.0));        // dark lanes
    vec3 light = vColor.rgb * hydrogen * 0.9 + vec3(0.25, 0.55, 0.75) * oxygen * 0.7;
    light += vec3(0.9, 0.8, 0.85) * pow(max(1.0 - length(vUnit) * 1.6, 0.0), 3.0) * 0.5;
    return vec4(1.6 * light * falloff * (1.0 - 0.6 * dust), 0.0);
}

vec4 cometTail() {
    float x = vUnit.x;
    float along = clamp(x, 0.0, 1.0);
    float start = smoothstep(0.0, 0.02, x);
    float ion = gaussian(vUnit.y / (0.008 + 0.025 * along)) * pow(1.0 - along, 1.2) * start;
    float dustCentre = vParam * along * along;
    float dust = gaussian((vUnit.y - dustCentre) / (0.012 + 0.11 * along)) * pow(1.0 - along, 2.0) * start;
    float comaPx = max(3.0 * vRadiusPx, 0.03 * vHalfSizePx);
    float coma = exp(-length(vUnit) * vHalfSizePx / comaPx) * (1.0 - smoothstep(0.7, 1.0, length(vUnit)));
    vec3 light = vec3(0.35, 0.6, 1.0) * ion * 0.9 + vec3(1.0, 0.88, 0.65) * dust * 0.55 + vColor.rgb * coma;
    return vec4(light, 0.0);
}

vec4 pulsarBeams() {
    float along = abs(vUnit.x);
    float widthPx = 0.5 * vRadiusPx + 0.1 * along * vHalfSizePx;
    float beam = gaussian(vUnit.y * vHalfSizePx / widthPx) * pow(1.0 - along, 1.5);
    beam *= smoothstep(0.0, vRadiusPx / vHalfSizePx, along);
    return vec4(vColor.rgb * beam * 1.6, 0.0);
}

// Lines of a dipole: r = L sin^2(theta), with the magnetic axis along local x.
vec4 magneticField() {
    vec2 px = vUnit * vHalfSizePx;
    float r = max(length(px), 1e-3);
    float s2 = max((px.y * px.y) / (r * r), 1e-3);
    float shell = r / s2;                                      // the L of the line through this point
    float gradient = sqrt(1.0 + 4.0 * (1.0 - s2) / s2) / s2;  // turns a difference in L into pixels
    float widthPx = max(0.06 * vRadiusPx, 1.0);
    float lines = 0.0;
    for (int i = 0; i < 4; ++i) {
        float target = vRadiusPx * (2.2 + 2.2 * float(i));
        lines += gaussian((shell - target) / (gradient * widthPx)) * (1.0 - 0.17 * float(i));
    }
    // No drawn line passes this close to the axis outside the body; without this the maths leaves a spike.
    lines *= smoothstep(0.03, 0.1, s2);
    float haze = 0.12 * exp(-r / (2.5 * vRadiusPx));
    return vec4(vColor.rgb * (lines * 0.9 + haze) * smoothstep(0.9, 1.1, r / vRadiusPx), 0.0);
}

vec4 blackHole() {
    float r = length(vUnit) * vHalfSizePx;
    float ringRadius = 1.5 * vRadiusPx;  // the photon sphere lies at 1.5 Schwarzschild radii
    float ring = gaussian((r - ringRadius) / max(0.07 * vRadiusPx, 1.0));
    float halo = r > ringRadius ? exp(-(r - ringRadius) / (0.6 * vRadiusPx)) : 0.0;
    float horizon = 1.0 - smoothstep(vRadiusPx - 0.5, vRadiusPx + 0.5, r);
    float shadow = max(horizon, 0.85 * (1.0 - smoothstep(vRadiusPx, ringRadius, r)));
    return vec4(vColor.rgb * (ring * 4.0 + halo * 0.35) * (1.0 - horizon), shadow);
}

void main() {
    vec4 result;
    if (vKind == 0) result = nebula();
    else if (vKind == 1) result = cometTail();
    else if (vKind == 2) result = pulsarBeams();
    else if (vKind == 3) result = magneticField();
    else result = blackHole();
    FragColor = result * vColor.a;
}
