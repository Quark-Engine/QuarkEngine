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

float2 ReadShadow(float2 uv)
{
    float2 tap = clamp(uv, 0.003, 0.997);
    return textureMap.SampleLevel(textureSampler, shadowTile.xy + tap * shadowTile.z, 0.0).rg;
}

float FadeShadow(float opacity)
{
    return smoothstep(0.0, 0.5, opacity);
}

bool IsDirectional()
{
    return lightShape.w > 5.0;
}

float2 TapOffset(float2 across, float along, int index)
{
    if (!IsDirectional())
    {
        return across * along;
    }
    float angle = float(index) * 2.3999632;
    float cosine = cos(angle);
    float sine = sin(angle);
    return float2(across.x * cosine - across.y * sine, across.x * sine + across.y * cosine) * along;
}

float SampleShadow(float2 uv, float noise)
{
    static const int TAPS = 13;
    float2 ray = uv - 0.5;
    float2 across = float2(-ray.y, ray.x) / max(length(ray), 0.0001) * shadowTile.w;
    if (IsDirectional())
    {
        across = float2(cos(noise * 6.2831853), sin(noise * 6.2831853)) * shadowTile.w;
    }
    float spread = 0.0;
    float blockers = 0.0;
    for (int i = 0; i < TAPS; ++i)
    {
        float along = (float(i) + noise) / float(TAPS) * 2.0 - 1.0;
        along *= abs(along);
        float2 blocker = ReadShadow(uv + TapOffset(across, along, i));
        float blockerSpread = clamp(blocker.x * 2.0 - 1.0, 0.0, 1.0);
        float blocking = step(0.25, blocker.x) * step(abs(along), blockerSpread + 0.02) * FadeShadow(blocker.y);
        spread += blockerSpread * blocking;
        blockers += blocking;
    }
    across *= spread / max(blockers, 0.0001);
    float shadow = 0.0;
    float total = 0.0;
    for (int j = 0; j < TAPS; ++j)
    {
        float along = (float(j) + noise) / float(TAPS) * 2.0 - 1.0;
        float weight = 1.0 - along * along;
        float2 tap = ReadShadow(uv + TapOffset(across, along, j));
        shadow += clamp(tap.x * 2.0, 0.0, 1.0) * FadeShadow(tap.y) * weight;
        total += weight;
    }
    return 1.0 - shadow / total;
}

float LightStrength(float2 local)
{
    if (IsDirectional())
    {
        return 1.0;
    }
    float distanceToLight = length(local);
    if (distanceToLight >= 1.0)
    {
        return 0.0;
    }
    float reach = clamp((1.0 - distanceToLight) / max(1.0 - lightShape.x, 0.0001), 0.0, 1.0);
    if (lightShape.w < 3.1415)
    {
        float angle = distanceToLight > 0.0001 ? acos(clamp(-local.y / distanceToLight, -1.0, 1.0)) : 0.0;
        reach *= clamp((lightShape.w - angle) / max(lightShape.w - lightShape.z, 0.0001), 0.0, 1.0);
    }
    return pow(reach * reach * (3.0 - 2.0 * reach), lightShape.y);
}

float4 ShadeLight(float2 uv, float2 pixel)
{
    float strength = LightStrength(uv * 2.0 - 1.0);
    if (strength <= 0.0)
    {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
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
