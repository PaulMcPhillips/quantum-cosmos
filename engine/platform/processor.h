// The physics of this program is built for processors with the instructions AVX2 and FMA. They calculate with
// eight numbers at the same time. An older processor does not know them. It stops the program at the first
// one, and Windows then closes the window without a word. Thus both programs look at the processor before
// they do anything else, and they say what is wrong (see processor.cpp).
#pragma once
#include <cstdint>

namespace qc {
// A program asks the processor with the instruction CPUID what it can do. The answer comes in pages with
// registers of 32 bits, and each bit stands for one ability. `basic` is the register ECX of page 1, and
// `extra` is the register EBX of page 7. `kept` names the registers that Windows saves when it changes to
// another program. Without the wide ones, the fast instructions would give wrong results.
constexpr bool fastInstructions(uint32_t basic, uint32_t extra, uint64_t kept) {
    const bool fma = basic >> 12 & 1, asks = basic >> 27 & 1, avx = basic >> 28 & 1, avx2 = extra >> 5 & 1;
    return fma && asks && avx && avx2 && (kept & 6) == 6;
}

// The same question for the processor of this computer
bool processorFits();
} // namespace qc
