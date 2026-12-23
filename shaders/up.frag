in vec2 vUv;
out vec4 o;
layout(binding = 0) uniform sampler2D uTex;

void main() {
    vec2 t = 1. / vec2(textureSize(uTex, 0));
    vec3 s = vec3(0);
    for (int y = -1; y < 2; ++y)
        for (int x = -1; x < 2; ++x)
            s += texture(uTex, vUv + vec2(x, y) * t).rgb * float((2 - abs(x)) * (2 - abs(y))) / 16.;
    o = vec4(s, 1.);
}
