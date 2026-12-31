#include "util.h"
#include "constants.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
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
#ifndef __EMSCRIPTEN__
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
            std::lock_guard l(m);
            quit = true;
        }
        wake.notify_all();
        for (auto &t : threads) t.join();
    }

    // Number of threads that do work, which includes the caller.
    int size() const { return int(threads.size()) + 1; }

    // Runs f over [0, count) in parts of partSize items. It returns when all parts are complete.
    void run(int count, int partSize, const std::function<void(int, int)> &f) {
        auto j = std::make_shared<Job>();
        j->f = &f;
        j->n = j->left = count;
        j->part = partSize;
        {
            std::lock_guard l(m);
            jobs.push_back(j);
        }
        wake.notify_all();
        take(*j); // The caller also does work.
        // Wait for the parts that other threads have. Do not wait for workers without a part: on a busy
        // computer, a sleeping worker can need 15 ms to wake up.
        std::unique_lock l(m);
        done.wait(l, [&] { return j->left == 0; });
        jobs.erase(std::find(jobs.begin(), jobs.end(), j));
    }

private:
    // One call of run(). A slow worker can still look at a job that is already complete. Thus each worker
    // holds a shared_ptr, which keeps the job in the memory.
    struct Job {
        const std::function<void(int, int)> *f = nullptr;
        int n = 0, part = 1;
        std::atomic<int> next{0}; // the first item that no thread has yet
        std::atomic<int> left{0}; // the number of items that are not complete
    };

    // Takes the next free part until no part remains. The atomic fetch_add gives each part to only
    // one thread, without a lock. A fast thread takes more parts.
    void take(Job &j) {
        for (;;) {
            int b = j.next.fetch_add(j.part);
            if (b >= j.n) return;
            int e = std::min(j.n, b + j.part);
            (*j.f)(b, e);
            if (j.left.fetch_sub(e - b) == e - b) { // this was the last part
                std::lock_guard l(m);
                done.notify_all();
            }
        }
    }

    // Main loop of a worker: sleep until a job has a free part, then help with this job.
    void work() {
        std::unique_lock l(m);
        for (;;) {
            std::shared_ptr<Job> j;
            wake.wait(l, [&] {
                for (auto &q : jobs)
                    if (q->next < q->n) {
                        j = q;
                        break;
                    }
                return quit || j;
            });
            if (quit) return;
            l.unlock();
            take(*j);
            l.lock();
        }
    }

    std::vector<std::thread> threads;
    std::mutex m;
    std::condition_variable wake, done;
    std::vector<std::shared_ptr<Job>> jobs; // more than one thread can call run() at the same time
    bool quit = false;
};

thread_local bool insideJob = false; // prevents a deadlock when a job calls parallelFor again
#endif                               // not __EMSCRIPTEN__
} // namespace

// Runs job on the parts of [0, n). minPart is the smallest part that is worth a thread.
// A call from inside a job runs on the same thread.
void parallelFor(int n, const std::function<void(int, int)> &job, int minPart) {
    if (n <= 0) return;
#ifdef __EMSCRIPTEN__
    // A page in a browser has one thread for the program. Threads need SharedArrayBuffer, and that needs
    // two HTTP headers that GitHub Pages cannot send. Thus the browser build does the work in one part.
    job(0, n);
    return;
#else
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
#endif
}

void workAlone() {
#ifndef __EMSCRIPTEN__
    insideJob = true; // each thread has its own copy of this mark
#endif
#ifdef _WIN32
    // When every core is busy, Windows then runs the thread of the picture first.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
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
    // A missing file gives no rows, and the program then works with an empty table. Name the file, because
    // the usual cause is a folder "data" that is not beside the program.
    if (!f) {
        std::fprintf(stderr, "cannot open %s\n", path.c_str());
        return rows;
    }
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

double toNumber(const std::string &text) {
    char *end = nullptr;
    double v = std::strtod(text.c_str(), &end);
    return end != text.c_str() && std::isfinite(v) ? v : 0;
}

std::string utf8(const std::filesystem::path &path) {
    auto u = path.u8string(); // C++20 gives a text of the type char8_t
    return {u.begin(), u.end()};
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
            if (fs::exists(p / rel, ec)) return utf8(p / rel);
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
