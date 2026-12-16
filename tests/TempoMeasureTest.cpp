// HOT-STEP LINK -- TempoMeasureTest.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// Direct tests of TempoMeasure (analyse / onsets / levelName) on synthetic tracks whose tempo,
// beat positions and accents are known from how they are built here, not from running the code
// under test: click tracks at 90 / 120 / 128 / 174 BPM, other sample rates, noise, half and
// double time (hint octave), silence, short and sparse input, tempo drift, the downbeat guess
// (kick on each of the four beat positions), the top-onset list, abort and determinism.
// Teeth: build against a mutated copy of the source with -DHSLINK_TEMPO_SRC=<dir holding a
// mutated TempoMeasure.cpp and TempoMeasure.h> (see CMakeLists.txt); each mutant must make at
// least one check FAIL.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
#include "TempoMeasure.h"

static int failures = 0, checks = 0;
static void check (bool ok, const std::string& what)
{
    ++checks;
    if (! ok)
        ++failures;
    std::printf ("%s: %s\n", ok ? "PASS" : "FAIL", what.c_str());
}

static std::string fmt (const char* f, double a = 0, double b = 0, double c = 0, double d = 0)
{
    char buf[512];
    std::snprintf (buf, sizeof buf, f, a, b, c, d);
    return buf;
}

static const double kPi = 3.14159265358979323846;

// Deterministic noise (LCG), -1..1.
struct Rng
{
    std::uint32_t s = 12345u;
    double next() { s = s * 1664525u + 1013904223u; return ((double) (s >> 8) / 8388608.0) - 1.0; }
};

enum class Voice { click, kick, hat };

// Adds one hit at time t (seconds). click: 1 kHz tone, 20 ms decay. kick: 60 Hz thump, 90 ms
// decay. hat: 8 kHz tone, 8 ms decay.
static void addHit (std::vector<float>& x, double sr, double t, Voice v, double amp)
{
    const double freq = v == Voice::kick ? 60.0 : v == Voice::hat ? 8000.0 : 1000.0;
    const double tau = v == Voice::kick ? 0.09 : v == Voice::hat ? 0.008 : 0.02;
    const auto start = (std::ptrdiff_t) std::llround (t * sr);
    const auto len = (std::ptrdiff_t) (tau * 8.0 * sr);
    for (std::ptrdiff_t i = 0; i < len; ++i)
    {
        const auto idx = start + i;
        if (idx < 0 || idx >= (std::ptrdiff_t) x.size())
            continue;
        const double age = (double) i / sr;
        x[(std::size_t) idx] += (float) (amp * std::sin (2.0 * kPi * freq * age) * std::exp (-age / tau));
    }
}

// Click track: a click every beat, the first at 'first' seconds.
static std::vector<float> clicks (double bpm, double seconds, double sr, double first = 0.5, double amp = 0.8)
{
    std::vector<float> x ((std::size_t) (seconds * sr), 0.0f);
    const double period = 60.0 / bpm;
    for (int k = 0; first + period * k < seconds - 0.2; ++k)
        addHit (x, sr, first + period * k, Voice::click, amp);
    return x;
}

// Click times of clicks().
static std::vector<double> clickTimes (double bpm, double seconds, double first = 0.5)
{
    std::vector<double> t;
    const double period = 60.0 / bpm;
    for (int k = 0; first + period * k < seconds - 0.2; ++k)
        t.push_back (first + period * k);
    return t;
}

// Clicks at the times given (a tempo that moves).
static std::vector<float> clicksAt (const std::vector<double>& times, double seconds, double sr)
{
    std::vector<float> x ((std::size_t) (seconds * sr), 0.0f);
    for (double t : times)
        addHit (x, sr, t, Voice::click, 0.8);
    return x;
}

static TempoMeasure::Result run (const std::vector<float>& x, double sr, double hint = 0.0)
{
    return TempoMeasure::analyse (x.data(), x.size(), sr, hint);
}

static double nearestDist (const std::vector<TempoMeasure::Onset>& on, double t)
{
    double best = 1.0e9;
    for (const auto& o : on)
        best = std::min (best, std::abs (o.sec - t));
    return best;
}

// Distance of a to b modulo m, in 0..m/2.
static double modDist (double a, double b, double m)
{
    double d = std::fmod (a - b, m);
    if (d < 0.0)
        d += m;
    return std::min (d, m - d);
}

