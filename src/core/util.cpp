#include "util.h"
#include "constants.h"
#include <atomic>
#include <condition_variable>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace qc {
namespace {
// A pool that keeps its threads. To start a thread costs about 50 microseconds, and the
// physics loops call parallelFor thousands of times each second.
class Pool {
public:
    // Starts the worker threads: hardware threads minus 2, from 1 to 10.
    Pool() {
        // Keep one hardware thread for the display and one for the background ephemeris.
        int n = std::max(1, int(std::thread::hardware_concurrency()) - 2);
        n = std::min(n, 10);
        for (int i = 0; i < n; ++i) threads.emplace_back([this] { work(); });
    }

    // Tells all workers to stop and waits for them.
    ~Pool() {
        {
            // A new generation number wakes each worker.
            std::lock_guard l(m);
            quit = true;
            ++generation;
        }
        wake.notify_all();
        for (auto &t : threads) t.join();
    }

    // Number of threads that do work, which includes the caller.
    int size() const { return int(threads.size()) + 1; }

    // Runs f over [0, count) in parts of partSize items. It returns when all parts are complete.
    void run(int count, int partSize, const std::function<void(int, int)> &f) {
        std::lock_guard only(entry); // one job at a time
        {
            std::lock_guard l(m);
            job = &f;
            n = count;
            part = partSize;
            next = 0;
            busy = int(threads.size());
            ++generation;
        }
        wake.notify_all();
        take(); // The caller also does work.
        // Wait until each worker is done. f must stay alive until then.
        std::unique_lock l(m);
        done.wait(l, [this] { return busy == 0; });
        job = nullptr;
    }

private:
    // Takes the next free part until no part remains. The atomic fetch_add gives each part to only
    // one thread, without a lock. A fast thread takes more parts.
    void take() {
        for (;;) {
            int b = next.fetch_add(part);
            if (b >= n) break;
            (*job)(b, std::min(n, b + part));
        }
    }

    // Main loop of a worker: sleep, do the parts of one job, report, and sleep again.
    void work() {
        uint64_t seen = 0;
        for (;;) {
            {
                std::unique_lock l(m);
                // seen prevents that a worker does the same job two times.
                wake.wait(l, [&] { return generation != seen; });
                seen = generation;
                if (quit) return;
            }
            take();
            {
                std::lock_guard l(m);
                --busy;
            }
            done.notify_one();
        }
    }

    std::vector<std::thread> threads;
    std::mutex m, entry;
    std::condition_variable wake, done;
    const std::function<void(int, int)> *job = nullptr;
    int n = 0, part = 1, busy = 0;
    std::atomic<int> next{0};
    uint64_t generation = 0;
    bool quit = false;
};

thread_local bool insideJob = false; // prevents a deadlock when a job calls parallelFor again
} // namespace

// Runs job on the parts of [0, n). minPart is the smallest part that is worth a thread.
// A call from inside a job runs on the same thread.
void parallelFor(int n, const std::function<void(int, int)> &job, int minPart) {
    if (n <= 0) return;
    if (n <= minPart || insideJob) {
        job(0, n);
        return;
    }
    // The first large job creates the pool.
    static Pool pool;
    // Approximately 4 parts for each thread balance the load.
    int part = std::max(minPart, n / (pool.size() * 4) + 1);
    // The wrapper marks the thread while it runs a part.
    std::function<void(int, int)> wrapped = [&](int b, int e) {
        insideJob = true;
        job(b, e);
        insideJob = false;
    };
    pool.run(n, part, wrapped);
}

// Turns two uniform numbers into one normal number. u is never 0, thus log(u) is safe.
double Rng::normal() { // Box-Muller method
    double u = 1.0 - uniform(), v = uniform();
    return std::sqrt(-2 * std::log(u)) * std::cos(2 * k::pi * v);
}

// Returns a random unit vector. A uniform height z and a uniform angle a give an even spread
// on the sphere (Archimedes).
dvec3 Rng::direction() {
    double z = range(-1, 1), a = range(0, 2 * k::pi), r = std::sqrt(1 - z * z);
    return {r * std::cos(a), r * std::sin(a), z};
}

// Splits each line at commas. A comma between quotes is part of the cell. The function removes
// all quote characters, and a cell cannot continue on the next line.
std::vector<std::vector<std::string>> readCsv(const std::string &path) {
    std::vector<std::vector<std::string>> rows;
    std::ifstream f(path);
    std::string line;
    bool header = true;
    while (std::getline(f, line)) {
        if (header) {
            header = false;
            continue;
        }
        // Remove the CR of a Windows line end.
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> cells(1);
        bool quoted = false;
        for (char ch : line) {
            if (ch == '"')
                quoted = !quoted;
            else if (ch == ',' && !quoted)
                cells.emplace_back();
            else
                cells.back() += ch;
        }
        rows.push_back(std::move(cells));
    }
    return rows;
}

// Looks for rel in the folder of the program (Windows) and in the current folder.
// In each case it also looks in up to 4 parent folders.
std::string findPath(const std::string &rel) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<fs::path> starts{fs::current_path(ec)};
#ifdef _WIN32
    wchar_t buf[2048];
    GetModuleFileNameW(nullptr, buf, 2048);
    starts.insert(starts.begin(), fs::path(buf).parent_path());
#endif
    for (auto p : starts)
        for (int up = 0; up < 5; ++up) {
            if (fs::exists(p / rel, ec)) return (p / rel).string();
            p = p.parent_path();
        }
#ifdef QC_SOURCE_DIR
    return std::string(QC_SOURCE_DIR) + "/" + rel; // the build folder can be on another path
#else
    return rel;
#endif
}

// Returns the Julian date: the count of days that astronomers use. It starts at noon.
// day can have a fraction for the time of day.
double julianDate(int y, int m, double d) { // Meeus, Astronomical Algorithms, chapter 7
    // January and February count as months 13 and 14 of the year before.
    if (m <= 2) {
        --y;
        m += 12;
    }
    // b is the Gregorian correction for the leap days that the century years do not have.
    int a = int(std::floor(y / 100.0)), b = 2 - a + int(std::floor(a / 4.0));
    return std::floor(365.25 * (y + 4716)) + std::floor(30.6001 * (m + 1)) + d + b - 1524.5;
}

// Converts a Julian date to date and time. It is the inverse of julianDate (method of Meeus).
void calendarDate(double jd, int &y, int &m, int &d, int &hh, int &mm, int &ss) {
    jd += 0.5 / 86400.0; // round to the nearest second
    double z = std::floor(jd + 0.5), f = jd + 0.5 - z;
    // al counts Gregorian centuries (36524.25 days each). a removes the Gregorian correction.
    double al = std::floor((z - 1867216.25) / 36524.25), a = z + 1 + al - std::floor(al / 4);
    // b, c, dd and e find the year and the month in a calendar that starts in March.
    double b = a + 1524, c = std::floor((b - 122.1) / 365.25), dd = std::floor(365.25 * c),
           e = std::floor((b - dd) / 30.6001);
    d = int(b - dd - std::floor(30.6001 * e));
    m = int(e < 14 ? e - 1 : e - 13);
    y = int(m > 2 ? c - 4716 : c - 4715);
    // s is the number of seconds from midnight.
    int s = int(f * 86400);
    hh = s / 3600;
    mm = s / 60 % 60;
    ss = s % 60;
}
} // namespace qc
