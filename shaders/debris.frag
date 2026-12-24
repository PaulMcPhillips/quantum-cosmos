// A rock in the light of the star. Large ones have an irregular shape, small ones are only a point of light.
#include "common.glsl"
in vec2 vC;
flat in vec4 vPos;
flat in vec4 vLook;
flat in vec3 vMore;
flat in vec3 vX, vY, vZ;
out vec4 o;
uniform vec3 uSunPos, uSunColour; // place of the star relative to the camera
uniform vec4 uBlock[6];           // bodies that can put a shadow on the debris: place and radius
uniform int uBlocks;

void main() {
    float large = smoothstep(3., 7., vMore.y), r2 = dot(vC, vC);
    if (r2 > 1.) discard;
    vec3 n = vX * vC.x + vY * vC.y - vZ * sqrt(1. - r2);
    if (large > 0.) { // bumps on the outline and on the surface
        vec3 q = n * 1.7 + vMore.x * 7.;
        if (r2 > 1. - large * (.1 + .75 * noise(q))) discard;
        n = normalize(n + large * (vec3(noise(q * 2.1), noise(q * 2.1 + 9.), noise(q * 2.1 + 23.)) - .5) * 1.7);
    }
    vec3 sun = normalize(uSunPos - vPos.xyz);
    float light = 1.;
    for (int i = 0; i < uBlocks; ++i) { // is this piece in the shadow of a planet?
        vec3 d = uBlock[i].xyz - vPos.xyz;
        float along = dot(d, sun);
        if (along > 0.) light *= smoothstep(.985, 1.01, length(d - sun * along) / uBlock[i].w);
    }
    // A small rock is a cloud of dust and stones. It has no dark side that the camera can see.
    light *= mix(.42 + .3 * dot(sun, -vZ), max(dot(n, sun), 0.), large);
    vec3 c = vLook.rgb * (.8 + .5 * hash1(vec3(vMore.x))) * light * uSunColour * 1.4;
    if (vLook.a > 500.) c += blackbody(vLook.a) * min(pow(vLook.a / 1700., 4.), 3.) * mix(1.6, .5 + noise(n * 4. + vMore.x) * 1.2, large);
    float a = vMore.z * mix(smoothstep(1., .35, r2), 1., large);
    o = vec4(c * a, a);
    gl_FragDepth = depthOf(vPos.xyz + n * vPos.w * large);
}
