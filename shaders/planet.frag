// Draws one planet or moon as an exact ellipsoid with relief, atmosphere, clouds, night lights and rings.
// All lengths are in units of the equatorial radius. Full sunlight on a white surface gives the value 1.
#include "common.glsl"
in vec3 vP;
layout(location = 0) out vec4 o;
uniform vec3 uCentre, uSun, uColour, uAirColour, uTint;
uniform mat3 uRot;
uniform float uFlat, uSunAngle, uAirHeight, uAirDensity, uOzone, uUnit, uSeed, uLight, uFill, uCloudShift,
    uKind, uHeat, uRelief, uCloudy, uHaze;
uniform vec2 uTexSize;            // width of the colour map and of the height map in pixels
uniform vec3 uShineDir, uShine;   // light that a near planet reflects to this moon
uniform int uHasTex, uEarth, uCraters, uShadowCount;
uniform vec4 uShadow[6];
uniform vec4 uRing; // inner radius, outer radius, on
layout(binding = 0) uniform sampler2D uDay;
layout(binding = 1) uniform sampler2D uNight;
layout(binding = 2) uniform sampler2D uClouds;
layout(binding = 3) uniform sampler2D uRingTex;
layout(binding = 4) uniform sampler2D uHeight;

// Distances along a ray to the entry and the exit of a sphere. x > y means "no hit".
vec2 hit(vec3 ro, vec3 rd, float r) {
    float b = dot(ro, rd);
    vec3 q = ro - rd * b;
    float h = r * r - dot(q, q);
    if (h < 0.) return vec2(1e9, -1e9);
    h = sqrt(h);
    return vec2(-b - h, -b + h);
}

vec2 uvOf(vec3 p) { return vec2(atan(p.y, p.x) / (2. * PI) + .5, .5 - asin(clamp(p.z, -1., 1.)) / PI); }

// ---- Map access. The size of one screen pixel on the map is known exactly from the geometry. The GPU then
// averages the correct long, thin area ("anisotropic filter"). Thus the edge of the planet stays sharp.
vec2 gAcross, gAlong;

vec2 mapStep(vec3 p, vec3 d) { // movement on the map for a small movement d on the sphere
    float c = max(1. - p.z * p.z, 1e-6);
    return vec2((p.x * d.y - p.y * d.x) / (2. * PI * c), -d.z / (PI * sqrt(c)));
}

vec4 look(sampler2D t, vec2 uv) { return textureGrad(t, uv, gAcross, gAlong); }

float heightAt(vec2 uv) { // height map: value = metres + 32768
    float m = look(uHeight, uv).r * 65535. - 32768.;
    return (uEarth == 1 ? max(m, 0.) : m) * uRelief;
}

