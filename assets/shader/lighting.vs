#version 330

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aTexCoord0;
layout(location = 3) in vec3 aTangent;
layout(location = 4) in mat4 aInstanceModel;

uniform mat4 view;
uniform mat4 projection;
uniform mat4 model;
uniform mat4 normalMatrix;
uniform int useInstancing;
uniform vec4 uvParams;

out vec3 fragPosition;
out vec2 fragTexCoord;
out vec4 fragColor;
out vec3 fragNormal;
out vec3 fragTangent;

vec2 ApplyUvParams(vec2 texCoord, vec3 localPosition, vec3 localNormal, mat4 activeModel, vec4 params)
{
    if (params.z < 0.5)
    {
        return texCoord;
    }

    vec3 scale = vec3(length(activeModel[0].xyz), length(activeModel[1].xyz), length(activeModel[2].xyz));
    if (params.z < 1.5)
    {
        return texCoord * params.xy * scale.xy;
    }

    vec3 axisWeight = abs(localNormal);
    vec2 projected;
    if (axisWeight.y > axisWeight.x && axisWeight.y > axisWeight.z)
    {
        projected = vec2(localPosition.x * scale.x, localPosition.z * scale.z);
    }
    else if (axisWeight.x > axisWeight.z)
    {
        projected = vec2(localPosition.z * scale.z, localPosition.y * scale.y);
    }
    else
    {
        projected = vec2(localPosition.x * scale.x, localPosition.y * scale.y);
    }
    return projected * params.xy;
}

void main()
{
    mat4 activeModel = (useInstancing != 0) ? aInstanceModel : model;
    mat3 activeNormal = (useInstancing != 0) ? transpose(inverse(mat3(activeModel))) : mat3(normalMatrix);

    fragPosition = vec3(activeModel * vec4(aPosition, 1.0));
    fragTexCoord = ApplyUvParams(aTexCoord0, aPosition, aNormal, activeModel, uvParams);
    fragColor    = vec4(1.0);
    fragNormal   = normalize(activeNormal * aNormal);
    fragTangent  = normalize(activeNormal * aTangent);

    gl_Position = projection * view * vec4(fragPosition, 1.0);
}
