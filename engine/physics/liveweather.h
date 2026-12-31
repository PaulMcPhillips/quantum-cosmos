// Runs the weather of one planet on a thread of its own, thus the game never waits for it.
//
// One step of the weather takes about 30 ms. A picture of the game must be ready after 16 ms, thus the
// weather may never run in the same thread as the picture. It also need not hurry: a step moves the air on
// by half an hour, and on the screen this takes about two seconds.
//
// The thread works ahead. It always has the next picture ready before the screen needs it. The game shows
// a mixture of two pictures, the one before the present moment and the one after it, thus the cloud moves
// smoothly although the model makes steps.
#pragma once
#include "atmosphere.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace qc {

// What the weather looked like at one moment.
struct WeatherPicture {
    double time = 0;           // the age of the weather, s
    int width = 0, height = 0; // size of `sky`, see Weather::picture()
    int wide = 0, high = 0;    // size of `winds`, see Weather::windPicture()
    std::vector<uint8_t> sky, winds;
    InkPicture ink; // the way of the air, see ink.h
    std::vector<Cyclone> storms;
    WeatherReport report;
};

class LiveWeather {
public:
    // Seconds of weather for each second of real time, at most: a third of a day. More would keep one core
    // of the processor busy all the time, and nobody can follow a cloud that crosses an ocean in a second.
    static constexpr double kMostPace = 28800;

    // Starts the thread. It needs some seconds until the first picture is there.
    LiveWeather(const AirSetup &s, const StarLight &sun, int fine);

    // Stops the thread and waits for it. This takes one step at most.
    ~LiveWeather();

    LiveWeather(const LiveWeather &) = delete;
    LiveWeather &operator=(const LiveWeather &) = delete;

    // Tells the thread to end, but does not wait. ended() says when it has ended.
    void stop();

    bool ended() const { return over; }

    // Moves the clock of the weather on. The game calls it once in each frame. `real` is the real time since
    // the last frame in seconds, `pace` the seconds of weather for each second of real time, and `sun` the
    // star as it stands now. When the next picture is not ready yet, the clock waits for it.
    void advance(double real, double pace, const StarLight &sun);

    // The two pictures around the present moment. They exist when ready() is true.
    bool ready() const { return before && after; }

    const WeatherPicture &from() const { return *before; }

    const WeatherPicture &to() const { return *after; }

    float blend() const; // 0 = from(), 1 = to()

    double shown() const { return clock; } // the age of the weather on the screen, s

    // Counts up each time the pair of pictures moves on. The renderer then sends the new one to the GPU.
    int turn() const { return turns; }

    // Changes how fine the pictures are, see Weather::refine(). The weather goes on.
    void refine(int fine);

private:
    void work(AirSetup s, StarLight sun, int fine); // the thread
    void hand(Weather &w);                          // gives a finished picture to the game

    // Only the thread of the game uses these.
    std::unique_ptr<WeatherPicture> before, after;
    double clock = 0;
    int turns = 0;

    // Both threads use these. The mutex allows only one of them at a time.
    std::mutex m;
    std::condition_variable wake;                       // the thread sleeps on it while it has nothing to do
    std::deque<std::unique_ptr<WeatherPicture>> ready_; // pictures that the game has not taken yet
    StarLight star;                                     // the star at the time `starTime` of the weather
    double starTime = 0;
    int steps = 1; // steps from one picture to the next
    int wantFine = 4;

    // Both threads may read and write an atomic number without the mutex.
    std::atomic<bool> quit{false}, over{false};
    std::thread thread; // the last member: it starts when all others exist
};
} // namespace qc
