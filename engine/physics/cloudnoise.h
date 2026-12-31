// A small block of noise for the fine shape of the clouds.
//
// Nothing uses this block any more. The clouds take their small shapes from a photo of the real Earth, see
// cloudshapes.h. The text below describes the clouds before that change (commit ec2ccbf).
//
// One pixel of the weather is 80 km wide on the Earth, and a cloud can be smaller than that. The shader
// fills in the small shapes. Until version 1.2 it calculated them in each pixel, from up to 16 sums of
// random numbers. Now the program calculates them once, at the start, and the graphics card only reads
// them. This is faster, and the shapes can be better, because the time to make them no longer counts.
#pragma once
#include <cstdint>
#include <vector>

namespace qc {

// How wide the numbers of the block spread around their mean of .5. The shader divides by it.
constexpr double kCloudNoiseWidth = .18;

// Makes a block of size x size x size cells with two bytes for each cell. It repeats without a seam in all
// three directions, thus a small block covers a whole planet. `size` must be a multiple of 16.
//   first byte    heaps: round tops with narrow gaps between them, as a field of cumulus cloud has
//   second byte   veils: soft shapes without an edge, for the ice cloud
std::vector<uint8_t> cloudNoise(int size);
} // namespace qc
