#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec2 aUV;
out vec2 vUV;

uniform mat4 uModelViewProjection;

void main() {
    vUV=aUV;
    gl_Position = uModelViewProjection * vec4(aPosition, 1.0);
}
