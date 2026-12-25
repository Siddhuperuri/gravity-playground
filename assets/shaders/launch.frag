#version 330 core
// The sky behind the opening animation, and very faintly behind the panels: stars, dust and a singularity that bends both.
uniform vec2 uSize;    // pixels
uniform vec2 uCentre;  // of the singularity, in pixels from the bottom left
uniform float uUnit;   // pixels: a quarter of the shorter side
uniform float uTime;   // s
uniform float uForm;   // 0: only sky, 1: the singularity is complete
uniform float uPulse;  // 0 to 1, with the heartbeat
uniform float uSky;    // brightness of stars and dust
out vec4 FragColor;

float hash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
// Turned between the layers and bent by itself, or its grid would show.
float layers(vec2 p) {
    const mat2 turn = mat2(1.6, 1.2, -1.2, 1.6);
    float sum = 0.5 * noise(p);
    p = turn * p + 7.0;
    sum += 0.27 * noise(p);
    p = turn * p + 19.0;
    return sum + 0.15 * noise(p) + 0.08 * noise(turn * p);
}
float dust(vec2 p) { return layers(p + 1.3 * vec2(noise(p * 0.9 + 31.0), noise(p * 0.9 - 17.0))); }

vec3 stars(vec2 p, float cells, float seed) {
    vec2 at = p * cells, cell = floor(at);
    float r = hash(cell + seed);
    if (r > 0.34) return vec3(0.0);
    vec2 place = 0.2 + 0.6 * vec2(hash(cell + seed + 3.1), hash(cell + seed + 9.7));
    float away = length(at - cell - place) * uUnit / cells;  // pixels
    float bright = 0.25 + 2.2 * r * r * 8.0, twinkle = 0.85 + 0.15 * sin(uTime * (1.0 + 3.0 * r) + 40.0 * r);
    return mix(vec3(0.65, 0.82, 1.0), vec3(1.0, 0.86, 0.7), hash(cell + 5.0)) * bright * twinkle * exp(-0.9 * away * away);
}

void main() {
    vec2 p = (gl_FragCoord.xy - uCentre) / uUnit;
    float r = max(length(p), 1e-3), hole = 0.36 * uForm;
    vec2 seen = p * (1.0 - uForm * 0.42 / (r * r + 0.1));  // light passes the singularity on a bent path

    vec3 color = vec3(0.012, 0.018, 0.036);
    float cloud = dust(seen * 0.55 + vec2(0.012 * uTime, 3.0)), veil = dust(seen * 0.8 - vec2(5.0, 0.009 * uTime));
    color += uSky * (vec3(0.10, 0.055, 0.22) * smoothstep(0.42, 0.95, cloud) + vec3(0.0, 0.10, 0.15) * smoothstep(0.5, 1.0, veil));
    vec2 drift = vec2(uTime, 0.35 * uTime);
    color += uSky * (0.35 * stars(seen + 0.006 * drift, 9.0, 1.0) + 0.6 * stars(seen + 0.012 * drift, 5.0, 23.0) + stars(seen + 0.022 * drift, 2.4, 51.0));

    if (uForm > 0.001) {
        // The disc lies tilted, so its far side shows bent up over the hole.
        float tilt = -0.32;
        vec2 q = mat2(cos(tilt), sin(tilt), -sin(tilt), cos(tilt)) * p;
        float rho = length(vec2(q.x, q.y / 0.24)), inner = 0.62, outer = 0.8 + 1.5 * uForm;
        float angle = atan(q.y / 0.24, q.x), turn = angle - 2.6 * uTime / pow(max(rho, 0.3), 1.5);
        float streaks = 0.35 + 0.95 * noise(vec2(rho * 9.0, 2.0 * cos(turn) + 11.0)) * noise(vec2(rho * 21.0, 3.0 * sin(turn) + 5.0)) * 2.0;
        float band = smoothstep(inner, inner + 0.16, rho) * pow(smoothstep(outer, inner, rho), 1.4);
        float approach = 1.0 - 0.62 * q.x / max(rho, 0.3);  // the side that comes towards us is brighter
        float behind = q.y > 0.0 ? smoothstep(hole * 0.98, hole * 1.06, r) : 1.0;
        vec3 heat = mix(vec3(1.0, 0.66, 0.24), vec3(0.16, 0.72, 0.95), smoothstep(inner, outer * 0.8, rho));
        color *= smoothstep(hole * 0.96, hole * 1.04, r);
        color += 1.25 * uForm * band * streaks * approach * behind * heat;
        float arch = exp(-pow((r - hole * 1.42) / 0.055, 2.0)) * (0.35 + 0.65 * smoothstep(-0.25, 0.35, q.y)) * (1.0 - 0.4 * q.x);
        color += uForm * vec3(1.0, 0.62, 0.26) * arch * (0.75 + 0.35 * noise(vec2(6.0 * angle, 2.0 * uTime)));
        float ring = exp(-pow((r - hole * 1.07) / 0.014, 2.0));
        color += uForm * vec3(1.0, 0.9, 0.72) * ring * (0.9 + 0.8 * uPulse);
        color += uForm * (0.05 + 0.13 * uPulse) * vec3(0.95, 0.55, 0.28) / (0.35 + 3.0 * r * r);
    }
    color = 1.0 - exp(-1.35 * color);
    color += (hash(gl_FragCoord.xy + fract(uTime)) - 0.5) / 255.0;  // hides steps in the dark gradients
    FragColor = vec4(color, 1.0);
}
