#include "liveweather.h"
#include <algorithm>
#include <cmath>

namespace qc {

// Pictures that wait for the game. One is enough: the thread then always works on the next one. More would
// only make the weather answer later when the player changes the speed.
static constexpr size_t kWaiting = 1;

LiveWeather::LiveWeather(const AirSetup &s, const StarLight &sun, int fine)
    : star(sun), wantFine(fine), thread([this, s, sun, fine] { work(s, sun, fine); }) {}

LiveWeather::~LiveWeather() {
    stop();
    if (thread.joinable()) thread.join();
}

void LiveWeather::stop() {
    {
        // The mark must change under the mutex. Without it, the thread could read "false", then lose its
        // turn, and go to sleep after the call of notify_all: it would never wake up again.
        std::lock_guard<std::mutex> lock(m);
        quit = true;
    }
    wake.notify_all();
}

void LiveWeather::refine(int fine) {
    std::lock_guard<std::mutex> lock(m);
    wantFine = fine;
}

void LiveWeather::hand(Weather &w) {
    auto p = std::make_unique<WeatherPicture>();
    p->time = w.age();
    p->sky = w.picture();
    p->winds = w.windPicture();
    p->ink = w.ink();
    p->width = w.width();
    p->height = w.height();
    p->wide = w.windWidth();
    p->high = w.windHeight();
    p->report = w.report();
    if (w.ground()) p->storms = w.ground()->cyclones();
    std::lock_guard<std::mutex> lock(m);
    ready_.push_back(std::move(p));
}

void LiveWeather::work(AirSetup s, StarLight sun, int fine) {
    workAlone(); // leave the other cores to the picture
    Weather w;
    w.reset(s, sun, fine, &quit);
    if (w.ready()) hand(w);
    while (!quit) {
        int count, want;
        double time;
        {
            std::unique_lock<std::mutex> lock(m);
            wake.wait(lock, [&] { return quit || ready_.size() < kWaiting; });
            if (quit) break;
            count = steps;
            want = wantFine;
            sun = star;
            time = starTime;
        }
        w.refine(want);
        // The thread works ahead of the screen, thus the star must also stand where it will stand then.
        for (int n = 0; n < count && !quit; ++n) w.step(sun.after(w.age() - time, s.spin));
        if (!quit) hand(w);
    }
    over = true;
}

void LiveWeather::advance(double real, double pace, const StarLight &sun) {
    pace = std::clamp(pace, 0., kMostPace);
    bool took = false;
    {
        std::lock_guard<std::mutex> lock(m);
        auto take = [&](std::unique_ptr<WeatherPicture> &place) {
            if (ready_.empty()) return false;
            place = std::move(ready_.front());
            ready_.pop_front();
            took = true;
            return true;
        };
        if (!before && take(before)) clock = before->time;
        if (before && !after && take(after)) ++turns;
        if (ready()) {
            clock += real * pace;
            // The present moment has left the pair of pictures: go on to the next pair. A fast clock can
            // need more than one, but only as many as are ready.
            while (clock >= after->time && !ready_.empty()) {
                std::swap(before, after);
                take(after);
                ++turns;
            }
            clock = std::min(clock, after->time); // the next picture is late: wait for it
        }
        star = sun;
        starTime = clock;
        // One step for each picture shows the movement best. A fast clock makes 16 steps in a second, and
        // then every second step is enough, because the screen mixes two pictures.
        steps = pace > 8 * Weather::kStep ? 2 : 1;
    }
    if (took) wake.notify_all();
}

float LiveWeather::blend() const {
    if (!ready() || after->time <= before->time) return 1;
    return float(std::clamp((clock - before->time) / (after->time - before->time), 0., 1.));
}
} // namespace qc
