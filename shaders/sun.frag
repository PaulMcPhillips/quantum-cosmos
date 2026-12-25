// A star: surface with limb darkening, granulation and spots, and a corona. Units: star radii.
#include "common.glsl"
in vec3 vP;
out vec4 o;
uniform vec3 uCentre;
uniform mat3 uRot;
uniform float uTemp, uUnit, uOuter, uPower, uSeed;
uniform int uHasTex, uPart; // part 0: the corona, part 1: the star itself
layout(binding = 0) uniform sampler2D uTex;
// The plasma of the surface (see engine/physics/weather.h). Red: the temperature of the cells, 128 =
// the mean. Green: the spots, above 128 dark and below 128 bright. uPlasma grows from 0 to 1 while the
// camera comes near, thus the surface does not change suddenly.
layout(binding = 1) uniform sampler2D uPlasmaTex;
uniform float uPlasma;

void main() {
    vec3 d = normalize(vP);
    float b = dot(d, uCentre);
    vec3 q = uCentre - d * b;
    float r2 = dot(q, q), r = sqrt(r2), h = 1. - r2;
    vec3 tint = blackbody(uTemp), col = vec3(0);
    float a = 0., t = b;
    float T = uRes.w * .03;
    vec3 side = q / max(r, 1e-4);
    bool disc = h > 0. && b > 0.;
    if (disc != (uPart == 1)) discard;
    float ang = fbm(side * 2.5 + vec3(0, 0, T) + uSeed, 4), ray = pow(fbm(side * 9. + T * .6 + uSeed, 4), 2.);
    if (disc) {
        t = b - sqrt(h);
        vec3 n = d * t - uCentre, p = transpose(uRot) * n;
        float mu = max(dot(n, -d), 0.); // limb darkening, solar values for red, green, blue
        vec3 limb = 1. - vec3(.52, .64, .78) * (1. - mu) - vec3(.08, .06, .02) * (1. - mu) * (1. - mu);
        float gr = fbm(p * 28. + T * 2., 4), gr2 = noise(p * 90. + T * 5.), spot = 1.;
        vec3 s = pow(tint, vec3(uTemp < 7500. ? 2.6 : 1.5)); // a strong filter makes the colour of the star visible
        vec2 uv = vec2(atan(p.y, p.x) / (2. * PI) + .5, .5 - asin(clamp(p.z, -1., 1.)) / PI);
        if (uHasTex == 1) {
            vec3 m = texture(uTex, uv).rgb;
            s *= (1.1 + 3. * m.g) * mix(vec3(1), vec3(1.05, .88, .62), .55); // hot and cool areas
        } else if (uTemp < 7500. && uPlasma < .999) { // only stars with convection have spots
            spot = smoothstep(.72, .62, fbm(p * 4. + uSeed, 5));
        }
        col = s * limb * (.65 + .6 * gr + .18 * gr2) * mix(.25, 1., spot) * uPower;
        if (uPlasma > 0.) {
            // The model of the plasma. The cells carry a difference of temperature of about 8 % of the
            // temperature of the star, and a spot is 30 % colder than the gas around it. The law of
            // Stefan and Boltzmann (light ~ T^4) turns that into light, and the colour comes from the
            // law of Planck: a cool spot is not only darker but also redder.
            vec2 pl = texture(uPlasmaTex, uv).rg * 2. - 1.;
            float warm = 1. + .08 * pl.x - (pl.y > 0. ? .30 : .10) * pl.y;
            // A spot stands lower than the surface around it, thus at the edge of the disc the wall of
            // the spot hides it (the effect of Wilson). The cells also become flat there.
            float face = smoothstep(0., .35, mu);
            warm = mix(1., warm, uPlasma * mix(.35, 1., face));
            // The brightness follows T^4, and the colour follows the two black bodies: both have their
            // largest channel at 1, thus the ratio holds only the change of colour.
            vec3 hot = blackbody(uTemp * warm);
            col *= pow(warm, 4.) * mix(vec3(1), hot / max(tint, vec3(1e-3)), uPlasma * .7);
        }
        col += tint * vec3(1, .4, .15) * pow(1. - mu, 5.) * uPower * .25;
        a = 1.;
    } else {
        float x = r - 1.;
        float c = exp(-x * 14.) * .9 +
                  (.10 + .22 * ang + .25 * ray) / (r2 * r2 * r) * smoothstep(uOuter, uOuter * .3, r);
        col = mix(tint, vec3(1), .3) * c * uPower * .16;
        float pr = smoothstep(.055, .0, x) *
                   smoothstep(.55, .75, fbm(side * 7. + vec3(0, 0, T * .5) + uSeed * 2., 5));
        col += vec3(1, .22, .08) * pr * uPower * .5 * step(uTemp, 7500.);
    }
    if (max(col.r, col.b) < 1e-4) discard;
    o = vec4(col, a);
    gl_FragDepth = uExtra.x / max(dot(d * t * uUnit, uFwd.xyz), uExtra.x);
}
