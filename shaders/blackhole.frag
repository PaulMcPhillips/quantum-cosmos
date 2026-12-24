// Light near a black hole that does not rotate. Unit: Schwarzschild radius. Each pixel follows a light ray
// backward with the exact photon equation of the Schwarzschild metric: d2x/dl2 = -3/2 h^2 x / r^5, h = |x
// cross dx/dl|.
#include "common.glsl"
in vec2 vUv;
out vec4 o;
uniform vec3 uEye;
uniform float uTime, uDiscIn, uDiscOut, uTemp, uDiscOn, uJet, uLensing, uDoppler, uGridOn, uSky; // uSky = brightness of the stars
uniform vec4 uBody[6];
uniform vec4 uBodyCol[6];
uniform int uBodies;

vec3 sky(vec3 d) { // stars and a galaxy band
    vec3 c = vec3(0);
    for (int k = 0; k < 3; ++k) {
        float s = 60. * pow(1.9, float(k));
        vec3 q = d * s, g = floor(q);
        vec3 r = hash3(g + float(k) * 13.);
        if (r.x > .82) {
            vec3 m = g + .3 + .4 * hash3(g + 5.);
            float l = length(normalize(m) - d) * s, b = pow(r.y, 9.) * 9. + .35;
            c += blackbody(mix(3200., 14000., r.z * r.z)) * b * exp(-l * l * 90.);
        }
    }
    vec3 n = normalize(vec3(.35, -.5, .8));
    float b = dot(d, n), f = fbm(d * 4., 5), f2 = fbm(d * 11. + 4., 4);
    vec3 band = mix(vec3(.55, .62, .9), vec3(1., .78, .55),
                    smoothstep(.2, 1., dot(d, normalize(cross(n, vec3(0, 0, 1))))));
    c += band * exp(-b * b * 26.) * (.05 + .5 * f * f) *
                   (1. - .85 * smoothstep(.42, .7, f2) * exp(-b * b * 130.)) * .3;
    return c * uSky;
}

vec4 disc(vec3 p, vec3 v, float h2) {
    float r = length(p.xy);
    if (r < uDiscIn || r > uDiscOut) return vec4(0);
    float om = sqrt(.5 / (r * r * r)); // Kepler rotation rate (c = rs = 1)
    // Temperature of a thin disc (Shakura & Sunyaev). The maximum is outside of the inner edge.
    float x = uDiscIn / r, T = uTemp * pow(max(x * x * x * (1. - sqrt(x)), 0.) / .0567, .25);
    vec3 vel = vec3(-p.y, p.x, 0.) * om;
    float g = sqrt(max(1. - 1.5 / r, .02)) / (1. + dot(normalize(v), vel) * 1.);
    g = mix(1., g, uDoppler); // Doppler shift and gravitational redshift
    float a = atan(p.y, p.x) - om * uTime, s = 0.;
    for (int k = 0; k < 2; ++k) {
        float ph = fract(uTime * .004 + float(k) * .5),
              an = atan(p.y, p.x) - om * (uTime * 0. + (ph - .5) * 250.);
        s += (1. - abs(ph * 2. - 1.)) *
             fbm(vec3(cos(an) * r * .9, sin(an) * r * .9, r * 2.6 + float(k) * 40.), 5);
    } // turbulence that moves with the gas
    float ed = smoothstep(uDiscIn, uDiscIn * 1.12, r) * smoothstep(uDiscOut, uDiscOut * .55, r),
          den = ed * (.25 + 1.9 * s * s);
    vec3 c = blackbody(T * g) * pow(g, 4.) * pow(T / uTemp, 4.) * den * 2.2;
    return vec4(c, clamp(den * 1.6, 0., .96));
}

void main() {
    if (uLensing <= 0. && uDiscOn <= 0.) {
        o = vec4(sky(pixelRay(vUv * 2. - 1.)), 1.);
        return;
    }
    vec3 p = uEye, v = pixelRay(vUv * 2. - 1.), col = vec3(0);
    float T = 1., h2 = dot(cross(p, v), cross(p, v)), far = max(length(uEye) * 1.5, 40.);
    bool cap = false;
    float depth = 0.;
    for (int i = 0; i < 420; ++i) {
        float r2 = dot(p, p), r = sqrt(r2);
        if (r < 1.) {
            cap = true;
            break;
        }
        if (r > far && dot(p, v) > 0.) break;
        float dt = clamp(r * .06, .02, 3.);
        dt *= clamp(abs(r - 1.5) + .25, .25, 1.);
        if (abs(p.z) < dt * 1.5 && r < uDiscOut * 1.2) dt = max(min(dt, abs(p.z) * .6 + .03), .02);
        vec3 a0 = -1.5 * uLensing * h2 * p / (r2 * r2 * r), vm = v + a0 * dt * .5, q = p + vm * dt;
        float rq = dot(q, q);
        vec3 vn = vm - 1.5 * uLensing * h2 * q / (rq * rq * sqrt(rq)) * dt * .5; // velocity Verlet step
        for (int b = 0; b < uBodies; ++b) {
            vec3 s = q - p, w = uBody[b].xyz - p;
            float l = length(s), k = clamp(dot(w, s) / (l * l), 0., 1.);
            vec3 e = p + s * k - uBody[b].xyz;
            float R = uBody[b].w, d = length(e);
            if (d < R) {
                vec3 sd = s / l;
                float bb = dot(-w, sd), hh = bb * bb - dot(w, w) + R * R;
                vec3 n = normalize(p + sd * (-bb - sqrt(max(hh, 0.))) - uBody[b].xyz);
                float mu = max(dot(n, -sd), 0.);
                col += T * uBodyCol[b].rgb * uBodyCol[b].a * (.35 + .65 * mu) *
                       (.8 + .4 * fbm(n * 6. + uTime * .01, 4));
                T = 0.;
                break;
            }
            col += T * uBodyCol[b].rgb * uBodyCol[b].a * .012 * l * R * R / (d * d);
        }
        if (T <= 0.) break;
        if (uJet > 0.) {
            float z = abs(q.z), R = length(q.xy), wj = .35 + z * .09;
            if (z > 1.2) {
                float an = atan(q.y, q.x);
                float j = exp(-R * R / (wj * wj)) * exp(-z * .05) *
                          (.55 + .9 * noise(vec3(cos(an + z * .8) * 2., sin(an + z * .8) * 2.,
                                                 z * .9 - uTime * .25)));
                col += T * vec3(.35, .55, 1.) * j * dt * uJet * .22 / (wj + .5);
            }
        }
        if (uDiscOn > .5 && p.z * q.z < 0.) {
            float k = p.z / (p.z - q.z);
            vec3 m = mix(p, q, k);
            vec4 c = disc(m, v, h2);
            col += T * c.rgb * uDiscOn;
            T *= 1. - c.a;
            if (T < .01) break;
        }
        p = q;
        v = vn;
    }
    if (!cap) col += T * sky(normalize(v));
    o = vec4(col, 1.);
}
