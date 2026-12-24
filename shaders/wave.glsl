// Shared by wave.vert and wave.frag: the height of the two surfaces of the scene "Wave".
layout(binding = 0) uniform sampler2D uPsi; // the wave function: real part, imaginary part
layout(binding = 1) uniform sampler2D uPot; // the potential energy
uniform float uL, uGain, uPotGain;          // width of the box in Bohr radii, scale of the two heights
uniform int uWhat;                          // 0 = the wave, 1 = the potential

// The height at a place of the map (0 to 1). The wave shows the chance to find the particle, |psi|^2.
float height(vec2 u) {
    if (uWhat == 1) return textureLod(uPot, u, 0.).r * uPotGain;
    vec2 p = textureLod(uPsi, u, 0.).rg;
    return dot(p, p) * uGain;
}
