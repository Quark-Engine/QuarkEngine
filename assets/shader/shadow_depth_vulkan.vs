#version 450

#define QUARK_VULKAN_GPU_MESH_TRANSFORM 1

layout(location = 0) in vec4 aPosition;
layout(location = 3) in vec4 aNormal;

struct InstanceTransform {
    mat4 modelViewProjection;
    mat4 model;
};

layout(std430, set = 0, binding = 11) readonly buffer InstanceTransforms {
    InstanceTransform instances[];
};

layout(push_constant) uniform MeshTransform {
    mat4 modelViewProjection;
    mat4 model;
    vec4 materialColor;
    int objectSpaceTransform;
    int useInstanceBuffer;
    int _padding1;
    int _padding2;
} meshTransform;

layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec3 vFaceClip;
layout(location = 2) out float vPointFace;

#define POINT_SHADOW_FACE_CODE 10
#define POINT_SHADOW_GRID vec2(3.0, 2.0)

vec4 ApplyPointShadowFace(vec4 clip)
{
    int face = int(floor(meshTransform.materialColor.r * 255.0 + 0.5)) - POINT_SHADOW_FACE_CODE;
    vFaceClip = clip.xyw;
    vPointFace = 0.0;
    if (face >= 0 && face < 6)
    {
        vec2 cell = vec2(float(face % 3), float(face / 3));
        clip.xy = clip.xy / POINT_SHADOW_GRID + ((2.0 * cell + 1.0) / POINT_SHADOW_GRID - 1.0) * clip.w;
        vPointFace = 1.0;
    }
    else if (face == 6)
    {
        vPointFace = 2.0;
    }
    return clip;
}

void main()
{
    if (meshTransform.objectSpaceTransform != 0) {
        mat4 activeMvp = (meshTransform.useInstanceBuffer != 0)
            ? instances[gl_InstanceIndex].modelViewProjection
            : meshTransform.modelViewProjection;
        mat4 activeModel = (meshTransform.useInstanceBuffer != 0)
            ? instances[gl_InstanceIndex].model
            : meshTransform.model;
        gl_Position = ApplyPointShadowFace(activeMvp * aPosition);
        vNormal = normalize(mat3(activeModel) * aNormal.xyz);
    } else {
        gl_Position = ApplyPointShadowFace(aPosition);
        vNormal = normalize(aNormal.xyz);
    }
}
