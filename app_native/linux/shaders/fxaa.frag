float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
void main() {
    vec2 p = u.a.xy;
    vec3 m = textureLod(t, v_uv, 0.0).rgb;
    float lM = luma(m);
    float nw = luma(textureLod(t, v_uv + vec2(-p.x, -p.y), 0.0).rgb), ne = luma(textureLod(t, v_uv + vec2(p.x, -p.y), 0.0).rgb);
    float sw = luma(textureLod(t, v_uv + vec2(-p.x, p.y), 0.0).rgb), se = luma(textureLod(t, v_uv + p, 0.0).rgb);
    float lo = min(lM, min(min(nw, ne), min(sw, se))), hi = max(lM, max(max(nw, ne), max(sw, se)));
    o = vec4(m, 1.0);
    if (hi - lo < max(0.045, hi * 0.125)) return;
    vec2 dir = vec2(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
    float reduce = max((nw + ne + sw + se) * 0.03125, 1.0 / 128.0);
    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), vec2(-6.0), vec2(6.0)) * p;
    vec3 a = 0.5 * (textureLod(t, v_uv - dir / 6.0, 0.0).rgb + textureLod(t, v_uv + dir / 6.0, 0.0).rgb);
    vec3 b = a * 0.5 + 0.25 * (textureLod(t, v_uv - dir * 0.5, 0.0).rgb + textureLod(t, v_uv + dir * 0.5, 0.0).rgb);
    float lb = luma(b);
    o.rgb = (lb < lo || lb > hi) ? a : b;
}
