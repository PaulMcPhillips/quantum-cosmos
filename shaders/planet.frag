// Draws one planet or moon as an exact ellipsoid with atmosphere, clouds, night lights and rings.
// All lengths are in units of the equatorial radius.
#include "common.glsl"
in vec3 vP;
layout(location = 0) out vec4 o;
uniform vec3 uCentre, uSun, uColour, uAirColour;
uniform mat3 uRot;
uniform float uFlat, uSunAngle, uAirHeight, uAirDensity, uUnit, uSeed, uTexWidth, uLight, uAmbient,
    uCloudShift, uKind;
uniform int uHasTex, uEarth, uCraters, uShadowCount;
uniform vec4 uShadow[6];
uniform vec4 uRing; // inner, outer, on
layout(binding = 0) uniform sampler2D uDay;
layout(binding = 1) uniform sampler2D uNight;
layout(binding = 2) uniform sampler2D uClouds;
layout(binding = 3) uniform sampler2D uRingTex;

vec2 hit(vec3 ro, vec3 rd, float r) {
    float b = dot(ro, rd);
    vec3 q = ro - rd * b;
    float h = r * r - dot(q, q);
    if (h < 0.) return vec2(1e9, -1e9);
    h = sqrt(h);
    return vec2(-b - h, -b + h);
}

vec2 uvOf(vec3 p) { return vec2(atan(p.y, p.x) / (2. * PI) + .5, .5 - asin(clamp(p.z, -1., 1.)) / PI); }

vec4 look(sampler2D t, vec3 p, float lod) { return textureLod(t, uvOf(p), lod); }

float sunVisible(vec3 p, vec3 sun) { // part of the Sun disc that other bodies do not cover (eclipses)
    float v = 1.;
    for (int i = 0; i < uShadowCount; ++i) {
        vec3 d = uShadow[i].xyz - p;
        float l = length(d), c = dot(d / l, sun);
        if (c <= 0.) continue;
        float a = acos(clamp(c, -1., 1.)), s = uShadow[i].w / l, u = uSunAngle;
        v *= 1. - min(1., s * s / (u * u)) * smoothstep(s + u, abs(s - u), a);
    }
    return v;
}

float ringAlpha(float r) {
    if (uRing.z < .5 || r < uRing.x || r > uRing.y) return 0.;
    return texture(uRingTex, vec2((r - uRing.x) / (uRing.y - uRing.x), .5)).a;
}

float height(vec3 p) { // procedural craters and hills, for moons without a map
    float h = fbm(p * 3. + uSeed, 5) * .9;
    for (int k = 0; k < 4; ++k) {
        float s = 3. * pow(2.3, float(k));
        vec3 q = p * s + uSeed * 3.1, c = floor(q);
        for (int i = 0; i < 27; ++i) {
            vec3 g = c + vec3(i % 3 - 1, i / 3 % 3 - 1, i / 9 - 1), r = hash3(g + float(k) * 7.);
            if (r.x < .55) continue;
            float d = length(q - g - r) / (.18 + .3 * r.y);
            if (d < 1.6)
                h += float(uCraters) * (d < 1. ? (d * d - 1.) * .5 + .1 : .1 * smoothstep(1.6, 1., d)) /
                     (1. + float(k));
        }
    }
    return h;
}

vec3 gasBands(vec3 p) {
    float y = p.z, t = fbm(vec3(p.xy * 3., y * 14.) + uSeed, 5) * .25,
          b = noise(vec3(uSeed, 0., (y + t * .22) * 13.));
    vec3 c = mix(uColour * .6, uColour * 1.25, b);
    float d = length(vec2((p.y - .5) * 1.4, (y + .35) * 2.6));
    return mix(c, uColour * vec3(1.3, .6, .42), smoothstep(.26, .1, d) * step(0., p.x) * .8);
}

