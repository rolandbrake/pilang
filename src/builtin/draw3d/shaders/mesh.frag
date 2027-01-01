#version 330 core

in vec3 color, normal;
in vec2 uv;
out vec4 result;

uniform bool lit, textured;
uniform sampler2D image;
uniform vec3 light_dir;
uniform float ambient;

void main() {
    result = vec4(color, 1);
    if (textured) result *= texture(image, vec2(uv.x, 1.0 - uv.y));
    if (lit) result.rgb *= ambient + (1.0 - ambient) *
        max(dot(normalize(normal), light_dir), 0.0);
}
