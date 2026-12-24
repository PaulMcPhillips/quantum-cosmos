in vec2 vUv;
out vec4 o;
layout(binding = 0) uniform sampler2D uTex;
uniform int uOn;

void main() { // FXAA, short version (Timothy Lottes)
    vec4 m = texture(uTex, vUv);
    if (uOn == 0) {
        o = vec4(m.rgb, 1.);
        return;
    }
    vec2 t = 1. / vec2(textureSize(uTex, 0));
    float a = texture(uTex, vUv - t).a, b = texture(uTex, vUv + vec2(t.x, -t.y)).a,
          c = texture(uTex, vUv + vec2(-t.x, t.y)).a, d = texture(uTex, vUv + t).a,
          lo = min(m.a, min(min(a, b), min(c, d))), hi = max(m.a, max(max(a, b), max(c, d)));
    if (hi - lo < max(.04, hi * .1)) {
        o = vec4(m.rgb, 1.);
        return;
    }
    float rl = 9., rh = 0.;
    for (int i = 0; i < 8; ++i) {
        float k = float(i) * .7853982, s = texture(uTex, vUv + vec2(cos(k), sin(k)) * 5. * t).a;
        rl = min(rl, s);
        rh = max(rh, s);
    }
    // The area around has only one brightness, or it is much darker than this place: this is a small star or a
    // small planet, not an edge. Without this test, small round points become crosses.
    if (rh - rl < .06 || rh < mix(lo, hi, .4)) {
        o = vec4(m.rgb, 1.);
        return;
    }
    vec2 v = vec2(-((a + b) - (c + d)), (a + c) - (b + d));
    float r = max((a + b + c + d) * .03125, .0078);
    v = clamp(v / (min(abs(v.x), abs(v.y)) + r), -8., 8.) * t;
    vec4 p = .5 * (texture(uTex, vUv - v / 6.) + texture(uTex, vUv + v / 6.)),
         q = p * .5 + .25 * (texture(uTex, vUv - v * .5) + texture(uTex, vUv + v * .5));
    o = vec4(q.a < lo || q.a > hi ? p.rgb : q.rgb, 1.);
}
