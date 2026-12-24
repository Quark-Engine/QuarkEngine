cbuffer Params : register(b0)
{
    float4 lightColor;
    float4 lightShape;
    float4 shadowTile;
};

Texture2D textureMap : register(t0);
SamplerState textureSampler : register(s0);

struct PSInput
{
    float4 position : SV_POSITION;
    float2 texCoord : TEXCOORD0;
    float4 color    : COLOR;
};

float InterleavedNoise(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}

float ReadShadow(float2 uv)
{
    float2 tap = clamp(uv, 0.003, 0.997);
    return textureMap.SampleLevel(textureSampler, shadowTile.xy + tap * shadowTile.z, 0.0).r;
}

float SampleShadow(float2 uv, float noise)
{
    static const int TAPS = 13;
    float2 ray = uv - 0.5;
    float2 across = float2(-ray.y, ray.x) / max(length(ray), 0.0001) * shadowTile.w;
    float spread = 0.0;
    float blockers = 0.0;
    for (int i = 0; i < TAPS; ++i)
    {
        float along = (float(i) + noise) / float(TAPS) * 2.0 - 1.0;
        along *= abs(along);
        float blocker = ReadShadow(uv + across * along);
        float blockerSpread = clamp(blocker * 2.0 - 1.0, 0.0, 1.0);
        float isBlocking = step(0.25, blocker) * step(abs(along), blockerSpread + 0.02);
        spread += blockerSpread * isBlocking;
        blockers += isBlocking;
    }
    across *= spread / max(blockers, 1.0);
    float shadow = 0.0;
    float total = 0.0;
    for (int j = 0; j < TAPS; ++j)
    {
        float along = (float(j) + noise) / float(TAPS) * 2.0 - 1.0;
        float weight = 1.0 - along * along;
        shadow += clamp(ReadShadow(uv + across * along) * 2.0, 0.0, 1.0) * weight;
        total += weight;
    }
    return 1.0 - shadow / total;
}

float4 ShadeLight(float2 uv, float2 pixel)
{
    float2 local = uv * 2.0 - 1.0;
    float distanceToLight = length(local);
    if (distanceToLight >= 1.0)
    {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
    float reach = clamp((1.0 - distanceToLight) / max(1.0 - lightShape.x, 0.0001), 0.0, 1.0);
    if (lightShape.w < 3.1415)
    {
        float angle = distanceToLight > 0.0001 ? acos(clamp(-local.y / distanceToLight, -1.0, 1.0)) : 0.0;
        reach *= clamp((lightShape.w - angle) / max(lightShape.w - lightShape.z, 0.0001), 0.0, 1.0);
    }
    float strength = pow(reach * reach * (3.0 - 2.0 * reach), lightShape.y);
    float2 noiseOffset = floor(lightColor.rg * 977.0 + shadowTile.xy * 331.0);
    float noise = InterleavedNoise(pixel + noiseOffset);
    if (lightColor.a > 0.0)
    {
        strength *= lerp(1.0, SampleShadow(uv, noise), lightColor.a);
    }
    float3 color = lightColor.rgb * strength;
    return float4(max(color + (noise - 0.5) / 255.0 * step(0.0001, color), float3(0.0, 0.0, 0.0)), 1.0);
}

float4 main(PSInput input) : SV_TARGET
{
    return ShadeLight(input.texCoord, input.position.xy);
}
