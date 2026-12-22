#version 450

layout(set = 0, binding = 4) uniform LightsBlock {
    vec4 ambient;
    vec4 postParams;
};

layout(push_constant) uniform MeshTransform {
    layout(offset = 152) int toneMapping;
} meshTransform;

layout(location = 0) in vec3 fragDir;
layout(location = 0) out vec4 finalColor;

vec3 ACESFilm(vec3 x)
{
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 NeutralCurve(vec3 x)
{
    const float a = 0.2;
    const float b = 0.29;
    const float c = 0.24;
    const float d = 0.272;
    const float e = 0.02;
    const float f = 0.3;
    return ((x * (a * x + c * b) + d * e) / (x * (a * x + b) + d * f)) - e / f;
}

vec3 NeutralToneMap(vec3 x)
{
    const float whiteLevel = 5.3;
    vec3 whiteScale = vec3(1.0) / NeutralCurve(vec3(whiteLevel));
    return clamp(NeutralCurve(x * whiteScale) * whiteScale, 0.0, 1.0);
}

vec3 ReinhardToneMap(vec3 x)
{
    const float whiteLevel = 4.0;
    float luma = dot(x, vec3(0.2126729, 0.7151522, 0.0721750));
    float scale = (1.0 + luma / (whiteLevel * whiteLevel)) / (1.0 + luma);
    return clamp(x * scale, 0.0, 1.0);
}

vec3 ApplyToneMap(vec3 color, int mode)
{
    if (mode == 1)
    {
        return ACESFilm(color);
    }
    if (mode == 2)
    {
        return NeutralToneMap(color);
    }
    if (mode == 3)
    {
        return ReinhardToneMap(color);
    }
    return clamp(color, 0.0, 1.0);
}

void main()
{
    vec3 dir = normalize(fragDir);
    vec3 sun = normalize(vec3(0.4, 0.75, 0.5));

    float y = dir.y;
    vec3 zenithColor  = vec3(0.09, 0.21, 0.44);
    vec3 horizonColor = vec3(0.42, 0.58, 0.78);
    vec3 groundColor  = vec3(0.08, 0.085, 0.095);

    vec3 skyColor;
    if (y >= 0.0)
    {
        float t = pow(clamp(y, 0.0, 1.0), 0.45);
        skyColor = mix(horizonColor, zenithColor, t);
    }
    else
    {
        float t = pow(clamp(-y, 0.0, 1.0), 0.35);
        skyColor = mix(horizonColor * 0.55, groundColor, t);
    }

    float sunDot = max(dot(dir, sun), 0.0);
    float horizonMask = smoothstep(-0.08, 0.12, y);
    float mieGlow = pow(sunDot, 10.0) * 0.28 + pow(sunDot, 96.0) * 0.65;
    float sunDisc = smoothstep(0.9985, 0.9996, sunDot) * 3.5;
    vec3 sunColor = vec3(1.0, 0.93, 0.82);
    skyColor += sunColor * (mieGlow + sunDisc) * horizonMask;

    float exposure = postParams.x > 0.001 ? postParams.x : 1.05;
    float bloomStrength = max(postParams.z, 0.0);

    vec3 color = skyColor * exposure;
    vec3 bloomExcess = max(color - vec3(1.0), vec3(0.0));
    color += bloomExcess * bloomStrength * 0.35;
    color = ApplyToneMap(color, meshTransform.toneMapping);
    color = pow(color, vec3(1.0 / 2.2));
    finalColor = vec4(color, 1.0);
}
