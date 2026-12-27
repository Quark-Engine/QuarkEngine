cbuffer ShadowParams : register(b0)
{
    float4x4 mvp;
    float4x4 normalMatrix;
    int useInstancing;
    int instanceBase;
    int2 _padInst;
    float4 colDiffuse;
};

#define POINT_SHADOW_FACE_CODE 10
static const float2 POINT_SHADOW_GRID = float2(3.0, 2.0);

struct InstanceTransform
{
    float4x4 model;
    float4x4 mvp;
    float4x4 normalMatrix;
};

StructuredBuffer<InstanceTransform> gInstances : register(t10);

struct VSInput
{
    float4 aPosition : POSITION;
    float4 aNormal   : NORMAL;
    uint instanceId  : SV_InstanceID;
};

struct VSOutput
{
    float4 position : SV_POSITION;
    float3 vNormal  : NORMAL;
    float3 faceClip : TEXCOORD1;
    float pointFace : TEXCOORD2;
};

VSOutput main(VSInput input)
{
    float4x4 activeMvp    = mvp;
    float4x4 activeNormal = normalMatrix;
    if (useInstancing != 0)
    {
        InstanceTransform inst = gInstances[instanceBase + input.instanceId];
        activeMvp    = inst.mvp;
        activeNormal = inst.normalMatrix;
    }

    VSOutput output;
    float4 clip = mul(activeMvp, input.aPosition);
    int face = (int)floor(colDiffuse.r * 255.0 + 0.5) - POINT_SHADOW_FACE_CODE;
    output.faceClip = clip.xyw;
    output.pointFace = 0.0;
    if (face >= 0 && face < 6)
    {
        float2 cell = float2((float)(face % 3), (float)(face / 3));
        clip.xy = clip.xy / POINT_SHADOW_GRID + ((2.0 * cell + 1.0) / POINT_SHADOW_GRID - 1.0) * clip.w;
        output.pointFace = 1.0;
    }
    else if (face == 6)
    {
        output.pointFace = 2.0;
    }
    output.position = clip;
    output.vNormal  = normalize(mul((float3x3)activeNormal, input.aNormal.xyz));
    return output;
}
