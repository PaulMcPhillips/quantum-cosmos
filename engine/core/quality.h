// How much work the picture is worth.
//
// A fast computer should spend its time on a better picture. A slow one must not, or the picture stops moving
// and the controls stop answering. Thus the program keeps one number, `level`, from 0 (least work) to 4
// (most), and watches the frame rate. When the frames come too slowly, it takes a level away. When there is
// room, it puts one back. Two things ask for the level:
//
//   - the picture: sharpness() says with how many pixels the program draws it. This helps in every scene,
//     because the graphics card spends nearly all of its time on pixels
//   - the weather of the planets: WeatherMaps::setLevel() says how fine it is
//
// A person who would rather choose can turn `automatic` off and set the level by hand.
#pragma once
#include <algorithm>
#include <cstdint>

namespace qc {
struct Quality {
    bool automatic = true; // lower the level when the frames come too slowly
    int level = 3;         // 0 least work, 4 most. 3 is the usual one
    // The highest level that the automatic part may choose. Level 4 draws the same picture as level 3 now,
    // thus a step from 3 to 4 would bring nothing. The user can move this limit in the panel.
    int most = 3;
    double floorFps = 20; // below this the level falls
    double easeFps = 48;  // above this it may rise again
    double seen = 60;     // the frame rate for the panel, smoothed
    int lowered = 0;      // how many times it has fallen since the program started

    static constexpr double kLook = 2.5; // the program looks at the mean frame rate of this time, s

    // The pixels of the picture along each side, as a part of the pixels of the window. The graphics card
    // makes the picture larger again, and the menus always keep their full sharpness.
    //
    // The steps have a limit. One level up may cost at most 2 times as many pixels, because the level rises
    // only at 48 frames in a second. After the step there are then still 24, and the level does not fall
    // again. A larger step would make the level go up and down for ever.
    double sharpness() const {
        static constexpr double part[5] = {.5, .7, .85, 1, 1};
        return part[std::clamp(level, 0, 4)];
    }

    // Measures the frame rate and moves the level. Call it once in each frame. `dt` is the true time that the
    // last frame took, in seconds. `scene` is a number that is different for each scene.
    void watch(double dt, uint32_t scene = 0) {
        seen += (1 / std::clamp(dt, .001, 1.) - seen) * .08;
        if (scene != watched) { // what the program learnt about the last scene does not count in this one
            if (state != Steady) level = from;
            watched = scene;
            state = Steady;
            frames = 0;
            time = pause = 0;
            patience = kPatience;
        }
        // One long frame among fast ones is a pause: a file loads, or the user holds the title bar of the
        // window. It says nothing about the speed of the computer, thus it does not count. On a computer that
        // is really slow, `seen` falls after some frames, and then the long frames count.
        if (dt > .3 && seen > floorFps) return;
        const double part = std::clamp(dt, 0., 1.);
        time += part;
        pause -= part;
        ++frames;
        if (time < kLook) return;
        const double mean = frames / time;
        time = 0;
        frames = 0;
        if (!automatic) {
            state = Steady;
            return;
        }
        if (state == Steady) {
            if (mean < floorFps && level > 0 && pause <= 0) {
                from = level;
                --level;
                state = Down;
            } else if (mean > easeFps)
                ++level;
        } else if (state == Down) {
            // One level down at each look, until the frame rate is good or the lowest level is reached. The
            // steps in between do not count: a screen shows 60, 30, 20 or 15 pictures in a second and nothing
            // between, thus one step can seem to do nothing although three steps help.
            if (mean < floorFps && level > 0) {
                --level;
            } else {
                found = level;
                rate = mean;
                level = from;
                state = Check;
            }
        } else {
            // The program has looked at the old level once more, thus it can compare the two. In some scenes
            // the time goes into the forces between the stars and not into the pixels, and at the start a
            // file may have loaded. A less sharp picture is then a loss without a gain. When even the lowest
            // level is too slow, the gain must be larger.
            state = Steady;
            if (mean < floorFps) {
                if (rate > mean * (rate < floorFps ? 1.3 : 1.1)) {
                    level = found;
                    ++lowered;
                    patience = kPatience;
                } else { // wait before the next try, and longer each time
                    pause = patience;
                    patience = std::min(patience * 2, 600.);
                }
            }
        }
        level = std::min(level, std::clamp(most, 0, 4)); // the user can move this limit at any time
    }

private:
    static constexpr double kPatience = 30;

    enum State { Steady, Down, Check };

    State state = Steady;
    uint32_t watched = 0;        // the scene of the last frame
    double time = 0;             // seconds since the last look
    int frames = 0;              // frames since the last look
    int from = 3;                // the level before the way down
    int found = 0;               // the level at the end of the way down
    double rate = 0;             // the frame rate at `found`
    double pause = 0;            // no way down for this time, s
    double patience = kPatience; // the length of the next pause, s
};
} // namespace qc
