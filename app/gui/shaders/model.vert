// Wizard 3D model, vertex stage (plan/features/0074 phase 2, S3; ADR-0497: baked by
// tools/shaderbake for SPIR-V 1.0, GLSL 100 es / 120 / 150, HLSL 50, MSL 12).
// Positions and normals are already in model space (gltf_model.h), so one matrix suffices.
// No integer attributes (GLSL 100 es / 120 have none).
#version 440

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;

layout(location = 0) out vec3 vPosition;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec2 vUv;

// model_view.cpp writes this block (std140, vec4 / mat4 members only).
layout(std140, binding = 0) uniform Frame {
    mat4 mvp;      // clipSpaceCorr * projection * view
    vec4 eye;      // xyz: eye position, model space
    vec4 lightDir; // xyz: unit vector towards the light
    vec4 params;   // x: ambient, y: specular strength, z: shininess
} frame;

out gl_PerVertex { vec4 gl_Position; };

void main()
{
    vPosition = position;
    vNormal = normal;
    vUv = uv;
    gl_Position = frame.mvp * vec4(position, 1.0);
}
