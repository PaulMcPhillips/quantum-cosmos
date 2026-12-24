// The sinking plate loses its water at a depth of about 100 km. The water melts the mantle, and volcanoes grow
// approximately 200 km behind the trench. See arc.vert.
in vec2 vInfo;
layout(location = 1) out vec4 oData; // these values are added to the map

void main() {
    float x = (vInfo.x - .52) / .20, high = exp(-x * x) * vInfo.y;
    oData = vec4(2300. * high, 0, 0, high);
}