static void testSteadyTempos()
{
    std::printf ("-- steady click tracks\n");
    const double sr = 44100.0;
    for (double bpm : { 90.0, 120.0, 128.0, 174.0 })
    {
        const auto x = clicks (bpm, 30.0, sr);
        const auto r = run (x, sr);
        const double period = 60.0 / bpm;
        std::printf ("  %.0f bpm -> bpm %.3f conf %.3f level %s drift %.1f ms beats %d first %.3f rule '%s'\n",
                     bpm, r.bpm, r.confidence, TempoMeasure::levelName (r.level), r.driftMs, r.beats, r.firstBeatSec, r.why.rule);
        check (std::abs (r.bpm - bpm) <= 0.5, fmt ("%.0f bpm click track: bpm within 0.5 (got %.3f)", bpm, r.bpm));
        check (r.level == TempoMeasure::Level::high && r.valid, fmt ("%.0f bpm: level high and valid (confidence %.3f)", bpm, r.confidence));
        check (r.confidence >= TempoMeasure::kHighConfidence && r.confidence <= 1.0, fmt ("%.0f bpm: confidence in [0.7, 1] (got %.3f)", bpm, r.confidence));
        check (r.driftMs < TempoMeasure::kSteadyMs, fmt ("%.0f bpm: steady take, drift %.1f ms under kSteadyMs", bpm, r.driftMs));
        // The grid beat: the click at 0.5 s sits on the lattice, so firstBeat is the click time
        // folded back into [0, period).
        check (modDist (r.firstBeatSec, 0.5, period) < 0.015, fmt ("%.0f bpm: firstBeatSec on the click lattice (got %.3f)", bpm, r.firstBeatSec));
        check (r.firstBeatSec >= 0.0 && r.firstBeatSec < period + 1.0e-9, fmt ("%.0f bpm: firstBeatSec in [0, period) (got %.3f)", bpm, r.firstBeatSec));
        const int expectBeats = (int) std::floor ((30.0 - r.firstBeatSec) / period) + 1;
        check (r.beats == expectBeats, fmt ("%.0f bpm: beats counts the grid beats in the file (want %.0f, got %.0f)", bpm, (double) expectBeats, (double) r.beats));
        check (std::string (r.why.rule) == "high", std::string ("rule is 'high', got '") + r.why.rule + "'");
        check (r.hintOctave == 0 && r.hintFit == 0.0, fmt ("%.0f bpm without a hint: hintOctave 0, hintFit 0", bpm));
    }
}

static void testSampleRatesAndNoise()
{
    std::printf ("-- sample rates, noise\n");
    for (double sr : { 22050.0, 48000.0, 96000.0 })
    {
        const auto x = clicks (128.0, 24.0, sr);
        const auto r = run (x, sr);
        check (std::abs (r.bpm - 128.0) <= 0.5 && r.valid, fmt ("128 bpm at %.0f Hz: bpm within 0.5 (got %.3f)", sr, r.bpm));
    }
    // Clicks over low-level noise (about -34 dB against the click peak).
    {
        const double sr = 44100.0;
        auto x = clicks (120.0, 30.0, sr);
        Rng rng;
        for (auto& v : x)
            v += (float) (0.02 * rng.next());
        const auto r = run (x, sr);
        check (std::abs (r.bpm - 120.0) <= 0.5 && r.valid, fmt ("120 bpm clicks over noise: bpm within 0.5 (got %.3f)", r.bpm));
    }
    // Noise alone has onsets but no grid: no number may be shown.
    {
        const double sr = 44100.0;
        std::vector<float> x ((std::size_t) (30.0 * sr));
        Rng rng;
        for (auto& v : x)
            v = (float) (0.3 * rng.next());
        const auto r = run (x, sr);
        std::printf ("  noise: bpm %.2f conf %.3f level %s rule '%s'\n", r.bpm, r.confidence, TempoMeasure::levelName (r.level), r.why.rule);
        check (! r.valid, "white noise: no valid tempo");
        check (r.confidence < TempoMeasure::kMediumConfidence, fmt ("white noise: confidence under kMediumConfidence (got %.3f)", r.confidence));
    }
    // Random hit times: also no grid.
    {
        const double sr = 44100.0;
        std::vector<float> x ((std::size_t) (30.0 * sr), 0.0f);
        Rng rng;
        double t = 0.3;
        while (t < 29.5)
        {
            addHit (x, sr, t, Voice::click, 0.8);
            t += 0.25 + 0.45 * (0.5 * (rng.next() + 1.0));
        }
        const auto r = run (x, sr);
        std::printf ("  random hits: bpm %.2f conf %.3f level %s rule '%s'\n", r.bpm, r.confidence, TempoMeasure::levelName (r.level), r.why.rule);
        check (! r.valid, "random hit times: no valid tempo");
    }
}

