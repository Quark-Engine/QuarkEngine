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

void main()
{
    if (meshTransform.objectSpaceTransform != 0) {
        mat4 activeMvp = (meshTransform.useInstanceBuffer != 0)
            ? instances[gl_InstanceIndex].modelViewProjection
            : meshTransform.modelViewProjection;
        mat4 activeModel = (meshTransform.useInstanceBuffer != 0)
            ? instances[gl_InstanceIndex].model
            : meshTransform.model;
        gl_Position = activeMvp * aPosition;
        vNormal = normalize(mat3(activeModel) * aNormal.xyz);
    } else {
        gl_Position = aPosition;
        vNormal = normalize(aNormal.xyz);
    }
}
