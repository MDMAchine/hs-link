// HOT-STEP LINK -- WarpCropTest.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// Direct tests of WarpMarkers::warpedCropRange, the mapping that decides which part of the warped
// render an Apply-warp export keeps when the take has a crop (S/E section). TakeEdit.cpp calls it
// for every cropped, warped export; before this file no test named it. Expected values are worked
// out by hand from the piecewise-linear definition (dst = dst0 + (src - src0) * dstSpan / srcSpan,
// llround), not taken from running the code under test.
// Teeth: build against a mutated copy of WarpMarkers.h with -DHSLINK_WARPCROP_SRC=<dir> (see
// CMakeLists.txt); each mutant must make at least one check FAIL.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "WarpMarkers.h"

using WarpMarkers::Marker;

static int failures = 0, checks = 0;
static void check (bool ok, const std::string& what)
{
    ++checks;
    if (! ok)
        ++failures;
    std::printf ("%s: %s\n", ok ? "PASS" : "FAIL", what.c_str());
}

// Runs warpedCropRange and checks the result flag and both ends.
static void expectRange (const std::vector<Marker>& m, std::int64_t cs, std::int64_t ce, std::int64_t outLen,
                         bool wantOk, std::int64_t wantStart, std::int64_t wantEnd, const std::string& what)
{
    std::int64_t a = -77, b = -77;
    const bool ok = WarpMarkers::warpedCropRange (m, cs, ce, outLen, a, b);
    const bool same = ok == wantOk && a == wantStart && b == wantEnd;
    check (same, what + " (want " + (wantOk ? "ok" : "empty") + " [" + std::to_string (wantStart) + ", " + std::to_string (wantEnd)
                  + "), got " + (ok ? "ok" : "empty") + " [" + std::to_string (a) + ", " + std::to_string (b) + "))");
}

int main()
{
    // Region 1: src [0, 48000) stretched to dst [0, 96000) (slower, x2). Region 2: src [48000, 96000)
    // squeezed to dst [96000, 120000) (faster, x0.5). The warped render is 120000 frames long.
    const std::vector<Marker> m { { 0, 0 }, { 48000, 96000 }, { 96000, 120000 } };
    const std::int64_t L = 120000;

    // Whole take, and crops that sit inside one region or straddle the middle marker.
    expectRange (m, 0, 96000, L, true, 0, 120000, "whole take maps to the whole render");
    expectRange (m, 24000, 48000, L, true, 48000, 96000, "crop inside the stretched region doubles");
    expectRange (m, 48000, 72000, L, true, 96000, 108000, "crop inside the squeezed region halves");
    expectRange (m, 24000, 72000, L, true, 48000, 108000, "crop across the middle marker");
    expectRange (m, 48000, 96000, L, true, 96000, 120000, "crop that starts on the middle marker");

    // The mapped section is shorter than the crop when squeezed: 24000 src frames give 12000 dst.
    {
        std::int64_t a = 0, b = 0;
        WarpMarkers::warpedCropRange (m, 60000, 84000, L, a, b);
        check (b - a == 12000, "squeezed crop of 24000 frames is 12000 long, got " + std::to_string (b - a));
    }

    // Empty and reversed crops are refused.
    expectRange (m, 30000, 30000, L, false, 48000 + 12000, 48000 + 12000, "zero length crop is empty");
    expectRange (m, 72000, 24000, L, false, 108000, 48000, "reversed crop is empty");

    // Clamping to the render length (outLength) and to zero.
    expectRange (m, 48000, 96000, 100000, true, 96000, 100000, "end past the render is clamped to its length");
    expectRange (m, 72000, 96000, 96000, false, 96000, 96000, "crop wholly past a short render is empty");
    expectRange (m, -500, 24000, L, true, 0, 48000, "negative start is clamped to 0");
    expectRange (m, 96000, 200000, L, false, 120000, 120000, "crop starting on the last marker has nothing after it");

    // Rounding: frame 1 of {0,0},{3,10} lands on 3.33 -> 3 and frame 2 on 6.67 -> 7 (round to nearest).
    {
        const std::vector<Marker> r { { 0, 0 }, { 3, 10 } };
        expectRange (r, 1, 2, 10, true, 3, 7, "mapped ends round to the nearest frame");
    }

    // No usable markers: the crop passes through unchanged (identity).
    const std::vector<Marker> none;
    const std::vector<Marker> one { Marker { 0, 0 } };
    expectRange (none, 1000, 5000, 10000, true, 1000, 5000, "no markers: identity");
    expectRange (one, 1000, 5000, 10000, true, 1000, 5000, "one marker: identity");

    // Identity markers (src == dst): the crop is unchanged.
    {
        const std::vector<Marker> id { { 0, 0 }, { 50000, 50000 }, { 100000, 100000 } };
        expectRange (id, 12345, 87654, 100000, true, 12345, 87654, "identity markers keep the crop");
    }

    std::printf ("WarpCropTest: %d checks, %d failure(s)\n", checks, failures);
    if (failures == 0)
        std::printf ("ALL PASS (0 failures)\n");
    return failures == 0 ? 0 : 1;
}
