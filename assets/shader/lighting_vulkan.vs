#version 450

#define QUARK_VULKAN_GPU_MESH_TRANSFORM 1

layout(location = 0) in vec4 aPosition;
layout(location = 1) in vec2 aTexCoord0;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec4 aNormal;
layout(location = 4) in vec4 aWorldPosition;
layout(location = 5) in vec4 aTangent;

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
    int toneMapping;
    int _padding;
    vec4 uvParams;
    vec4 emissionParams;
    vec4 pbrParams;
    vec4 fogPlane;
    vec3 fogParams;
    uint fogColor;
} meshTransform;

layout(location = 0) out vec2 fragTexCoord;
layout(location = 1) out vec4 fragColor;
layout(location = 2) out vec3 fragNormal;
layout(location = 3) out vec3 fragPosition;
layout(location = 4) out vec3 fragTangent;

vec2 ApplyUvParams(vec2 texCoord, vec3 localPosition, vec3 localNormal, mat4 activeModel, vec4 params)
{
    if (params.z < 0.5)
    {
        return texCoord;
    }

    vec3 scale = vec3(length(activeModel[0].xyz), length(activeModel[1].xyz), length(activeModel[2].xyz));
    if (params.z < 1.5)
    {
        return texCoord * params.xy * scale.xy;
    }

    vec3 axisWeight = abs(localNormal);
    vec2 projected;
    if (axisWeight.y > axisWeight.x && axisWeight.y > axisWeight.z)
    {
        projected = vec2(localPosition.x * scale.x, localPosition.z * scale.z);
    }
    else if (axisWeight.x > axisWeight.z)
    {
        projected = vec2(localPosition.z * scale.z, localPosition.y * scale.y);
    }
    else
    {
        projected = vec2(localPosition.x * scale.x, localPosition.y * scale.y);
    }
    return projected * params.xy;
}

void main()
{
    fragTexCoord = aTexCoord0;
    if (meshTransform.objectSpaceTransform != 0) {
        mat4 activeMvp = (meshTransform.useInstanceBuffer != 0)
            ? instances[gl_InstanceIndex].modelViewProjection
            : meshTransform.modelViewProjection;
        mat4 activeModel = (meshTransform.useInstanceBuffer != 0)
            ? instances[gl_InstanceIndex].model
            : meshTransform.model;

        fragTexCoord = ApplyUvParams(aTexCoord0, aPosition.xyz, aNormal.xyz, activeModel, meshTransform.uvParams);
        gl_Position  = activeMvp * aPosition;
        fragColor    = aColor * meshTransform.materialColor;
        mat3 activeNormal = transpose(inverse(mat3(activeModel)));
        fragNormal   = normalize(activeNormal * aNormal.xyz);
        fragPosition = (activeModel * aPosition).xyz;
        fragTangent  = normalize(activeNormal * aTangent.xyz);
    } else {
        gl_Position  = aPosition;
        fragColor    = aColor;
        fragNormal   = normalize(aNormal.xyz);
        fragPosition = aWorldPosition.xyz;
        fragTangent  = normalize(aTangent.xyz);
    }
}
