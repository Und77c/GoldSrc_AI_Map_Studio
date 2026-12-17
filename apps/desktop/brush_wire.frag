#version 440
layout(std140,binding=0) uniform Camera {
    mat4 viewMatrix;
    vec4 lensFarWorld;
    vec4 focalGridMask;
    vec4 picking;
    vec4 tint;
    vec4 sky;
} camera;
layout(location=0) out vec4 result;
void main() {
    float invZ = gl_FragCoord.w;
    if (camera.lensFarWorld.z > 0.0 && invZ * camera.lensFarWorld.z < 1.0) discard;
    // Indexed wire draws use a uniform color per range. Point markers still
    // use the ordinary triangle pipeline.
    vec3 rgb = camera.tint.x == 1.0 ? vec3(255,69,69) : vec3(164,197,212);
    result = vec4(rgb / 255.0, 1);
}
