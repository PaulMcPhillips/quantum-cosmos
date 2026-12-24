#include "text.h"
#include "constants.h"
#include <cmath>
#include <cstdio>

namespace qc {
// Changes a number into text for the screen. d is the number of significant digits.
// Very large and very small numbers get the form 1.23x10^4 with superscript digits.
std::string number(double v, int d) {
    char b[64];
    if (v == 0) return "0";
    // Infinity and "not a number" have no exponent. The lines below would read outside of the list of digits.
    if (!std::isfinite(v)) return std::isnan(v) ? "?" : "unlimited";
    double a = std::abs(v);
    // e is the decimal exponent. s holds the superscript digits 0 to 9 as UTF-8 text.
    if (a >= 1e5 || a < 1e-3) {
        int e = int(std::floor(std::log10(a)));
        static const char *s[] = {"\u2070", "\u00b9", "\u00b2", "\u00b3", "\u2074",
                                  "\u2075", "\u2076", "\u2077", "\u2078", "\u2079"};
        snprintf(b, 64, "%.*f\u00d710", d - 1, v / std::pow(10., e));
        std::string o = b;
        // U+207B is the superscript minus sign.
        if (e < 0) o += "\u207b";
        for (char c : std::to_string(std::abs(e))) o += s[c - '0'];
        return o;
    }
    if (a >= 1000)
        snprintf(b, 64, "%.0f", v);
    else
        snprintf(b, 64, "%.*g", d + 1, v);
    return b;
}

// Writes a value with the largest unit that is not larger than the value.
struct Unit {
    double size;
    const char *name;
};

template <size_t N>
static std::string withUnit(double v, const Unit (&units)[N]) {
    if (!std::isfinite(v)) return "?";
    const Unit *best = &units[0];
    for (auto &u : units)
        if (std::abs(v) >= u.size * .9995) best = &u;
    double x = v / best->size;
    if (std::abs(x) >= 1e5 || (x != 0 && std::abs(x) < 1e-3)) return number(x) + " " + best->name;
    char b[64];
    snprintf(b, 64, "%.3g %s", x, best->name);
    if (std::abs(x) >= 1000) snprintf(b, 64, "%.0f %s", x, best->name); // "%.3g" would give 1.23e+03
    return b;
}

std::string lengthText(double m) {
    static const Unit units[] = {{1e-15, "fm"},
                                 {1e-12, "pm"},
                                 {1e-9, "nm"},
                                 {1e-6, "\u00b5m"},
                                 {1e-3, "mm"},
                                 {1e-2, "cm"},
                                 {1, "m"},
                                 {1000, "km"},
                                 {k::au_km * 1000, "au"},
                                 {9.4607304725808e15, "light years"},
                                 {9.4607304725808e21, "million light years"},
                                 {9.4607304725808e24, "billion light years"}};
    return withUnit(m, units);
}

std::string timeText(double s) {
    static const Unit units[] = {{1e-24, "ys"},
                                 {1e-21, "zs"},
                                 {1e-18, "as"},
                                 {1e-15, "fs"},
                                 {1e-12, "ps"},
                                 {1e-9, "ns"},
                                 {1e-6, "\u00b5s"},
                                 {1e-3, "ms"},
                                 {1, "s"},
                                 {60, "minutes"},
                                 {3600, "hours"},
                                 {k::day, "days"},
                                 {k::year, "years"},
                                 {k::year * 1e6, "million years"},
                                 {k::year * 1e9, "billion years"}};
    return withUnit(s, units);
}
} // namespace qc
