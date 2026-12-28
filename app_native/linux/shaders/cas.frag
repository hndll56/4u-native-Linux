// Contrast adaptive sharpening (the method of AMD FidelityFX CAS): less where the contrast is already high.
void main() {
    vec2 p = u.a.xy;
    vec3 e = textureLod(t, v_uv, 0.0).rgb;
    vec3 b = textureLod(t, v_uv - vec2(0, p.y), 0.0).rgb, h = textureLod(t, v_uv + vec2(0, p.y), 0.0).rgb;
    vec3 d = textureLod(t, v_uv - vec2(p.x, 0), 0.0).rgb, f = textureLod(t, v_uv + vec2(p.x, 0), 0.0).rgb;
    vec3 lo = min(e, min(min(b, h), min(d, f))), hi = max(e, max(max(b, h), max(d, f)));
    vec3 k = sqrt(clamp(min(lo, 1.0 - hi) / max(hi, vec3(1e-4)), 0.0, 1.0)) * (-1.0 / mix(8.0, 5.0, u.c.x));
    o = vec4(clamp((e + k * (b + d + f + h)) / (1.0 + 4.0 * k), 0.0, 1.0), 1.0);
}
