#version 440
layout(binding = 0) uniform sampler2D scene;
layout(location = 0) out vec4 outputColor;
void main() {
    outputColor = vec4(texelFetch(scene, ivec2(gl_FragCoord.xy), 0).rgb, 1.0);
}
