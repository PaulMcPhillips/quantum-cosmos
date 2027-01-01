// What the shaders of the scene "Evolution" share. All places are in pixels from the upper left corner of the picture.
#include "common.glsl"

// A smooth random field in two dimensions, 0..1
float hash21(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * .1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

vec2 hash22(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * vec3(.1031, .1030, .0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.xx + q.yz) * q.zy);
}

float noise2(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3. - 2. * f);
    return mix(mix(hash21(i), hash21(i + vec2(1, 0)), f.x), mix(hash21(i + vec2(0, 1)), hash21(i + vec2(1, 1)), f.x),
               f.y);
}

float fbm2(vec2 p, int n) {
    float a = .5, s = 0.;
    for (int i = 0; i < n; ++i) {
        s += a * noise2(p);
        p = mat2(1.6, 1.2, -1.2, 1.6) * p + 7.3;
        a *= .5;
    }
    return s;
}

const vec3 SUN = vec3(-.52, .62, .59);          // direction to the sun on the page: from the upper left, before the page
const vec3 SUN_COLOUR = vec3(1.5, 1.36, 1.12);  // warm light
const vec3 SKY_COLOUR = vec3(.34, .46, .66);    // light from the blue sky

// A point of the page, in pixels, becomes a place of the picture.
vec4 toScreen(vec2 p) { return vec4(p.x / uRes.x * 2. - 1., 1. - p.y / uRes.y * 2., 0., 1.); }
