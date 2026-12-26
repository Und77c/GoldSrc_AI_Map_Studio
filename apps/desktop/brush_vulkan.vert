#version 440
layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
#ifdef GAMS_COMPACT
layout(location=2) in float shade;
layout(location=3) in vec4 packedFlags;
layout(location=4) in vec2 texels;
#else
layout(location=2) in vec2 lightUv;
layout(location=3) in vec4 base;
layout(location=4) in vec4 grid;
#endif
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
void main() {
#ifdef GAMS_COMPACT
    ivec3 flags = ivec3(round(packedFlags.xyz * 255.0));
    vec2 lightUv = vec2(float(flags.x),shade);
    vec4 base = vec4(flags.z != 0 ? vec3(1.0) : vec3(151,171,179)/255.0,0.0);
    vec4 grid = vec4(flags.y == 0 ? position.yz : flags.y == 1 ? position.zx : position.xy,texels);
#endif
    pickingId = camera.picking;
    diffuseIndex = camera.tint.z > 0.0 ? int(lightUv.x) : 0;
    vec3 p = camera.lensFarWorld.w != 0.0 ? (camera.viewMatrix * vec4(position,1)).xyz : position;
    if (camera.lensFarWorld.w == 2.0) {
        // Match CPU-clipped neighbours. Subtract the eye before multiplying
        // and preserve the CPU dot product's order and rounding.
        precise vec3 relative = position - camera.viewMatrix[3].xyz;
        precise vec3 projected = relative.x * camera.viewMatrix[0].xyz +
                                 relative.y * camera.viewMatrix[1].xyz +
                                 relative.z * camera.viewMatrix[2].xyz;
        p = projected;
    }
    // A negative uniform alpha marks a merged opaque marker run.
    if (camera.picking.a < 0.0 || (camera.tint.y > 0.0 && abs(lightUv.y) > 0.5)) {
        vec2 halves = camera.tint.y > 0.0 && lightUv.y > 0.0 ? base.rg : grid.xy;
        uint id = uint(halves.x) | (uint(halves.y) << 16);
        pickingId = vec4((id >> 16) & 255u, (id >> 8) & 255u, id & 255u, id >> 24) / 255.0;
    }
    if (camera.tint.y > 0.0 && lightUv.y > 0.5) {
        // Each instance emits TL, TR, BR, TL, BR, BL, in the original order.
        diffuseIndex = int(base.b);
        if (gl_VertexIndex == 1 || gl_VertexIndex == 2 || gl_VertexIndex == 4) p.x = uv.x;
        if (gl_VertexIndex == 2 || gl_VertexIndex >= 4) p.y = uv.y;
    }
    gl_Position = vec4(p.xy * camera.lensFarWorld.xy, 1.0, p.z);
    diffuseCoord = uv;
    lightCoord = lightUv;
    color = base;
    if (camera.tint.y < 0.0) {
        // Reuse original texel-space coordinates even across image sizes.
        diffuseIndex = 0;
        diffuseCoord = (grid.zw + camera.picking.z) * camera.picking.xy;
        color.rgb = vec3(1);
        pickingId = vec4(0);
    }
    // F5 light arrays encode the slice and selection bit in negative tint.
    // Negative indices still select diffuse sampler zero in the fragment stage.
    if (base.a < 0.0 && base.a > -1.0) {
        // Atlas UVs occupy both components. Fractional negative tint stores
        // the diffuse slot, leaving integer negative tints for F5 layers.
        diffuseIndex = int(-base.a*8.0);
        color.a = 0.0;
    } else if (base.a < 0.0) {
        int packedLight = int(-base.a)-1;
        diffuseIndex = -1-(packedLight >> 1);
        color.a = float(packedLight & 1)*(2.0/3.0);
    }
    // Unlit static MAP faces use a white lightmap. Its unused second UV
    // component stores the directional factor shared by edit and walk modes.
    if (camera.tint.w > 0.0) color.rgb *= lightUv.y;
    gridCoord = grid;
}
