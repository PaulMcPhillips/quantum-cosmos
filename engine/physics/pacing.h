// How fast the clock must run so that the user sees the most change at the zoom level that they chose.
//
// Every structure has its own time. A low orbit of the Earth takes 90 minutes, the orbit of Jupiter takes
// 12 years, and the Sun needs 230 million years for one turn of the galaxy. A single speed can therefore
// never suit the whole range of a scene: at the speed that shows the galaxy, a planet is a blur, and at the
// speed that shows a planet, the galaxy never moves.
//
// The functions here give the time of the structure that fills the picture. The space then sets its clock
// so that this time passes in a few seconds of real time. The user zooms out, and the clock follows.
#pragma once
#include "../core/constants.h"
#include <algorithm>
#include <cmath>

namespace qc {
// The time of one full circle at the radius r around a mass, in seconds (Kepler's third law:
// T = 2 pi sqrt(r^3 / GM)). r and gm must use the same unit of length, thus metres with m^3/s^2, or
// kilometres with km^3/s^2. A radius or a mass of zero gives zero, which means "no such time".
inline double orbitTime(double r, double gm) {
    if (!(r > 0) || !(gm > 0)) return 0;
    return 2 * k::pi * std::sqrt(r * r * r / gm);
}

// The time that a cloud of the size r needs to change its shape, in seconds. Its parts move at the speed
// v. A galaxy of 15 kpc whose stars move at 200 km/s needs about 230 million years, which is one turn.
inline double crossTime(double r, double v) {
    if (!(r > 0) || !(v > 0)) return 0;
    return r / v;
}

// The speed of a clock that shows one period in `show` seconds of real time.
//   period: the time of the structure, in seconds
//   show:   how long the user waits for it, in seconds of real time
//   unit:   the length of one unit of the clock, in seconds (Space::second())
// The result is in units of the clock for each second of real time, which is Space::rate.
inline double paceOf(double period, double show, double unit) {
    if (!(period > 0) || !(show > 0) || !(unit > 0)) return 0;
    return period / show / unit;
}

// How long the user waits for one period. Six seconds is long enough to follow a planet around its star
// and short enough that nobody loses patience.
inline constexpr double showTime = 6;
} // namespace qc
