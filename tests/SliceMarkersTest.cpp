// HOT-STEP LINK -- SliceMarkersTest.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// Roadmap row 57e25819, slice 1: the pure slice marker model (source/SliceMarkers.h).
// No JUCE. Build by hand (x64 Native Tools prompt):
//   cl /nologo /std:c++17 /EHsc /W4 /I source tests\SliceMarkersTest.cpp source\TempoMeasure.cpp /Fe:SliceMarkersTest.exe
// Slice 2 adds the detection wrapper (TempoMeasure::onsets) and the undo history.
// Teeth: add /DHSLINK_TEETH_<NAME>=1 with NAME one of SL_SENS_IGNORED, SL_NO_SUPPRESS,
// SL_NO_CLAMP, SL_DROP_PINNED, SL_DETECT_OFF, SL_SEC_AS_FRAME, SL_REDO_KEPT, SL_NO_CAP,
// SL_PUSH_SAME, SL_OLD_SPAN, SL_CODEC_DROP_PIN, SL_DECODE_NO_CHECK, SL_EXPORT_OFF_BY_ONE,
// SL_EXPORT_NO_CROP, SL_EXPORT_NAME_WIDTH, SL_EXPORT_OVERWRITE, SL_EXPORT_NO_CAP,
// SL_EXPORT_KEEP_TINY. Each must make at least one check below FAIL. Slice 3: rank mapping
// (T3) and the sidecar text (C1 to C4). Slice 4a: export bounds, names, cap (X1 to X7).
#include "SliceMarkers.h"
#include <atomic>
#include <cmath>
#include <cstdio>

namespace
{
int failures = 0, passes = 0;
void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    (ok ? passes : failures)++;
}
using namespace SliceMarkers;

constexpr double kSr = 48000.0;
constexpr std::int64_t kLen = 48000 * 8; // 8 s take

// Eight hits, 0.5 s apart (120 bpm); levels 0, -12, -24, -48 dB repeating in pairs.
std::vector<Onset> hits()
{
    const double lv[4] = { 1.0, 0.2512, 0.0631, 0.00398 }; // 0, -12, -24, -48 dB
    std::vector<Onset> v;
    for (int i = 0; i < 8; ++i)
        v.push_back ({ (std::int64_t) (kSr * 0.5 * (i + 1)), lv[i % 4] });
    return v;
}

bool strictlyRising (const State& st)
{
    for (size_t i = 1; i < st.s.size(); ++i)
        if (st.s[i].src <= st.s[i - 1].src)
            return false;
    return true;
}
}

