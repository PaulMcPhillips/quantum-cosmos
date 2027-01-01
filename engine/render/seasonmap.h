// The bridge between the model of snow and ice (engine/physics/seasons.h) and the GPU.
//
// The model works out one complete year in a thread. This takes about one second and happens only once, or
// again when the user changes the climate. After that a date costs almost nothing: the shader mixes the two
// pictures of the year that lie around it, and every ten days of the calendar one new picture goes to the
// GPU. Thus the snow follows the clock, and also backwards.
//
// The clock of the game can make ten years in one second. The snow of a whole continent would then flash ten
// times in a second. This is unpleasant, and it is dangerous for people with epilepsy (the limit in the rules
// for web pages is three flashes in a second). Thus the seasons fade out when a year takes less than one
// second. The planet then shows one fixed state between winter and summer, see SnowYear::middle().
#pragma once
#include "../physics/seasons.h"
#include "gl.h"
#include "planet.h"
#include <atomic>
#include <memory>
#include <thread>

namespace qc {

class SeasonMap {
public:
    SeasonMap() = default;
    ~SeasonMap();
    SeasonMap(const SeasonMap &) = delete;
    SeasonMap &operator=(const SeasonMap &) = delete;

    bool on = true; // the switch of the menu

    // Moves the clock on. Call it once for each picture of the space, also when the Earth is not in the
    // picture. `wall` is the real time in seconds.
    void tick(double wall);

    // Fills in the snow of the Earth. Call it in each picture that shows the Earth with its maps. `air` and
    // `sun` are the climate with all changes of the user, and `days` is the date.
    void apply(PlanetLook &p, const AirSetup &air, const StarLight &sun, double days);

    // True while the snow that belongs to the screen is not there yet. A test waits for it. It is false when
    // the Earth has left the screen, because nothing goes on then.
    bool building() const;

    // What the last picture showed, for the menu.
    struct Shown {
        bool maps = false;    // the maps of the Earth are there, see PlanetLook::snowMaps()
        bool ready = false;   // false while there is no year yet
        bool tooFast = false; // the clock is too fast for seasons, thus the picture shows one fixed state
        // The real time of that picture, s. The values are old when the Earth is out of the picture
        double wall = -1;
        double time = 0;              // the part of the year since the point nearest to the star, 0 to 1
        StarLight light;              // the orbit of `year`, with the light and the season of this moment
        WhiteAreas area;              // on this date, or the mean of the year when `tooFast` is true
        std::vector<WhiteAreas> year; // on all dates of the year, see SnowYear::kDates
    };

    const Shown &shown() const { return now; }

    bool lacksData() const { return missing; } // a file of the folder data is not there

private:
    // The numbers that make a climate. A new year is worth its work only when one of them moves clearly: the
    // Moon pulls the Earth to and fro, thus the light changes a little all the time.
    struct Climate {
        double meanT = 0, poleDrop = 0, water = 0, density = 0, gravity = 0;  // the air
        double tilt = 0, flux = 0, others = 0, year = 0, ecc = 0, nearAt = 0; // the stars and the orbit
        bool near_(const Climate &o) const;
    };

    // One thread that makes one year
    struct Job {
        Climate climate;
        std::unique_ptr<SnowYear> year;
        std::atomic<bool> stop{false}, done{false};
        std::thread thread; // the last member: it starts when all others exist

        Job(const Climate &c, const AirSetup &air, const StarLight &sun);
        ~Job();
    };

    void use(std::shared_ptr<const SnowYear> y, const Climate &c); // a new year for the screen
    // Brings the picture of one date to the GPU
    void send(int layer, int date, double days);

    std::shared_ptr<const SnowYear> year, old; // on the screen, and the one before it
    Climate climate, wanted;                   // of `year`, and the last one that apply() got
    // The last year that any space has made. A new space starts with it when its climate is the same. Thus
    // the snow is there at once, for example after "Undo" in the editor.
    static inline std::shared_ptr<const SnowYear> lastYear;
    static inline Climate lastClimate;
    std::unique_ptr<Job> job;
    GLuint tex = 0;
    int held[2] = {-1, -1};    // the date that each layer of the texture holds
    double strength = 0;       // how much of the snow shows, 0 to 1
    double fade = 1;           // from the old year (0) to the new one (1)
    double rush = 0;           // how fast the calendar runs, see apply()
    double calm = 0, sent = 0; // how much of the fixed state shows, 0 to 1: now, and in the texture
    double lastDays = 0;       // the date of the last picture
    DateCount counted;         // the number of this date, for the storms
    // The numbers of the two dates for the storms, and the age of the ice edge in months
    vec3 dates{0};
    std::vector<float> still; // the fixed state between winter and summer, empty while nobody needs it
    double moved = 0;         // the clock at which the climate changed the last time, s
    double agreed = 0;        // the clock at which the snow fitted to the climate the last time, s
    double clock = 0;         // real time in which this space was on the screen, s
    double last = 0;          // `wall` of the last picture
    double seen = -1;         // the clock at the last picture with the Earth, or -1
    bool missing = false;     // the data files are not there
    Shown now;
};
} // namespace qc
