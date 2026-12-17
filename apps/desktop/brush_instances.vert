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
layout(location=4) flat out int diffuseIndex;
layout(location=5) flat out vec4 pickingId;
layout(location=5) in vec4 column0;
layout(location=6) in vec4 column1;
layout(location=7) in vec4 column2;
layout(location=8) in vec4 column3;
layout(location=9) in vec4 instanceId;
layout(location=10) in vec4 instanceTint;
void main() {
    vec3 p = (mat4(column0,column1,column2,column3)*vec4(position,1)).xyz;
    gl_Position = vec4(p.xy * camera.lensFarWorld.xy, 1.0, p.z);
    pickingId = instanceId;
    diffuseIndex = int(lightUv.x);
    diffuseCoord = uv;
    lightCoord = lightUv;
    gridCoord = grid;
    color = vec4(base.rgb,instanceTint.x);
}
