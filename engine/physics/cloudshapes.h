// The small shapes of the clouds, taken from a photo of the real Earth.
//
// One cell of the weather model is 80 km wide. A real field of cloud holds heaps of 5 to 40 km, rows, cells
// and thin bands. No model that runs beside a game can work these out, but the satellites have photographed
// them. This file turns their cloud photo into a table that answers one question: "How is the water shared
// out inside a field of cloud?"
//
//     share(x) = water at x / mean water in the neighbourhood of x
//
// The share is large in the middle of a heap and zero in the gap between two heaps. Its mean is 1 everywhere.
// Thus the table adds shapes, but it adds no water and takes none away. The weather model still decides where
// a cloud is and how much water it holds:
//
//     depth of the cloud = water of the model * share
//
// The photo stands still, and real clouds move. The shader therefore reads the table at the place where the
// air stood some hours ago. The maps in ink.h know this place.
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

namespace qc {

// The largest share that the table can hold. A heap in a nearly clear sky holds almost all water of its
// neighbourhood, thus the number is large. The shader holds the same number (kShareMost in planet.frag).
constexpr double kShareMost = 64;

struct CloudShapes {
    int width = 0, height = 0;
    // For each pixel the cube root of (share / kShareMost), 255 = 1. The rows start at the north pole. The
    // cube root gives the small numbers more steps. The photo itself has the same law: its grey is about the
    // cube root of the depth of the cloud.
    std::vector<uint8_t> root;

    double shareAt(int i, int j) const {
        const double r = root[size_t(j) * width + i] / 255.;
        return kShareMost * r * r * r;
    }
};

// Works the table out. `photo` holds one byte for each pixel, 0 = clear and 255 = the thickest cloud. The
// width must be a multiple of 512, and the height must be half of it. `reach` is the size of the
// neighbourhood in km on the Earth (the width of a Gauss curve). When another thread sets `stop`, the
// function returns early with an empty table.
CloudShapes cloudShapes(const uint8_t *photo, int width, int height, double reach = 700,
                        const std::atomic<bool> *stop = nullptr);
} // namespace qc
