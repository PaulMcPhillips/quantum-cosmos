// Paints a silhouette as a round body: with light from the upper left, a light belly, a pattern and a surface (fur,
// scales, feathers, shell ...). The atlas holds for each place: the direction of the surface (red and green), how much
// of the body is there (blue) and the marks that the artist drew (alpha).
#include "evo.glsl"
in vec2 vAt;
flat in vec4 vUvBox, vKind, vBack, vBelly, vMarks;
flat in vec2 vSize;
out vec4 o;
layout(binding = 0) uniform sampler2D uAtlas;
layout(binding = 1) uniform sampler2D uGirls;
uniform float uCalm;

// Places outside of the picture are empty.
vec4 look(vec2 at, float blur) {
    vec2 b = step(abs(at), vec2(1.));
    vec2 uv = vUvBox.xy + (vec2(at.x * vKind.z, at.y) * .5 + .5) * vUvBox.zw;
    return textureLod(uAtlas, uv, blur) * b.x * b.y;
}

void main() {
    vec2 at = vAt;
    float move = vKind.w * uCalm, seed = vMarks.w;
    if (move > 0.) { // swimming: a wave runs along the body and grows toward the tail
        float tail = .5 - .5 * at.x * vKind.z;
        at.y += move * (.25 + tail) * .09 * sin(at.x * vKind.z * 3. + uRes.w * 2.1 + seed * 40.);
    }
    if (move < 0.) { // a plant in the wind: the top moves most
        float high = .5 - .5 * at.y;
        at.x += move * high * high * .07 * sin(uRes.w * 1.1 + seed * 40.);
    }
    // The size of one pixel of the picture in the atlas: it selects the level of the mipmap, and how sharp an edge is.
    vec2 cells = vUvBox.zw * vec2(textureSize(uAtlas, 0));
    float texels = cells.x / max(vSize.x * 2., 1.), lod = max(log2(texels), 0.);
    if (vKind.x > 9.5) { // the three girls have their own colours
        vec2 uv = at * .5 + .5;
        vec4 g = texture(uGirls, uv);
        if (any(greaterThan(abs(at), vec2(1.)))) g = vec4(0);
        vec3 c = pow(g.rgb, vec3(2.2)) * 1.15;
        o = vec4(c, 1.) * g.a * vBack.a;
        return;
    }
    vec4 t = look(at, lod);
    float a = clamp((t.b - .5) / clamp(texels, .28, 1.) + .5, 0., 1.);
    int kind = int(vKind.x + .5), pattern = int(vKind.y + .5);
    vec2 px = at * vSize;                       // pixels from the middle
    vec2 q = vec2(at.x * vKind.z * vSize.x, at.y * vSize.y) / max(vSize.x, vSize.y); // the same for each size
    vec3 n = vec3((t.rg * 2. - 1.) * vec2(vKind.z, 1.), 0.);
    n.z = sqrt(max(1. - dot(n.xy, n.xy), .03));
    vec2 w = q + .35 * n.xy; // the pattern follows the round body
    float broad = fbm2(w * 6. + seed * 50., 4), fine = fbm2(w * 42. + seed * 9., 3), spec = 0., glow = 0.;
    // ---- the base: dark on the back, light on the belly. Most animals have it: it hides them from their hunters.
    float up = clamp(.52 + .62 * n.y - .30 * at.y + .25 * (broad - .5), 0., 1.);
    vec3 c = mix(vBelly.rgb, vBack.rgb, smoothstep(.18, .66, up));
    // ---- the pattern
    float m = 0.;
    if (pattern == 1) m = smoothstep(.52, .62, .5 + .5 * sin(w.x * 46. + 5. * broad + 3. * w.y)) * smoothstep(.25, .6, up);
    if (pattern == 2) {
        vec2 g = w * 21. + 2. * broad, i = floor(g), r = hash22(i + floor(seed * 90.));
        m = smoothstep(.10, .0, length(fract(g) - .3 - .4 * r) - .15 - .14 * r.x) * step(.25, r.y) * smoothstep(.2, .5, up);
    }
    if (pattern == 3) m = .75 * smoothstep(.55, .75, .5 + .5 * sin(w.x * 27. + 3. * broad)) * smoothstep(.35, .7, up);
    if (pattern == 4) m = .8 * smoothstep(.62, .95, up + .1 * broad);
    c = mix(c, vMarks.rgb, m * .8);
    // ---- the surface
    float bump = 0.;
    if (kind == 0) { // skin
        c *= .80 + .40 * fine;
        spec = .10;
    } else if (kind == 1) { // fur: short hairs that lie along the body
        float hair = noise2(vec2(w.x * 62. + 14. * broad, w.y * 190.));
        c *= .66 + .62 * hair;
        bump = hair - .5;
    } else if (kind == 2) { // scales: rows of small arcs
        vec2 g = w * vec2(44., 52.);
        g.x += .5 * mod(floor(g.y), 2.);
        vec2 f = fract(g) - .5;
        float s = length(f - vec2(0., -.2));
        c *= .72 + .42 * smoothstep(.72, .25, s);
        spec = .30 * smoothstep(.5, .1, s);
    } else if (kind == 3) { // feathers
        vec2 g = w * vec2(19., 27.);
        g.x += .5 * mod(floor(g.y), 2.);
        vec2 f = fract(g) - .5;
        float s = length(f * vec2(1., .8) - vec2(0., -.3));
        c *= (.70 + .45 * smoothstep(.95, .35, s)) * (.84 + .32 * noise2(w * vec2(240., 60.)));
        spec = .10;
    } else if (kind == 4) { // shell and armour
        float growth = .5 + .5 * sin(length(w - vec2(-.25, .2)) * 48. + 9. * broad);
        c *= .76 + .14 * growth + .26 * fine;
        spec = .42;
    } else if (kind == 5) { // a body of jelly: the edge is bright, the middle is clear
        float rim = 1. - n.z;
        c = mix(c * .9, c * 1.25, rim) * (.85 + .3 * broad);
        a *= .60 + .40 * smoothstep(.1, .6, rim);
        glow = .22;
        spec = .5;
    } else if (kind == 6) { // leaves
        c *= .62 + .75 * fbm2(w * 30. + seed * 30., 4);
        n = normalize(n + vec3(.5 * (broad - .5), .5 * (fine - .5), .3));
    } else if (kind == 7) { // bark and rock in layers
        c *= .65 + .7 * fine;
    } else { // a cell: a clear body with a strong skin
        float rim = smoothstep(.45, .95, 1. - n.z);
        c = mix(c * (.88 + .30 * broad), vMarks.rgb * 1.1, rim * .55);
        glow = .16;
        spec = .35;
    }
    // ---- the marks of the artist: light ones and dark ones
    float ink = t.a;
    vec3 mark = kind == 8 || kind == 5 ? mix(vMarks.rgb, vBelly.rgb * 1.25, smoothstep(.3, .75, ink)) : mix(c, mix(vMarks.rgb, vBelly.rgb * 1.15, smoothstep(.25, .8, ink)), .9);
    c = mix(c, mark, smoothstep(.06, .35, ink) * .9);
    // ---- stronger and brighter colours, so that the life-forms stand out from the page
    // "full" is 0 for grey and 1 for a pure colour. A pale colour gets the most, and a strong one gets little: thus
    // skin does not become orange and olive does not become yellow. A grey animal (wolf, seal) stays grey.
    // Plants and wood get less of it: they are the background of the animals.
    float strong = kind == 6 || kind == 7 ? .35 : 1.;
    float most = max(c.r, max(c.g, c.b)), least = min(c.r, min(c.g, c.b));
    float full = (most - least) / max(most, 1e-4), grey = dot(c, vec3(.2126, .7152, .0722));
    c = max(mix(vec3(grey), c, 1. + strong * (.12 + .70 * (1. - full))), 0.) * (1. + .34 * strong);
    // ---- the light
    vec3 N = normalize(n + vec3(.22 * bump, .22 * bump, 0.));
    float sun = max(dot(N, SUN), 0.), back = max(-N.y, 0.);
    vec3 light = SUN_COLOUR * (.20 + .95 * sun) + SKY_COLOUR * (.34 + .22 * N.y) + vec3(.16, .11, .06) * back;
    vec3 h = normalize(SUN + vec3(0, 0, 1));
    c = c * (light * .86 + glow) + spec * pow(max(dot(N, h), 0.), 34.) * SUN_COLOUR * .55;
    // A dark line at the edge, as in an old book about nature
    c *= 1. - .42 * smoothstep(.62, .98, 1. - n.z) * step(float(kind), 7.5) * step(.5, abs(float(kind) - 5.));
    c = mix(c, vec3(.56, .68, .84), vBelly.a); // the air of a far place
    // ---- a soft shadow on the page, lower right
    float s = look(at - vec2(3.5, 4.5) / vSize, lod + 2.5).b * .52 * (1. - vBelly.a) * step(vBelly.a, .005);
    float all = a + s * (1. - a);
    o = vec4(c * a, all) * vBack.a;
}
