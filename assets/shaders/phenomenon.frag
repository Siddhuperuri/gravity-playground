#version 330 core
// Procedural visual approximation: shapes chosen to look right, not simulated.
in vec2 vUnit;
uniform int uType;  // matches PhenomenonType
uniform float uProgress;
uniform vec4 uColor;
uniform float uIntensity;
out vec4 FragColor;  // blended additively

float gaussian(float x) { return exp(-x * x); }

// Shells that sweep outward and slow down, uneven like real ejecta.
vec3 explosion(float r, float angle, bool hyper) {
    float front = 0.92 * pow(uProgress, 0.55), fade = pow(1.0 - uProgress, 1.5);
    float ragged = 1.0 + 0.02 * sin(3.0 * angle + 2.0) + 0.012 * sin(7.0 * angle) + 0.006 * sin(16.0 * angle + 1.0);
    float x = r / ragged;
    float width = 0.012 + 0.05 * uProgress;
    float shock = gaussian((x - front) / (0.5 * width));
    float middle = gaussian((x - 0.8 * front) / width);
    float inner = gaussian((x - 0.58 * front) / (1.6 * width));
    float knots = 0.75 + 0.25 * sin(13.0 * angle + 9.0 * x) * sin(5.0 * angle - 4.0 * x);  // clumps in the gas
    middle *= knots;
    inner *= knots;
    float gas = 0.18 * smoothstep(front, 0.0, x);
    float flash = exp(-r / 0.06) * exp(-7.0 * uProgress) * 6.0;
    vec3 light = uColor.rgb * middle + vec3(0.55, 0.8, 1.0) * shock * 0.8 + vec3(1.0, 0.35, 0.25) * inner * 0.7 +
                 uColor.rgb * gas + vec3(1.0, 0.95, 0.85) * flash;
    if (hyper) {  // and a pair of wide jets
        float along = abs(vUnit.x);
        light += uColor.rgb * gaussian(vUnit.y / (0.03 + 0.2 * along)) * (1.0 - smoothstep(0.7, 1.0, along / max(1.08 * front, 1e-3))) * 0.6;
    }
    return light * fade;
}

vec3 jets() {
    float along = abs(vUnit.x), front = min(3.0 * uProgress, 1.0);
    float cone = gaussian(vUnit.y / (0.012 + 0.09 * along));
    float core = gaussian(vUnit.y / (0.006 + 0.02 * along));
    float reach = (1.0 - smoothstep(0.85 * front, front + 1e-3, along)) * (1.0 - along);
    float flash = exp(-length(vUnit) / 0.05) * 2.0;
    return (uColor.rgb * cone * 0.5 * reach + vec3(1.0) * core * reach + uColor.rgb * flash) * pow(1.0 - uProgress, 1.2);
}

// Rings whose strength follows the four-lobed pattern of a quadrupole wave.
vec3 ripples(float r, float angle) {
    float front = 1.02 * uProgress, behind = front - r;
    float envelope = smoothstep(0.0, 0.03, behind) * exp(-3.0 * behind) * (1.0 - smoothstep(0.85, 1.0, r));
    float crest = pow(0.5 + 0.5 * cos(70.0 * behind), 3.0);
    return uColor.rgb * crest * envelope * (0.05 + 0.95 * abs(cos(2.0 * angle))) * (1.0 - 0.5 * uProgress);
}

void main() {
    float r = length(vUnit), angle = atan(vUnit.y, vUnit.x);
    vec3 light;
    if (uType <= 1) light = explosion(r, angle, uType == 1);
    else if (uType == 2) light = jets();
    else light = ripples(r, angle);
    FragColor = vec4(light * uIntensity * (1.0 - smoothstep(0.95, 1.0, r)), uColor.a);
}