int main()
{
    const auto on = hits();

    // S1 sensitivity changes the count: 0 -> only the 0 dB class, 0.3 -> down to -18 dB,
    // 0.5 -> -30 dB, 1 -> -60 dB (everything).
    State a;
    int n0 = 0, n3 = 0, n5 = 0, n1 = 0;
    applySensitivity (a, 0.0, on, kLen, kSr); n0 = (int) a.s.size();
    applySensitivity (a, 0.3, on, kLen, kSr); n3 = (int) a.s.size();
    applySensitivity (a, 0.5, on, kLen, kSr); n5 = (int) a.s.size();
    applySensitivity (a, 1.0, on, kLen, kSr); n1 = (int) a.s.size();
    std::printf ("      counts at s=0, 0.3, 0.5, 1: %d %d %d %d (expect 2 4 6 8)\n", n0, n3, n5, n1);
    check (n0 == 2, "S1a s=0 keeps the two 0 dB hits only");
    check (n3 == 4, "S1b s=0.3 (-18 dB) keeps the 0 and -12 dB hits");
    check (n5 == 6, "S1c s=0.5 (-30 dB) keeps down to -24 dB");
    check (n1 == 8, "S1d s=1 keeps every hit");
    check (strictlyRising (a), "S1e markers are strictly rising");

    // S2 a removed detected marker stays gone when the sensitivity changes.
    State b;
    applySensitivity (b, 0.5, on, kLen, kSr);
    const std::int64_t gone = b.s[1].src;
    removeAt (b, 1);
    const int afterRemove = (int) b.s.size();
    applySensitivity (b, 1.0, on, kLen, kSr);
    bool back = false;
    for (const auto& m : b.s) back = back || m.src == gone;
    std::printf ("      removed frame %lld: count %d after remove, %d after s=1 (7 expected, not 8)\n",
                 (long long) gone, afterRemove, (int) b.s.size());
    check (afterRemove == 5, "S2a remove at s=0.5 leaves 5 of 6");
    check (! back && (int) b.s.size() == 7, "S2b the removed hit does not return at s=1 (7 of 8)");

    // S3 suppression covers plus or minus 5 ms, not 6 ms.
    State c;
    applySensitivity (c, 1.0, on, kLen, kSr);
    const std::int64_t f = c.s[2].src;
    removeAt (c, 2);
    const auto near = std::vector<Onset> { { f + 240, 1.0 } };   // 5 ms at 48 kHz
    const auto far  = std::vector<Onset> { { f + 289, 1.0 } };   // 6.02 ms
    State c1 = c, c2 = c;
    c1.s.clear(); c2.s.clear();
    applySensitivity (c1, 1.0, near, kLen, kSr);
    applySensitivity (c2, 1.0, far, kLen, kSr);
    std::printf ("      onset +5 ms: %d marker, onset +6 ms: %d marker\n", (int) c1.s.size(), (int) c2.s.size());
    check (c1.s.empty(), "S3a an onset 5 ms from a suppressed frame stays suppressed");
    check (c2.s.size() == 1, "S3b an onset 6 ms from it is a new marker");

    // S4 a pinned marker survives a sensitivity change.
    State d;
    applySensitivity (d, 1.0, on, kLen, kSr);
    const bool added = add (d, 12345, kLen);
    applySensitivity (d, 0.0, on, kLen, kSr);
    bool hasPin = false;
    for (const auto& m : d.s) hasPin = hasPin || (m.src == 12345 && m.pinned);
    std::printf ("      add ok=%d, count at s=0 with one pinned: %d (expect 3)\n", (int) added, (int) d.s.size());
    check (added && hasPin && (int) d.s.size() == 3, "S4 the added marker stays at s=0 beside the two loudest hits");

    // S5 add refusals: too close to a neighbour, outside the take.
    State e;
    applySensitivity (e, 0.0, on, kLen, kSr);
    const std::int64_t at = e.s[0].src;
    check (! add (e, at + 63, kLen), "S5a add 63 frames from a marker refused");
    check (add (e, at + 64, kLen), "S5b add 64 frames from a marker accepted");
    check (! add (e, -1, kLen) && ! add (e, kLen, kLen), "S5c add outside 0..length refused");
    check (strictlyRising (e), "S5d still strictly rising after adds");

    // S6 a drag stays kMinGapFrames inside its neighbours, and becomes pinned.
    State g;
    applySensitivity (g, 1.0, on, kLen, kSr);
    const std::int64_t prev = g.s[2].src, next = g.s[4].src;
    const auto hi = moveTo (g, 3, next + 5000, kLen);
    const auto lo = moveTo (g, 3, prev - 5000, kLen);
    std::printf ("      drag past next -> %lld (next %lld); past previous -> %lld (previous %lld)\n",
                 (long long) hi, (long long) next, (long long) lo, (long long) prev);
    check (hi == next - kMinGapFrames, "S6a dragged past the next marker stops 64 frames short of it");
    check (lo == prev + kMinGapFrames, "S6b dragged past the previous marker stops 64 frames after it");
    check (g.s[3].pinned && strictlyRising (g), "S6c a moved marker is pinned and the order holds");
    check (moveTo (g, 99, 0, kLen) == -1, "S6d a bad index returns -1");

    // S7 removing a pinned marker leaves no suppression; removing a detected one leaves one.
    State h;
    applySensitivity (h, 0.0, on, kLen, kSr);
    add (h, 777, kLen);
    const size_t sup0 = h.suppressed.size();
    int pi = -1;
    for (int i = 0; i < (int) h.s.size(); ++i) if (h.s[(size_t) i].src == 777) pi = i;
    removeAt (h, pi);
    const size_t sup1 = h.suppressed.size();
    removeAt (h, 0);
    std::printf ("      suppressed entries: %d, after pinned remove %d, after detected remove %d\n",
                 (int) sup0, (int) sup1, (int) h.suppressed.size());
    check (sup1 == sup0 && h.suppressed.size() == sup0 + 1, "S7 pinned remove leaves no suppression, detected remove leaves one");

    // ---- Slice 2: detection wrapper (plan T1, T2) ----
    const int kN = (int) (kSr * 5.0);
    auto burst = [&] (std::vector<float>& x, double atSec, float amp, unsigned seed)
    {
        unsigned r = seed;
        const std::int64_t a = (std::int64_t) (atSec * kSr);
        for (int i = 0; i < (int) (kSr * 0.04) && a + i < kN; ++i)
        {
            r = r * 1664525u + 1013904223u;
            const float n = (float) ((r >> 8) & 0xFFFF) / 32768.0f - 1.0f;
            x[(size_t) (a + i)] += amp * n * std::exp (-(float) i / (float) (kSr * 0.004));
        }
    };
    std::vector<float> clicks ((size_t) kN, 0.0f);
    for (int i = 0; i < 8; ++i)
        burst (clicks, 0.5 * (i + 1), 0.8f, 7u + (unsigned) i); // 0.5, 1.0 ... 4.0 s
    const auto det = detect (clicks.data(), clicks.size(), kSr);
    double maxErrMs = 0.0;
    for (size_t i = 0; i < det.size() && i < 8; ++i)
        maxErrMs = std::max (maxErrMs, std::fabs ((double) det[i].frame / kSr - 0.5 * (double) (i + 1)) * 1000.0);
    std::printf ("      T1 detected %d onsets of 8, worst error %.2f ms, first frames %lld %lld %lld\n", (int) det.size(), maxErrMs,
                 det.size() > 0 ? (long long) det[0].frame : -1LL, det.size() > 1 ? (long long) det[1].frame : -1LL,
                 det.size() > 2 ? (long long) det[2].frame : -1LL);
    check (det.size() == 8, "T1a eight clicks at 120 bpm give eight onsets");
    check (det.size() == 8 && maxErrMs <= 10.0, "T1b every onset within 10 ms of its click");
    bool sorted = true;
    for (size_t i = 1; i < det.size(); ++i) sorted = sorted && det[i].frame > det[i - 1].frame;
    check (sorted, "T1c onsets are sorted by frame");
    check (detect (nullptr, 0, kSr).empty() && detect (clicks.data(), clicks.size(), 100.0).empty(),
           "T1d null input and an out of range rate give none");
    std::atomic_bool stop { true };
    check (detect (clicks.data(), clicks.size(), kSr, [&] { return stop.load(); }).empty(), "T1e an abort flag already set gives none");

    // Mono mix: two channels average, a null channel is silence.
    const float l[3] = { 1.0f, 0.5f, -1.0f }, rgt[3] = { 0.0f, 0.5f, 1.0f };
    const float* chs[2] = { l, rgt };
    const auto mm = monoMix (chs, 2, 3);
    const float* chn[2] = { l, nullptr };
    const auto mn = monoMix (chn, 2, 3);
    check (mm.size() == 3 && mm[0] == 0.5f && mm[1] == 0.5f && mm[2] == 0.0f, "T1f mono mix averages the channels");
    check (mn.size() == 3 && mn[0] == 0.5f, "T1g a null channel counts as silence");

    // T2 three levels (0, -12, -24 dB), two clicks each: print what the detector reports, then
    // check the sensitivity range works on its output.
    std::vector<float> lv ((size_t) kN, 0.0f);
    const float amps[3] = { 0.8f, 0.2f, 0.05f };
    for (int i = 0; i < 6; ++i)
        burst (lv, 0.5 * (i + 1), amps[i / 2], 31u + (unsigned) i);
    const auto d3 = detect (lv.data(), lv.size(), kSr);
    std::printf ("      T2 detected %d; strengths:", (int) d3.size());
    for (const auto& o : d3) std::printf (" %.3f", o.strength);
    std::printf ("\n");
    State t2;
    applySensitivity (t2, 0.0, d3, kN, kSr); const int lo2 = (int) t2.s.size();
    applySensitivity (t2, 1.0, d3, kN, kSr); const int hi2 = (int) t2.s.size();
    std::printf ("      T2 markers at s=0: %d, at s=1: %d\n", lo2, hi2);
    check (d3.size() == 6, "T2a six clicks of three levels give six onsets");
    check (hi2 == 6 && lo2 < hi2 && lo2 >= 1, "T2b s=1 keeps all six, s=0 keeps fewer");

    // ---- Slice 2: undo history ----
    State A;
    applySensitivity (A, 1.0, on, kLen, kSr);
    State B = A; add (B, 5000, kLen);
    State C = B; moveTo (C, 0, 9000, kLen);
    History hist;
    const bool p1 = hist.commit (A, B), p2 = hist.commit (B, C);
    State cur = C;
    const bool u1 = hist.undo (cur); const bool atB = sameState (cur, B);
    const bool u2 = hist.undo (cur); const bool atA = sameState (cur, A);
    const bool u3 = hist.undo (cur);
    const bool r1 = hist.redo (cur); const bool backB = sameState (cur, B);
    const bool r2 = hist.redo (cur); const bool backC = sameState (cur, C);
    const bool r3 = hist.redo (cur);
    std::printf ("      U1 steps pushed %d %d, undo %d %d (third %d), redo %d %d (third %d)\n",
                 (int) p1, (int) p2, (int) u1, (int) u2, (int) u3, (int) r1, (int) r2, (int) r3);
    check (p1 && p2 && u1 && atB && u2 && atA && ! u3, "U1a two undos walk C to B to A, the third has nothing");
    check (r1 && backB && r2 && backC && ! r3, "U1b two redos walk back to C exactly, the third has nothing");

    History h2;
    check (! h2.commit (A, A) && h2.undoStack.empty(), "U2 an unchanged state pushes no step");

    History h3;
    h3.commit (A, B); h3.commit (B, C);
    State cur3 = C;
    h3.undo (cur3);
    const size_t redoBefore = h3.redoStack.size();
    State D = cur3; add (D, 20000, kLen);
    h3.commit (cur3, D);
    std::printf ("      U3 redo list %d before a new step, %d after\n", (int) redoBefore, (int) h3.redoStack.size());
    check (redoBefore == 1 && h3.redoStack.empty(), "U3 a new step clears the redo list");

    History h4;
    State s0; s0.sens = 0.0;
    for (int i = 0; i < 105; ++i)
    {
        State a2; a2.sens = 0.001 * i;
        State b2; b2.sens = 0.001 * (i + 1);
        h4.commit (a2, b2);
    }
    std::printf ("      U4 depth after 105 steps: %d, oldest kept sens %.3f (expect 100 and 0.005)\n",
                 (int) h4.undoStack.size(), h4.undoStack.empty() ? -1.0 : h4.undoStack.front().sens);
    check ((int) h4.undoStack.size() == History::kUndoCap && std::fabs (h4.undoStack.front().sens - 0.005) < 1e-9,
           "U4 history capped at 100, the oldest five dropped");

    // U5 a sensitivity drag is one step: the state from before the drag comes back whole.
    State base;
    applySensitivity (base, 0.5, on, kLen, kSr);
    add (base, 5000, kLen);
    State live = base;
    applySensitivity (live, 0.3, on, kLen, kSr);
    applySensitivity (live, 0.1, on, kLen, kSr);
    applySensitivity (live, 0.0, on, kLen, kSr);
    History h5;
    h5.commit (base, live);
    const size_t depth5 = h5.undoStack.size();
    h5.undo (live);
    std::printf ("      U5 depth after the drag: %d; markers back to %d (was %d), sens %.2f\n",
                 (int) depth5, (int) live.s.size(), (int) base.s.size(), live.sens);
    check (depth5 == 1 && sameState (live, base), "U5 a whole slider drag is one step and undo restores the earlier state exactly");

    // ---- Slice 3: the slider spreads evenly over the detector's real (compressed) strengths ----
    // Sweep s over 0..1 in 21 steps on the six detected onsets of T2 and print the kept counts.
    {
        State sw;
        int counts[21];
        double firstAll = -1.0;
        bool seen[7] = { false };
        std::printf ("      T3 kept counts, s = 0, 0.05 .. 1:");
        for (int i = 0; i <= 20; ++i)
        {
            applySensitivity (sw, 0.05 * i, d3, kN, kSr);
            counts[i] = (int) sw.s.size();
            if (counts[i] >= 0 && counts[i] <= 6) seen[counts[i]] = true;
            if (firstAll < 0.0 && counts[i] == 6) firstAll = 0.05 * i;
            std::printf (" %d", counts[i]);
        }
        std::printf ("\n      T3 first s that keeps all six: %.2f (slice 1 mapping: about 0.13)\n", firstAll);
        bool rising = true;
        for (int i = 1; i <= 20; ++i) rising = rising && counts[i] >= counts[i - 1];
        check (seen[1] && seen[2] && seen[3] && seen[4] && seen[5] && seen[6] && rising,
               "T3a every count from 1 to 6 is reachable and the count never falls as s rises");
        check (firstAll >= 0.75, "T3b the slider is not used up early: all six are first kept at s=0.75 or later");
        applySensitivity (sw, 0.5, d3, kN, kSr);
        check ((int) sw.s.size() == 4, "T3c the default s=0.5 keeps four of the six");

        // T3d removing a marker does not change what the others need: same s, same others.
        State rm;
        applySensitivity (rm, 0.6, d3, kN, kSr);
        const int before = (int) rm.s.size();
        removeAt (rm, 0);
        applySensitivity (rm, 0.6, d3, kN, kSr);
        check ((int) rm.s.size() == before - 1, "T3d a removed marker does not shift the others at the same sensitivity");
    }

    // ---- Slice 3: the sidecar text ----
    {
        State cs;
        applySensitivity (cs, 0.37, on, kLen, kSr);
        add (cs, 12345, kLen);
        moveTo (cs, 1, cs.s[1].src + 500, kLen);
        removeAt (cs, 0);
        const auto txt = encode (cs);
        State back2;
        const bool ok = decode (txt, back2);
        std::printf ("      C1 %s\n", txt.c_str());
        check (ok && sameState (cs, back2), "C1 encode then decode gives back the same state (sens, pins, suppressed)");
        State empty, e2;
        e2.sens = 0.9; e2.s.push_back ({ 5, true });
        check (decode (encode (empty), e2) && sameState (e2, empty), "C2 an empty state round-trips (and replaces the old one)");

        State keep = cs;
        const char* bad[] = { "", "S2|0.5||", "S1|0.5|", "S1|abc||", "S1|0.5|100:1,100:0|", "S1|0.5|100:0,150:0|",
                              "S1|0.5|-5:0|", "S1|0.5|100:2|", "S1|0.5|x:0|", "S1|nan||", "S1|0.5||q" };
        int refused = 0;
        for (const char* txtBad : bad)
            refused += decode (txtBad, keep) ? 0 : 1;
        std::printf("      C3 refused %d of %d bad texts; state untouched: %d\n", refused, (int) (sizeof bad / sizeof bad[0]), (int) sameState (keep, cs));
        check (refused == (int) (sizeof bad / sizeof bad[0]) && sameState (keep, cs), "C3 malformed, unordered, too-close or negative lists are refused and leave the state alone");

        State clampd;
        check (decode ("S1|7.5||", clampd) && clampd.sens == 1.0, "C4 an out-of-range sensitivity is clamped into 0..1");
    }

    // ---- Slice 4a: export bounds, names, cap ----
    {
        State ex;
        for (std::int64_t fr : { 24000, 48000, 72000, 96000 })
            add (ex, fr, kLen);
        const auto xb1 = boundsForExport (ex, -1, -1, kLen);
        std::printf ("      X1");
        for (const auto& bd : xb1)
            std::printf (" [%lld,%lld)", (long long) bd.start, (long long) bd.end);
        std::printf ("\n");
        check (xb1.size() == 4 && xb1[0].start == 24000 && xb1[0].end == 48000 && xb1[1].end == 72000 && xb1[2].end == 96000
                   && xb1[3].start == 96000 && xb1[3].end == kLen,
               "X1 four markers give four slices marker to marker, the last to the file end, nothing before the first");

        const auto xb2 = boundsForExport (ex, 40000, 80000, kLen);
        std::printf ("      X2 crop 40000..80000 gives %d slices, first [%lld,%lld) last [%lld,%lld)\n", (int) xb2.size(),
                     xb2.empty() ? -1LL : (long long) xb2.front().start, xb2.empty() ? -1LL : (long long) xb2.front().end,
                     xb2.empty() ? -1LL : (long long) xb2.back().start, xb2.empty() ? -1LL : (long long) xb2.back().end);
        check (xb2.size() == 3 && xb2[0].start == 40000 && xb2[0].end == 48000 && xb2[2].start == 72000 && xb2[2].end == 80000,
               "X2 the crop cuts a straddling slice and skips one outside it");

        const auto xb3 = boundsForExport (ex, 0, 48010, kLen);
        const auto xb3b = boundsForExport (ex, 0, 24030, kLen);
        std::printf ("      X3 a 10 frame piece: %d slices; a 30 frame piece alone: %d slices\n", (int) xb3.size(), (int) xb3b.size());
        check (xb3.size() == 1 && xb3b.empty(), "X3 a piece under the minimum gap is dropped");

        check (boundsForExport (State(), -1, -1, kLen).empty() && boundsForExport (ex, -1, -1, 0).empty() && boundsForExport (ex, 90000, 50000, kLen).empty(),
               "X4 no markers, no audio or an empty crop give no slices");

        const std::string xn3 = sliceFileName ("take 1.wav", 3, 4), xn150 = sliceFileName ("a.b.wav", 7, 150), xn0 = sliceFileName ("noext", 2, 4);
        std::printf ("      X5 %s | %s | %s\n", xn3.c_str(), xn150.c_str(), xn0.c_str());
        check (xn3 == "take 1_s03.wav" && xn150 == "a.b_s007.wav" && xn0 == "noext_s02.wav",
               "X5 names are stem_sNN.wav, three digits from 100 slices, extension dropped only at the last dot");

        std::vector<std::string> xtaken { "t_s01.wav" };
        auto xexists = [&xtaken] (const std::string& n) { return std::find (xtaken.begin(), xtaken.end(), n) != xtaken.end(); };
        const std::string xf2 = freeSliceName ("t.wav", 1, 4, xexists);
        xtaken.push_back (xf2);
        const std::string xf3 = freeSliceName ("t.wav", 1, 4, xexists);
        const std::string xf1 = freeSliceName ("t.wav", 2, 4, xexists);
        std::printf ("      X6 %s | %s | %s\n", xf2.c_str(), xf3.c_str(), xf1.c_str());
        check (xf2 == "t_s01-2.wav" && xf3 == "t_s01-3.wav" && xf1 == "t_s02.wav", "X6 an existing name gets -2, -3, and a free name is left alone");

        State many;
        for (int i = 0; i < 200; ++i)
            add (many, 1000 + (std::int64_t) i * 1000, 400000);
        const auto xbm = boundsForExport (many, -1, -1, 400000);
        std::printf ("      X7 %d slices: over cap %d; 128: %d; 129: %d\n", (int) xbm.size(), (int) overCap (xbm.size()), (int) overCap (128), (int) overCap (129));
        check (xbm.size() == 200 && overCap (xbm.size()) && ! overCap (128) && overCap (129), "X7 more than 128 slices is reported, 128 is not");
    }

    std::printf ("%d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
