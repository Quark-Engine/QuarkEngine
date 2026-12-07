cbuffer ShadowParams : register(b0)
{
    float4x4 mvp;
    float4x4 normalMatrix;
    int useInstancing;
    int instanceBase;
    int2 _padInst;
};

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
    output.position = mul(activeMvp, input.aPosition);
    output.vNormal  = normalize(mul((float3x3)activeNormal, input.aNormal.xyz));
    return output;
}