static void testLevelNames()
{
    std::printf ("-- levelName, constants\n");
    check (std::string (TempoMeasure::levelName (TempoMeasure::Level::none)) == "none", "levelName none");
    check (std::string (TempoMeasure::levelName (TempoMeasure::Level::low)) == "low", "levelName low");
    check (std::string (TempoMeasure::levelName (TempoMeasure::Level::medium)) == "medium", "levelName medium");
    check (std::string (TempoMeasure::levelName (TempoMeasure::Level::high)) == "high", "levelName high");
    check (TempoMeasure::kMinSeconds == 4.0 && TempoMeasure::kMinBpm == 50.0 && TempoMeasure::kMaxBpm == 220.0,
           "documented limits: 4 s minimum, 50 to 220 BPM search range");
    check (TempoMeasure::kSteadyMs == 15.0 && TempoMeasure::kWanderMs == 40.0, "documented drift limits 15 / 40 ms");
    check (TempoMeasure::kHighConfidence == 0.7 && TempoMeasure::kMediumConfidence == 0.3 && TempoMeasure::kLowConfidence == 0.15,
           "documented confidence limits 0.7 / 0.3 / 0.15");
}

static void testNoResult()
{
    std::printf ("-- silence, short, sparse, bad input\n");
    const double sr = 44100.0;
    {
        std::vector<float> x ((std::size_t) (10.0 * sr), 0.0f);
        const auto r = run (x, sr);
        check (r.level == TempoMeasure::Level::none && ! r.valid && r.bpm == 0.0, "silence: level none, no tempo");
        check (std::string (r.why.rule) == "no signal or aborted", std::string ("silence: rule 'no signal or aborted', got '") + r.why.rule + "'");
        check (r.beats == 0 && r.topOnsets.empty() && r.confidence == 0.0, "silence: no beats, no onsets, confidence 0");
    }
    {
        const auto x = clicks (120.0, 3.9, sr, 0.2);
        const auto r = run (x, sr);
        check (r.level == TempoMeasure::Level::none && r.bpm == 0.0, "3.9 s of clicks (under kMinSeconds): level none");
        check (std::string (r.why.rule) == "shorter than kMinSeconds", std::string ("3.9 s: rule 'shorter than kMinSeconds', got '") + r.why.rule + "'");
    }
    {
        const auto x = clicks (120.0, 6.0, sr, 0.2);
        const auto r = run (x, sr);
        check (std::string (r.why.rule) != "shorter than kMinSeconds", "6 s of clicks: long enough to be analysed");
        check (std::abs (r.bpm - 120.0) <= 0.5 || r.level == TempoMeasure::Level::none, fmt ("6 s of clicks: 120 bpm or no result (got %.3f)", r.bpm));
    }
    {
        // Six clicks in 12 s: fewer than 8 onsets.
        std::vector<float> x ((std::size_t) (12.0 * sr), 0.0f);
        for (int k = 0; k < 6; ++k)
            addHit (x, sr, 0.5 + 1.7 * k, Voice::click, 0.8);
        const auto r = run (x, sr);
        check (r.level == TempoMeasure::Level::none && r.bpm == 0.0, "6 clicks: level none");
        check (std::string (r.why.rule) == "fewer than 8 onsets", std::string ("6 clicks: rule 'fewer than 8 onsets', got '") + r.why.rule + "'");
        check (r.why.onsets == 6, fmt ("6 clicks: why.onsets 6 (got %.0f)", (double) r.why.onsets));
    }
    {
        // One long steady tone: nothing to count.
        std::vector<float> x ((std::size_t) (10.0 * sr));
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = (float) (0.3 * std::sin (2.0 * kPi * 220.0 * (double) i / sr));
        const auto r = run (x, sr);
        check (r.level == TempoMeasure::Level::none && ! r.valid, "steady tone: level none");
    }
    {
        const auto x = clicks (120.0, 20.0, sr);
        const auto rn = TempoMeasure::analyse (nullptr, x.size(), sr);
        check (rn.level == TempoMeasure::Level::none && std::string (rn.why.rule) == "not analysed", "null buffer: level none, not analysed");
        const auto lo = TempoMeasure::analyse (x.data(), x.size(), 3999.0);
        check (lo.level == TempoMeasure::Level::none && std::string (lo.why.rule) == "not analysed", "sample rate 3999: refused");
        const auto hi = TempoMeasure::analyse (x.data(), x.size(), 768001.0);
        check (hi.level == TempoMeasure::Level::none && std::string (hi.why.rule) == "not analysed", "sample rate 768001: refused");
        check (TempoMeasure::onsets (nullptr, x.size(), sr).empty(), "onsets: null buffer gives an empty list");
        check (TempoMeasure::onsets (x.data(), x.size(), 3999.0).empty(), "onsets: sample rate 3999 gives an empty list");
        check (TempoMeasure::onsets (x.data(), 10, sr).empty(), "onsets: 10 samples gives an empty list");
        const std::vector<float> z ((std::size_t) (5.0 * sr), 0.0f);
        check (TempoMeasure::onsets (z.data(), z.size(), sr).empty(), "onsets: silence gives an empty list");
    }
}

