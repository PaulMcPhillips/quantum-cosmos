// Small helpers that all modules share: threads, random numbers, CSV files and dates.
#pragma once
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <glm/glm.hpp>

namespace qc {
using glm::dmat3;
using glm::dvec3;
using glm::vec3;
using glm::vec4;

// Splits [0, n) into parts and runs them on a pool of worker threads. The call returns
// when all parts are complete. Small jobs run on the calling thread.
void parallelFor(int n, const std::function<void(int begin, int end)> &job, int minPart = 64);

// After this call, parallelFor does all its work on the thread that calls it, and the thread gives way to
// others. A thread that runs beside the game uses it: thus it never takes the workers or the processor away
// from the picture that the player waits for.
void workAlone();

// Counter-based random numbers. The result depends only on the inputs, thus the result
// is the same for each run and does not change with the thread order.
// How strongly a crowd of small bodies must melt together, from the radius of one body on the screen in
// pixels. Over nine pixels a body shows its own round shape, thus nothing melts and the result is 0.
// Under two and a half pixels no single body can be told from its neighbour, thus the melt is whole and
// the result is 1. The limits are wide because a scene gives the user only a few turns of the wheel
// before the next scale takes over, and the melt has to finish inside that range.
//
// Between the limits the curve is smooth (3t^2 - 2t^3) and its slope is zero at both ends, thus the
// change stays invisible while the user turns the wheel. See engine/render/cells.h for its use.
inline float meltStrength(float pixels) {
    const float t = std::clamp((9.f - pixels) / 6.5f, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

inline uint64_t hash64(uint64_t x) { // SplitMix64
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

struct Rng { // A sequential generator that uses the same hash.
    uint64_t s = 1;

    double uniform() { return double(hash64(s++) >> 11) * 0x1.0p-53; } // 0 <= x < 1

    double range(double a, double b) { return a + (b - a) * uniform(); }

    double normal();   // mean 0, standard deviation 1
    dvec3 direction(); // uniform on the unit sphere
};

// Reads a CSV file and returns its rows. The first row (the header) is not included.
std::vector<std::vector<std::string>> readCsv(const std::string &path);
// Changes a text into a number. A text without a normal number gives 0. (std::stod throws an exception for
// such a text. Then one bad line in a data file would stop the complete program.)
double toNumber(const std::string &text);
// Finds a file or folder of the project from the folder of the program.
std::string findPath(const std::string &relative);
// The text of a path in UTF-8. path.string() uses the "code page" of Windows. This is an old list of 256
// letters, and the function throws an exception for a folder name with a different letter. The file
// utf8.manifest tells Windows that this program uses UTF-8. Thus std::ifstream and fopen can open a file with
// this text.
std::string utf8(const std::filesystem::path &path);

// Calendar date <-> Julian date (proleptic Gregorian calendar).
double julianDate(int y, int m, double day);
void calendarDate(double jd, int &y, int &m, int &d, int &hh, int &mm, int &ss);
} // namespace qc
