#include "common.glsl"

layout(std430, binding = 0) readonly buffer A { vec4 pos[]; };

layout(std430, binding = 1) readonly buffer B { vec4 vel[]; };

uniform vec3 uEye;
uniform float uBright, uHalo, uPix; // uPix: size of 1 kpc at a distance of 1 kpc, in pixels
uniform int uColour, uGlow;         // uGlow 1: the soft light around a particle, 0: the point
uniform int uSub;                   // stars that the sharp pass draws for each particle
uniform float uSoft;                // quantity of the soft light. 0 = only sharp stars
out vec3 vCol;

void main() {
    // Each particle stands for millions of real stars. The sharp pass draws uSub stars for each particle: a
    // small group at random places with different brightness. The picture then shows single stars and not a
    // smooth fog. The random numbers come from the number of the vertex, thus a star never flickers.
    int sub = uGlow == 1 ? 1 : max(uSub, 1);
    int id = gl_VertexID / sub;
    vec4 q = pos[id];
    float type = vel[id].w;
    vec3 group = vec3(0.);
    float lum = 1.;
    if (sub > 1) {
        vec3 h = hash3(vec3(float(gl_VertexID) * .0137, 7.13, 1.37));
        // The group has the width of the softening length of the gravity: smaller is not calculated.
        float wide = type > 1.5 && type < 2.5 ? .18 : .40; // the bulge is dense, thus its group is small
        group = (h * 2. - 1.) * wide * (type > 4.5 && type < 5.5 ? 0. : 1.);
        // The light of the stars follows a steep law: very many faint stars and few bright ones. The
        // bright ones become single points in the picture, the faint ones stay a soft light. The mean of
        // the law is 1.24, thus the division keeps the light of the galaxy correct.
        lum = mix(.1, 4.5, pow(h.z, 3.)) / (1.2 * float(sub));
    }
    vec3 p = q.xyz + group - uEye;
    gl_Position = uViewProj * vec4(p, 1.);
    float d =
        length(p); // type: 0 halo, 1 old disc A, 2 bulge, 3 old disc B, 4 young stars, 5 black hole, 6 gas
    // A small point looks like a star. A large point looks like fog, thus the point stays small.
    float s = clamp(150. / d, 1.5, 7.) * uRes.y / 1080.;
    vec3 c = type < .5    ? vec3(.25, .2, .6) * uHalo
             : type < 1.5 ? vec3(1., .72, .45)
             : type < 2.5 ? vec3(1., .62, .32)
             : type < 3.5 ? vec3(.65, .78, 1.)
             : type < 4.5 ? vec3(.35, .55, 1.4)
             : type < 5.5 ? vec3(30., 12., 40.)
                          : vec3(1.2, .35, .5);
    if (uColour == 1) {
        float v = length(vel[id].xyz) / .0010227 / 500.;
        c = hsv(.66 - .66 * clamp(v, 0., 1.), .85, 1.) * (type < .5 ? uHalo : 1.);
    }
    gl_PointSize = type > 4.5 && type < 5.5 ? 14. : s;
    // 1.85: the curve of the star in stars.frag is narrow (exp(-6.5 r)). The factor gives the star the
    // same quantity of light as a wide curve.
    vCol = c * pow(2.8 / max(s * 1080. / uRes.y, 2.8), 1.7) * uBright * clamp(40. / d, .15, 1.2) * 2.2 * lum;
    if (uGlow == 1) {
        // The soft light has a width of 3 kpc. When its picture must be larger than that, it gets weaker, thus
        // the quantity of light stays correct. Each second particle is sufficient for a smooth picture. The
        // light in the bulge (type 2) is weak, because its particles are very near to each other.
        float real = 1.3 * uPix / d, size = clamp(real, 5., 44.);
        gl_PointSize = size;
        // The weight follows the width: a narrow light must be brighter to carry the same quantity of
        // light as a wide one. The last factor keeps the quantity when the point must be wider than the
        // light itself.
        // The soft light stands for the stars that the sharp pass cannot show. From near, the sharp stars
        // do this work, thus the soft light goes away: without this, each particle becomes a blob.
        float near_ = clamp(10. / max(real, 1.), 0., 1.);
        vCol = c * (type > 1.5 && type < 2.5 ? .020 : .055) * uSoft * uBright * near_ *
               min(real * real / (size * size), 1.);
        if ((id & 1) == 1 || (type > 4.5 && type < 5.5)) gl_Position = vec4(2, 2, 2, 1);
    }
    if (type < .5 && uHalo <= 0.) gl_Position = vec4(2, 2, 2, 1);
}
