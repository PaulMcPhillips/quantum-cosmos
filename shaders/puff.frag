// A soft cloud of gas or dust. Many of them together look like one continuous stream.
#include "common.glsl"
in vec2 vC;
flat in vec4 vPos;
flat in vec4 vLook;
flat in vec3 vMore;
flat in vec3 vX, vY, vZ;
out vec4 o;
uniform vec3 uSunPos, uSunColour;
uniform vec4 uBlock[6]; // bodies that can put a shadow on the dust
uniform int uBlocks, uGas;

void main() {
    float r2 = dot(vC, vC);
    if (r2 > 1.) discard;
    float a = exp(-r2 * 3.4) * (1. - r2) * vMore.z;
    if (uGas == 1) { // hot gas has its own light. The noise makes threads and holes in the cloud
        if (vMore.y > 12.) {
            float n = fbm(vec3(vC * 1.6 + vMore.x * 90., vMore.x * 40. + uRes.w * .05), 4);
            a *= mix(1., smoothstep(.28, .75, n) * 2.2, smoothstep(12., 30., vMore.y));
        }
        o = vec4(vLook.rgb * a, a * .12);
        return;
    }
    vec3 sun = normalize(uSunPos - vPos.xyz);
    float light = 1.;
    for (int i = 0; i < uBlocks; ++i) {
        vec3 d = uBlock[i].xyz - vPos.xyz;
        float along = dot(d, sun);
        if (along > 0.) light *= smoothstep(.96, 1.04, length(d - sun * along) / uBlock[i].w);
    }
    // Dust sends most of the light forward. Thus it is bright when the star is behind it.
    float forward = max(dot(sun, vZ), 0.);
    vec3 c = vLook.rgb * (.45 + 1.4 * pow(forward, 10.)) * light * uSunColour;
    // The brightness of hot rock grows with T^4. The picture shows less, otherwise everything is white.
    if (vLook.a > 500.) c += blackbody(min(vLook.a, 2600.)) * min(pow(vLook.a / 1700., 3.), 1.9) * .75;
    o = vec4(c * a, a);
}
