#version 450
layout(push_constant) uniform Camera { mat4 viewProjection; } camera;
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 surfaceColor;
void main() {
    gl_Position = camera.viewProjection * vec4(position, 1.0);
    worldPosition = position;
    surfaceColor = color;
}