static void testOctaves()
{
    std::printf ("-- half / double time, hint\n");
    const double sr = 44100.0;
    // A 140 BPM take (clicks at 140) with the tempo asked as 70: stays 140, relation +1 (double).
    {
        const auto x = clicks (140.0, 30.0, sr);
        const auto r = run (x, sr, 70.0);
        std::printf ("  140 clicks, hint 70: bpm %.3f hintOctave %d hintFit %.3f\n", r.bpm, r.hintOctave, r.hintFit);
        check (std::abs (r.bpm - 140.0) <= 0.5, fmt ("140 bpm clicks, hint 70: still 140 (got %.3f)", r.bpm));
        check (r.hintOctave == 1, fmt ("140 bpm clicks, hint 70: hintOctave +1 (got %.0f)", (double) r.hintOctave));
        check (r.hintFit < TempoMeasure::kHintOctaveFit && r.hintFit > 0.0, fmt ("140 bpm clicks, hint 70: the half grid fits worse than kHintOctaveFit (got %.3f)", r.hintFit));
    }
    // Same take, hint 140: octave 0.
    {
        const auto r = run (clicks (140.0, 30.0, sr), sr, 140.0);
        check (std::abs (r.bpm - 140.0) <= 0.5 && r.hintOctave == 0, fmt ("hint = tempo: hintOctave 0 (got %.0f)", (double) r.hintOctave));
    }
    // A 70 BPM take with the onsets on every half beat as well (8th notes): 70 or 140 both fit; the
    // faster is taken since the half beats carry onsets.
    {
        std::vector<float> x ((std::size_t) (30.0 * sr), 0.0f);
        const double period = 60.0 / 70.0;
        for (int k = 0; 0.5 + period * 0.5 * k < 29.8; ++k)
            addHit (x, sr, 0.5 + period * 0.5 * k, Voice::click, k % 2 == 0 ? 0.8 : 0.6);
        const auto r = run (x, sr);
        std::printf ("  70 + off beats: bpm %.3f\n", r.bpm);
        check (std::abs (r.bpm - 140.0) <= 0.5, fmt ("70 bpm with off-beat onsets: read as 140 (got %.3f)", r.bpm));
        // Hint 70: its grid fits only about half the weight: the measured octave stays, relation +1.
        const auto rh = run (x, sr, 70.0);
        std::printf ("  8ths, hint 70: bpm %.3f hintOctave %d hintFit %.3f\n", rh.bpm, rh.hintOctave, rh.hintFit);
        check (std::abs (rh.bpm - 140.0) <= 0.5 && rh.hintOctave == 1, fmt ("70 bpm with off beats, hint 70: stays 140, hintOctave +1 (got %.3f, %.0f)", rh.bpm, (double) rh.hintOctave));
        check (rh.hintFit > 0.0 && rh.hintFit < TempoMeasure::kHintOctaveFit, fmt ("70 bpm with off beats, hint 70: hintFit under 0.8 (got %.3f)", rh.hintFit));
    }
    // A 70 BPM take with only the beat: stays 70 inside the 70 to 180 octave.
    {
        const auto r = run (clicks (70.0, 40.0, sr), sr);
        std::printf ("  70 clicks: bpm %.3f\n", r.bpm);
        check (std::abs (r.bpm - 70.0) <= 0.5, fmt ("70 bpm quarter clicks: stays 70 (got %.3f)", r.bpm));
    }
    // 60 BPM clicks: below 70, folded up one octave into 70 to 180.
    {
        const auto r = run (clicks (60.0, 40.0, sr), sr);
        std::printf ("  60 clicks: bpm %.3f\n", r.bpm);
        check (r.bpm >= 69.5 && r.bpm <= 180.5, fmt ("60 bpm clicks: result inside the 69.5 to 180.5 octave (got %.3f)", r.bpm));
        check (std::abs (r.bpm - 120.0) <= 0.5, fmt ("60 bpm clicks: read as 120 (got %.3f)", r.bpm));
    }
    // 200 BPM clicks: above 180, folded down.
    {
        const auto r = run (clicks (200.0, 30.0, sr), sr);
        std::printf ("  200 clicks: bpm %.3f\n", r.bpm);
        check (r.bpm >= 69.5 && r.bpm <= 180.5, fmt ("200 bpm clicks: result inside the 69.5 to 180.5 octave (got %.3f)", r.bpm));
        check (std::abs (r.bpm - 100.0) <= 0.5, fmt ("200 bpm clicks: read as 100 (got %.3f)", r.bpm));
    }
    // Hint octave lead: 60 asked on 120 clicks lets the half grid in (range allows 60): fit about half, stays 120, relation -1.
    {
        const auto r = run (clicks (120.0, 30.0, sr), sr, 240.0);
        std::printf ("  120 clicks, hint 240: bpm %.3f hintOctave %d hintFit %.3f\n", r.bpm, r.hintOctave, r.hintFit);
        check (std::abs (r.bpm - 120.0) <= 0.5, fmt ("120 bpm clicks, hint 240 (above the search range): stays 120 (got %.3f)", r.bpm));
        check (r.hintOctave == -1, fmt ("120 bpm clicks, hint 240: hintOctave -1 (got %.0f)", (double) r.hintOctave));
        check (r.hintFit == 0.0, fmt ("120 bpm clicks, hint 240: the hint octave is outside the search range, hintFit 0 (got %.3f)", r.hintFit));
    }
    // A hint near the tempo is the same octave; a hint far from every octave sets no relation.
    {
        const auto x = clicks (128.0, 30.0, sr);
        const auto near = run (x, sr, 130.0);
        check (std::abs (near.bpm - 128.0) <= 0.5 && near.hintOctave == 0, "hint 130 on 128 bpm: octave 0, tempo unchanged");
        const auto far = run (x, sr, 100.0);
        check (std::abs (far.bpm - 128.0) <= 0.5 && far.hintOctave == 0, fmt ("hint 100 on 128 bpm: no octave relation (got %.3f, %.0f)", far.bpm, (double) far.hintOctave));
        // 90 is nearest to the 64 octave (|log2(90/128)| rounds to -1) but 128 / 180 is 29 percent off
        // the 4 percent window: no relation, and the tempo is the measured one.
        const auto off = run (x, sr, 90.0);
        check (std::abs (off.bpm - 128.0) <= 0.5 && off.hintOctave == 0, fmt ("hint 90 on 128 bpm: no octave relation (got %.3f, %.0f)", off.bpm, (double) off.hintOctave));
        const auto badLow = run (x, sr, 20.0);
        check (std::abs (badLow.bpm - 128.0) <= 0.5 && badLow.hintOctave == 0 && badLow.hintFit == 0.0, "hint 20 (outside 30..300): ignored");
        const auto badHigh = run (x, sr, 400.0);
        check (std::abs (badHigh.bpm - 128.0) <= 0.5 && badHigh.hintOctave == 0 && badHigh.hintFit == 0.0, "hint 400 (outside 30..300): ignored");
    }
}

