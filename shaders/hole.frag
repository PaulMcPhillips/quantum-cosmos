// A black hole in front of a finished picture. The shader follows each light ray backward through the curved
// space, with the exact photon equation of the Schwarzschild metric (see blackhole.frag). Then it reads the
// colour at the place that the bent ray reaches, from a copy of the picture. Unit: Schwarzschild radius.
#include "common.glsl"
in vec3 vP;
out vec4 o;
uniform vec3 uCentre;
uniform mat3 uDisc; // axes of the gas disc. z = its axis of rotation
uniform float uOuter, uUnit, uGas, uTemp, uTime, uSkyLight;
layout(binding = 0) uniform sampler2D uPicture;
layout(binding = 1) uniform sampler2D uDepths;
layout(binding = 2) uniform samplerCube uSky; // the Milky Way, for rays that leave the picture

const float inside = 3., outside = 13.; // edges of the disc. 3 = last stable orbit

vec4 disc(vec3 p, vec3 v) {
    float r = length(p.xy);
    if (r < inside || r > outside) return vec4(0);
    float om = sqrt(.5 / (r * r * r)); // turns of the gas (law of Kepler)
    // Temperature of a thin disc (Shakura & Sunyaev). The maximum is outside of the inner edge.
    float x = inside / r, T = uTemp * pow(max(x * x * x * (1. - sqrt(x)), 0.) / .0567, .25);
    // Doppler shift and gravitational redshift: the side that comes toward the camera is brighter.
    float g = sqrt(max(1. - 1.5 / r, .02)) / (1. + dot(normalize(v), vec3(-p.y, p.x, 0.) * om));
    float s = 0.;
    for (int k = 0; k < 2; ++k) { // turbulence that moves with the gas
        float ph = fract(uTime * .06 + float(k) * .5), an = atan(p.y, p.x) - om * (ph - .5) * 90.;
        s += (1. - abs(ph * 2. - 1.)) * fbm(vec3(cos(an) * r * .9, sin(an) * r * .9, r * 2.6 + float(k) * 40.), 5);
    }
    float edge = smoothstep(inside, inside * 1.12, r) * smoothstep(outside, outside * .5, r), den = edge * (.25 + 1.9 * s * s);
    return vec4(blackbody(T * g) * pow(g, 4.) * pow(T / uTemp, 4.) * den * 3., clamp(den * 1.6, 0., .96) * uGas);
}

void main() {
    // An object in front of the hole stays visible. Behind the hole, only the black disc hides the lines that
    // the program draws later. For all other rays the depth of the picture does not change.
    float mine = depthOf(uCentre * uUnit), old = texelFetch(uDepths, ivec2(gl_FragCoord.xy), 0).r;
    if (old > mine) discard;
    vec3 d = normalize(vP), eye = -uCentre;
    float b = dot(eye, d), h = uOuter * uOuter - dot(eye - d * b, eye - d * b);
    if (h <= 0. || -b + sqrt(h) < 0.) discard;
    mat3 inv = transpose(uDisc);
    vec3 p = inv * (eye + d * max(-b - sqrt(h), 0.)), v = inv * d, col = vec3(0);
    float h2 = dot(cross(p, v), cross(p, v)), pass = 1.;
    bool lost = false;
    for (int i = 0; i < 240; ++i) {
        float r2 = dot(p, p), r = sqrt(r2);
        if (r < 1.) {
            lost = true;
            break;
        }
        if (r > uOuter * 1.001 && dot(p, v) > 0.) break;
        float dt = clamp(r * .09, .03, 4.) * clamp(abs(r - 1.5) + .25, .25, 1.);
        if (uGas > 0. && abs(p.z) < dt * 1.5 && r < outside * 1.3) dt = max(min(dt, abs(p.z) * .6 + .03), .02);
        vec3 vm = v - 1.5 * h2 * p / (r2 * r2 * r) * dt * .5, q = p + vm * dt;
        float rq = dot(q, q);
        if (uGas > 0. && p.z * q.z < 0.) { // the ray goes through the plane of the disc
            vec4 c = disc(mix(p, q, p.z / (p.z - q.z)), vm);
            col += pass * c.rgb * uGas;
            pass *= 1. - c.a;
        }
        p = q;
        v = vm - 1.5 * h2 * q / (rq * rq * sqrt(rq)) * dt * .5;
    }
    if (!lost) {
        vec3 from = (uCentre + uDisc * p) * uUnit;
        // Far from the hole the bending is weak. Near the edge of this area it goes to zero, thus the edge is
        // not visible.
        v = normalize(mix(d, normalize(uDisc * v), smoothstep(uOuter, uOuter * .45, sqrt(max(uOuter * uOuter - h, 0.)))));
        // Which object does the bent ray reach? Start with an object at infinity, then use its real distance.
        vec4 x = vec4(v, 0);
        vec2 uv = vec2(0);
        bool seen = false;
        for (int k = 0; k < 5; ++k) {
            vec4 c = uViewProj * x;
            uv = c.xy / c.w * .5 + .5;
            seen = c.w > 0. && clamp(uv, 0., 1.) == uv;
            if (!seen) break;
            float z = texture(uDepths, uv).r, way = dot(v, uFwd.xyz);
            if (z <= 0.) break;
            float s = (uExtra.x / z - dot(from, uFwd.xyz)) / way;
            if (s <= 0.) break; // this object is in front of the hole
            x = vec4(from + v * s, 1);
        }
        col += pass * (seen ? textureLod(uPicture, uv, 0.).rgb : texture(uSky, v).rgb * uSkyLight);
    }
    o = vec4(col, 1.);
    gl_FragDepth = lost || pass < .5 ? mine : old;
}
