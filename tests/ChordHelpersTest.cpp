// HOT-STEP LINK -- ChordHelpersTest.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// Direct tests of the pure helpers in ChordExport.h that MidiChordTest only reaches through
// analyseChords on synthetic audio: pcName / chordName, qualityIntervals / qualitySuffix /
// isSeventh (table and clamping), keySigFor (circle of fifths, major and minor), detectKey
// (all 24 keys from rotated reference profiles, and the silent-chroma case), inKey (scale
// membership, wrap past pitch class 11, the raised 7th in minor), voiceChord (exact first
// voicing, range, ascending order, pitch classes, minimal movement) and fft (impulse, DC,
// a cosine and a sine at one bin). Expected values come from music theory and DSP
// definitions written out here, not from running the code under test.
// Teeth: build against a mutated copy of the header with -DHSLINK_CHORDHELPERS_SRC=<dir>
// (see CMakeLists.txt); each mutant must make at least one check FAIL.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include "ChordExport.h"

using namespace ChordExport;

static int failures = 0, checks = 0;
static void check (bool ok, const std::string& what)
{
    ++checks;
    if (! ok)
        ++failures;
    std::printf ("%s: %s\n", ok ? "PASS" : "FAIL", what.c_str());
}

static std::string s (const juce::String& j) { return std::string (j.toRawUTF8()); }

