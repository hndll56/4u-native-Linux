float w(float x) {
    if (abs(x) < 1e-4) return 1.0;
    if (abs(x) >= 2.0) return 0.0;
    float p = 3.14159265 * x;
    return 2.0 * sin(p) * sin(p * 0.5) / (p * p);
}
void main() {
    vec2 at = v_uv * u.a.zw - 0.5, base = floor(at), f = at - base;
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int y = -1; y <= 2; ++y)
        for (int x = -1; x <= 2; ++x) {
            float k = w(float(x) - f.x) * w(float(y) - f.y);
            sum += k * texelFetch(t, clamp(ivec2(base) + ivec2(x, y), ivec2(0), ivec2(u.a.zw) - 1), 0).rgb;
            total += k;
        }
    o = vec4(clamp(sum / total, 0.0, 1.0), 1.0);
}
