#version 440
layout(location=0) in uint packedPixel;
layout(location=1) in float invDepth;
layout(binding=0) uniform sampler2D sceneDepth;
layout(location=0) flat out uint ink;
layout(location=1) flat out float expected;
void main() {
    vec2 pixel = vec2(packedPixel & 32767u, (packedPixel >> 15) & 32767u);
    gl_Position = vec4((pixel + 0.5) * 2.0 / vec2(textureSize(sceneDepth,0)) - 1.0, 0.0, 1.0);
    gl_PointSize = 1.0;
    ink = packedPixel >> 30;
    expected = invDepth;
}
