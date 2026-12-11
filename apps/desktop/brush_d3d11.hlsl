cbuffer Camera : register(b0) {
    row_major float4x4 viewMatrix;
    float2 lens;
    float farClip, worldSpace;
    float focalPixels, gridStep, uvGrid, masked;
    float4 pickingColor;
    float modelTint;
};
struct Vertex {
    float3 position : POSITION;
    float2 uv : TEXCOORD0;
    float2 lightUv : TEXCOORD1;
    float4 color : COLOR0;
    float4 grid : TEXCOORD2;
};
struct Pixel {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float2 lightUv : TEXCOORD1;
    float4 color : COLOR0;
    float4 grid : TEXCOORD2;
    float clipDistance : SV_ClipDistance0;
};
Pixel vsMain(Vertex v) {
    Pixel p;
    float3 view = worldSpace ? mul(viewMatrix, float4(v.position, 1)).xyz : v.position;
    p.position = float4(view.xy * lens, 1, view.z);
    p.clipDistance = worldSpace && farClip > 0 ? farClip - view.z : 1;
    p.uv = v.uv;
    p.lightUv = v.lightUv;
    p.color = v.color;
    p.grid = v.grid;
    return p;
}
Texture2D diffuse : register(t0);
Texture2D lightmap : register(t1);
SamplerState repeated : register(s0);
SamplerState clamped : register(s1);
bool onLine(float coordinate, float step, float footprint) {
    return footprint < step * .42 && abs(coordinate - step * round(coordinate / step)) <= min(step * .22, footprint * .7);
}
struct Output { float4 color : SV_Target0; float4 id : SV_Target1; };
Output psMain(Pixel p) {
    float4 sampleColor = diffuse.Sample(repeated, p.uv);
    if (masked && sampleColor.a < .5) discard;
    float3 rgb = saturate(sampleColor.rgb * p.color.rgb * lightmap.Sample(clamped, p.lightUv).rgb);
    rgb = lerp(rgb, float3(1, 0, 0), max(p.color.a, modelTint));
    if (gridStep > 0 || uvGrid) {
        // This projection stores reciprocal view distance in the depth buffer.
        float footprint = max(.01, 1 / (p.position.z * focalPixels));
        if (gridStep > 0 && (onLine(p.grid.x, gridStep, footprint) || onLine(p.grid.y, gridStep, footprint)))
            rgb = float3(82, 210, 220) / 255;
        float2 texelWidth = max(.01, max(abs(ddx(p.grid.zw)), abs(ddy(p.grid.zw))));
        if (uvGrid && onLine(p.grid.z, 16, texelWidth.x)) rgb = float3(245, 58, 44) / 255;
        if (uvGrid && onLine(p.grid.w, 16, texelWidth.y)) rgb = float3(77, 238, 68) / 255;
    }
    Output output;
    output.color = float4(rgb, 1);
    output.id = pickingColor;
    return output;
}
