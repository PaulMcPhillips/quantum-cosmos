#include "atom.h"
#include "constants.h"
#include <cmath>

namespace qc {
// Returns the radial wave function R_nl(r) of a hydrogen-like atom (one electron, charge Z).
// R = N e^(-x/2) x^l L(x), with x = 2Zr/n and L an associated Laguerre polynomial.
// r is in Bohr radii. R is in units of (Bohr radius)^(-3/2).
double radialWave(int n, int l, double Z, double r) {
    double x = 2 * Z * r / n;
    // kk is the degree of the polynomial (also the number of radial nodes). a is its upper index.
    int kk = n - l - 1, a = 2 * l + 1;
    double L0 = 1, L1 = 1 + a - x, L = kk == 0 ? L0 : L1; // associated Laguerre polynomial
    // Laguerre recurrence: (j+1) L[j+1] = (2j+1+a-x) L[j] - (j+a) L[j-1].
    for (int j = 1; j < kk; ++j) {
        L = ((2 * j + 1 + a - x) * L1 - (j + a) * L0) / (j + 1);
        L0 = L1;
        L1 = L;
    }
    // N = sqrt((2Z/n)^3 (n-l-1)! / (2n (n+l)!)). It makes the integral of R^2 r^2 dr equal to 1.
    // lgamma gives the logarithm of each factorial, thus large factorials do not overflow.
    double norm =
        std::sqrt(std::pow(2 * Z / n, 3) * std::exp(std::lgamma(n - l) - std::lgamma(n + l + 1)) / (2 * n));
    return norm * std::exp(-x / 2) * std::pow(x, l) * L;
}

// Returns the theta part of the spherical harmonic Y_lm. c is cos(theta).
// It uses the recurrence of the associated Legendre polynomials P_l^m.
double harmonicTheta(int l, int m, double c) {
    int am = std::abs(m);
    // s is sin(theta). The loop starts at P_m^m = (-1)^m (2m-1)!! s^m (Condon-Shortley phase).
    double s = std::sqrt(std::max(0.0, 1 - c * c)), pmm = 1;
    for (int j = 1; j <= am; ++j) pmm *= -(2 * j - 1) * s; // associated Legendre recurrence
    double p = pmm;
    if (l > am) {
        // P_(m+1)^m = c (2m+1) P_m^m.
        double p1 = c * (2 * am + 1) * pmm;
        p = p1;
        // Then: (q-m) P_q = (2q-1) c P_(q-1) - (q+m-1) P_(q-2).
        for (int q = am + 2; q <= l; ++q) {
            p = ((2 * q - 1) * c * p1 - (q + am - 1) * pmm) / (q - am);
            pmm = p1;
            p1 = p;
        }
    }
    // Normalisation: the integral of |Y_lm|^2 over the full sphere is 1.
    double norm =
        std::sqrt((2 * l + 1) / (4 * k::pi) * std::exp(std::lgamma(l - am + 1) - std::lgamma(l + am + 1)));
    // For negative m, Y_l,-m has the extra sign (-1)^m.
    return norm * p * (m < 0 && am % 2 ? -1 : 1);
}

// Returns the wave function psi_nlm = R_nl(r) Theta_lm(theta) exp(i m phi) at the point p.
// p is in Bohr radii, with the nucleus at the origin and the z axis as the polar axis.
std::complex<double> orbital(int n, int l, int m, double Z, dvec3 p) {
    double r = glm::length(p), c = r > 1e-12 ? p.z / r : 1, phi = std::atan2(p.y, p.x);
    return std::polar(1.0, m * phi) * (radialWave(n, l, Z, r) * harmonicTheta(l, m, c));
}

// Bohr energy E_n = -13.6 eV Z^2 / n^2. It ignores fine structure and the motion of the nucleus.
double levelEnergy(double Z, int n) { return -k::rydberg_eV * Z * Z / (n * n); }

// Mean distance <r> of the electron from the nucleus: (3n^2 - l(l+1)) / (2Z), in Bohr radii.
double meanRadius(int n, int l, double Z) { return (3.0 * n * n - l * (l + 1)) / (2 * Z); }

// Rate of the transition (n1,l1) -> (n2,l2) by one photon (electric dipole), in 1/s.
// A = (4 alpha w^3 / (3 c^2)) (max(l1,l2) / (2 l1 + 1)) I^2, with I the radial dipole integral.
double emissionRate(double Z, int n1, int l1, int n2, int l2) {
    if (n1 <= n2 || std::abs(l1 - l2) != 1) return 0;   // selection rule: l changes by 1
    double I = 0, R = 12.0 * n1 * n1 / Z, d = R / 6000; // integral of R1 r^3 R2 dr
    // The upper limit R is far out, where the wave function is very small. The end points add
    // almost nothing, thus the loop skips them. The weights 4, 2, 4, ... are those of Simpson's rule.
    for (int j = 1; j < 6000; ++j) {
        double r = j * d;
        I += (j % 2 ? 4 : 2) * radialWave(n1, l1, Z, r) * radialWave(n2, l2, Z, r) * r * r * r;
    }
    I *= d / 3 * k::a0; // Simpson rule, metres
    // Angular frequency of the photon: w = dE / hbar. kB / kB_eV converts eV to joules.
    double w = (levelEnergy(Z, n1) - levelEnergy(Z, n2)) / k::kB_eV * k::kB / k::hbar;
    return 4 * k::alpha * w * w * w / (3 * k::c * k::c) * std::max(l1, l2) / (2.0 * l1 + 1) * I * I;
}

// Bethe-Weizsaecker formula: the binding energy of a nucleus with z protons and n neutrons, in MeV.
// The model treats the nucleus as a drop of liquid. The result is an estimate.
double weizsacker(int z, int n) {
    double A = z + n, a3 = std::cbrt(A);
    if (A < 1) return 0;
    // Pairing: even-even nuclei get more binding energy, odd-odd nuclei get less.
    double pair = (z % 2 == 0 && n % 2 == 0) ? 1 : (z % 2 && n % 2) ? -1 : 0;
    // volume, surface, Coulomb, asymmetry and pairing terms
    return 15.75 * A - 17.8 * a3 * a3 - 0.711 * z * (z - 1) / a3 - 23.7 * (n - z) * (n - z) / A +
           pair * 11.18 / std::sqrt(A);
}

// Slater's rules give the nuclear charge that each electron sees through the other electrons.
// Returns the effective charge Z_eff = Z - shielding for one electron of the subshell (n, l).
static double slater(const std::vector<Subshell> &s, int Z, int n, int l) {
    double sh = 0;
    bool dOrF = l >= 2;
    // Slater groups: (ns, np) together, and each d or f subshell alone.
    // An electron in the same group shields 0.35 (0.30 in 1s). The electron does not shield itself.
    for (auto &q : s) {
        bool same = q.n == n && (dOrF ? q.l == l : q.l < 2);
        if (same)
            sh += (q.electrons - (q.l == l ? 1 : 0)) * (n == 1 ? 0.30 : 0.35);
        else if (dOrF) {
            if (q.n < n || (q.n == n && q.l < l)) sh += q.electrons;
        } else if (q.n == n - 1)
            // For an s or p electron: shell n-1 shields 0.85 each, inner shells shield 1.
            sh += 0.85 * q.electrons;
        else if (q.n < n - 1)
            sh += q.electrons;
    }
    // At least the charge of one proton stays visible.
    return std::max(1.0, Z - sh);
}

// Returns the effective principal quantum number n* for Slater-type orbitals.
// For the shells 4 and higher, n* is less than n.
static double effectiveN(int n) {
    static const double t[] = {0, 1, 2, 3, 3.7, 4.0, 4.2, 4.4};
    return t[std::min(n, 7)];
}

// Returns the electron density at distance r (Bohr radii) from the nucleus.
// Each electron has the radial part r^(n*-1) exp(-z r), with z = Z_eff / n*.
double electronDensity(const Element &e, double r) { // Slater-type orbitals
    double d = 0;
    for (auto &s : e.shells) {
        double ns = effectiveN(s.n), z = s.zEff / ns;
        // Logarithm of the normalised R^2: (2z)^(2n*+1) / Gamma(2n*+1) r^(2n*-2) exp(-2zr).
        // The logarithm prevents overflow. The division by 4 pi gives the mean over all directions.
        double logR2 = (2 * ns + 1) * std::log(2 * z) - std::lgamma(2 * ns + 1) +
                       (2 * ns - 2) * std::log(std::max(r, 1e-6)) - 2 * z * r;
        d += s.electrons * std::exp(logR2) / (4 * k::pi);
    }
    return d;
}

// Converts a CSV cell to a number. An empty or incorrect cell gives 0.
static double num(const std::string &s) {
    try {
        return s.empty() ? 0 : std::stod(s);
    } catch (...) { return 0; }
}

// Reads elements.csv and nuclides.csv from the folder.
// Returns true only if it gets 118 elements and more than 3000 nuclides.
bool AtomData::load(const std::string &folder) {
    elements.clear();
    table.clear();
    for (auto &r : readCsv(folder + "/elements.csv")) {
        if (r.size() < 16) continue;
        Element e;
        e.z = std::stoi(r[0]);
        e.symbol = r[1];
        e.name = r[2];
        e.weight = num(r[3]);
        e.config = r[5];
        // Column 4 is a colour as 6 hexadecimal digits (RRGGBB).
        if (r[4].size() == 6) {
            int c = std::stoi(r[4], nullptr, 16);
            e.colour = vec3(c >> 16, c >> 8 & 255, c & 255) / 255.f;
        }
        e.chi = num(r[6]);
        e.radiusPm = num(r[7]);
        e.ionisation = num(r[8]);
        e.state = r[11];
        e.melt = num(r[12]);
        e.boil = num(r[13]);
        e.density = num(r[14]);
        e.group = r[15];
        // Parse text such as "[Ar]3d5 4s1". The symbol in brackets is an earlier element.
        std::string c = e.config;
        size_t p = 0;
        if (!c.empty() && c[0] == '[') {
            p = c.find(']');
            // Copy the subshells of the element in brackets. This works because that element comes
            // earlier in the file.
            if (auto *core = bySymbol(c.substr(1, p - 1))) e.shells = core->shells;
            ++p;
        }
        // Each term is: digit n, letter for l (s, p, d, f = 0 to 3), number of electrons.
        for (; p + 2 < c.size(); ++p) {
            int l = c[p + 1] == 's'   ? 0
                    : c[p + 1] == 'p' ? 1
                    : c[p + 1] == 'd' ? 2
                    : c[p + 1] == 'f' ? 3
                                      : -1;
            if (!isdigit((unsigned char)c[p]) || l < 0) continue;
            int n = c[p] - '0', q = 0;
            p += 2;
            while (p < c.size() && isdigit((unsigned char)c[p])) q = q * 10 + c[p++] - '0';
            e.shells.push_back({n, l, q, 0});
            // Step back, because the loop adds 1 to p.
            --p;
        }
        // Calculate Z_eff after the list of subshells is complete.
        for (auto &s : e.shells) s.zEff = slater(e.shells, e.z, s.n, s.l);
        elements.push_back(e);
    }
    for (auto &r : readCsv(folder + "/nuclides.csv")) {
        if (r.size() < 6) continue;
        Nuclide q{std::stoi(r[0]), std::stoi(r[1]), r[2], num(r[3]), num(r[4]), r[5] == "1"};
        table[{q.z, q.n}] = q;
    }
    return elements.size() == 118 && table.size() > 3000;
}

// Finds an element by its symbol (for example "Fe"). Returns nullptr if there is none.
const Element *AtomData::bySymbol(const std::string &s) const {
    for (auto &e : elements)
        if (e.symbol == s) return &e;
    return nullptr;
}

// Returns the table entry for z protons and n neutrons, or nullptr.
const Nuclide *AtomData::nuclide(int z, int n) const {
    auto i = table.find({z, n});
    return i == table.end() ? nullptr : &i->second;
}

// Returns the total binding energy in MeV. The table gives keV per nucleon.
// If the nucleus is not in the table, the liquid-drop formula gives an estimate.
double AtomData::binding(int z, int n, bool *measured) const {
    auto *q = nuclide(z, n);
    if (measured) *measured = q && q->measured;
    return q ? q->bindingPerA * (z + n) / 1000 : weizsacker(z, n);
}

// Returns the Q-value of a reaction: mass before minus mass after, in MeV.
// A positive value means that the reaction releases energy.
double AtomData::qValue(std::vector<std::pair<int, int>> in, std::vector<std::pair<int, int>> out) const {
    // Energy = lost mass x c^2. Atomic masses include the electrons, thus positron annihilation is included.
    double q = 0;
    // Mass excess of one atom, in MeV. Without data, build it from the hydrogen atom (7.289 MeV),
    // the neutron (8.0713 MeV) and the binding energy.
    auto mass = [&](int z, int n) {
        if (auto *d = nuclide(z, n)) return d->massExcess / 1000;
        return z * 7.289 + n * 8.0713 - weizsacker(z, n);
    };
    for (auto [z, n] : in) q += mass(z, n);
    for (auto [z, n] : out) q -= mass(z, n);
    return q;
}

// Returns the name of the decay that the energy balance permits.
// The order of the tests sets the priority. It does not calculate half-lives.
std::string AtomData::decayMode(int z, int n) const {
    if (z + n <= 0) return "empty";
    if (z + n == 1) return z ? "stable" : "beta- (half-life 10.2 min)";
    if (z == 0) return "not bound";
    if (binding(z, n) < 0) return "not bound";
    // A nucleon "drips" off if the nucleus without it, plus the free nucleon, has less mass.
    if (n > 0 && nuclide(z, n - 1) && qValue({{z, n}}, {{z, n - 1}, {0, 1}}) > 0) return "neutron emission";
    if (z > 1 && nuclide(z - 1, n) && qValue({{z, n}}, {{z - 1, n}, {1, 0}}) > 0) return "proton emission";
    // Pairs: in light nuclei like beryllium-6, one proton cannot leave alone, but two can leave together. In
    // heavier nuclei, the electric barrier is too high, and a beta decay is faster.
    if (z > 2 && z < 13 && nuclide(z - 2, n) && qValue({{z, n}}, {{z - 2, n}, {1, 0}, {1, 0}}) > 0)
        return "two protons leave";
    if (n > 2 && nuclide(z, n - 2) && qValue({{z, n}}, {{z, n - 2}, {0, 1}, {0, 1}}) > 0)
        return "two neutrons leave";
    // Beryllium-8 is a special case.
    if (z == 4 && n == 4) return "splits into 2 alpha particles";
    // The limit 0.001 MeV ignores very small differences.
    if (n > 0 && qValue({{z, n}}, {{z + 1, n - 1}}) > 0.001) return "beta- (neutron becomes proton)";
    if (qValue({{z, n}}, {{z - 1, n + 1}}) > 0.001) return "beta+ or electron capture";
    // All heavy nuclei can release energy by alpha decay, but below 4 MeV the tunnel time is longer than the
    // age of the universe.
    if (z > 2 && n > 2 && qValue({{z, n}}, {{z - 2, n - 2}, {2, 2}}) > 4.0) return "alpha decay";
    return "stable";
}

// Returns the neutron number of the measured nuclide of element z with the most binding energy
// per nucleon.
int AtomData::stableNeutrons(int z) const {
    if (z == 1) return 0;
    int best = z;
    double b = -1e9;
    for (auto &[key, q] : table)
        if (q.z == z && q.measured && q.bindingPerA > b) {
            b = q.bindingPerA;
            best = q.n;
        }
    return best;
}
} // namespace qc
