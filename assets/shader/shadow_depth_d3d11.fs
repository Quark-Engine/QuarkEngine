#define SHADOW_DEPTH_RANGE 1000.0
#define SHADOW_NEAR_PLANE 0.1

struct PSInput
{
    float4 position : SV_POSITION;
    float3 vNormal  : NORMAL;
    float3 faceClip : TEXCOORD1;
    float pointFace : TEXCOORD2;
};

float3 packDepth24(float value)
{
    value = clamp(value, 0.0, 0.99999);
    float3 enc = frac(value * float3(1.0, 255.0, 65025.0));
    enc -= enc.yzz * float3(1.0 / 255.0, 1.0 / 255.0, 0.0);
    return enc;
}

float4 main(PSInput input) : SV_TARGET
{
    bool directional = input.pointFace > 1.5;
    if (input.pointFace > 0.5 && !directional && (abs(input.faceClip.x) > input.faceClip.z || abs(input.faceClip.y) > input.faceClip.z))
    {
        discard;
    }
    float viewDepth = directional
        ? lerp(SHADOW_NEAR_PLANE, SHADOW_DEPTH_RANGE, input.position.z)
        : input.position.w;
    float linearDepth = viewDepth / SHADOW_DEPTH_RANGE;
    return float4(packDepth24(linearDepth), 1.0);
}
