#version 450

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(push_constant) uniform PostProcessParams {
    layout(offset = 48) vec4 gradeParams;
    vec4 whiteBalance;
    vec4 colorFilter;
    vec4 vignetteParams;
};

layout(location = 0) in vec2 vTexCoord;
layout(location = 1) in vec4 vColor;
layout(location = 0) out vec4 fragColor;

vec3 LinearToLogC(vec3 x)
{
    return 0.244161 * log2(5.555556 * max(x, vec3(0.0)) + 0.047996) * 0.30103 + 0.386036;
}

vec3 LogCToLinear(vec3 x)
{
    return (pow(vec3(10.0), (x - 0.386036) / 0.244161) - 0.047996) / 5.555556;
}

vec3 BalanceWhite(vec3 color, vec3 coefficients)
{
    vec3 lms = vec3(dot(vec3(0.390405, 0.549941, 0.00892632), color),
                    dot(vec3(0.0708416, 0.963172, 0.00135775), color),
                    dot(vec3(0.0231082, 0.128021, 0.936245), color));
    lms *= coefficients;
    return vec3(dot(vec3(2.85847, -1.62879, -0.0248910), lms),
                dot(vec3(-0.210182, 1.15820, 0.000324281), lms),
                dot(vec3(-0.0418120, -0.118169, 1.06867), lms));
}

vec3 ShiftHue(vec3 color, float angle)
{
    vec3 axis = vec3(0.57735027);
    float cosAngle = cos(angle);
    return color * cosAngle + cross(axis, color) * sin(angle) + axis * dot(axis, color) * (1.0 - cosAngle);
}

vec3 SampleScene(vec2 uv, float aberration)
{
    if (aberration <= 0.0)
    {
        return texture(texture0, uv).rgb;
    }
    vec2 coords = 2.0 * uv - 1.0;
    vec2 stepUv = -coords * dot(coords, coords) * aberration / 3.0;
    return vec3(texture(texture0, uv).r, texture(texture0, uv + stepUv).g, texture(texture0, uv + stepUv * 2.0).b);
}

vec3 PostProcess(vec2 uv)
{
    vec3 color = pow(max(SampleScene(uv, whiteBalance.w), vec3(0.0)), vec3(2.2));

    color = BalanceWhite(color * gradeParams.x, whiteBalance.rgb);
    if (gradeParams.y != 1.0)
    {
        color = LogCToLinear((LinearToLogC(color) - 0.4135884) * gradeParams.y + 0.4135884);
    }
    color = max(color * colorFilter.rgb, vec3(0.0));
    if (gradeParams.w != 0.0)
    {
        color = max(ShiftHue(color, gradeParams.w), vec3(0.0));
    }
    float luma = dot(color, vec3(0.2126729, 0.7151522, 0.0721750));
    color = max(vec3(luma) + (color - vec3(luma)) * gradeParams.z, vec3(0.0));

    vec2 offset = abs(uv - 0.5) * vignetteParams.w;
    float vignette = pow(clamp(1.0 - dot(offset, offset), 0.0001, 1.0), colorFilter.w);
    color *= mix(vignetteParams.rgb, vec3(1.0), vignette);
    return clamp(pow(color, vec3(1.0 / 2.2)), 0.0, 1.0);
}

void main()
{
    fragColor = vec4(PostProcess(clamp(vTexCoord, 0.0, 1.0)), 1.0);
}
