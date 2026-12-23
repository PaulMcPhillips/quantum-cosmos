// Physically based light for atoms and other small objects: GGX highlights and a soft studio environment.
vec3 studio(vec3 d, float rough) { // a simple environment: dark floor, blue-grey sky, two soft lamps
    vec3 c = mix(vec3(.02, .022, .03), vec3(.16, .2, .28), smoothstep(-.6, 1., d.z));
    float w = mix(60., 4., rough);
    c += vec3(1.9, 1.75, 1.6) * pow(max(dot(d, normalize(vec3(.5, .6, .8))), 0.), w) +
         vec3(.35, .5, .9) * pow(max(dot(d, normalize(vec3(-.8, -.3, .3))), 0.), w);
    return c;
}

vec3 shade(vec3 n, vec3 v, vec3 base, float metal, float rough) {
    vec3 F0 = mix(vec3(.04), base, metal), col = vec3(0);
    float nv = max(dot(n, v), 1e-3), a = rough * rough;
    vec3 L[2] = vec3[](normalize(uRight.xyz * .5 + uUp.xyz * .8 - uFwd.xyz * .6),
                       normalize(-uRight.xyz * .9 - uUp.xyz * .2 - uFwd.xyz * .2));
    vec3 I[2] = vec3[](vec3(2.6, 2.5, 2.35), vec3(.35, .5, .8));
    for (int i = 0; i < 2; ++i) {
        vec3 h = normalize(L[i] + v);
        float nl = max(dot(n, L[i]), 0.), nh = max(dot(n, h), 0.), q = nh * nh * (a * a - 1.) + 1.;
        float D = a * a / (PI * q * q), k = a * .5,
              G = 1. / ((nl * (1. - k) + k) * (nv * (1. - k) + k) * 4. + 1e-4);
        vec3 F = F0 + (1. - F0) * pow(1. - max(dot(h, v), 0.), 5.);
        col += I[i] * nl * (base * (1. - metal) * (1. - F) / PI + D * G * F);
    }
    vec3 F = F0 + (1. - F0) * pow(1. - nv, 5.);
    col += base * (1. - metal) * studio(n, 1.) * .55 + F * studio(reflect(-v, n), rough) * .8;
    return col;
}
