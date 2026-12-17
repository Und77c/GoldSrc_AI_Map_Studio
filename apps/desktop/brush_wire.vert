#version 440
layout(location=0) in vec3 position;
layout(std140,binding=0) uniform Camera {
    mat4 viewMatrix;
    vec4 lensFarWorld;
    vec4 focalGridMask;
    vec4 picking;
    vec4 tint;
    vec4 sky;
} camera;
void main() {
    vec3 p = camera.lensFarWorld.w != 0.0 ? (camera.viewMatrix * vec4(position,1)).xyz : position;
    gl_Position = vec4(p.xy * camera.lensFarWorld.xy, 1.0, p.z);
}
