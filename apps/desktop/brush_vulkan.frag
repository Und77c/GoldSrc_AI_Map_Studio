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
layout(location=4) flat in int diffuseIndex;
layout(location=5) flat in vec4 pickingId;
layout(binding=1) uniform sampler2D diffuse[8];
layout(binding=2) uniform sampler2D lightmap;
layout(binding=3) uniform sampler2DArray lightLayers;
layout(location=0) out vec4 result;
#ifdef GAMS_COLOR_ONLY
vec4 entityId;
float reciprocalDepth;
#else
layout(location=1) out vec4 entityId;
layout(location=2) out float reciprocalDepth;
#endif
bool onLine(float coordinate, float stepSize, float footprint) {
    return footprint < stepSize*.42 && abs(coordinate-stepSize*round(coordinate/stepSize)) <= min(stepSize*.22, footprint*.7);
}
ivec4 spritePixel(sampler2D frame, ivec2 texel) {
    if (any(lessThan(texel,ivec2(0))) || any(greaterThanEqual(texel,textureSize(frame,0)))) discard;
    return ivec4(round(texelFetch(frame,texel,0)*255.0));
}
void main() {
    float invZ = gl_FragCoord.w;
    if (camera.lensFarWorld.z > 0.0 && invZ * camera.lensFarWorld.z < 1.0) discard;
    // For an overlay, lightCoord.y distinguishes a tool face (0) from
    // indexed sprite pixels (1 normal, 2 additive). Never filter a palette index.
    if (camera.tint.y > 0.0 && lightCoord.y > 0.5) {
        ivec2 texel = ivec2(floor((gl_FragCoord.xy - gridCoord.xy) * gridCoord.zw));
        // Each animated frame can have its own dimensions. Use constant
        // sampler indices just as for brush textures below.
        // Atlas sprites retain the exact frame bounds, even for partially
        // occupied cells. Bits 0..2 always select the sampler.
        int extent = diffuseIndex >> 3;
        int mode = int(round(lightCoord.y))-1;
        if (extent > 0) {
            ivec2 size = ivec2((extent-1)&127,(extent-1)>>7)+1;
            if (any(lessThan(texel,ivec2(0))) || any(greaterThanEqual(texel,size))) discard;
            int cell = mode >> 1;
            texel += ivec2(cell&15,cell>>4)*128;
        }
        ivec4 pixel;
        switch (diffuseIndex & 7) {
        case 1: pixel = spritePixel(diffuse[1],texel); break;
        case 2: pixel = spritePixel(diffuse[2],texel); break;
        case 3: pixel = spritePixel(diffuse[3],texel); break;
        case 4: pixel = spritePixel(diffuse[4],texel); break;
        case 5: pixel = spritePixel(diffuse[5],texel); break;
        case 6: pixel = spritePixel(diffuse[6],texel); break;
        case 7: pixel = spritePixel(diffuse[7],texel); break;
        default: pixel = spritePixel(diffuse[0],texel); break;
        }
        int alpha = int(round(lightCoord.x))*pixel.a/255;
        bool additive = (mode & 1) != 0;
        if (alpha == 0 || (additive && all(equal(pixel.rgb,ivec3(0))))) discard;
        // Match the editor's integer selection tint after testing holes and
        // black additive texels so highlighting cannot fill a transparent area.
        if (color.a > 0.5) pixel.rgb = (pixel.rgb + ivec3(510,0,0))/3;
        if (camera.tint.y > 1.5) {
            // Premultiplied color. Zero source alpha adds without attenuating
            // the background. Keep integer truncation for additive sprites.
            float a = float(alpha)/255.0;
            result = additive ? vec4(vec3(alpha*pixel.rgb/255)/255.0,0.0)
                              : vec4(vec3(pixel.rgb)/255.0*a,a);
            entityId = pickingId;
            reciprocalDepth = invZ;
            return;
        }
        vec4 behind = texelFetch(lightmap,ivec2(gl_FragCoord.xy),0);
        ivec3 dst = behind.a == 0.0 ? ivec3(28,34,41) : ivec3(round(behind.rgb*255.0));
        ivec3 blended = additive ? min(ivec3(255),dst+alpha*pixel.rgb/255)
                                 : (alpha*pixel.rgb+(255-alpha)*dst)/255;
        result = vec4(vec3(blended)/255.0,1);
        entityId = pickingId;
        reciprocalDepth = invZ;
        return;
    }
    // Constant array indices also work without sampledImageArrayDynamicIndexing.
    vec2 dx = dFdx(diffuseCoord), dy = dFdy(diffuseCoord);
    vec4 sampleColor;
    switch (diffuseIndex) {
    case 1: sampleColor = textureGrad(diffuse[1],diffuseCoord,dx,dy); break;
    case 2: sampleColor = textureGrad(diffuse[2],diffuseCoord,dx,dy); break;
    case 3: sampleColor = textureGrad(diffuse[3],diffuseCoord,dx,dy); break;
    case 4: sampleColor = textureGrad(diffuse[4],diffuseCoord,dx,dy); break;
    case 5: sampleColor = textureGrad(diffuse[5],diffuseCoord,dx,dy); break;
    case 6: sampleColor = textureGrad(diffuse[6],diffuseCoord,dx,dy); break;
    case 7: sampleColor = textureGrad(diffuse[7],diffuseCoord,dx,dy); break;
    default: sampleColor = textureGrad(diffuse[0],diffuseCoord,dx,dy); break;
    }
    if (camera.focalGridMask.w != 0.0 && sampleColor.a < .5) discard;
    bool overlay = camera.tint.y > 0.0;
    vec3 light = overlay ? vec3(1) : (diffuseIndex < 0
        ? textureLod(lightLayers,vec3(lightCoord,float(-1-diffuseIndex)),0.0).rgb
        : textureLod(lightmap,lightCoord,0.0).rgb);
    vec3 rgb = clamp(sampleColor.rgb * color.rgb * light,0.0,1.0);
    bool faceMask = color.a > 1.5 || camera.tint.x > 1.5;
    if (!faceMask)
        rgb = camera.tint.x == 1.0 ? vec3(255,69,69)/255.0 : mix(rgb,vec3(1,0,0),max(color.a,camera.tint.x));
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
    // Mask the final texel (including grid lines), before transparent-layer blending.
    if (faceMask)
        rgb = vec3((2 * ivec3(round(rgb*255.0)) + ivec3(255,0,0)) / 3) / 255.0;
    if ((camera.tint.x < 0.0 || (overlay && lightCoord.y < -1.5)) &&
        max(abs(diffuseCoord.x), abs(diffuseCoord.y)) > .92)
        rgb = vec3(255,69,69)/255.0;
    if (camera.tint.y > 1.5) {
        float a = round(lightCoord.x)/255.0;
        result = vec4(round(rgb*255.0)/255.0*a,a);
        entityId = pickingId;
        reciprocalDepth = invZ;
        return;
    }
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
    entityId = pickingId;
    reciprocalDepth = invZ;
}