// Part of the Sun disc that other bodies do not cover (eclipses).
float sunVisible(vec3 p, vec3 sun) {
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

// ---- Rings
float ringAlpha(float r) {
    if (uRing.z < .5 || r < uRing.x || r > uRing.y) return 0.;
    return texture(uRingTex, vec2((r - uRing.x) / (uRing.y - uRing.x), .5)).a;
}

// Light that a slanted ray loses in the ring: the path through the ring is longer (Beer-Lambert law).
float ringBlock(float r, float slope) {
    float a = min(ringAlpha(r), .985);
    return 1. - pow(1. - a, min(.45 / max(abs(slope), .02), 12.));
}

// ---- Procedural surfaces, for bodies without a map
float craters(vec3 p, float first, int octaves) {
    float h = 0.;
    for (int k = 0; k < octaves; ++k) {
        float s = first * pow(2.3, float(k));
        vec3 q = p * s + uSeed * 3.1, c = floor(q);
        for (int i = 0; i < 27; ++i) {
            vec3 g = c + vec3(i % 3 - 1, i / 3 % 3 - 1, i / 9 - 1), r = hash3(g + float(k) * 7.);
            if (r.x < .55) continue;
            float d = length(q - g - r) / (.18 + .3 * r.y); // 1 = the rim of the crater
            if (d < 1.6)
                h += (d < 1. ? (d * d - 1.) * .5 + .1 : .1 * smoothstep(1.6, 1., d)) / (1. + float(k));
        }
    }
    return h;
}

float ridged(vec3 p, int n) { // noise with sharp ridges: mountain chains
    float a = .5, s = 0., w = 1.;
    for (int i = 0; i < n; ++i) {
        float r = 1. - abs(noise(p) * 2. - 1.);
        r *= r * w;
        w = clamp(r * 1.6, 0., 1.);
        s += r * a;
        p = p * 2.07 + 11.3;
        a *= .5;
    }
    return s;
}

float worldHeight(vec3 p) { // a planet with seas: 0 = sea level, 1 = about 8 km
    vec3 q = p * 1.35 + uSeed * 1.7;
    q += (vec3(fbm(q * 1.7 + 3., 3), fbm(q * 1.7 + 19., 3), fbm(q * 1.7 + 41., 3)) - .44) * .9;
    float c = fbm(q, 7) - .47;
    return c * 1.6 + smoothstep(-.02, .12, c) * ridged(p * 4.3 + uSeed, 6) * .42;
}

float height(vec3 p) { // rock without water
    float h = fbm(p * 3. + uSeed, 6) * .9;
    return uCraters == 1 ? h + craters(p, 3., 4) : h + ridged(p * 3.1 + uSeed, 5) * .4;
}

vec3 gasBands(vec3 p) {
    float y = p.z, t = fbm(vec3(p.xy * 3., y * 14.) + uSeed, 5) * .25;
    float w = fbm(vec3(p.xy * 7., y * 34.) + uSeed * 2., 5) - .5;
    float b = noise(vec3(uSeed, 0., (y + t * .22 + w * .012) * 13.)), f = noise(vec3(uSeed, 5., (y + w * .03) * 47.));
    vec3 c = mix(uColour * vec3(.5, .46, .42), uColour * 1.3, clamp(b * .8 + f * .3, 0., 1.));
    float d = length(vec2((p.y - .5) * 1.4, (y + .35) * 2.6));
    return mix(c, uColour * vec3(1.25, .55, .36), smoothstep(.26, .1, d) * step(0., p.x) * .8);
}

// ---- Atmosphere
// Length of the path of the sunlight to a point in the air, in units of the vertical column ("Chapman
// function", approximation of Schueler 2012). X = planet radius / scale height, h = height / scale height,
// c = cosine of the angle between the vertical and the Sun. Behind the horizon the value becomes very large.
float sunPath(float X, float h, float c) {
    float q = sqrt((X + h) * 1.5708); // sqrt(pi / 2 * x): the value for a Sun on the horizon
    if (c >= 0.) return q / ((q - 1.) * c + 1.) * exp(-h);
    float x0 = sqrt(max(1. - c * c, 0.)) * (X + h), q0 = sqrt(x0 * 1.5708);
    return 2. * q0 * exp(min(X - x0, 30.)) - q / ((q - 1.) * -c + 1.) * exp(-h);
}

// The ozone layer is about 25 km high. It takes green and orange light away, thus the twilight is blue.
vec3 ozone(float c) {
    float s = 1. - c * c, k = 1. / sqrt(max(1. - s * .9922, .004));
    return vec3(.0098, .0282, .0013) * uOzone * k * (c < 0. ? 1.7 : 1.);
}

// Collects the sunlight that the air scatters into the view ray between s0 and s1 (Rayleigh and Mie).
void air(vec3 ro, vec3 rd, float s0, float s1, bool ground, vec3 sun, out vec3 light, out vec3 pass) {
    const int N = 14;
    float H = uAirHeight, X = 1. / H, Hm = H * .16, mu = dot(rd, sun), od = 0., om = 0.;
    vec3 beta = uAirColour * .28 * uAirDensity, R = vec3(0), M = vec3(0); // vertical optical depth
    float bm = .016 * uAirDensity, a = s0;
    for (int i = 1; i <= N; ++i) {
        // The steps are short where the air is dense: at the ground, or in the middle of a ray past the edge.
        float u = min(float(i) / float(N), 1.), x = u * 2. - 1.; // without min(), pow() can fail
        u = ground ? 1. - pow(max(1. - u, 0.), 1.9) : .5 + .5 * sign(x) * pow(abs(x), 1.7);
        float b = mix(s0, s1, u), ds = b - a;
        vec3 p = ro + rd * (a + b) * .5;
        a = b;
        float r = length(p), h = max(r - 1., 0.), c = dot(p, sun) / r;
        float dr = exp(-h / H) * ds / H, dm = exp(-h / Hm) * ds / Hm;
        float pr = sunPath(X, h / H, c), pm = sunPath(1. / Hm, h / Hm, c);
        vec3 T = exp(-beta * (od + dr * .5 + pr) - bm * 1.1 * (om + dm * .5 + pm) - ozone(c));
        if (uShadowCount > 0) T *= sunVisible(p, sun);
        od += dr;
        om += dm;
        R += T * dr;
        M += T * dm;
    }
    // Phase functions: Rayleigh scatters evenly, dust and drops (Mie) scatter forward. The factor 1.18 is
    // for light that the air scatters more than one time.
    light = PI * (R * beta * .0597 * (1. + mu * mu) * 1.18 +
                  M * bm * .1194 * .4224 * (1. + mu * mu) / (pow(1.5776 - 1.52 * mu, 1.5) * 2.5776));
    pass = exp(-beta * od - bm * 1.1 * om);
}

// Shadow of mountains and crater walls: walk from the ground to the Sun and look for higher ground.
float reliefShadow(vec3 p, float h, vec3 sun, float nl, float first) {
    if (uRelief <= 0. || nl > .5) return 1.;
    float v = 1., s = first;
    for (int i = 0; i < 14; ++i) {
        vec3 q = p * (1. + h) + sun * s;
        float r = length(q);
        v = min(v, .5 + (r - 1. - heightAt(uvOf(q / r))) / (s * uSunAngle * 6. + 1e-7));
        if (v <= 0.) return 0.;
        s *= 1.42;
    }
    return clamp(v, 0., 1.);
}

void main() {
    vec3 dir = normalize(vP);
    mat3 inv = transpose(uRot);
    vec3 sq = vec3(1, 1, 1. / (1. - uFlat)); // stretch the space so that the ellipsoid becomes a sphere
    vec3 ro = inv * -uCentre * sq, rs = inv * dir * sq;
    float k = length(rs);
    vec3 rd = rs / k, sun = normalize(inv * uSun * sq);
    float pix = uRes.z * 2. / uRes.y; // angle of one screen pixel
    vec2 g = hit(ro, rd, 1.);
    bool solid = g.x < 1e8 && g.y > 0.;
    float t = max(g.x, 0.), alpha = 0., tEnd = 1e9, edge = 1.;
    vec3 col = vec3(0);
    if (solid) {
        vec3 p = ro + rd * t, n = normalize(p);
        float nv = max(dot(n, -rd), 0.), nl = dot(n, sun);
        // The edge pixels are partly covered by the planet. This gives a smooth edge.
        float side = length(ro - rd * dot(ro, rd));
        edge = clamp((1. - side) / max(t * pix, 1e-7) + .5, 0., 1.);
        vec3 ea = normalize(vec3(-p.y, p.x, 1e-5)), no = cross(p, ea); // east and north
        vec3 across = normalize(cross(p, rd) + 1e-6), along = cross(across, p);
        float foot = t * pix, slant = foot / max(nv, .04);
        gAcross = mapStep(p, across * foot);
        gAlong = mapStep(p, along * slant);
        vec2 uv = uvOf(p);
        float shadow = sunVisible(p, sun), e = max(foot, 1.2 * PI / uTexSize.y);
        vec3 base, bump = n, glow = vec3(0);
        float sea = 0., cloud = 0., cloudShade = 1., cloudLight = 0., h = 0., dust = 1.;

        // 1. The surface: colour, relief, water
        if (uRelief > 0.) {
            h = heightAt(uv);
            float hx = heightAt(uv + mapStep(p, ea * e)) - heightAt(uv - mapStep(p, ea * e)),
                  hy = heightAt(uv + mapStep(p, no * e)) - heightAt(uv - mapStep(p, no * e));
            bump = normalize(n - (ea * hx + no * hy) / (2. * e));
            shadow *= reliefShadow(p, h, sun, nl, e * 1.3);
        }
        if (uHasTex == 1) {
            base = look(uDay, uv).rgb * uTint;
            if (uRelief <= 0. && uCraters == 1) { // no height map: bright areas are assumed to be higher
                float d = max(foot, 2. * PI / uTexSize.x);
                vec2 a = mapStep(p, ea * d), b = mapStep(p, no * d);
                const vec3 w = vec3(.3333);
                float hx = dot(look(uDay, uv + a).rgb - look(uDay, uv - a).rgb, w),
                      hy = dot(look(uDay, uv + b).rgb - look(uDay, uv - b).rgb, w);
                bump = normalize(n - (ea * hx + no * hy) * .8 * smoothstep(.02, .002, foot));
            }
            // The map has no details below its pixel size. Add small noise when the camera is near.
            float zoomed = smoothstep(4., .7, foot * uTexSize.x / (2. * PI));
            if (zoomed > 0. && uKind < 1.5) {
                float s = uTexSize.x * .22;
                float d = fbm(p * s, 4) - .47;
                base *= 1. + d * zoomed * .55;
                bump = normalize(bump + (vec3(noise(p * s * 2.), noise(p * s * 2. + 31.), noise(p * s * 2. + 67.)) - .5) *
                                            .22 * zoomed);
            }
            if (uEarth == 1) {
                sea = smoothstep(.0, .035, base.b - base.r * 1.08) * smoothstep(.22, .1, base.r);
                // The map includes the blue light of the air. The shader adds this light itself, thus remove it.
                base = max(base - vec3(.002, .005, .012), 0.);
                base = mix(base * vec3(1.06, 1., .86), base * vec3(.42, .5, .5), sea);
                glow = pow(look(uNight, uv).rgb, vec3(1.35)) * vec3(1., .74, .42) * 1.5;
            }
        } else if (uKind > 1.5 && uKind < 2.5)
            base = gasBands(p);
        else if (uKind > .9) { // a planet with seas
            h = worldHeight(p);
            float d = max(slant, .0015);
            sea = smoothstep(.004, -.004, h);
            vec3 q = n - (ea * (worldHeight(normalize(p + ea * d)) - h) + no * (worldHeight(normalize(p + no * d)) - h)) /
                             d * .045;
            bump = sea > .5 ? n : normalize(q);
            float lat = abs(p.z) + (fbm(p * 5. + uSeed, 4) - .47) * .22, dry = fbm(p * 3.1 + uSeed * 3., 5);
            // Climate: rain forest at the equator, deserts near 25 degrees, forest, tundra and ice.
            vec3 land = mix(vec3(.045, .075, .02), vec3(.36, .25, .13), smoothstep(.40, .56, dry + .2 * exp(-pow((lat - .42) * 7., 2.))));
            land = mix(land, vec3(.07, .085, .035), smoothstep(.5, .66, lat));
            land = mix(land, vec3(.24, .2, .17), smoothstep(.12, .4, h));
            land = mix(land, vec3(.78, .82, .86), smoothstep(.86, .94, lat + max(h, 0.) * .85));
            base = mix(land, mix(vec3(.004, .014, .034), vec3(.012, .06, .075), smoothstep(-.09, 0., h)), sea);
            float ice = smoothstep(.93, .955, lat);
            base = mix(base, vec3(.72, .78, .84), ice);
            sea *= 1. - ice;
        } else {
            float d = max(slant * 1.5, .002);
            h = height(p);
            bump = normalize(n - (ea * (height(normalize(p + ea * d)) - h) + no * (height(normalize(p + no * d)) - h)) /
                                     d * .05);
            base = uColour * (.55 + .8 * fbm(p * 5. + uSeed * 2., 5)) * (.8 + .4 * h);
        }
        base = mix(base, uColour, uHaze); // thick haze hides the ground (Titan)
        if (uHeat > 600.) { // molten rock: a dark crust with glowing cracks. Hot bodies glow everywhere.
            float crack = pow(ridged(p * 5. + uSeed + uRes.w * .004, 6), 2.), hot = smoothstep(900., 1900., uHeat);
            float T = mix(uHeat * .62, uHeat * 1.08, clamp(crack * 1.5 + hot * .55, 0., 1.));
            glow += blackbody(T) * pow(T / 1700., 4.) * (.35 + crack * 2.);
            base = mix(base, vec3(.03, .026, .024), smoothstep(600., 1000., uHeat));
            sea = 0.;
        }

        // 2. Clouds. They float above the ground, thus the view ray meets them at a different place.
        if (uEarth == 1 && uCloudy > 0.) {
            float top = 1.0016;
            vec3 pc = ro + rd * max(hit(ro, rd, top).x, 0.);
            vec2 uc = uvOf(pc / top) + vec2(uCloudShift, 0.), c0 = mapStep(p, ea * max(foot, .0011)),
                 c1 = mapStep(p, no * max(foot, .0011));
            float c = look(uClouds, uc).r, d = smoothstep(3., .5, foot * 8192. / (2. * PI));
            if (d > 0.) c *= 1. + (fbm(pc * 1500., 4) - .47) * 1.1 * d; // small detail near the ground
            cloud = smoothstep(.06, .78, c) * uCloudy;
            // The brightness of a cloud is a measure of its height. The slope then gives light and shadow.
            vec2 slope = vec2(look(uClouds, uc + c0).r - look(uClouds, uc - c0).r,
                              look(uClouds, uc + c1).r - look(uClouds, uc - c1).r);
            vec3 nc = normalize(n - (ea * slope.x + no * slope.y) * 1.3);
            float toSun = look(uClouds, uc + mapStep(p, sun * .004)).r;
            cloudLight = max(dot(nc, sun) * .85 + nl * .15, 0.) * (1. - .35 * smoothstep(0., .5, toSun - c)) *
                         mix(.72, 1., smoothstep(.1, .9, c));
            vec2 us = uvOf(normalize(p + sun * .0022 / max(nl, .15))) + vec2(uCloudShift, 0.);
            cloudShade = 1. - .72 * uCloudy * smoothstep(.06, .8, look(uClouds, us).r);
        } else if (uKind > .9 && uKind < 1.5) {
            vec3 q = p * vec3(2.6, 2.6, 5.) + uSeed * 5.;
            q += (vec3(fbm(q * 1.3, 4), fbm(q * 1.3 + 9., 4), 0.) - .45) * 1.7;
            float c = fbm(q, 7);
            cloud = smoothstep(.47, .72, c) * uCloudy;
            cloudLight = max(nl, 0.) * mix(.75, 1., smoothstep(.5, .7, c));
            cloudShade = 1. - .6 * uCloudy * smoothstep(.47, .72, fbm(q + sun * .02, 6));
        }

        // 3. Sunlight at the ground, after its way through the air
        if (uRing.z > .5 && sun.z * p.z < 0.) {
            float a = -p.z / sun.z;
            shadow *= 1. - .93 * ringBlock(length(p.xy + sun.xy * a), sun.z);
        }
        vec3 pass = vec3(1), sky = vec3(0);
        if (uAirDensity > 0.) {
            vec3 od = uAirColour * .28 * uAirDensity;
            float path = sunPath(1. / uAirHeight, 0., nl);
            pass = exp(-od * path * .8 - .018 * uAirDensity * min(path, 40.) - ozone(nl));
            // Light of the blue sky: at noon a small part, after sunset the only light.
            sky = (1. - exp(-od * 1.6)) * exp(-od * .35 * path) * smoothstep(-.12, .35, nl) * .55;
        }
        // The Sun is a disc and not a point, thus the light does not stop suddenly at the terminator.
        // A mountain top sees the Sun a short time longer than the ground (term with h).
        float soft = uSunAngle * 1.3, up = uRelief > 0. ? sqrt(max(2. * h, 0.)) : 0.,
              mu0 = max(dot(bump, sun), 0.) * smoothstep(-soft, soft, nl + up) * shadow;
        vec3 lit;
        if ((uKind > 1.5 && uKind < 2.5) || uHaze > .5) {
            // Gas giants: the light goes into the cloud layers and comes back mostly upwards (Minnaert law).
            float m0 = max(nl * .985 + .015, 0.);
            lit = base * pow(m0, 1.05) * pow(max(nv, .02), .12) * shadow;
            lit *= mix(vec3(1), vec3(1.03, .97, .88), pow(1. - nv, 3.)); // haze at the edge
        } else if (uAirDensity <= .5 && uKind < .9) {
            // Dusty bodies without much air: Lommel-Seeliger law mixed with Lambert's law (McEwen 1991).
            // The full disc looks flat, and the contrast grows toward the terminator.
            float phase = acos(clamp(dot(sun, -rd), -1., 1.)), L = clamp(1. - phase * .62, 0., 1.),
                  mv = max(dot(bump, -rd), .03);
            lit = base * mu0 * mix(1., 2. / (mu0 + mv + .02) * .5, L) * (1. + .35 * exp(-phase * 7.)) * pass;
        } else
            lit = base * (mu0 * pass * cloudShade + sky * shadow * mix(1., cloudShade, .4));

        // 4. Water: the waves are many small mirrors. Their slopes give the size of the bright Sun spot
        // (measured by Cox and Munk, 1954, here for a wind of 6 m/s).
        if (sea > 0. && nl > -.05) {
            vec3 hv = normalize(sun - rd);
            float ch = max(dot(n, hv), .01), slope2 = (1. - ch * ch) / (ch * ch), mss = .034;
            float wind = .55 + .9 * fbm(p * 22., 3); // smooth and rough areas
            float f = .02 + .98 * pow(1. - max(dot(hv, -rd), 0.), 5.);
            float glint = f * exp(-slope2 / mss) / (4. * mss * ch * ch * ch * ch * max(nv, .06)) * wind * .75;
            lit += sea * glint * pass * shadow * cloudShade * smoothstep(-.02, .06, nl);
            lit += sea * (.02 + .98 * pow(1. - nv, 5.)) * sky * .5; // mirror image of the sky
        }
        vec3 cloudCol = vec3(.88, .9, .93) * (cloudLight * pass * smoothstep(-soft, soft + .01, nl) + sky * .55) * shadow;
        lit = mix(lit, cloudCol, cloud * .94);
        if (uEarth == 1) glow *= smoothstep(.02, -.14, nl) * (1. - cloud * .85);

        // 5. Weak light on the night side: from a near planet, from the bright ring, or fill light of the menu
        lit += base * uShine * max(dot(bump, inv * uShineDir), 0.);
        if (uRing.z > .5) lit += base * .045 * smoothstep(0., .5, p.z * sign(sun.z)) * abs(sun.z) * 2.;
        lit += base * uFill;
        col = lit * uLight + glow;
        alpha = edge;
        tEnd = t;
    }

    // The thin layer of air, before the planet and around its edge
    if (uAirDensity > 0.) {
        vec2 a = hit(ro, rd, 1. + uAirHeight * 9.);
        if (a.x < 1e8 && a.y > 0.) {
            float s0 = max(a.x, 0.), s1 = solid ? min(a.y, t) : a.y;
            if (s1 > s0) {
                vec3 light, pass;
                air(ro, rd, s0, s1, solid, sun, light, pass);
                col = col * pass + light * uLight;
                if (!solid) alpha = 1. - dot(pass, vec3(.3333));
            }
        }
    }
    if (solid) col *= edge; // colours are multiplied by their opacity ("premultiplied alpha")

    if (uRing.z > .5 && abs(rd.z) > 1e-5) {
        float tr = -ro.z / rd.z;
        vec3 p = ro + rd * tr;
        float r = length(p.xy), a = tr > 0. && tr < tEnd ? ringBlock(r, rd.z) : 0.;
        if (a > 0.) {
            vec3 tint = texture(uRingTex, vec2((r - uRing.x) / (uRing.y - uRing.x), .5)).rgb;
            // Shadow of the planet on the ring, with a soft edge
            float along = dot(p, sun), miss = length(p - sun * along),
                  sh = along < 0. ? smoothstep(-.004, .004, miss - 1. + .0008 * along) : 1.;
            // The lit face reflects. The other face shows only the light that comes through thin parts.
            bool same = rd.z * sun.z < 0.;
            float thin = ringAlpha(r), cosPh = dot(rd, sun);
            float face = same ? .62 + .3 * pow(max(-cosPh, 0.), 12.) : .30 * thin * (1. - thin * .85) * 2.2;
            vec3 rc = tint * 1.9 * face * sh * (1. + 1.6 * pow(max(cosPh, 0.), 10.) * (1. - thin));
            rc += tint * .012 * smoothstep(-.3, 1., dot(normalize(p), sun)) * (1.25 / r); // light from the planet
            rc = rc * uLight + tint * uFill;
            col = rc * a + col * (1. - a);
            alpha = a + alpha * (1. - a);
            if (a > .4 && !solid) tEnd = tr;
        }
    }
    if (alpha <= .001 && dot(col, col) < 1e-9) discard;
    o = vec4(col, alpha);
    gl_FragDepth = tEnd < 1e8 ? uExtra.x / max(dot(dir * (tEnd / k) * uUnit, uFwd.xyz), uExtra.x)
                              : uExtra.x / max(length(uCentre) * uUnit, uExtra.x);
}