static void testNames()
{
    const char* sharps[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const char* flats[12]  = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    for (int pc = 0; pc < 12; ++pc)
    {
        check (s (pcName (pc, false)) == sharps[pc], std::string ("pcName sharp ") + sharps[pc]);
        check (s (pcName (pc, true)) == flats[pc], std::string ("pcName flat ") + flats[pc]);
    }
    check (s (pcName (-1, false)) == "B", "pcName -1 wraps to B");
    check (s (pcName (-13, true)) == "B", "pcName -13 wraps to B");
    check (s (pcName (13, false)) == "C#", "pcName 13 wraps to C#");
    check (s (pcName (24, true)) == "C", "pcName 24 wraps to C");

    check (s (chordName (0, Maj, false)) == "C", "chordName C major has no suffix");
    check (s (chordName (1, Min, true)) == "Dbm", "chordName Dbm");
    check (s (chordName (7, Dom7, false)) == "G7", "chordName G7");
    check (s (chordName (10, Maj7, true)) == "Bbmaj7", "chordName Bbmaj7");
    check (s (chordName (2, Min7, false)) == "Dm7", "chordName Dm7");
    check (s (chordName (2, Sus2, false)) == "Dsus2", "chordName Dsus2");
    check (s (chordName (2, Sus4, false)) == "Dsus4", "chordName Dsus4");
    check (s (chordName (11, Dim, false)) == "Bdim", "chordName Bdim");
    check (s (chordName (8, Aug, true)) == "Abaug", "chordName Abaug");
}

static void testQualities()
{
    const std::vector<std::vector<int>> want = {
        { 0, 4, 7 }, { 0, 3, 7 }, { 0, 4, 7, 10 }, { 0, 4, 7, 11 }, { 0, 3, 7, 10 },
        { 0, 2, 7 }, { 0, 5, 7 }, { 0, 3, 6 }, { 0, 4, 8 } };
    const char* suf[9] = { "", "m", "7", "maj7", "m7", "sus2", "sus4", "dim", "aug" };
    check (kNumQualities == 9, "nine qualities");
    for (int q = 0; q < kNumQualities; ++q)
    {
        check (qualityIntervals (q) == want[(size_t) q], "qualityIntervals " + std::to_string (q));
        check (std::string (qualitySuffix (q)) == suf[q], "qualitySuffix " + std::to_string (q));
        const bool seventh = (q == Dom7 || q == Maj7 || q == Min7);
        check (isSeventh (q) == seventh, "isSeventh " + std::to_string (q));
    }
    // Out of range clamps to the first / last quality, never reads past the tables.
    check (qualityIntervals (-5) == want[0], "qualityIntervals below range clamps to major");
    check (qualityIntervals (99) == want[8], "qualityIntervals above range clamps to aug");
    check (std::string (qualitySuffix (-1)) == "", "qualitySuffix below range clamps to major");
    check (std::string (qualitySuffix (50)) == "aug", "qualitySuffix above range clamps to aug");
}

static void testKeySig()
{
    // Major keys by tonic pitch class C..B: 0 sharps/flats, then the circle of fifths.
    const int major[12] = { 0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5 };
    // Minor keys: relative major is 3 semitones up. A minor 0, E minor 1, B minor 2, C minor -3 ...
    const int minorPc[8]  = { 9, 4, 11, 6, 2, 0, 5, 10 };
    const int minorSig[8] = { 0, 1, 2, 3, -1, -3, -4, -5 };
    for (int pc = 0; pc < 12; ++pc)
    {
        const auto k = keySigFor (pc, false);
        check (k.sharpsOrFlats == major[pc] && ! k.minor, "keySigFor major tonic " + std::to_string (pc));
    }
    for (int i = 0; i < 8; ++i)
    {
        const auto k = keySigFor (minorPc[i], true);
        check (k.sharpsOrFlats == minorSig[i] && k.minor, "keySigFor minor tonic " + std::to_string (minorPc[i]));
    }
}

static std::array<double, 12> rotated (const double* prof, int tonic)
{
    std::array<double, 12> c {};
    for (int i = 0; i < 12; ++i)
        c[(size_t) ((i + tonic) % 12)] = prof[i];
    return c;
}

static void testDetectKey()
{
    // Krumhansl-Kessler profiles (published values) rotated onto each tonic: every one of the
    // 24 keys must come back as itself.
    const double maj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    const double mnr[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    int good = 0;
    for (int t = 0; t < 12; ++t)
        for (int m = 0; m < 2; ++m)
        {
            const auto k = detectKey (rotated (m ? mnr : maj, t));
            const bool ok = k.tonic == t && k.minor == (m != 0)
                            && k.sig.sharpsOrFlats == keySigFor (t, m != 0).sharpsOrFlats && k.sig.minor == (m != 0);
            if (ok) ++good;
            else std::printf ("  detectKey tonic %d %s -> tonic %d %s\n", t, m ? "minor" : "major", k.tonic, k.minor ? "minor" : "major");
        }
    check (good == 24, "detectKey recovers all 24 rotated reference profiles (got " + std::to_string (good) + ")");

    // A plain C major scale with a heavy tonic is C major, a plain A natural minor with a
    // heavy tonic is A minor; scaling the chroma by 50 must not change the answer.
    std::array<double, 12> cMaj {};
    for (int pc : { 0, 2, 4, 5, 7, 9, 11 }) cMaj[(size_t) pc] = 1.0;
    cMaj[0] = 3.0; cMaj[7] = 2.0; cMaj[4] = 1.5;
    auto k1 = detectKey (cMaj);
    check (k1.tonic == 0 && ! k1.minor && k1.sig.sharpsOrFlats == 0, "detectKey C major scale");
    std::array<double, 12> big = cMaj;
    for (auto& v : big) v *= 50.0;
    auto k2 = detectKey (big);
    check (k2.tonic == 0 && ! k2.minor, "detectKey is scale invariant");
    std::array<double, 12> aMin {};
    for (int pc : { 9, 11, 0, 2, 4, 5, 7 }) aMin[(size_t) pc] = 1.0;
    aMin[9] = 3.0; aMin[4] = 2.0; aMin[0] = 1.5;
    auto k3 = detectKey (aMin);
    check (k3.tonic == 9 && k3.minor && k3.sig.sharpsOrFlats == 0 && k3.sig.minor, "detectKey A minor scale");

    // Flat (silent) chroma has no correlation anywhere: documented fallback is C major, no crash.
    std::array<double, 12> flat {};
    flat.fill (1.0);
    auto k4 = detectKey (flat);
    check (k4.tonic == 0 && ! k4.minor && k4.sig.sharpsOrFlats == 0, "detectKey flat chroma falls back to C major");
    std::array<double, 12> zero {};
    auto k5 = detectKey (zero);
    check (k5.tonic == 0 && ! k5.minor, "detectKey all-zero chroma falls back to C major");
}

static void testInKey()
{
    Key c; c.tonic = 0; c.minor = false;
    check (inKey (0, Maj, c), "C in C major");
    check (inKey (7, Maj, c), "G in C major");
    check (inKey (5, Maj, c), "F in C major");
    check (inKey (9, Min, c), "Am in C major");
    check (inKey (7, Dom7, c), "G7 in C major");
    check (inKey (0, Maj7, c), "Cmaj7 in C major");
    check (inKey (2, Min7, c), "Dm7 in C major");
    check (inKey (11, Dim, c), "Bdim in C major");
    check (inKey (7, Sus4, c), "Gsus4 in C major");
    check (! inKey (2, Maj, c), "D major (F#) is out of C major");
    check (! inKey (0, Dom7, c), "C7 (Bb) is out of C major");
    check (! inKey (0, Aug, c), "Caug (G#) is out of C major");
    check (! inKey (4, Maj, c), "E major (G#) is out of C major");
    check (! inKey (1, Maj, c), "Db major is out of C major");

    Key a; a.tonic = 9; a.minor = true;
    check (inKey (9, Min, a), "Am in A minor");
    check (inKey (4, Min, a), "Em in A minor");
    check (inKey (4, Maj, a), "E major (raised 7th G#) allowed in A minor");
    check (inKey (4, Dom7, a), "E7 allowed in A minor");
    check (inKey (7, Maj, a), "G in A minor");
    check (! inKey (9, Maj, a), "A major (C#) is out of A minor");
    check (! inKey (2, Maj, a), "D major (F#) is out of A minor");

    // Wrap past pitch class 11: B major has F#, so F# major (F# A# C#) is in, C major is out.
    Key b; b.tonic = 11; b.minor = false;
    check (inKey (6, Maj, b), "F# major in B major (interval sum wraps past 11)");
    check (inKey (11, Maj, b), "B major in B major");
    check (inKey (4, Maj, b), "E major in B major");
    check (! inKey (0, Maj, b), "C major out of B major");
    check (! inKey (5, Maj, b), "F major out of B major");
}

static int totalMove (const std::vector<int>& a, const std::vector<int>& b)
{
    int d = 0;
    for (size_t i = 0; i < a.size(); ++i) d += std::abs (a[i] - b[i]);
    return d;
}

static void testVoicing()
{
    // Exact: C major with no previous chord. Root position {48,52,55} sits 4.33 below the
    // centre 56, first inversion {52,55,60} 0.33 below, second {55,60,64} 3.67 above, so the
    // first inversion wins.
    check (voiceChord (0, Maj, {}) == std::vector<int> { 52, 55, 60 }, "voiceChord C major first voicing is 52 55 60");

    int shapeOk = 0, total = 0, rangeOk = 0;
    for (int root = 0; root < 12; ++root)
        for (int q = 0; q < kNumQualities; ++q)
        {
            ++total;
            const auto v = voiceChord (root, q, {});
            const auto& iv = qualityIntervals (q);
            bool ok = v.size() == iv.size();
            ok = ok && std::is_sorted (v.begin(), v.end()) && std::adjacent_find (v.begin(), v.end()) == v.end();
            std::vector<int> pcs, wantPcs;
            for (int n : v) pcs.push_back (((n % 12) + 12) % 12);
            for (int i : iv) wantPcs.push_back ((root + i) % 12);
            std::sort (pcs.begin(), pcs.end());
            std::sort (wantPcs.begin(), wantPcs.end());
            ok = ok && pcs == wantPcs;
            if (ok) ++shapeOk;
            else std::printf ("  voiceChord shape bad root %d q %d\n", root, q);
            // Close voicing: the whole chord fits in one octave plus a third at most, and
            // sits in the 48..64 window (the top may reach 64 at most).
            if (! v.empty() && v.front() >= 48 && v.back() <= 64 && v.back() - v.front() <= 12) ++rangeOk;
            else std::printf ("  voiceChord range bad root %d q %d: %d..%d\n", root, q, v.empty() ? -1 : v.front(), v.empty() ? -1 : v.back());
        }
    check (shapeOk == total, "voiceChord: size, ascending, pitch classes right for all " + std::to_string (total) + " chords (" + std::to_string (shapeOk) + ")");
    check (rangeOk == total, "voiceChord: every voicing inside 48..64 (" + std::to_string (rangeOk) + " of " + std::to_string (total) + ")");

    // Minimal movement: the chord that follows is the closest voicing, never a jump.
    const auto c = voiceChord (0, Maj, {});
    const auto g = voiceChord (7, Maj, c);      // C -> G: B D G is one step each way
    const auto am = voiceChord (9, Min, g);
    const auto f = voiceChord (5, Maj, am);
    check (totalMove (c, g) <= 5, "voiceChord C to G moves " + std::to_string (totalMove (c, g)) + " semitones in total (want 5 or less)");
    check (totalMove (g, am) <= 5, "voiceChord G to Am moves " + std::to_string (totalMove (g, am)) + " in total");
    check (totalMove (am, f) <= 5, "voiceChord Am to F moves " + std::to_string (totalMove (am, f)) + " in total");
    // A long chain (root up a fifth each step, quality cycling, so triads and sevenths alternate and
    // voicings are chosen against a previous chord): every voicing stays inside 48..64 and keeps
    // its pitch classes. Without the range penalty the nearest voicing drifts out of the window.
    {
        std::vector<int> prev;
        int inRange = 0, n = 0, worstTop = 0, bestLow = 999;
        for (int i = 0; i < 216; ++i)
        {
            const int r = (i * 7) % 12, q = (i * 5) % kNumQualities;
            const auto v = voiceChord (r, q, prev);
            ++n;
            if (! v.empty()) { worstTop = std::max (worstTop, v.back()); bestLow = std::min (bestLow, v.front()); }
            if (! v.empty() && v.front() >= 48 && v.back() <= 64) ++inRange;
            prev = v;
        }
        check (inRange == n, "voiceChord chain of " + std::to_string (n) + " chords stays in 48..64 (" + std::to_string (inRange) + " in range, lowest " + std::to_string (bestLow) + ", highest " + std::to_string (worstTop) + ")");
    }
    // A different chord size falls back to the mean-distance rule and still returns a full chord.
    const auto g7 = voiceChord (7, Dom7, c);
    check (g7.size() == 4 && g7.front() >= 48 && g7.back() <= 64, "voiceChord triad to seventh keeps a full voicing in range");
}

static void testFft()
{
    const size_t N = 64;
    const double pi = juce::MathConstants<double>::pi;
    {   // Impulse: every bin is 1.
        std::vector<std::complex<double>> a (N);
        a[0] = 1.0;
        fft (a);
        double worst = 0.0;
        for (auto& x : a) worst = std::max (worst, std::abs (x - std::complex<double> (1.0, 0.0)));
        check (worst < 1.0e-12, "fft impulse is flat 1 (worst error " + std::to_string (worst) + ")");
    }
    {   // DC: bin 0 is N, the rest 0.
        std::vector<std::complex<double>> a (N, std::complex<double> (1.0, 0.0));
        fft (a);
        double rest = 0.0;
        for (size_t i = 1; i < N; ++i) rest = std::max (rest, std::abs (a[i]));
        check (std::abs (a[0] - std::complex<double> ((double) N, 0.0)) < 1.0e-9 && rest < 1.0e-9, "fft DC is N in bin 0 only");
    }
    {   // Cosine at bin 5: N/2 in bins 5 and N-5, nothing elsewhere.
        std::vector<std::complex<double>> a (N);
        for (size_t n = 0; n < N; ++n) a[n] = std::cos (2.0 * pi * 5.0 * (double) n / (double) N);
        fft (a);
        double rest = 0.0;
        for (size_t i = 0; i < N; ++i) if (i != 5 && i != N - 5) rest = std::max (rest, std::abs (a[i]));
        check (std::abs (a[5] - std::complex<double> (N / 2.0, 0.0)) < 1.0e-9 && std::abs (a[N - 5] - std::complex<double> (N / 2.0, 0.0)) < 1.0e-9
                   && rest < 1.0e-9,
               "fft cosine at bin 5 gives N/2 in bins 5 and N-5");
    }
    {   // Sine at bin 3: forward transform X[k] = sum x e^{-j...}, so bin 3 is -j N/2 and bin N-3 is +j N/2.
        std::vector<std::complex<double>> a (N);
        for (size_t n = 0; n < N; ++n) a[n] = std::sin (2.0 * pi * 3.0 * (double) n / (double) N);
        fft (a);
        check (std::abs (a[3] - std::complex<double> (0.0, -(double) N / 2.0)) < 1.0e-9
                   && std::abs (a[N - 3] - std::complex<double> (0.0, (double) N / 2.0)) < 1.0e-9,
               "fft sine at bin 3 has the forward sign (-j N/2 in bin 3)");
    }
    {   // Parseval: sum |x|^2 = (1/N) sum |X|^2 for a mixed signal, at the production size.
        const size_t M = (size_t) kFftSize;
        std::vector<std::complex<double>> a (M);
        double e = 0.0;
        for (size_t n = 0; n < M; ++n)
        {
            const double v = 0.7 * std::sin (2.0 * pi * 100.0 * (double) n / (double) M) + 0.3 * std::cos (2.0 * pi * 777.0 * (double) n / (double) M)
                             + 0.1 * (double) ((n * 2654435761u) % 1000u) / 1000.0;
            a[n] = v; e += v * v;
        }
        fft (a);
        double f = 0.0;
        for (auto& x : a) f += std::norm (x);
        f /= (double) M;
        check (std::abs (e - f) < 1.0e-6 * e, "fft Parseval at 4096 (time " + std::to_string (e) + " freq " + std::to_string (f) + ")");
    }
}

int main()
{
    testNames();
    testQualities();
    testKeySig();
    testDetectKey();
    testInKey();
    testVoicing();
    testFft();
    std::printf ("ChordHelpersTest: %d checks, %d failure(s)\n", checks, failures);
    if (failures == 0) std::printf ("ALL PASS (0 failures)\n");
    return failures == 0 ? 0 : 1;
}
