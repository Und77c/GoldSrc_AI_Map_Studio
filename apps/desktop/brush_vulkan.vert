#version 440
layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
layout(location=2) in vec2 lightUv;
layout(location=3) in vec4 base;
layout(location=4) in vec4 grid;
layout(std140,binding=0) uniform Camera {
    mat4 viewMatrix;
    vec4 lensFarWorld;
    vec4 focalGridMask;
    vec4 picking;
    vec4 tint;
    vec4 sky;
} camera;
layout(location=0) out vec2 diffuseCoord;
layout(location=1) out vec2 lightCoord;
layout(location=2) out vec4 color;
layout(location=3) out vec4 gridCoord;
void main() {
    vec3 p = camera.lensFarWorld.w != 0.0 ? (camera.viewMatrix * vec4(position,1)).xyz : position;
    gl_Position = vec4(p.xy * camera.lensFarWorld.xy, 1.0, p.z);
    diffuseCoord = uv;
    lightCoord = lightUv;
    color = base;
    gridCoord = grid;
}
