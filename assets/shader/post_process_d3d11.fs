cbuffer Params : register(b0)
{
    float4 gradeParams;
    float4 whiteBalance;
    float4 colorFilter;
    float4 vignetteParams;
};

Texture2D textureMap : register(t0);
SamplerState textureSampler : register(s0);

struct PSInput
{
    float4 position : SV_POSITION;
    float2 texCoord : TEXCOORD0;
    float4 color    : COLOR;
};

float3 LinearToLogC(float3 x)
{
    return 0.244161 * log2(5.555556 * max(x, float3(0.0, 0.0, 0.0)) + 0.047996) * 0.30103 + 0.386036;
}

float3 LogCToLinear(float3 x)
{
    return (pow(float3(10.0, 10.0, 10.0), (x - 0.386036) / 0.244161) - 0.047996) / 5.555556;
}

float3 BalanceWhite(float3 color, float3 coefficients)
{
    float3 lms = float3(dot(float3(0.390405, 0.549941, 0.00892632), color),
                    dot(float3(0.0708416, 0.963172, 0.00135775), color),
                    dot(float3(0.0231082, 0.128021, 0.936245), color));
    lms *= coefficients;
    return float3(dot(float3(2.85847, -1.62879, -0.0248910), lms),
                dot(float3(-0.210182, 1.15820, 0.000324281), lms),
                dot(float3(-0.0418120, -0.118169, 1.06867), lms));
}

float3 ShiftHue(float3 color, float angle)
{
    float3 axis = float3(0.57735027, 0.57735027, 0.57735027);
    float cosAngle = cos(angle);
    return color * cosAngle + cross(axis, color) * sin(angle) + axis * dot(axis, color) * (1.0 - cosAngle);
}

float3 SampleScene(float2 uv, float aberration)
{
    if (aberration <= 0.0)
    {
        return textureMap.Sample(textureSampler, uv).rgb;
    }
    float2 coords = 2.0 * uv - 1.0;
    float2 stepUv = -coords * dot(coords, coords) * aberration / 3.0;
    return float3(textureMap.Sample(textureSampler, uv).r, textureMap.Sample(textureSampler, uv + stepUv).g, textureMap.Sample(textureSampler, uv + stepUv * 2.0).b);
}

float3 PostProcess(float2 uv)
{
    float3 color = pow(max(SampleScene(uv, whiteBalance.w), float3(0.0, 0.0, 0.0)), float3(2.2, 2.2, 2.2));

    color = BalanceWhite(color * gradeParams.x, whiteBalance.rgb);
    if (gradeParams.y != 1.0)
    {
        color = LogCToLinear((LinearToLogC(color) - 0.4135884) * gradeParams.y + 0.4135884);
    }
    color = max(color * colorFilter.rgb, float3(0.0, 0.0, 0.0));
    if (gradeParams.w != 0.0)
    {
        color = max(ShiftHue(color, gradeParams.w), float3(0.0, 0.0, 0.0));
    }
    float luma = dot(color, float3(0.2126729, 0.7151522, 0.0721750));
    color = max(float3(luma, luma, luma) + (color - float3(luma, luma, luma)) * gradeParams.z, float3(0.0, 0.0, 0.0));

    float2 offset = abs(uv - 0.5) * vignetteParams.w;
    float vignette = pow(clamp(1.0 - dot(offset, offset), 0.0001, 1.0), colorFilter.w);
    color *= lerp(vignetteParams.rgb, float3(1.0, 1.0, 1.0), vignette);
    return clamp(pow(color, float3(1.0 / 2.2, 1.0 / 2.2, 1.0 / 2.2)), 0.0, 1.0);
}

float4 main(PSInput input) : SV_TARGET
{
    return float4(PostProcess(saturate(input.texCoord)), 1.0);
}
