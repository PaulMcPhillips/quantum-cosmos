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

    // Adds a state. The result is true if the list was full: each second state is gone now.
    bool add(double t, State s) {
        frames.emplace_back(t, std::move(s));
        if (frames.size() < limit) return false;
        size_t w = 0;
        for (size_t i = 0; i < frames.size(); i += 2) {
            if (w != i) frames[w] = std::move(frames[i]);
            ++w;
        }
        frames.resize(w);
        interval *= 2;
        return true;
    }

    // Returns the last state at or before t, and removes later states. The simulation then
    // continues from this state and makes a new future.
    const State *rewind(double t, double &found) {
        if (frames.empty()) return nullptr;
        while (frames.size() > 1 && frames.back().first > t) frames.pop_back();
        found = frames.back().first;
        return &frames.back().second;
    }

    // Returns the last state at or before t. Later states stay in the list.
    const State *find(double t, double &found) const {
        auto it = std::upper_bound(frames.begin(), frames.end(), t,
                                   [](double x, const std::pair<double, State> &f) { return x < f.first; });
        if (it == frames.begin()) return nullptr;
        found = (--it)->first;
        return &it->second;
    }

    // Removes all states for which the function `wrong(time, state)` is true.
    template <class F>
    void removeIf(F wrong) {
        std::erase_if(frames, [&](const auto &f) { return wrong(f.first, f.second); });
    }

    double last() const { return frames.empty() ? 0 : frames.back().first; }

private:
    std::vector<std::pair<double, State>> frames;
};
} // namespace qc
