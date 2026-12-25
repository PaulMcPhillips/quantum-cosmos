// A running mean of a set of points. It turns a shaking picture into a still one.
#pragma once
#include <glm/glm.hpp>
#include <vector>

namespace qc {
using glm::vec3;

// Small things never stand still. An atom at body heat moves at hundreds of metres a second, and a
// protein is struck by water about ten thousand billion times in a second. A picture that shows every
// one of those pushes is true but unreadable.
//
// The answer is the one that physics itself uses. The shape of a protein in any table of structures is
// not one moment of it: it is the mean of the molecule over a very long time, because every measurement
// that made it took far longer than one shake. The mean stands still and shows the shape; the single
// moment shakes and hides it.
//
// This class keeps that mean. Each call mixes the new points into it:
//     mean = mean * keep + points * (1 - keep)
// This is a low-pass filter of the first order. With keep = .9 the mean holds about the last ten
// frames, with .98 about the last fifty. A movement that lasts longer than that still shows in full;
// only the shaking, which changes sign every frame, cancels itself out.
class Steady {
public:
    // Mixes the points into the mean and gives the mean back. The result lives in this object, thus the
    // caller must use it before the next call. A list of another length starts the mean again, which is
    // what must happen when the thing itself changes (a new protein, another cell).
    const std::vector<vec3> &of(const std::vector<vec3> &points, float keep) {
        if (mean.size() != points.size() || keep <= 0) {
            mean = points;
            return mean;
        }
        for (size_t i = 0; i < mean.size(); ++i) mean[i] = mean[i] * keep + points[i] * (1 - keep);
        return mean;
    }

    // Forgets the mean. A scene calls this when it jumps in time, or the old shape would creep in.
    void clear() { mean.clear(); }

    bool empty() const { return mean.empty(); }

private:
    std::vector<vec3> mean;
};
} // namespace qc