// Beats at a steady tempo for the first half, then a moving tempo: the late part wanders.
static std::vector<double> wanderTimes (double bpm, double seconds, double amplitudeSec, double wavePeriodBeats)
{
    std::vector<double> t;
    const double period = 60.0 / bpm;
    for (int k = 0; 0.5 + period * k < seconds - 0.3; ++k)
        t.push_back (0.5 + period * k + amplitudeSec * std::sin (2.0 * kPi * (double) k / wavePeriodBeats));
    return t;
}

static void testDrift()
{
    std::printf ("-- drift\n");
    const double sr = 44100.0;
    // A slowing take: the late beats fall behind the fixed grid, driftEndMs positive (late).
    {
        std::vector<double> t;
        double now = 0.5;
        for (int k = 0; now < 60.0; ++k)
        {
            t.push_back (now);
            now += 0.5 + 0.00035 * k; // 120 BPM slowing by 0.7 ms per beat per beat
        }
        const auto r = run (clicksAt (t, 62.0, sr), sr);
        std::printf ("  slowing: bpm %.2f conf %.3f level %s drift %.1f end %.1f rule '%s'\n", r.bpm, r.confidence, TempoMeasure::levelName (r.level), r.driftMs, r.driftEndMs, r.why.rule);
        check (r.level != TempoMeasure::Level::high, "slowing take: not level high");
        if (r.level != TempoMeasure::Level::none)
            check (r.driftMs > TempoMeasure::kSteadyMs, fmt ("slowing take: drift %.1f ms over kSteadyMs", r.driftMs));
        if (r.level != TempoMeasure::Level::none)
            check (r.driftEndMs * r.driftMs != 0.0, "slowing take: driftEndMs reported");
    }
    // Sign of driftEndMs: the same take mirrored in time speeds up; the end window moves the other way.
    {
        std::vector<double> slow, fast;
        double now = 0.5;
        for (int k = 0; now < 40.0; ++k)
        {
            slow.push_back (now);
            now += 0.5 + 0.0002 * k;
        }
        now = 0.5;
        for (int k = 0; now < 40.0; ++k)
        {
            fast.push_back (now);
            now += std::max (0.30, 0.65 - 0.0002 * k);
        }
        const auto a = run (clicksAt (slow, 42.0, sr), sr);
        const auto b = run (clicksAt (fast, 42.0, sr), sr);
        std::printf ("  slow end %.1f (lvl %s)  fast end %.1f (lvl %s)\n", a.driftEndMs, TempoMeasure::levelName (a.level), b.driftEndMs, TempoMeasure::levelName (b.level));
        if (a.level != TempoMeasure::Level::none)
            check (a.driftEndMs > 0.0, fmt ("slowing take: last window is late, driftEndMs %.1f > 0", a.driftEndMs));
        if (b.level != TempoMeasure::Level::none)
            check (b.driftEndMs < 0.0, fmt ("speeding take: last window is early, driftEndMs %.1f < 0", b.driftEndMs));
    }
    // Property over several wanders of growing size: level never above what the drift allows,
    // valid only for medium and up, confidence stays 0..1 and the rule text agrees.
    {
        int seen = 0, lowSeen = 0, mediumSeen = 0;
        for (double ampMs : { 0.0, 5.0, 10.0, 20.0, 30.0, 45.0, 60.0 })
        {
            const auto r = run (clicksAt (wanderTimes (120.0, 40.0, ampMs / 1000.0, 24.0), 40.0, sr), sr);
            std::printf ("  wander %.0f ms: bpm %.2f conf %.3f level %s drift %.1f rule '%s'\n", ampMs, r.bpm, r.confidence, TempoMeasure::levelName (r.level), r.driftMs, r.why.rule);
            if (r.level == TempoMeasure::Level::none)
                continue;
            ++seen;
            lowSeen += r.level == TempoMeasure::Level::low;
            mediumSeen += r.level == TempoMeasure::Level::medium;
            check (r.valid == (r.level >= TempoMeasure::Level::medium), fmt ("wander %.0f ms: valid exactly for medium and up", ampMs));
            check (r.confidence >= 0.0 && r.confidence <= 1.0, fmt ("wander %.0f ms: confidence in 0..1", ampMs));
            if (r.driftMs > TempoMeasure::kWanderMs)
                check (r.level <= TempoMeasure::Level::low, fmt ("wander %.0f ms: drift over kWanderMs caps the level at low", ampMs));
            else if (r.driftMs > TempoMeasure::kSteadyMs)
                check (r.level <= TempoMeasure::Level::medium, fmt ("wander %.0f ms: drift over kSteadyMs caps the level at medium", ampMs));
            if (r.level == TempoMeasure::Level::high)
                check (r.confidence >= TempoMeasure::kHighConfidence && r.driftMs <= TempoMeasure::kSteadyMs, fmt ("wander %.0f ms: high needs confidence 0.7 and steady drift", ampMs));
        }
        check (seen >= 4, fmt ("wander series: at least 4 of 7 takes got a level (got %.0f)", (double) seen));
        std::printf ("  wander series: %d with a level, %d low, %d medium\n", seen, lowSeen, mediumSeen);
    }
}

