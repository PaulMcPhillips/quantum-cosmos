// Why a cloud looks like white ink in clear water, and how the program makes this look.
//
// Put a drop of ink into water and move the water once. The water turns in eddies, large ones and small ones.
// They pull the drop into a thread, fold the thread and roll it up. After some time the ink shows the shape
// of the whole movement. The air does the same with a cloud.
//
// The model of the weather alone cannot show this. Its cells of air are 310 km wide, thus it has no eddy that
// is smaller than two cells, and its cells of water are 80 km wide, thus they cannot hold a thin thread. This
// file adds the two parts that are missing.
//
// 1. The small eddies. From the middle to the edge they measure 620 to 240 km, and at half of their height
//    they are about as wide. The stream function psi holds all of them: a hill in psi is an eddy that turns
//    one way, and a hollow is one that turns the other way. Their wind is
//
//        u = -d(psi)/dy,   v = d(psi)/dx
//
//    A wind that is made like this never flows together and never spreads out, just as water does. The large
//    wind carries the eddies along, they fade in 20 hours, and new ones appear at random places all over the
//    planet. Their wind is strongest where the air already turns: in the storms of the middle latitudes.
//
// 2. The way back. The program does not carry the ink. It carries the answer to the question "where did this
//    air stand before?". Each cell of a map holds the place on the planet where its air stood when the map
//    started. One step of weather moves the map with the wind like every other field:
//
//        M(x)  <-  M(x - wind dt)
//
//    The shader then asks the map for the old place, and there it reads the small shapes of the cloud from a
//    photo of the real Earth (see cloudshapes.h). Thus the wind carries the shapes along, and it pulls them
//    into threads and folds, because neighbours on the planet can have old places that are far from each
//    other.
//
//    One map can hold only a smooth movement. Therefore each map stops after ten hours, and the next one
//    starts. The complete way back is a chain:
//
//        y1 = M1(x),   y2 = M2(y1)
//
//    Each map is smooth and fits on coarse cells, but the chain has folds that are finer than a cell. This is
//    the "characteristic mapping method" (Mercier, Yin and Nave, 2020). Every pixel of the screen gets a
//    sharp thread, and the maps stay small.
//
//    A real cloud lives only for some hours. Therefore each place changes over from the old map to the young
//    one at some time, and a new cloud grows there in place of the old one. The shapes of a map are 12 to 18
//    hours old when they go. The wind has then made most of them 1.3 to 1.6 times longer, and in a strong
//    storm much longer. Two maps are thus always enough.
#pragma once
#include "sphere.h"
#include <array>
#include <deque>
#include <memory>

namespace qc {

// One map in the form that the graphics card reads. A finished map never changes again, thus all pictures of
// the weather share it.
struct InkSheet {
    int id = 0;                // the number of the map, see InkMaps::photoOf()
    int width = 0, height = 0; // pixels. `height` counts the kEdge rows behind each pole too
    std::vector<int16_t> way;  // four numbers for each pixel: old place minus this place. 32767 = 2 radii
};

// The chain of maps at one moment, the newest map first.
struct InkPicture {
    struct Link {
        std::shared_ptr<const InkSheet> sheet;
        double age = 0; // s since this map started
    };

    std::vector<Link> chain;
};

class InkMaps {
public:
    static constexpr int kMaps = 2;             // maps in the chain
    static constexpr double kEach = 10 * 3600.; // s from the start of one map to the start of the next one
    static constexpr double kLife = 20 * 3600.; // s in which an eddy becomes weaker by e
    static constexpr int kEdge = 2;             // rows behind each pole in the picture of a map

    // Starts again without eddies. `radius` is in m, `spin` in 1/s. The same `seed` gives the same eddies.
    void reset(double radius, double spin, uint64_t seed);

    // Sets the number of cells. The maps go on. nx must be a power of two, and ny = nx / 2.
    void resize(int nx, int ny);

    bool on() const { return nx > 0; }

    // One step of `dt` seconds. The winds of the high layer (1) and of the low layer (2) must have the cells
    // of this map. z1 and z2 are the spin of the two layers on any map; they say where the storms are.
    void move(double dt, const Field &u1, const Field &v1, const Field &u2, const Field &v2, const Field &z1,
              const Field &z2);

    // Adds the wind of the small eddies to a wind of the model, thus the water of the model feels them too.
    void addWind(Field &u, Field &v) const;

    // The maps for the graphics card.
    InkPicture picture();

    // Where a map reads the photo of the clouds. Without this, each new map would show the same clouds again.
    struct Photo {
        float shift; // moves the photo along the equator, 1 = once round the planet
        bool flip;   // upside down: a storm of the north is then a correct storm of the south
    };

    static Photo photoOf(int id);

    // ---- For the tests
    double strength = 1; // of the small eddies. 0 = only the large wind moves the ink

    // Where the air of the place p stood when the oldest of the `maps` newest maps started. p is a unit
    // vector.
    glm::vec3 from(glm::vec3 p, int maps = kMaps) const;

    int started() const { return serial; } // the number of maps so far

private:
    struct Row {
        float lat, sin, cos, tan;
    };

    struct alignas(16) Four { // four numbers that the processor can work on at the same time
        float v[4];
    };

    struct Wind {
        float u, v;
    };

    // x, y, z = the old place as a unit vector. The fourth number is psi in the unit kPsi. It rides in the
    // newest map, thus one pass carries both.
    struct Map {
        std::vector<Four> v;
        double born = 0; // s, the clock when the map started
        int id = 0;
        std::shared_ptr<const InkSheet> sheet; // only for a finished map
    };

    static constexpr float kPsi = 1e6f; // m^2/s

    void begin(); // starts a new map
    void sow(double dt, const Field &z1, const Field &z2);
    void patch(double lon, double lat, double wide, float add);
    void blow(); // works out the wind of the eddies
    Wind eddyAt(float x, float y) const;
    Four cubicAt(const std::vector<Four> &f, float x, float y) const;
    std::shared_ptr<const InkSheet> sheetOf(const Map &m) const;

    int index(int i, int j) const { // the cell for any pair of indices, see Field::index()
        if (j < 0) {
            j = -1 - j;
            i += nx / 2;
        } else if (j >= ny) {
            j = 2 * ny - 1 - j;
            i += nx / 2;
        }
        return j * nx + (i & mask);
    }

    int nx = 0, ny = 0, mask = 0;
    double a = 6.371e6, omega = 7.292e-5, clock = 0;
    std::vector<Row> row;
    std::vector<float> lonCos, lonSin; // of the longitude of each column
    std::vector<Wind> eddy; // nx + 1 columns and ny + 2 rows, thus no reading needs a test at the edge
    std::deque<Map> maps;   // the newest one first
    std::vector<Four> work;
    int serial = 0;
    Rng dice;
};
} // namespace qc
