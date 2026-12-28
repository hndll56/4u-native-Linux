// Brightness / contrast / gamma (c.x, c.y, c.z; c.w: on), then the colour filter (colour_filter.h: gamma d.x, matrix).
layout(set = 3, binding = 1) uniform M { vec4 row0, row1, row2; } m;
void main() {
    vec3 x = textureLod(t, v_uv, 0.0).rgb;
    if (u.c.w > 0.5) x = pow(clamp((x - 0.5) * u.c.y + 0.5 + u.c.x, 0.0, 1.0), vec3(1.0 / u.c.z));
    x = pow(x, vec3(u.d.x));
    vec4 v = vec4(x, 1.0);
    o = vec4(clamp(vec3(dot(m.row0, v), dot(m.row1, v), dot(m.row2, v)), 0.0, 1.0), 1.0);
}
