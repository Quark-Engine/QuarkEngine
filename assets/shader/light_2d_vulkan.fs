#version 450

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(push_constant) uniform LightParams {
    layout(offset = 48) vec4 lightColor;
    vec4 lightShape;
    vec4 shadowTile;
};

layout(location = 0) in vec2 vTexCoord;
layout(location = 1) in vec4 vColor;
layout(location = 0) out vec4 fragColor;

float InterleavedNoise(vec2 pixel)
{
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

float ReadShadow(vec2 uv)
{
    vec2 tap = clamp(uv, 0.003, 0.997);
    return texture(texture0, shadowTile.xy + tap * shadowTile.z).r;
}

float SampleShadow(vec2 uv, float noise)
{
    const int TAPS = 13;
    vec2 ray = uv - 0.5;
    vec2 across = vec2(-ray.y, ray.x) / max(length(ray), 0.0001) * shadowTile.w;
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

vec4 ShadeLight(vec2 uv, vec2 pixel)
{
    vec2 local = uv * 2.0 - 1.0;
    float distanceToLight = length(local);
    if (distanceToLight >= 1.0)
    {
        return vec4(0.0);
    }
    float reach = clamp((1.0 - distanceToLight) / max(1.0 - lightShape.x, 0.0001), 0.0, 1.0);
    if (lightShape.w < 3.1415)
    {
        float angle = distanceToLight > 0.0001 ? acos(clamp(-local.y / distanceToLight, -1.0, 1.0)) : 0.0;
        reach *= clamp((lightShape.w - angle) / max(lightShape.w - lightShape.z, 0.0001), 0.0, 1.0);
    }
    float strength = pow(reach * reach * (3.0 - 2.0 * reach), lightShape.y);
    vec2 noiseOffset = floor(lightColor.rg * 977.0 + shadowTile.xy * 331.0);
    float noise = InterleavedNoise(pixel + noiseOffset);
    if (lightColor.a > 0.0)
    {
        strength *= mix(1.0, SampleShadow(uv, noise), lightColor.a);
    }
    vec3 color = lightColor.rgb * strength;
    return vec4(max(color + (noise - 0.5) / 255.0 * step(0.0001, color), vec3(0.0)), 1.0);
}

void main()
{
    fragColor = ShadeLight(vTexCoord, gl_FragCoord.xy);
}
