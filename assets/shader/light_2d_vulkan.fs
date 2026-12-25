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

vec2 ReadShadow(vec2 uv)
{
    vec2 tap = clamp(uv, 0.003, 0.997);
    return texture(texture0, shadowTile.xy + tap * shadowTile.z).rg;
}

float FadeShadow(float opacity)
{
    return smoothstep(0.0, 0.5, opacity);
}

bool IsDirectional()
{
    return lightShape.w > 5.0;
}

vec2 TapOffset(vec2 across, float along, int index)
{
    if (!IsDirectional())
    {
        return across * along;
    }
    float angle = float(index) * 2.3999632;
    float cosine = cos(angle);
    float sine = sin(angle);
    return vec2(across.x * cosine - across.y * sine, across.x * sine + across.y * cosine) * along;
}

float SampleShadow(vec2 uv, float noise)
{
    const int TAPS = 13;
    vec2 ray = uv - 0.5;
    vec2 across = vec2(-ray.y, ray.x) / max(length(ray), 0.0001) * shadowTile.w;
    if (IsDirectional())
    {
        across = vec2(cos(noise * 6.2831853), sin(noise * 6.2831853)) * shadowTile.w;
    }
    float spread = 0.0;
    float blockers = 0.0;
    for (int i = 0; i < TAPS; ++i)
    {
        float along = (float(i) + noise) / float(TAPS) * 2.0 - 1.0;
        along *= abs(along);
        vec2 blocker = ReadShadow(uv + TapOffset(across, along, i));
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
        vec2 tap = ReadShadow(uv + TapOffset(across, along, j));
        shadow += clamp(tap.x * 2.0, 0.0, 1.0) * FadeShadow(tap.y) * weight;
        total += weight;
    }
    return 1.0 - shadow / total;
}

float LightStrength(vec2 local)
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

vec4 ShadeLight(vec2 uv, vec2 pixel)
{
    float strength = LightStrength(uv * 2.0 - 1.0);
    if (strength <= 0.0)
    {
        return vec4(0.0);
    }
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
