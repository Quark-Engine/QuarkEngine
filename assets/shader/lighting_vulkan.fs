#version 450

struct Light {
    vec3  position;
    vec3  target;
    vec4  color;
    float attenuation;
    int   enabled;
    int   type;
    float spotAngle;
};

layout(set = 0, binding = 1) uniform sampler2D albedo;
layout(set = 0, binding = 2) uniform sampler2D shadowMaps[4];
layout(set = 0, binding = 3) uniform ShadowMatrices {
    mat4 lightViews[4];
    mat4 lightProjections[4];
};
layout(set = 0, binding = 4) uniform LightsBlock {
    vec4  ambient;
    vec4  postParams;
    vec3  viewPos;
    float shadowBias;
    Light lights[4];
};
layout(set = 0, binding = 5) uniform sampler2D metalnessMap;
layout(set = 0, binding = 6) uniform sampler2D normalMap;
layout(set = 0, binding = 7) uniform sampler2D roughnessMap;
layout(set = 0, binding = 8) uniform sampler2D occlusionMap;
layout(set = 0, binding = 9) uniform sampler2D emissionMap;

layout(push_constant) uniform MeshTransform {
    mat4 modelViewProjection;
    mat4 model;
    vec4 materialColor;
    int objectSpaceTransform;
    int useInstanceBuffer;
    int toneMapping;
    int _padding;
    vec4 uvParams;
    vec4 emissionParams;
    vec4 pbrParams;
    vec4 fogPlane;
    vec3 fogParams;
    uint fogColor;
} meshTransform;

layout(location = 0) in vec2 fragTexCoord;
layout(location = 1) in vec4 fragColor;
layout(location = 2) in vec3 fragNormal;
layout(location = 3) in vec3 fragPosition;
layout(location = 4) in vec3 fragTangent;

layout(location = 0) out vec4 finalColor;

#define MAX_LIGHTS        4
#define LIGHT_DIRECTIONAL 0
#define LIGHT_POINT       1
#define LIGHT_SPOT        2
#define LIGHT_AREA        3

vec3 decodeLightColor(int lightIndex)
{
    return lights[lightIndex].color.rgb;
}

float decodeLightRange(int lightIndex)
{
    return max(lights[lightIndex].color.a, 0.001);
}

float decodeSpotAngle(int lightIndex)
{
    return lights[lightIndex].spotAngle;
}

#define SHADOW_DEPTH_RANGE 1000.0

const vec2 POISSON_DISK[16] = vec2[16](
    vec2(-0.94201624, -0.39906216), vec2( 0.94558609, -0.76890725),
    vec2(-0.09418410, -0.92938870), vec2( 0.34495938,  0.29387760),
    vec2(-0.91588581,  0.45771432), vec2(-0.81544232, -0.87912464),
    vec2(-0.38277543,  0.27676845), vec2( 0.97484398,  0.75648379),
    vec2( 0.44323325, -0.97511554), vec2( 0.53742981, -0.47373420),
    vec2(-0.26496911, -0.41893023), vec2( 0.79197514,  0.19090188),
    vec2(-0.24188840,  0.99706507), vec2(-0.81409955,  0.91437590),
    vec2( 0.19984126,  0.78641367), vec2( 0.14383161, -0.14100790)
);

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

