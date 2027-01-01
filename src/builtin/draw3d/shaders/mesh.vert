#version 330 core

layout(location = 0) in vec3 p;
layout(location = 1) in vec3 c;
layout(location = 2) in vec3 n;
layout(location = 3) in vec2 t;

uniform mat4 mvp, model;
out vec3 color, normal;
out vec2 uv;

void main() {
    gl_Position = mvp * vec4(p, 1);
    color = c;
    uv = t;
    normal = mat3(model) * n;
}
