in vec2 vUv;
out vec4 o;
layout(binding = 0) uniform sampler2D uTex;
uniform int uFirst;

void main() { // 13-sample filter (Jimenez 2014). In the first pass, limit very bright pixels to prevent
              // flicker.
    vec2 t = 1. / vec2(textureSize(uTex, 0));
    vec3 s = vec3(0);
    float w = 0.;
    vec2 k[13] =
        vec2[](vec2(-2, -2), vec2(0, -2), vec2(2, -2), vec2(-2, 0), vec2(0, 0), vec2(2, 0), vec2(-2, 2),
               vec2(0, 2), vec2(2, 2), vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1));
    float q[13] =
        float[](.03125, .0625, .03125, .0625, .125, .0625, .03125, .0625, .03125, .125, .125, .125, .125);
    for (int i = 0; i < 13; ++i) {
        vec3 c = max(texture(uTex, vUv + k[i] * t).rgb, 0.);
        float a = q[i];
        if (any(isnan(c)) || any(isinf(c))) continue;
        if (uFirst == 1) a /= 1. + max(c.r, max(c.g, c.b)) * .15;
        s += c * a;
        w += a;
    }
    o = vec4(s / max(w, 1e-6), 1.);
}