vec3 ApplyFog(vec3 color, vec3 worldPosition)
{
    if (meshTransform.fogParams.z < 0.5)
    {
        return color;
    }
    float amount = max(dot(meshTransform.fogPlane.xyz, worldPosition) + meshTransform.fogPlane.w, 0.0) * meshTransform.fogParams.x;
    float visibility = meshTransform.fogParams.z < 1.5
        ? clamp(meshTransform.fogParams.y - amount, 0.0, 1.0)
        : exp(meshTransform.fogParams.z < 2.5 ? -amount : -amount * amount);
    return mix(unpackUnorm4x8(meshTransform.fogColor).rgb, color, visibility);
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

float InterleavedGradientNoise(vec2 screenPos)
{
    vec3 magic = vec3(0.06711056, 0.00583715, 52.9829189);
    return fract(magic.z * fract(dot(screenPos, magic.xy)));
}

float unpackDepth24(vec3 rgb)
{
    return dot(rgb, vec3(1.0, 1.0 / 255.0, 1.0 / 65025.0)) * SHADOW_DEPTH_RANGE;
}

float sampleShadowBilinear(int lightIndex, vec2 uv, ivec2 mapSize, float currentDepth, float bias)
{
    vec2 texelCoord = uv * vec2(mapSize) - vec2(0.5);
    ivec2 baseTexel = ivec2(floor(texelCoord));
    vec2 f = texelCoord - vec2(baseTexel);

    ivec2 t00 = clamp(baseTexel + ivec2(0, 0), ivec2(0), mapSize - 1);
    ivec2 t10 = clamp(baseTexel + ivec2(1, 0), ivec2(0), mapSize - 1);
    ivec2 t01 = clamp(baseTexel + ivec2(0, 1), ivec2(0), mapSize - 1);
    ivec2 t11 = clamp(baseTexel + ivec2(1, 1), ivec2(0), mapSize - 1);

    float s00 = currentDepth - bias > unpackDepth24(texelFetch(shadowMaps[lightIndex], t00, 0).rgb) ? 1.0 : 0.0;
    float s10 = currentDepth - bias > unpackDepth24(texelFetch(shadowMaps[lightIndex], t10, 0).rgb) ? 1.0 : 0.0;
    float s01 = currentDepth - bias > unpackDepth24(texelFetch(shadowMaps[lightIndex], t01, 0).rgb) ? 1.0 : 0.0;
    float s11 = currentDepth - bias > unpackDepth24(texelFetch(shadowMaps[lightIndex], t11, 0).rgb) ? 1.0 : 0.0;

    return mix(mix(s00, s10, f.x), mix(s01, s11, f.x), f.y);
}

#define POINT_SHADOW_GRID vec2(3.0, 2.0)
#define POINT_SHADOW_EDGE_TEXELS 4.0

const vec3 POINT_SHADOW_FORWARD[6] = vec3[6](
    vec3(1.0, 0.0, 0.0), vec3(-1.0, 0.0, 0.0),
    vec3(0.0, 1.0, 0.0), vec3(0.0, -1.0, 0.0),
    vec3(0.0, 0.0, 1.0), vec3(0.0, 0.0, -1.0));
const vec3 POINT_SHADOW_UP[6] = vec3[6](
    vec3(0.0, 1.0, 0.0), vec3(0.0, 1.0, 0.0),
    vec3(0.0, 0.0, -1.0), vec3(0.0, 0.0, 1.0),
    vec3(0.0, 1.0, 0.0), vec3(0.0, 1.0, 0.0));

vec4 PointShadowClip(int lightIndex, vec3 worldPosition, vec2 mapSize)
{
    vec3 rel = (lightViews[lightIndex] * vec4(worldPosition, 1.0)).xyz;
    vec3 axisWeight = abs(rel);
    int face;
    if (axisWeight.x >= axisWeight.y && axisWeight.x >= axisWeight.z)
    {
        face = rel.x > 0.0 ? 0 : 1;
    }
    else if (axisWeight.y >= axisWeight.z)
    {
        face = rel.y > 0.0 ? 2 : 3;
    }
    else
    {
        face = rel.z > 0.0 ? 4 : 5;
    }

    vec3 forward = POINT_SHADOW_FORWARD[face];
    vec3 side = normalize(cross(forward, POINT_SHADOW_UP[face]));
    vec3 upAxis = cross(side, forward);
    vec4 clip = lightProjections[lightIndex] * vec4(dot(side, rel), dot(upAxis, rel), -dot(forward, rel), 1.0);

    vec2 limit = vec2(1.0) - POINT_SHADOW_EDGE_TEXELS * 2.0 * POINT_SHADOW_GRID / max(mapSize, vec2(1.0));
    clip.xy = clamp(clip.xy / clip.w, -limit, limit) * clip.w;
    vec2 cell = vec2(float(face % 3), float(face / 3));
    clip.xy = clip.xy / POINT_SHADOW_GRID + ((2.0 * cell + 1.0) / POINT_SHADOW_GRID - 1.0) * clip.w;
    return clip;
}

float shadow_factor(int lightIndex, vec3 worldPosition, vec3 normal, vec3 lightDir, int filterQuality)
{
    float NdotL = clamp(dot(normal, lightDir), 0.0, 1.0);
    if (NdotL <= 0.0001) return 1.0;
    float baseBias = max(shadowBias, 0.0005);

    bool pointLight = (lights[lightIndex].type & 3) == LIGHT_POINT;
    bool directional = (lights[lightIndex].type & 3) == LIGHT_DIRECTIONAL;
    ivec2 mapSize = textureSize(shadowMaps[lightIndex], 0);
    float texelWorldSize = 2.0 / (lightProjections[lightIndex][0][0] * float(max(mapSize.x, 1)));
    if (directional)
    {
        float filterRadius = (filterQuality <= 0) ? 1.0 : ((filterQuality == 1) ? 2.65 : 3.75);
        worldPosition += normal * texelWorldSize * filterRadius * sqrt(max(1.0 - NdotL * NdotL, 0.0));
    }
    vec4 lightSpacePosition = pointLight
        ? PointShadowClip(lightIndex, worldPosition, vec2(textureSize(shadowMaps[lightIndex], 0)))
        : lightProjections[lightIndex] * lightViews[lightIndex] * vec4(worldPosition, 1.0);
    if (lightSpacePosition.w <= 0.0) return 0.0;

    vec3 projected = lightSpacePosition.xyz / lightSpacePosition.w;
    projected.xy = projected.xy * 0.5 + 0.5;

    if (projected.x < 0.0 || projected.x > 1.0 ||
        projected.y < 0.0 || projected.y > 1.0)
        return 0.0;

    float currentDepth = directional
        ? -(lightViews[lightIndex] * vec4(worldPosition, 1.0)).z
        : lightSpacePosition.w;
    float slopeFactor = 1.0 - NdotL;
    float baseDepthBias = currentDepth * baseBias * (1.2 + 3.5 * slopeFactor) + 0.012;
    float tapSlopeBias = currentDepth * baseBias * (0.9 + 2.5 * slopeFactor) + 0.005;
    if (directional)
    {
        baseDepthBias = shadowBias + texelWorldSize * 0.25;
        tapSlopeBias = 0.0;
    }

    vec2 texelSize = 1.0 / max(vec2(mapSize), vec2(1.0));

    float shadow = 0.0;
    if (filterQuality <= 0)
    {
        shadow = sampleShadowBilinear(lightIndex, projected.xy, mapSize, currentDepth, baseDepthBias);
    }
    else
    {
        int tapCount = (filterQuality == 1) ? 8 : 16;
        float spreadTexels = (filterQuality == 1) ? 1.65 : 2.75;
        float angle = InterleavedGradientNoise(gl_FragCoord.xy) * 6.2831853;
        float s = sin(angle);
        float c = cos(angle);
        mat2 rot = mat2(c, -s, s, c);

        for (int t = 0; t < 16; ++t)
        {
            if (t >= tapCount) break;
            vec2 offset = (rot * POISSON_DISK[t]) * spreadTexels;
            float tapBias = baseDepthBias + tapSlopeBias * length(offset);
            shadow += sampleShadowBilinear(lightIndex, projected.xy + offset * texelSize,
                                           mapSize, currentDepth, tapBias);
        }
        shadow /= float(tapCount);
    }

    float edgeFade = smoothstep(0.0, 0.05, projected.x) *
                     smoothstep(1.0, 0.95, projected.x) *
                     smoothstep(0.0, 0.05, projected.y) *
                     smoothstep(1.0, 0.95, projected.y);
    return pointLight ? shadow : shadow * edgeFade;
}

void main()
{
    int globalFlags = lights[3].type >> 2;
    bool shadowsEnabled = (globalFlags & 1) != 0;
    int shadowFilterQuality = (globalFlags >> 1) & 3;

    vec4 texelColor = texture(albedo, fragTexCoord);

    vec3 tint    = fragColor.rgb;
    vec3 normal  = normalize(fragNormal);
    vec3 tangent = normalize(fragTangent);
    if (abs(dot(normal, tangent)) < 0.999f)
    {
        vec3 bitangent = normalize(cross(normal, tangent));
        vec3 mapNormal = texture(normalMap, fragTexCoord).rgb * 2.0 - 1.0;
        normal = normalize(mat3(tangent, bitangent, normal) * mapNormal);
    }

    vec3 viewD      = normalize(viewPos - fragPosition);
    vec3 baseColor  = texelColor.rgb * tint;
    vec4 pbrParams  = meshTransform.pbrParams;
    float metallic  = clamp(pbrParams.x * texture(metalnessMap, fragTexCoord).r, 0.0, 1.0);
    float roughness = clamp((pbrParams.y > 0.001 ? pbrParams.y : 0.5) * texture(roughnessMap, fragTexCoord).r, 0.04, 1.0);
    float ao        = clamp(texture(occlusionMap, fragTexCoord).r, 0.0, 1.0);
    vec3 mapEmission = texture(emissionMap, fragTexCoord).rgb;
    vec3 F0         = mix(vec3(0.04), baseColor, metallic);
    vec3 lightAccum = vec3(0.0);
    vec3 specular   = vec3(0.0);

    for (int i = 0; i < MAX_LIGHTS; i++)
    {
        if (lights[i].enabled != 1) continue;

        int lightType = lights[i].type & 3;
        vec3 lightDir = vec3(0.0);
        float attenuation = 1.0;
        vec3 lightColor = decodeLightColor(i);

        if (lightType == LIGHT_DIRECTIONAL)
        {
            lightDir = normalize(lights[i].position - lights[i].target);
        }
        else if (lightType == LIGHT_POINT)
        {
            vec3 toLight = lights[i].position - fragPosition;
            float dist = max(length(toLight), 0.35);
            lightDir = toLight / dist;

            float range = decodeLightRange(i);
            attenuation = clamp(1.0 - dist / range, 0.0, 1.0);
            attenuation *= attenuation;
        }
        else if (lightType == LIGHT_SPOT)
        {
            vec3 toLight = lights[i].position - fragPosition;
            float dist = max(length(toLight), 0.35);

            lightDir = toLight / dist;
            float range = decodeLightRange(i);
            attenuation = clamp(1.0 - dist / range, 0.0, 1.0);
            attenuation *= attenuation;

            vec3 spotDir = normalize(lights[i].position - lights[i].target);
            float theta = dot(lightDir, spotDir);
            float cutoff = cos(radians(decodeSpotAngle(i)));

            if (theta < cutoff)
                attenuation = 0.0;
            else
                attenuation *= smoothstep(cutoff, cutoff + 0.05, theta);
        }
        else if (lightType == LIGHT_AREA)
        {
            vec3 toLight = lights[i].position - fragPosition;
            float dist = max(length(toLight), 0.35);

            lightDir = toLight / dist;

            float range = decodeLightRange(i);
            attenuation = sqrt(clamp(1.0 - dist / range, 0.0, 1.0));
        }

        if (attenuation <= 0.0)
        {
            continue;
        }

        float directLight = max(dot(normal, lightDir), 0.0);
        float shadow = (shadowsEnabled && directLight > 0.0001)
            ? shadow_factor(i, fragPosition, normalize(fragNormal), lightDir, shadowFilterQuality) : 0.0;
        float wrappedLight = clamp((dot(normal, lightDir) + 0.50) / 1.50, 0.0, 1.0);
        float directTerm = directLight * (1.0 - shadow);
        float wrapTerm = wrappedLight * 0.30 * (1.0 - shadow * clamp(directLight * 4.0, 0.0, 1.0));
        float diffuse = max(directTerm, wrapTerm);

        vec3 bounce = lightColor * attenuation * 0.08;
        lightAccum += (lightColor * diffuse * attenuation) + bounce;

        if (directLight > 0.0)
        {
            vec3 H = normalize(viewD + lightDir);
            float NdotV = max(dot(normal, viewD), 0.001);
            float NdotH = max(dot(normal, H), 0.0);
            float HdotV = max(dot(H, viewD), 0.0);

            float a = roughness * roughness;
            float a2 = a * a;
            float denomD = (NdotH * NdotH * (a2 - 1.0) + 1.0);
            float D = a2 / max(3.14159265 * denomD * denomD, 0.0001);

            float k = ((roughness + 1.0) * (roughness + 1.0)) * 0.125;
            float Gv = NdotV / (NdotV * (1.0 - k) + k);
            float Gl = directLight / (directLight * (1.0 - k) + k);
            float G = Gv * Gl;

            vec3 F = F0 + (1.0 - F0) * pow(clamp(1.0 - HdotV, 0.0, 1.0), 5.0);
            vec3 specBrdf = (D * G * F) / max(4.0 * NdotV * directLight, 0.001);
            specular += min(specBrdf, vec3(8.0)) * lightColor * attenuation * directLight * (1.0 - shadow);
        }
    }

    float hemiFactor = normal.y * 0.5 + 0.5;
    vec3 skyAmbient = mix(vec3(0.035, 0.035, 0.04), vec3(0.075, 0.095, 0.13), hemiFactor);
    vec3 envAmbient = max(ambient.rgb, skyAmbient * (postParams.w > 0.5 ? 1.0 : 0.45));

    vec3 reflDir = reflect(-viewD, normal);
    float reflHemi = reflDir.y * 0.5 + 0.5;
    vec3 envRefl = mix(vec3(0.08, 0.08, 0.09), vec3(0.32, 0.42, 0.58), reflHemi);
    float NdotVEnv = max(dot(normal, viewD), 0.0);
    vec3 FEnv = F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - NdotVEnv, 0.0, 1.0), 5.0);
    vec3 kD = (vec3(1.0) - FEnv) * (1.0 - metallic);

    vec3 color = baseColor * kD * (envAmbient * ao + lightAccum) + specular + envRefl * FEnv * ao * (1.0 - roughness * 0.7);
    color += mapEmission + meshTransform.emissionParams.rgb * max(meshTransform.emissionParams.w, 0.0);

    float exposure = postParams.x > 0.001 ? postParams.x : 1.05;
    int toneMapping = postParams.x > 0.001 ? meshTransform.toneMapping : 1;
    float bloomStrength = postParams.x > 0.001 ? max(postParams.z, 0.0) : 0.25;

    color *= exposure;
    vec3 bloomExcess = max(color - vec3(1.0), vec3(0.0));
    color += bloomExcess * bloomStrength * 0.45;

    color = ApplyToneMap(color, toneMapping);

    float outAlpha = texelColor.a * fragColor.a;
    if (outAlpha < 0.1) discard;
    finalColor = vec4(ApplyFog(pow(color, vec3(1.0 / 2.2)), fragPosition), outAlpha);
}
