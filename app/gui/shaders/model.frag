// Wizard 3D model, fragment stage (plan/features/0074 phase 2, S3): one Blinn-Phong light plus
// ambient, the material's base colour (linear factor times the optional sRGB base-colour texture,
// plan decision D9) and the highlight colour of the view file's nodes. Lighting is done in linear
// space; the output is sRGB-encoded for the RGBA8 target of QQuickRhiItem.
#version 440

layout(location = 0) in vec3 vPosition;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vUv;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform Frame {
    mat4 mvp;
    vec4 eye;
    vec4 lightDir;
    vec4 params;
} frame;

// One block per draw range (dynamic offset).
layout(std140, binding = 1) uniform Range {
    vec4 baseColor; // linear RGBA factor
    vec4 highlight; // rgb: sRGB highlight colour, a: 1 when the range is highlighted, else 0
    vec4 flags;     // x: 1 when the material has a base-colour texture
} range;

layout(binding = 2) uniform sampler2D baseTexture;

void main()
{
    vec3 base = range.baseColor.rgb;
    if (range.flags.x > 0.5) {
        base *= pow(texture(baseTexture, vUv).rgb, vec3(2.2));
    }
    base = mix(base, pow(range.highlight.rgb, vec3(2.2)), range.highlight.a);

    vec3 n = normalize(vNormal);
    vec3 v = normalize(frame.eye.xyz - vPosition);
    if (dot(n, v) < 0.0) {
        n = -n; // back faces of double-sided or open CAD surfaces
    }
    vec3 l = normalize(frame.lightDir.xyz);
    float diffuse = max(dot(n, l), 0.0);
    vec3 h = normalize(l + v);
    float specular = pow(max(dot(n, h), 0.0), frame.params.z) * frame.params.y;
    vec3 color = base * (frame.params.x + (1.0 - frame.params.x) * diffuse) + vec3(specular);
    fragColor = vec4(pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
