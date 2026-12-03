shader_type spatial;
render_mode unshaded, cull_back;
uniform sampler2D indices : filter_nearest, repeat_enable;
uniform sampler2D palette : source_color, filter_nearest, repeat_disable;
uniform sampler2D baked : filter_linear, repeat_disable;
uniform bool missing;
uniform bool masked;
uniform bool lit;
uniform int mode;
void fragment() {
    float index = floor(texture(indices, UV).r * 255.0 + 0.5);
    vec3 albedo = texture(palette, vec2((index + 0.5)/256.0, 0.5)).rgb;
    if (masked && !missing && index > 254.5) discard;
    if (missing) {
        float tile = mod(floor(UV.x*4.0)+floor(UV.y*4.0),2.0);
        albedo = mix(vec3(0.17),vec3(0.78,0.21,0.56),tile);
    }
    vec3 light = lit ? texture(baked,UV2).rgb : vec3(1.0);
    ALBEDO = mode == 2 ? (lit ? light : vec3(0.2,0.08,0.24)) :
             mode == 1 ? albedo : mode == 3 ? vec3(0.22) : albedo*light;
}
