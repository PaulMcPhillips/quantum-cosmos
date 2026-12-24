in vec2 vUv;
out vec4 o;
layout(binding = 0) uniform sampler2D uTex;
layout(binding = 1) uniform sampler2D uGlow;
layout(binding = 2) uniform sampler2D uAoTex;
uniform float uExposure, uBloom, uAo, uVignette, uContrast, uSaturation;

vec3 aces(vec3 x) { // ACES film curve (fit of Stephen Hill)
    x = mat3(.59719, .076, .0284, .35458, .90834, .13383, .04823, .01566, .83777) * x;
    x = (x * (x + .0245786) - .000090537) / (x * (.983729 * x + .432951) + .238081);
    return clamp(mat3(1.60475, -.10208, -.00327, -.53108, 1.10813, -.07276, -.07367, -.00605, 1.07602) * x,
                 0., 1.);
}

void main() {
    vec3 c = max(texture(uTex, vUv).rgb, 0.);
    if (any(isnan(c)) || any(isinf(c))) c = vec3(0);
    if (uAo > 0.) {
        float a = 0.;
        vec2 t = 1. / vec2(textureSize(uAoTex, 0));
        for (int y = -2; y < 3; ++y)
            for (int x = -2; x < 3; ++x) a += texture(uAoTex, vUv + vec2(x, y) * t).r;
        c *= mix(1., a / 25., uAo);
    }
    c += texture(uGlow, vUv).rgb * uBloom;
    vec2 q = vUv - .5;
    c *= 1. - uVignette * dot(q, q) * 1.6;
    c *= uExposure * 1.6;
    // Contrast around middle grey (0.18). The change is on a logarithmic scale, as our eyes see light.
    c = .18 * pow(max(c, 0.) / .18, vec3(uContrast));
    c = max(mix(vec3(dot(c, vec3(.2126, .7152, .0722))), c, uSaturation), 0.);
    c = pow(aces(c), vec3(1. / 2.2));
    float n = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);
    o = vec4(c + (n - .5) / 255., dot(c, vec3(.299, .587, .114)));
} // the noise prevents colour bands
