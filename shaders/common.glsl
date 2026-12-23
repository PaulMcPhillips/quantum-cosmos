// Data and functions that all shaders can use.
layout(std140, binding = 0) uniform Frame {
    mat4 uViewProj;         // the camera is at the origin
    vec4 uRes;              // width, height, tan(fov / 2), time in seconds
    vec4 uRight, uUp, uFwd; // camera axes
    vec4 uExtra;            // x = near plane
};

const float PI = 3.14159265;

float hash1(vec3 p) {
    p = fract(p * .1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}

vec3 hash3(vec3 p) {
    p = fract(p * vec3(.1031, .1030, .0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.xxy + p.yxx) * p.zyx);
}

float noise(vec3 p) { // smooth random field, 0..1
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3. - 2. * f);
    return mix(mix(mix(hash1(i), hash1(i + vec3(1, 0, 0)), f.x),
                   mix(hash1(i + vec3(0, 1, 0)), hash1(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(hash1(i + vec3(0, 0, 1)), hash1(i + vec3(1, 0, 1)), f.x),
                   mix(hash1(i + vec3(0, 1, 1)), hash1(i + vec3(1, 1, 1)), f.x), f.y),
               f.z);
}

float fbm(vec3 p, int n) {
    float a = .5, s = 0.;
    for (int i = 0; i < n; ++i) {
        s += a * noise(p);
        p = p * 2.03 + 17.1;
        a *= .5;
    }
    return s;
}

float armPhase(float R, float a,
               float turn) { // angle inside the spiral pattern: 4 arms, pitch angle 12 degrees. The noise
                             // makes the arms irregular, as in real galaxies.
    a += turn;
    vec3 q = vec3(R * cos(a), R * sin(a), 4.);
    return 4. * a - 4. * log(max(R, .1) / 8.178) / tan(.2094) + 1.2 + (fbm(q * .42, 3) - .44) * 7. +
           (fbm(q * 1.7 + 9., 3) - .44) * 2.4;
}

vec3 blackbody(float T) { // colour of a hot body, linear RGB, largest channel = 1
    float t = clamp(T, 1000., 40000.) / 100.;
    vec3 c;
    c.r = t <= 66. ? 1. : 1.2929 * pow(t - 60., -.1332);
    c.g = t <= 66. ? .39008 * log(t) - .63184 : 1.12989 * pow(t - 60., -.0755);
    c.b = t >= 66. ? 1. : t <= 19. ? 0. : .54321 * log(t - 10.) - 1.19625;
    return pow(clamp(c, 0., 1.), vec3(2.2));
}

vec3 pixelRay(vec2 ndc) {
    return normalize(uFwd.xyz + uRes.z * (ndc.x * uRes.x / uRes.y * uRight.xyz + ndc.y * uUp.xyz));
}

float depthOf(vec3 rel) { return uExtra.x / max(dot(rel, uFwd.xyz), uExtra.x); } // reversed-Z depth

vec3 hsv(float h, float s, float v) {
    return v * mix(vec3(1), clamp(abs(fract(h + vec3(1, 2. / 3., 1. / 3.)) * 6. - 3.) - 1., 0., 1.), s);
}
