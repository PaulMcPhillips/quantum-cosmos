// The glow of billions of stars that are too weak to draw one by one, and the dust that hides them.
#include "common.glsl"
#include "cube.glsl"
in vec2 vUv;
out vec4 o;
uniform vec3 uEye;
uniform mat3 uToWorld;
uniform float uGyr, uPattern, uBright, uArm; // eye in galactic axes, kpc
uniform int uFace;  // -1 = the view of the camera, 0 to 5 = a face of a cube map
uniform vec4 uTile; // the part of the face that this picture fills: corner and size, 0 to 1

void main() {
    vec3 ray = uFace < 0 ? pixelRay(vUv * 2. - 1.) : faceRay(uFace, (uTile.xy + vUv * uTile.zw) * 2. - 1.);
    vec3 rd = transpose(uToWorld) * ray, ro = uEye;
    float z = 1.8, rm = 17.;
    float t0 = 0., t1 = 1e4; // limits: a flat cylinder
    if (abs(rd.z) > 1e-5) {
        vec2 s = (vec2(-z, z) - ro.z) / rd.z;
        t0 = max(t0, min(s.x, s.y));
        t1 = min(t1, max(s.x, s.y));
    } else if (abs(ro.z) > z) {
        o = vec4(0);
        return;
    }
    float A = dot(rd.xy, rd.xy), B = dot(ro.xy, rd.xy), C = dot(ro.xy, ro.xy) - rm * rm, h = B * B - A * C;
    if (h < 0.) {
        o = vec4(0);
        return;
    }
    h = sqrt(h);
    t0 = max(t0, (-B - h) / A);
    t1 = min(t1, (-B + h) / A);
    if (t1 <= t0) {
        o = vec4(0);
        return;
    }
    if (t0 <= 0.) t0 = min(.35, t1 * .5); /* the near stars are drawn one by one */
    vec3 col = vec3(0), T = vec3(1);
    int N = uFace < 0 ? 64 : 128; // the stored sky is calculated one time only, thus it can be better
    float jit = hash1(vec3(gl_FragCoord.xy, 5.)), L = t1 - t0, prev = t0;
    bool inside = t0 <= .35;
    float ba = -uPattern * 1.4 * uGyr + .47, cb = cos(ba), sb = sin(ba);
    for (int i = 0; i < N; ++i) {
        float u = (float(i) + jit) / float(N), t = t0 + L * (inside ? u * u * u : u), ds = t - prev;
        prev = t;
        vec3 p = ro + rd * t;
        float R = length(p.xy), az = abs(p.z);
        if (R > rm) continue;
        float a = atan(p.y, p.x);
        float th = armPhase(R, a, uPattern * uGyr), w = smoothstep(2.6, 4.2, R) * uArm,
              arm = mix(1., pow(.5 + .5 * cos(th), 1.6) * (1.1 + .5 * cos(2. * a)) + .45, w),
              lane = pow(.5 + .5 * cos(th + .75), 4.) * w;
        float rot = 28. * uGyr;
        vec3 q = vec3(p.xy * mat2(cos(rot), -sin(rot), sin(rot), cos(rot)), p.z);
        float n = fbm(q * vec3(2.2, 2.2, 6.) + 3., 5), n2 = fbm(q * vec3(7., 7., 15.) + 11., 4),
              disc = exp(-R / 2.9) * exp(-az / .28) * arm, edge = smoothstep(rm, 11., R);
        vec2 bp = vec2(p.x * cb + p.y * sb, (-p.x * sb + p.y * cb) / .42);
        float bar = exp(-length(vec3(bp, p.z * 2.1)) / .75) * 9. + exp(-length(p) / .22) * 30.;
        vec3 e = (vec3(1., .82, .62) * disc * 2.6 +
                  vec3(.45, .62, 1.) * disc * w * pow(arm, 1.5) * (.3 + 1.6 * n) * 1.5) *
                     edge +
                 vec3(1., .74, .46) * bar +
                 vec3(1., .22, .35) * disc * w * smoothstep(.62, .8, n2) * arm * 2.2 *
                     edge; // old stars, young stars, bar, hydrogen clouds
        float dust = exp(-az / .09) * exp(-R / 5.) * edge * (.35 + 3.2 * lane + .5 * arm) *
                     smoothstep(.36, .68, n * .65 + n2 * .4) * smoothstep(.3, 1.8, R) * 16.;
        vec3 k = vec3(.55, .78, 1.12) * dust * ds;
        col += T * e * ds * uBright;
        T *= exp(-k);
    }
    o = vec4(col, 1. - dot(T, vec3(.333)));
}
