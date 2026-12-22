#version 440
layout(binding = 0) uniform sampler2D scene;
layout(binding = 1) uniform sampler2D guides;
layout(location = 0) out vec4 outputColor;
void main() {
    ivec2 at = ivec2(gl_FragCoord.xy);
    vec4 ink = vec4(0.0);
    // The walking HUD ends with a clean row of the underwater tint (or clear).
    // Repeat it below the HUD without uploading a full-screen texture each frame.
    ivec2 size = textureSize(guides, 0);
    if (at.x < size.x)
        ink = texelFetch(guides, ivec2(at.x, min(at.y, size.y - 1)), 0);
    outputColor = vec4(ink.rgb + (1.0 - ink.a) * texelFetch(scene, at, 0).rgb, 1.0);
}
