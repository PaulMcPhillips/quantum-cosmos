in vec3 vCol;
out vec4 o;

void main() {
    vec2 c = gl_PointCoord * 2. - 1.;
    float r = dot(c, c);
    // A narrow curve makes a sharp star with a bright middle. A wide curve makes a soft spot.
    o = vec4(vCol * exp(-r * 6.5) * max(1. - r, 0.), 0.);
}
