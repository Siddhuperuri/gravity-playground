#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vTexCoord;

uniform sampler2D uBaseColorMap;
uniform vec4 uBaseColorFactor;
uniform float uTextureBias;
uniform int uAlphaMode;  // AlphaMode: 0 opaque, 1 mask, 2 blend
uniform float uAlphaCutoff;
uniform bool uIsEmissive;
uniform float uGlowIntensity;
uniform float uLightIntensity;
uniform vec4 uTint;  // colour and how much of it
uniform float uEmission;
uniform vec3 uPrimaryLightPos;
uniform int uBlockerCount;
uniform vec4 uBlockers[8];  // centre and radius of bodies that may stand before the star

out vec4 FragColor;

const float AMBIENT = 0.08;

void main() {
    vec4 baseColor = texture(uBaseColorMap, vTexCoord, uTextureBias) * uBaseColorFactor;
    if (uAlphaMode == 0) baseColor.a = 1.0;
    if (uAlphaMode == 1) {
        if (baseColor.a < uAlphaCutoff) discard;
        baseColor.a = 1.0;
    }
    baseColor.rgb = mix(baseColor.rgb, dot(baseColor.rgb, vec3(0.2126, 0.7152, 0.0722)) * uTint.rgb, uTint.a);
    if (uIsEmissive) {
        FragColor = vec4(baseColor.rgb * uGlowIntensity, baseColor.a);
        return;
    }
    vec3 normal = normalize(vNormal);
    if (!gl_FrontFacing) normal = -normal;
    vec3 toLight = normalize(uPrimaryLightPos - vWorldPos);
    float diffuse = max(dot(normal, toLight), 0.0);
    // Rings are a cloud of particles, which scatter light whatever angle the sheet has to the star.
    if (uAlphaMode == 2) diffuse = max(diffuse, 0.7);
    for (int i = 0; i < uBlockerCount; ++i) {
        vec3 offset = uBlockers[i].xyz - vWorldPos;
        float ahead = dot(offset, toLight), radius = uBlockers[i].w;
        if (ahead > 0.0) diffuse *= smoothstep(0.9 * radius, 1.1 * radius, length(offset - ahead * toLight));
    }
    FragColor = vec4(baseColor.rgb * (AMBIENT + (1.0 - AMBIENT) * diffuse * uLightIntensity + uEmission), baseColor.a);
}
