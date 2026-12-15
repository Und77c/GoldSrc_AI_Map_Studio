#version 440
layout(location=0) in vec2 diffuseCoord;
layout(location=1) in vec2 lightCoord;
layout(location=2) in vec4 color;
layout(location=3) in vec4 gridCoord;
layout(std140,binding=0) uniform Camera {
    mat4 viewMatrix;
    vec4 lensFarWorld;
    vec4 focalGridMask;
    vec4 picking;
    vec4 tint;
    vec4 sky;
} camera;
layout(binding=1) uniform sampler2D diffuse;
layout(binding=2) uniform sampler2D lightmap;
layout(location=0) out vec4 result;
layout(location=1) out vec4 entityId;
bool onLine(float coordinate, float stepSize, float footprint) {
    return footprint < stepSize*.42 && abs(coordinate-stepSize*round(coordinate/stepSize)) <= min(stepSize*.22, footprint*.7);
}
layout(location=2) out float reciprocalDepth;
void main() {
    float invZ = gl_FragCoord.w;
    if (camera.lensFarWorld.z > 0.0 && invZ * camera.lensFarWorld.z < 1.0) discard;
    vec4 sampleColor = texture(diffuse,diffuseCoord);
    if (camera.focalGridMask.w != 0.0 && sampleColor.a < .5) discard;
    bool overlay = camera.tint.y > 0.0;
    vec3 light = overlay ? vec3(1) : texture(lightmap,lightCoord).rgb;
    vec3 rgb = clamp(sampleColor.rgb * color.rgb * light,0.0,1.0);
    rgb = mix(rgb,vec3(1,0,0),max(color.a,camera.tint.x));
    if (camera.sky.x > 0.0) {
        vec2 pixel = gl_FragCoord.xy - vec2(.5);
        float height = clamp(.5 - (pixel.y - camera.sky.y*.5)/camera.focalGridMask.x + camera.sky.z, 0.0, 1.0);
        float cloud = .5 + .5*sin(camera.sky.w + pixel.x*4.0/camera.sky.x);
        rgb = floor(vec3(130,173,202) - height*vec3(76,73,30) + cloud*vec3(13,12,10))/255.0;
    }
    float footprint = max(.01,1.0/(invZ*camera.focalGridMask.x));
    float stepSize = camera.focalGridMask.y;
    if (stepSize > 0.0 && (onLine(gridCoord.x,stepSize,footprint) || onLine(gridCoord.y,stepSize,footprint)))
        rgb = vec3(82,210,220)/255.0;
    if (camera.focalGridMask.z != 0.0) {
        vec2 texelWidth = max(vec2(.01), max(abs(dFdx(gridCoord.zw)), abs(dFdy(gridCoord.zw))));
        if (onLine(gridCoord.z,16.0,texelWidth.x)) rgb = vec3(245,58,44)/255.0;
        if (onLine(gridCoord.w,16.0,texelWidth.y)) rgb = vec3(77,238,68)/255.0;
    }
    if (camera.tint.x < 0.0 && max(abs(diffuseCoord.x), abs(diffuseCoord.y)) > .92)
        rgb = vec3(255,69,69)/255.0;
    if (overlay) {
        // Binding 2 holds the previous layer instead of a lightmap. Use the
        // editor's integer division so stacked faces retain its rounding.
        vec4 behind = texelFetch(lightmap, ivec2(gl_FragCoord.xy), 0);
        ivec3 dst = behind.a == 0.0 ? ivec3(28,34,41) : ivec3(round(behind.rgb * 255.0));
        ivec3 src = ivec3(round(rgb * 255.0));
        int alpha = int(round(lightCoord.x));
        rgb = vec3((alpha * src + (255-alpha) * dst) / 255) / 255.0;
    }
    result = vec4(rgb,1);
    entityId = camera.picking;
    reciprocalDepth = invZ;
}
