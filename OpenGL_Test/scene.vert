#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTexCoord;
layout (location = 3) in float aMatType; // 材质类型: 0=地毯, 1=墙纸, 2=天花板, 3=灯管, 4=诡异物体

out vec3 FragPos;
out vec3 Normal;
out vec2 TexCoord;
flat out int MatType;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

void main()
{
    FragPos = vec3(model * vec4(aPos, 1.0));
    Normal = mat3(transpose(inverse(model))) * aNormal;
    TexCoord = aTexCoord;
    MatType = int(aMatType + 0.5);
    gl_Position = projection * view * vec4(FragPos, 1.0);
}