static void testDownbeat()
{
    std::printf ("-- downbeat\n");
    const double sr = 44100.0;
    const double bpm = 120.0, period = 0.5, bar = 4.0 * period;
    // Hats on every beat, a kick on one beat of four (beat position 'pos' of the first bar from t = 0.5).
    for (int pos = 0; pos < 4; ++pos)
    {
        std::vector<float> x ((std::size_t) (30.0 * sr), 0.0f);
        double kickFirst = 0.0;
        for (int k = 0; 0.5 + period * k < 29.7; ++k)
        {
            const double t = 0.5 + period * k;
            addHit (x, sr, t, Voice::hat, 0.5);
            if (k % 4 == pos)
            {
                addHit (x, sr, t, Voice::kick, 0.8);
                if (kickFirst == 0.0)
                    kickFirst = t;
            }
        }
        const auto r = run (x, sr);
        std::printf ("  kick on beat %d (first %.2f): bpm %.3f first %.3f downbeat %.3f snapped %.3f\n", pos, kickFirst, r.bpm, r.firstBeatSec, r.downbeatSec, r.downbeatSnappedSec);
        check (std::abs (r.bpm - bpm) <= 0.5, fmt ("kick pattern %.0f: bpm within 0.5 (got %.3f)", (double) pos, r.bpm));
        check (modDist (r.downbeatSec, kickFirst, bar) < 0.02, fmt ("kick on beat %.0f: downbeatSec on the kick bar position (distance %.3f s)", (double) pos, modDist (r.downbeatSec, kickFirst, bar)));
        check (r.downbeatSec >= r.firstBeatSec - 1.0e-9 && r.downbeatSec < r.firstBeatSec + bar - 1.0e-9, fmt ("kick on beat %.0f: downbeat inside the first bar", (double) pos));
        check (modDist (r.downbeatSnappedSec, kickFirst, bar) < 0.012, fmt ("kick on beat %.0f: snapped downbeat within 12 ms of a kick (distance %.4f s)", (double) pos, modDist (r.downbeatSnappedSec, kickFirst, bar)));
    }
    // Steady clicks, all equal: even beats give the first beat.
    {
        const auto r = run (clicks (120.0, 30.0, sr), sr);
        check (std::abs (r.downbeatSec - r.firstBeatSec) < 1.0e-9, fmt ("equal beats: downbeat is the first beat (diff %.4f)", r.downbeatSec - r.firstBeatSec));
        check (std::abs (r.downbeatSnappedSec - r.downbeatSec) < 0.012, "equal beats: snapped downbeat within 12 ms of the lattice downbeat");
    }
}

