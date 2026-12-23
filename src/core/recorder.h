// Saves states of a simulation so that the time slider can go back.
#pragma once
#include <algorithm>
#include <vector>

namespace qc {
// State must be a type that you can copy. When the list is full, the recorder removes each
// second state and doubles the interval. Thus the memory has a limit but the full time
// range stays available.
template <class State>
class Recorder {
public:
    size_t limit = 240;
    double interval = 1;

    void clear(double newInterval) {
        frames.clear();
        interval = newInterval;
    }

    bool due(double t) const { return frames.empty() || t >= frames.back().first + interval * 0.9999; }

    void add(double t, State s) {
        frames.emplace_back(t, std::move(s));
        if (frames.size() < limit) return;
        size_t w = 0;
        for (size_t i = 0; i < frames.size(); i += 2) {
            if (w != i) frames[w] = std::move(frames[i]);
            ++w;
        }
        frames.resize(w);
        interval *= 2;
    }

    // Returns the last state at or before t, and removes later states. The simulation then
    // continues from this state and makes a new future.
    const State *rewind(double t, double &found) {
        if (frames.empty()) return nullptr;
        while (frames.size() > 1 && frames.back().first > t) frames.pop_back();
        found = frames.back().first;
        return &frames.back().second;
    }

    double last() const { return frames.empty() ? 0 : frames.back().first; }

private:
    std::vector<std::pair<double, State>> frames;
};
} // namespace qc
