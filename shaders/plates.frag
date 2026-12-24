// Writes the number of the plate and the data of the crust. See plates.vert.
flat in uint vPlate;
flat in vec2 vCrust;
layout(location = 0) out uint oId;
layout(location = 1) out vec4 oData; // change of the height (m), height (m), age of the sea floor (Ma), volcanoes
uniform float uAge;

// New sea floor is hot and high. It cools and sinks (GDH1 model, Stein and Stein 1992). Result in m.
float depthOfAge(float t) { return t < 20. ? 2600. + 365. * sqrt(t) : 5651. - 2473. * exp(-.0278 * t); }

void main() {
    float then = max(vCrust.x - uAge, 0.); // age of the crust at that time
    oId = vPlate;
    if (vCrust.y > .5) oData = vec4(0, 0, 400, 0); // continent. The value 400 marks land
    else oData = vec4(depthOfAge(vCrust.x) - depthOfAge(then), -depthOfAge(then), then, 0);
}