static void testOnsetsList()
{
    std::printf ("-- onsets, topOnsets\n");
    const double sr = 44100.0;
    {
        const auto x = clicks (120.0, 20.0, sr);
        const auto on = TempoMeasure::onsets (x.data(), x.size(), sr);
        const auto times = clickTimes (120.0, 20.0);
        std::printf ("  onsets: %zu for %zu clicks\n", on.size(), times.size());
        check (on.size() == times.size(), fmt ("onsets: one onset per click (want %.0f, got %.0f)", (double) times.size(), (double) on.size()));
        double worst = 0.0;
        for (double t : times)
            worst = std::max (worst, nearestDist (on, t));
        check (worst < 0.006, fmt ("onsets: every click has an onset within 6 ms (worst %.4f s)", worst));
        bool sorted = true, positive = true;
        for (std::size_t i = 0; i < on.size(); ++i)
        {
            positive = positive && on[i].strength > 0.0 && on[i].sec >= 0.0;
            if (i > 0 && on[i].sec <= on[i - 1].sec)
                sorted = false;
        }
        check (sorted && positive, "onsets: time-ordered, strengths positive, times not negative");
        for (std::size_t i = 1; i < on.size(); ++i)
            if (on[i].sec - on[i - 1].sec < 0.03)
                sorted = false;
        check (sorted, "onsets: no two closer than 30 ms");
    }
    // Soft hits between loud ones: under 15 percent of the 90th percentile they are dropped.
    {
        std::vector<float> x ((std::size_t) (20.0 * sr), 0.0f);
        int loud = 0;
        for (int k = 0; 0.5 + 0.5 * k < 19.7; ++k)
        {
            addHit (x, sr, 0.5 + 0.5 * k, Voice::click, 0.8);
            ++loud;
            addHit (x, sr, 0.75 + 0.5 * k, Voice::click, 0.01); // about 1/80 of the loud hit: strong enough to be picked, under 15 percent of the 90th percentile
        }
        const auto on = TempoMeasure::onsets (x.data(), x.size(), sr);
        check ((int) on.size() == loud, fmt ("onsets: very soft hits are dropped (want %.0f, got %.0f)", (double) loud, (double) on.size()));
    }
    // topOnsets: at most kTopOnsets, the strongest, in time order. 300 clicks at 150 BPM, every 5th
    // louder; 256 of the 300 are kept and all 60 loud ones must be among them.
    {
        std::vector<float> x ((std::size_t) (121.0 * sr), 0.0f);
        const double period = 0.4;
        std::vector<double> loudTimes;
        for (int k = 0; k < 300; ++k)
        {
            const bool loud = k % 5 == 0;
            const double t = 0.5 + period * k;
            addHit (x, sr, t, Voice::click, loud ? 0.8 : 0.3 + 0.0006 * k);
            if (loud)
                loudTimes.push_back (t);
        }
        const auto r = TempoMeasure::analyse (x.data(), x.size(), sr);
        std::printf ("  300 clicks: level %s bpm %.3f topOnsets %zu\n", TempoMeasure::levelName (r.level), r.bpm, r.topOnsets.size());
        check (r.level != TempoMeasure::Level::none, "300 clicks: analysed");
        check (r.topOnsets.size() == TempoMeasure::kTopOnsets, fmt ("300 clicks: topOnsets capped at kTopOnsets 256 (got %.0f)", (double) r.topOnsets.size()));
        bool ordered = true;
        for (std::size_t i = 1; i < r.topOnsets.size(); ++i)
            ordered = ordered && r.topOnsets[i].sec > r.topOnsets[i - 1].sec;
        check (ordered, "300 clicks: topOnsets in time order");
        int found = 0;
        for (double t : loudTimes)
            found += nearestDist (r.topOnsets, t) < 0.01;
        check (found == (int) loudTimes.size(), fmt ("300 clicks: all 60 loud hits kept in topOnsets (found %.0f)", (double) found));
        double weakest = 1.0e9, strongestOut = 0.0;
        for (const auto& o : r.topOnsets)
            weakest = std::min (weakest, o.strength);
        const auto all = TempoMeasure::onsets (x.data(), x.size(), sr);
        for (const auto& o : all)
            if (nearestDist (r.topOnsets, o.sec) > 0.01)
                strongestOut = std::max (strongestOut, o.strength);
        check (strongestOut <= weakest + 1.0e-9, fmt ("300 clicks: nothing left out is stronger than the weakest kept (out %.3f, kept min %.3f)", strongestOut, weakest));
    }
    // A short take that has a level carries its few onsets.
    {
        const auto r = run (clicks (128.0, 12.0, sr), sr);
        check (! r.topOnsets.empty() && (int) r.topOnsets.size() == r.why.onsets, fmt ("short take: topOnsets holds every onset (%.0f of %.0f)", (double) r.topOnsets.size(), (double) r.why.onsets));
    }
}

