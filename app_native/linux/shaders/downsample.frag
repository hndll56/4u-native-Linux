// Supersampling's way down: 4x4 linear taps over the output pixel's footprint (one bilinear tap skips texels past 2x).
void main() {
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) sum += textureLod(t, v_uv + ((vec2(x, y) + 0.5) / 4.0 - 0.5) * u.b.xy, 0.0).rgb;
    o = vec4(sum / 16.0, 1.0);
}
