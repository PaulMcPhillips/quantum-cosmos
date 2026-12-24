// The same colour scale as heat() in gfx/render.cpp: blue > cyan > green > yellow > red for t = 0 to 1.
vec3 heat(float t) {
    const vec3 c[5] = vec3[](vec3(.05, .1, .6), vec3(.05, .6, .9), vec3(.4, .95, .4), vec3(1, .8, .15), vec3(1, .15, .08));
    float x = clamp(t, 0., 1.) * 3.999;
    int i = int(x);
    return mix(c[i], c[i + 1], x - float(i));
}

float warmth(float kelvin) { return log(kelvin / 45.) / log(12.); } // 45 K = blue, 540 K = red