void main() {
    vec3 dir = normalize(vP);
    mat3 inv = transpose(uRot);
    vec3 sq = vec3(1, 1, 1. / (1. - uFlat)); // stretch the space so that the ellipsoid becomes a sphere
    vec3 ro = inv * -uCentre * sq, rdw = inv * dir, rs = rdw * sq;
    float k = length(rs);
    vec3 rd = rs / k, sun = normalize(inv * uSun * sq);
    vec2 g = hit(ro, rd, 1.);
    bool solid = g.x < 1e8 && g.y > 0.;
    float t = max(g.x, 0.);
    vec3 col = vec3(0);
    float alpha = 0., tEnd = 1e9;
    float pix = uRes.z * 2. / uRes.y;
    if (solid) {
        vec3 p = ro + rd * t, n = normalize(p);
        float nv = max(dot(n, -rd), 0.), nl = dot(n, sun),
              lod = log2(max(1., uTexWidth * t * pix / (2. * PI * max(nv, .12))));
        vec3 base;
        float spec = 0., cloud = 0.;
        vec3 night = vec3(0), bump = n;
        if (uHasTex == 1) {
            base = look(uDay, p, lod).rgb;
            float e = max(2. * PI / uTexWidth * exp2(lod), .0008);
            if (uCraters > 0 || uEarth == 1) {
                vec3 ea = normalize(vec3(-p.y, p.x, 1e-5)), no = cross(p, ea);
                float h0 = dot(base, vec3(.33)),
                      hx = dot(look(uDay, normalize(p + ea * e), lod).rgb, vec3(.33)),
                      hy = dot(look(uDay, normalize(p + no * e), lod).rgb, vec3(.33));
                bump = normalize(n - (ea * (hx - h0) + no * (hy - h0)) * (uEarth == 1 ? .6 : 2.2) *
                                         smoothstep(7., 1., lod));
            }
            if (uEarth == 1) {
                float sea = smoothstep(.0, .035, base.b - base.r * 1.08) * smoothstep(.22, .1, base.r);
                spec = sea;
                if (sea > .5)
                    bump = normalize(n + (vec3(noise(p * 900. + uRes.w * .15),
                                               noise(p * 900. + 40. - uRes.w * .12), noise(p * 900. + 80.)) -
                                          .5) *
                                             .02 * smoothstep(3., 0., lod));
                night = pow(look(uNight, p, lod).rgb, vec3(1.3)) * vec3(1., .78, .5) * 2.2;
                float cs = cos(uCloudShift), sn = sin(uCloudShift);
                mat3 R = mat3(cs, sn, 0, -sn, cs, 0, 0, 0, 1);
                cloud = look(uClouds, R * p, lod).r;
                float sh = look(uClouds, R * normalize(p + sun * .006), lod + 1.).r;
                base *= 1. - .55 * sh;
                cloud = smoothstep(.08, .85, cloud);
            }
        } else if (uKind > 1.5)
            base = gasBands(p);
        else {
            float e = max(t * pix * 2., .002), h = height(p);
            vec3 ea = normalize(vec3(-p.y, p.x, 1e-5)), no = cross(p, ea);
            bump = normalize(
                n - (ea * (height(normalize(p + ea * e)) - h) + no * (height(normalize(p + no * e)) - h)) /
                        e * .05);
            base = uColour * (.55 + .8 * fbm(p * 5. + uSeed * 2., 5)) * (.8 + .4 * h);
            if (uKind > .5) {
                float w = fbm(p * 2.2 + uSeed, 7);
                float sea = smoothstep(.5, .47, w);
                base = mix(mix(vec3(.16, .2, .07), vec3(.35, .27, .16), smoothstep(.5, .65, w)),
                           vec3(.008, .03, .08), sea * step(1., uKind));
                spec = sea;
                if (sea > .5) bump = n;
                cloud = smoothstep(.5, .75, fbm(p * vec3(3, 3, 6) + uSeed * 5., 6));
            }
        }
        float shadow = sunVisible(p, sun);
        if (uRing.z > .5 && sun.z * p.z < 0.) {
            float a = -p.z / sun.z;
            shadow *= 1. - .85 * ringAlpha(length(p.xy + sun.xy * a));
        }
        float day = clamp(nl * 1.04 + .02, 0., 1.) * shadow,
              bl = max(dot(bump, sun), 0.) * smoothstep(-.02, .08, nl) * shadow;
        vec3 sunCol = vec3(1);
        float path = uAirDensity > 0. ? 1. / (max(nl, 0.) + .06) : 0.;
        vec3 trans = exp(-uAirColour * .28 * uAirDensity * min(path, 14.) * .9);
        vec3 lit = base * bl * trans * 1.15; // the constant includes the light that the air scatters down
        if (spec > 0.) {
            vec3 h = normalize(sun - rd);
            float nh = max(dot(bump, h), 0.), a = .012, q = nh * nh * (a - 1.) + 1.;
            lit += spec * vec3(1, .93, .82) * trans * a / (PI * q * q) * .06 * day *
                   (.02 + .98 * pow(1. - max(dot(h, -rd), 0.), 5.)) * 9.;
            lit += spec * uAirColour * .05 * pow(1. - nv, 5.) * day;
        }
        lit = mix(lit, vec3(.92, .94, .97) * day * trans, cloud * .92);
        lit += night * smoothstep(.06, -.12, nl) * (1. - cloud * .8) * .55;
        if (uAirDensity <= 0. && uKind < 1.5 && uHasTex + uCraters > 0)
            lit *= mix(1., 1. / (max(nl, 0.) + max(nv, .05)) * 1.1,
                       .35); // Lommel-Seeliger law: dusty surfaces look flat at full phase
        col = lit * uLight + base * uAmbient;
        alpha = 1.;
        tEnd = t;
    }
    if (uAirDensity >
        0.) { // one scatter event of sunlight in the air, integrated along the view ray (Rayleigh + Mie)
        float H = uAirHeight, top = 1. + H * 9.;
        vec2 a = hit(ro, rd, top);
        if (a.x < 1e8 && a.y > 0.) {
            float s0 = max(a.x, 0.), s1 = min(a.y, tEnd), ds = (s1 - s0) / 16.;
            vec3 beta = uAirColour * .28 * uAirDensity / H;
            float bm = .02 * uAirDensity / (H * .15), mu = dot(rd, sun), od = 0., om = 0.;
            vec3 R = vec3(0);
            float M = 0.;
            vec3 Mt = vec3(0);
            if (ds > 0.)
                for (int i = 0; i < 16; ++i) {
                    vec3 p = ro + rd * (s0 + ds * (float(i) + .5));
                    float h = max(length(p) - 1., 0.), dr = exp(-h / H) * ds, dm = exp(-h / (H * .15)) * ds;
                    od += dr;
                    om += dm;
                    vec2 e = hit(p, sun, 1.);
                    float lit = e.x < 1e8 && e.y > 0. && e.x > -.0 ? 0. : 1.;
                    if (lit <= 0.) continue;
                    float ls = hit(p, sun, top).y / 5., ol = 0., omL = 0.;
                    for (int j = 0; j < 5; ++j) {
                        float hh = max(length(p + sun * ls * (float(j) + .5)) - 1., 0.);
                        ol += exp(-hh / H) * ls;
                        omL += exp(-hh / (H * .15)) * ls;
                    }
                    vec3 T = exp(-beta * (od + ol) - bm * 1.1 * (om + omL)) * sunVisible(p, sun);
                    R += T * dr;
                    Mt += T * dm;
                }
            vec3 sc = R * beta * .0597 * (1. + mu * mu) +
                      Mt * bm * .1194 * (.4224 * (1. + mu * mu)) / (pow(1.5776 - 1.52 * mu, 1.5) * 2.5776);
            vec3 Tr = exp(-beta * od - bm * 1.1 * om);
            float ta = dot(Tr, vec3(.3333));
            col = col * Tr + sc * 3.6 * uLight;
            alpha = solid ? 1. : 1. - ta;
        }
    }
    if (uRing.z > .5 && abs(rd.z) > 1e-5) {
        float tr = -ro.z / rd.z;
        vec3 p = ro + rd * tr;
        float r = length(p.xy), a = tr > 0. ? ringAlpha(r) : 0.;
        if (a > 0.) {
            vec3 tint = texture(uRingTex, vec2((r - uRing.x) / (uRing.y - uRing.x), .5)).rgb;
            vec2 e = hit(p, sun, 1.);
            float sh = e.x < 1e8 && e.y > 0. ? .02 : 1.;
            bool same = rd.z * sun.z < 0.;
            float cosPh = dot(rd, sun); // small ice particles scatter light forward
            vec3 rc = tint * (same ? .85 : .3 * (1. - a * .6)) * sh * (1. + 1.2 * pow(max(cosPh, 0.), 8.)) *
                          uLight +
                      tint * uAmbient;
            if (tr < tEnd) {
                col = mix(col, rc, a);
                alpha = alpha + a * (1. - alpha);
                if (a > .4 && !solid) tEnd = tr;
            } else { /* the planet is in front */
            }
        }
    }
    if (alpha <= .001) discard;
    o = vec4(col, alpha);
    gl_FragDepth = tEnd < 1e8 ? uExtra.x / max(dot(dir * (tEnd / k) * uUnit, uFwd.xyz), uExtra.x)
                              : uExtra.x / max(length(uCentre) * uUnit, uExtra.x);
}
