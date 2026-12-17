#version 440
layout(binding = 0) uniform sampler2D scene;
layout(binding = 1) uniform sampler2D guides;
layout(location = 0) out vec4 outputColor;
void main() {
    ivec2 at = ivec2(gl_FragCoord.xy);
    vec4 ink = vec4(0.0);
    if (all(lessThan(at, textureSize(guides, 0))))
        ink = texelFetch(guides, at, 0);
    outputColor = vec4(ink.rgb + (1.0 - ink.a) * texelFetch(scene, at, 0).rgb, 1.0);
}
