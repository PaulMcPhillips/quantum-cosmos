#include "common.glsl"

layout(std430, binding = 0) readonly buffer A { vec4 pos[]; };

layout(std430, binding = 1) readonly buffer B { vec4 vel[]; };

uniform vec3 uEye;
uniform float uBright, uHalo, uPix; // uPix: size of 1 kpc at a distance of 1 kpc, in pixels
uniform int uColour, uGlow;         // uGlow 1: the soft light around a particle, 0: the point
out vec3 vCol;

void main() {
    vec4 q = pos[gl_VertexID];
    float type = vel[gl_VertexID].w;
    vec3 p = q.xyz - uEye;
    gl_Position = uViewProj * vec4(p, 1.);
    float d =
        length(p); // type: 0 halo, 1 old disc A, 2 bulge, 3 old disc B, 4 young stars, 5 black hole, 6 gas
    float s = clamp(170. / d, 2., 9.) * uRes.y / 1080.;
    vec3 c = type < .5    ? vec3(.25, .2, .6) * uHalo
             : type < 1.5 ? vec3(1., .72, .45)
             : type < 2.5 ? vec3(1., .62, .32)
             : type < 3.5 ? vec3(.65, .78, 1.)
             : type < 4.5 ? vec3(.35, .55, 1.4)
             : type < 5.5 ? vec3(30., 12., 40.)
                          : vec3(1.2, .35, .5);
    if (uColour == 1) {
        float v = length(vel[gl_VertexID].xyz) / .0010227 / 500.;
        c = hsv(.66 - .66 * clamp(v, 0., 1.), .85, 1.) * (type < .5 ? uHalo : 1.);
    }
    gl_PointSize = type > 4.5 && type < 5.5 ? 14. : s;
    vCol = c * pow(2.8 / max(s * 1080. / uRes.y, 2.8), 1.7) * uBright * clamp(40. / d, .15, 1.2) * 1.2;
    if (uGlow == 1) {
        // The soft light has a width of 3 kpc. When its picture must be larger than that, it gets weaker, thus
        // the quantity of light stays correct. Each second particle is sufficient for a smooth picture. The
        // light in the bulge (type 2) is weak, because its particles are very near to each other.
        float real = 3. * uPix / d, size = clamp(real, 6., 72.);
        gl_PointSize = size;
        vCol = c * (type > 1.5 && type < 2.5 ? .004 : .011) * uBright * min(real * real / (size * size), 1.);
        if ((gl_VertexID & 1) == 1 || (type > 4.5 && type < 5.5)) gl_Position = vec4(2, 2, 2, 1);
    }
    if (type < .5 && uHalo <= 0.) gl_Position = vec4(2, 2, 2, 1);
}
