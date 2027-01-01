#include "processor.h"
#include <cstdio>
#include <intrin.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Windows makes the objects of this file before those of all other files. This is necessary: the physics
// makes its tables before main() starts, and it uses the fast instructions for them. The warning 4073 only
// repeats what this line does.
#pragma warning(disable : 4073)
#pragma init_seg(lib)

namespace qc {
bool processorFits() {
    int page[4]; // the registers EAX, EBX, ECX and EDX
    __cpuid(page, 0);
    // The number of the last page. A processor without page 7 is from before 2013
    if (page[0] < 7) return false;
    __cpuid(page, 1);
    const uint32_t basic = uint32_t(page[2]);
    // Bit 27 says that a program may ask which registers Windows saves
    const uint64_t kept = basic >> 27 & 1 ? _xgetbv(0) : 0;
    __cpuidex(page, 7, 0);
    return fastInstructions(basic, uint32_t(page[1]), kept);
}

namespace {
struct Check {
    Check() {
        if (processorFits()) return;
        const char *why = "This program cannot run on this processor. It needs the instructions AVX2.\n\n"
                          "Intel makes processors with AVX2 since 2013, and AMD since 2015. Some Pentium and "
                          "Celeron models do not have it.";
        printf("%s\n", why);
        fflush(stdout);
        MessageBoxA(nullptr, why, "Quantum Cosmos", MB_ICONERROR);
        ExitProcess(1);
    }
} check; // its constructor is the check
} // namespace
} // namespace qc
