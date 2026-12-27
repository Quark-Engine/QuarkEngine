#version 450

#define SHADOW_DEPTH_RANGE 1000.0
#define SHADOW_NEAR_PLANE 0.1

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vFaceClip;
layout(location = 2) in float vPointFace;

layout(location = 0) out vec4 finalColor;

vec3 packDepth24(float value)
{
    value = clamp(value, 0.0, 0.99999);
    vec3 enc = fract(value * vec3(1.0, 255.0, 65025.0));
    enc -= enc.yzz * vec3(1.0 / 255.0, 1.0 / 255.0, 0.0);
    return enc;
}

void main()
{
    bool directional = vPointFace > 1.5;
    if (vPointFace > 0.5 && !directional && (abs(vFaceClip.x) > vFaceClip.z || abs(vFaceClip.y) > vFaceClip.z))
    {
        discard;
    }
    float viewDepth = directional
        ? mix(SHADOW_NEAR_PLANE, SHADOW_DEPTH_RANGE, gl_FragCoord.z)
        : 1.0 / gl_FragCoord.w;
    float linearDepth = viewDepth / SHADOW_DEPTH_RANGE;
    finalColor = vec4(packDepth24(linearDepth), 1.0);
}
