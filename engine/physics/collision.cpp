// Collision laws. See collision.h for the sources.
#include "collision.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>

namespace qc {
namespace {
// Specific energy (J/kg) that breaks a pair of objects so much that the largest piece has half of the mass.
// The law starts with two equal objects that hit head-on. Then it corrects for different masses and for the
// part of the projectile that misses the target. (Leinhardt & Stewart 2012, equations 28, 23 and 15)
double breakEnergy(double M, double m, double touching) {
    double total = M + m, gamma = m / M;
    // Radius of the total mass if its density were 1000 kg/m^3. The law uses this as the size of the event.
    double RC1 = std::cbrt(3 * total / (4 * k::pi * 1000));
    // Large planets behave like a fluid. Small bodies lose more energy because they consist of loose pieces.
    double planet = std::clamp(std::log10(RC1 / 3e5), 0., 1.); // 0 below 300 km, 1 above 3000 km
    double c = std::exp(std::log(5.0) + (std::log(1.9) - std::log(5.0)) * planet), mu = .37 - .01 * planet;
    double equal = c * .8 * k::pi * 1000 * k::G * RC1 * RC1;
    double Q = equal * std::pow((gamma + 1) * (gamma + 1) / (4 * gamma), 2 / (3 * mu) - 1);
    // Reduced masses: of the two objects, and of the target with only the part that touches it.
    double all = M * m / total, part = touching * m * M / (touching * m + M);
    return Q * std::pow(all / part, 2 - 1.5 * mu);
}

// Mass of the largest piece as a part of the total mass. x = energy of the impact / breakEnergy().
double largestPiece(double x) { return x < 1.8 ? 1 - .5 * x : .1 * std::pow(x / 1.8, -1.5); }
} // namespace

// Decides the type of the collision and the masses of the largest pieces.
Aftermath crash(const Impact &i) {
    Aftermath a;
    double total = i.M + i.m, D = i.R + i.r;
    // l = length of the part of the projectile that is in front of the target. The volume of this part of a
    // sphere, divided by the volume of the sphere, gives `touching`.
    double l = D * (1 - i.b);
    a.touching = l >= 2 * i.r ? 1 : std::max(1e-4, (3 * i.r * l * l - l * l * l) / (4 * i.r * i.r * i.r));
    a.escape = std::sqrt(2 * k::G * total / D);
    a.energy = .5 * (i.M * i.m / total) * i.V * i.V / total;
    a.limit = breakEnergy(i.M, i.m, a.touching);
    a.largest = largestPiece(a.energy / a.limit);
    // Grazing hits: the largest speed for a merger depends on the masses and the angle (Genda and others).
    double G = (i.M - i.m) / total, T = std::pow(1 - i.b, 2.5);
    a.mergeSpeed = a.escape * (2.43 * G * T - .0408 * G + 1.86 * T + 1.08);

    // The hit is grazing if the centre of the projectile misses the target.
    bool grazing = i.b > i.R / D;
    if (grazing) {
        if (i.V < a.mergeSpeed) {
            a.largest = 1;
            return a;
        }
        if (a.largest * total >= i.M) {
            a.type = Crash::HitAndRun;
            a.largest = i.M / total;
            // Look at the collision from the other side: a part of the target hits the projectile. This part
            // is a cylinder. Its cross-section is the area where the two discs overlap.
            double phi = l >= 2 * i.r ? 0 : 2 * std::acos(std::clamp((l - i.r) / i.r, -1., 1.));
            double area = i.r * i.r * (k::pi - (phi - std::sin(phi)) / 2);
            double length = 2 * std::sqrt(std::max(0., i.R * i.R - (i.R - l / 2) * (i.R - l / 2)));
            double density = i.M / (4. / 3 * k::pi * i.R * i.R * i.R);
            double hit = std::clamp(area * length * density, 1e-6 * i.m, i.M), both = hit + i.m;
            double Q = .5 * (hit * i.m / both) * i.V * i.V / both;
            double piece = largestPiece(Q / breakEnergy(std::max(hit, i.m), std::min(hit, i.m), 1)) * both;
            a.second = std::min(piece, i.m) / total;
            return a;
        }
    } else {
        // Slow hits: everything stays together. The limit is the escape speed of the mass that takes part.
        double part = i.M + a.touching * i.m, radius = i.R * std::cbrt(part / i.M);
        if (i.V <= std::max(a.escape * 1.0001, std::sqrt(2 * k::G * part / radius))) {
            a.largest = 1;
            return a;
        }
    }
    a.type = a.largest * total > i.M ? Crash::Accretion : a.largest > .1 ? Crash::Erosion : Crash::Shatter;
    // The sizes of the smaller pieces follow a power law with the exponent 2.85. This gives the largest of
    // them.
    a.second = .15 * (1 - a.largest) / (2 * 2.85);
    return a;
}

double discFraction(const Impact &i) {
    double part = i.m / (i.M + i.m), l = (i.R + i.r) * (1 - i.b);
    double touching = l >= 2 * i.r ? 1 : (3 * i.r * l * l - l * l * l) / (4 * i.r * i.r * i.r);
    double pass = part * (1 - touching); // the part of the projectile that flies past the target
    return 2.8 * std::pow(.1 / part, 1.25) * pass * pass;
}

double moonFraction(double spin, double escaped) {
    return std::clamp(1.9 * spin - 1.15 - 1.9 * escaped, 0., 1.);
}

double starLoss(double q) { return .3 * q / ((1 + q) * (1 + q)); }

// Two black holes without rotation become one. q = small mass / large mass. The result has the part of the
// mass that remains, the rotation of the new hole and the speed that it gets from the gravitational waves.
HoleMerger mergeHoles(double q) {
    double eta = q / ((1 + q) * (1 + q)); // 0.25 for equal masses
    HoleMerger h;
    // The waves take 5.7 % of a very light partner (exact result) and 4.85 % of two equal black holes.
    double one = 1 - std::sqrt(8. / 9);
    h.mass = 1 - one * eta - (.0485 - one * .25) / .0625 * eta * eta;
    h.spin = std::clamp(2 * std::sqrt(3.) * eta - 3.517 * eta * eta + 2.576 * eta * eta * eta, 0., 1.);
    // More waves go to one side when the masses are different. Thus the new black hole moves to the other
    // side.
    h.kick = 1.2e4 * eta * eta * std::sqrt(std::max(0., 1 - 4 * eta)) * (1 - .93 * eta);
    return h;
}
} // namespace qc
