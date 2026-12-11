#version 450
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 surfaceColor;
layout(location = 0) out vec4 pixel;
void main() {
    vec3 dx = dFdx(worldPosition);
    vec3 dy = dFdy(worldPosition);
    vec3 normal = abs(cross(dx, dy));
    vec2 uv = normal.z >= max(normal.x, normal.y) ? worldPosition.xy :
              normal.x >= normal.y ? worldPosition.yz : worldPosition.xz;
    vec2 cell = uv / 32.0;
    vec2 width = max(fwidth(cell), vec2(0.001));
    vec2 lines = 1.0 - smoothstep(vec2(0.0), width, abs(fract(cell - 0.5) - 0.5));
    lines *= 1.0 - smoothstep(vec2(0.15), vec2(0.55), width);
    pixel = vec4(mix(surfaceColor, surfaceColor * 0.67, max(lines.x, lines.y)), 1.0);
}
