#version 330

layout(location = 0) in vec3 aPosition;
layout(location = 4) in mat4 aInstanceModel;

uniform mat4 view;
uniform mat4 projection;
uniform mat4 model;
uniform int useInstancing;
uniform vec4 colDiffuse;

#define POINT_SHADOW_FACE_CODE 10
#define POINT_SHADOW_GRID vec2(3.0, 2.0)

out vec3 vFaceClip;
out float vPointFace;

void main()
{
    mat4 activeModel = (useInstancing != 0) ? aInstanceModel : model;
    vec4 clip = projection * view * activeModel * vec4(aPosition, 1.0);
    int face = int(floor(colDiffuse.r * 255.0 + 0.5)) - POINT_SHADOW_FACE_CODE;
    vFaceClip = clip.xyw;
    vPointFace = 0.0;
    if (face >= 0 && face < 6)
    {
        vec2 cell = vec2(float(face % 3), float(face / 3));
        clip.xy = clip.xy / POINT_SHADOW_GRID + ((2.0 * cell + 1.0) / POINT_SHADOW_GRID - 1.0) * clip.w;
        vPointFace = 1.0;
    }
    else if (face == 6)
    {
        vPointFace = 2.0;
    }
    gl_Position = clip;
}