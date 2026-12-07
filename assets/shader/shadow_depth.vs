#version 330

layout(location = 0) in vec3 aPosition;
layout(location = 4) in mat4 aInstanceModel;

uniform mat4 view;
uniform mat4 projection;
uniform mat4 model;
uniform int useInstancing;

void main()
{
    mat4 activeModel = (useInstancing != 0) ? aInstanceModel : model;
    gl_Position = projection * view * activeModel * vec4(aPosition, 1.0);
}