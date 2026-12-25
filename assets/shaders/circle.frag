#version 330 core
in vec2 vLocalPos;
flat in vec4 vColor;
flat in float vGlow;
out vec4 FragColor;

void main() {
    float d = length(vLocalPos);
    float aa = 0.5 * fwidth(d);
    float coverage = 1.0 - smoothstep(1.0 - aa, 1.0 + aa, d);

    float facing = sqrt(max(1.0 - d * d, 0.0));  // 1 at the centre, 0 at the limb
    vec3 lit = vColor.rgb * mix(0.55, 1.0, facing);
    vec3 emission = vColor.rgb * vGlow;
    FragColor = vec4(lit + emission, vColor.a * coverage);
}
