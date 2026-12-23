#version 440
layout(binding=0) uniform sampler2D sceneDepth;
layout(location=0) flat in uint ink;
layout(location=1) flat in float expected;
layout(location=0) out vec4 result;
void main() {
    // The MAP projection stores 1/z. Test both sides of the plane so a
    // transparent texel cannot paint a guide on a more distant surface.
    float drawn = texelFetch(sceneDepth,ivec2(gl_FragCoord.xy),0).r;
    if (abs(drawn-expected) > expected * .0001) discard;
    vec3 rgb = ink == 0u ? vec3(250) : ink == 1u ? vec3(25) :
               ink == 2u ? vec3(255,211,60) : vec3(58,235,255);
    result = vec4(rgb/255.0,1.0);
}