static void testAbortAndDeterminism()
{
    std::printf ("-- abort, determinism\n");
    const double sr = 44100.0;
    const auto x = clicks (128.0, 30.0, sr);
    {
        int calls = 0;
        const auto r = TempoMeasure::analyse (x.data(), x.size(), sr, 0.0, [&calls] { ++calls; return true; });
        check (r.level == TempoMeasure::Level::none && r.bpm == 0.0 && ! r.valid, "abort at once: level none, no tempo");
        check (calls >= 1, fmt ("abort callback was asked (%.0f calls)", (double) calls));
        const auto on = TempoMeasure::onsets (x.data(), x.size(), sr, [] { return true; });
        check (on.empty(), "abort at once: onsets empty");
    }
    {
        // How often the callback is asked over a whole run, then an abort at several points of it:
        // each ends the analysis early with level none, as documented.
        int never = 0;
        const auto full = TempoMeasure::analyse (x.data(), x.size(), sr, 0.0, [&never] { ++never; return false; });
        check (full.level == TempoMeasure::Level::high && never > 20, fmt ("never-abort callback: full result, asked %.0f times", (double) never));
        for (int at : { 2, never / 4, never / 2, (never * 9) / 10 })
        {
            int calls = 0;
            const auto r = TempoMeasure::analyse (x.data(), x.size(), sr, 0.0, [&calls, at] { return ++calls > at; });
            check (r.level == TempoMeasure::Level::none && r.bpm == 0.0 && ! r.valid,
                   fmt ("abort after %.0f of %.0f asks: level none", (double) at, (double) never));
        }
    }
    {
        const auto copy = x;
        const auto a = run (x, sr), b = run (x, sr);
        check (a.bpm == b.bpm && a.confidence == b.confidence && a.beats == b.beats && a.firstBeatSec == b.firstBeatSec
                   && a.downbeatSec == b.downbeatSec && a.topOnsets.size() == b.topOnsets.size(),
               "same input twice: identical result");
        check (copy == x, "input buffer not modified");
    }
}

int main()
{
    testSteadyTempos();
    testSampleRatesAndNoise();
    testLevelNames();
    testNoResult();
    testOctaves();
    testDrift();
    testDownbeat();
    testOnsetsList();
    testAbortAndDeterminism();
    std::printf ("TempoMeasureTest: %d checks, %d failure(s)\n", checks, failures);
    if (failures == 0)
        std::printf ("ALL PASS (0 failures)\n");
    return failures == 0 ? 0 : 1;
}
