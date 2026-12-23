// Stars of the Milky Way model. Each star moves on an epicycle orbit in the real gravity field, thus
// the position is an exact function of time and the time slider can go to any date.
#include "common.glsl"
layout(location = 0) in vec4 aOrbit; // guiding radius (kpc), radial amplitude, start angle, epicycle phase
layout(location = 1) in vec4 aRates; // orbit rate, epicycle rate, vertical rate (rad/Gyr), vertical amplitude
layout(location = 2) in vec4 aStar;  // vertical phase, luminosity, temperature, type
uniform vec3 uEye;
uniform mat3 uToWorld;
uniform float uGyr, uBright, uArm, uPattern;
out vec3 vCol;

void main() {
    float R0 = aOrbit.x, ph = aRates.y * uGyr + aOrbit.w, R = R0 + aOrbit.y * cos(ph),
          a = aOrbit.z - aRates.x * uGyr + 2. * aRates.x / max(aRates.y, .1) * aOrbit.y / R0 * sin(ph);
    // Spiral density wave (4 arms, pitch angle 12 degrees). It turns with its own constant speed and collects
    // the stars.
    float w = smoothstep(2.6, 4.2, R) * smoothstep(17., 11., R) * uArm;
    if (aStar.w < 2.5) {
        float th = armPhase(R, a, uPattern * uGyr);
        a -= w * (aStar.w > .5 ? .8 : .4) * sin(th) / 4.;
    }
    vec3 g = vec3(R * cos(a), R * sin(a), aRates.w * cos(aRates.z * uGyr + aStar.x));
    if (aStar.w > 2.5) {
        float b = -uPattern * 1.4 * uGyr + .47;
        g = vec3(g.x * cos(b) * 1. - g.y * sin(b) * .45, g.x * sin(b) + g.y * cos(b) * .45, g.z);
    } // the bar
    vec3 p = uToWorld * (g - uEye);
    float d = max(length(p), 1e-4);
    vec4 q = uViewProj * vec4(p / d, 1.);
    q.z = 0.;
    gl_Position = q;
    float f = aStar.y / (d * d + .02) * uBright,
          s = clamp(2.2 + .7 * sqrt(f), 2.2, aStar.w > 1.5 && aStar.w < 2.5 ? 9. : 6.) * uRes.y / 1080.;
    gl_PointSize = max(s, 1.4);
    vCol = (aStar.w > 1.5 && aStar.w < 2.5 ? vec3(1., .2, .32) : blackbody(aStar.z)) * min(f, 5.) /
           max(s * s * .3, 1.);
    if (f < .0008) gl_Position = vec4(2, 2, 2, 1);
}
