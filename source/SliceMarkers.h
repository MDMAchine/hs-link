// HOT-STEP LINK -- SliceMarkers.h
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// Open source plugin: must not include closed suite headers.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "TempoMeasure.h"

// Transient slicing of the take editor (roadmap row 57e25819, slice 1): the model only.
// No UI, no sidecar, no audio, no JUCE. Pure and message thread only, in the style of
// WarpMarkers.h. Detection itself stays in TempoMeasure::onsets; this header takes its
// result as {frame, strength} and decides which onsets become slice markers.
//
// Sensitivity s in 0..1 (default 0.5) keeps the loudest k = 1 + round (s * (n - 1)) of the
// n usable onsets (see rankThreshold; slices 1 and 2 used a 60 dB span, which the
// detector's compressed strengths squeezed into the first 13 percent of the slider). s = 0
// keeps the loudest class, s = 1 keeps everything. More sensitivity means more markers.
// Moving the slider never runs detection again: the full onset list is cached by the
// caller and filtered here.
//
// Marker kinds: a detected marker (pinned = false) comes and goes with the sensitivity.
// A marker the user added or dragged is pinned and always stays. A detected marker the
// user removed is remembered as a suppressed frame, so a later sensitivity change does not
// bring it back.
namespace SliceMarkers
{
    struct Onset { std::int64_t frame = 0; double strength = 0.0; };
    struct Slice { std::int64_t src = 0; bool pinned = false; };

    struct State
    {
        double sens = 0.5;
        std::vector<Slice> s;                     // strictly rising by src
        std::vector<std::int64_t> suppressed;     // frames of removed detected markers
    };

    constexpr double kDefaultSens = 0.5;
    constexpr double kSpanDb = 60.0;               // the sensitivity range
    constexpr std::int64_t kMinGapFrames = 64;     // smallest distance between two markers
    constexpr double kSuppressSeconds = 0.005;     // a suppressed frame covers plus or minus 5 ms

    // Test mutants (teeth), 0 in the plugin. 1: the sensitivity is ignored (every onset
    // kept). 2: removing a detected marker does not remember it. 3: a drag is not clamped.
    // 4: a sensitivity change drops the pinned markers.
#if defined (HSLINK_TEETH_SL_SENS_IGNORED)
    constexpr int kMutant = 1;
#elif defined (HSLINK_TEETH_SL_NO_SUPPRESS)
    constexpr int kMutant = 2;
#elif defined (HSLINK_TEETH_SL_NO_CLAMP)
    constexpr int kMutant = 3;
#elif defined (HSLINK_TEETH_SL_DROP_PINNED)
    constexpr int kMutant = 4;
#elif defined (HSLINK_TEETH_SL_DETECT_OFF)
    constexpr int kMutant = 5;
#elif defined (HSLINK_TEETH_SL_SEC_AS_FRAME)
    constexpr int kMutant = 6;
#elif defined (HSLINK_TEETH_SL_REDO_KEPT)
    constexpr int kMutant = 7;
#elif defined (HSLINK_TEETH_SL_NO_CAP)
    constexpr int kMutant = 8;
#elif defined (HSLINK_TEETH_SL_PUSH_SAME)
    constexpr int kMutant = 9;
#elif defined (HSLINK_TEETH_SL_OLD_SPAN)
    constexpr int kMutant = 10;
#elif defined (HSLINK_TEETH_SL_CODEC_DROP_PIN)
    constexpr int kMutant = 11;
#elif defined (HSLINK_TEETH_SL_DECODE_NO_CHECK)
    constexpr int kMutant = 12;
#elif defined (HSLINK_TEETH_SL_EXPORT_OFF_BY_ONE)
    constexpr int kMutant = 13;
#elif defined (HSLINK_TEETH_SL_EXPORT_NO_CROP)
    constexpr int kMutant = 14;
#elif defined (HSLINK_TEETH_SL_EXPORT_NAME_WIDTH)
    constexpr int kMutant = 15;
#elif defined (HSLINK_TEETH_SL_EXPORT_OVERWRITE)
    constexpr int kMutant = 16;
#elif defined (HSLINK_TEETH_SL_EXPORT_NO_CAP)
    constexpr int kMutant = 17;
#elif defined (HSLINK_TEETH_SL_EXPORT_KEEP_TINY)
    constexpr int kMutant = 18;
#else
    constexpr int kMutant = 0;
#endif
    // 5: detect returns nothing. 6: detect stores seconds as the frame. 7: a new step keeps
    // the redo list. 8: the history is not capped. 9: an unchanged edit still pushes a step.
    // 10: sensitivity uses the old 60 dB span instead of the rank. 11: encode drops the
    // pinned flag. 12: decode accepts any marker list unchecked.

    inline double clampSens (double s) { return std::isfinite (s) ? std::min (1.0, std::max (0.0, s)) : kDefaultSens; }

    // The slice 1 dB-span rule, kept only for the SL_OLD_SPAN mutant: the detector's
    // strengths are compressed, so a 60 dB span used the first 13 percent of the slider.
    inline double thresholdFor (double sens, double maxStrength)
    {
        return maxStrength * std::pow (10.0, -(kSpanDb / 20.0) * clampSens (sens));
    }

    // Slice 3: sensitivity maps by rank. With n candidate onsets, sensitivity s keeps the
    // loudest k = 1 + round (s * (n - 1)) of them (onsets with an equal strength stay
    // together), so the slider moves through every count evenly whatever the strengths are.
    // Returns the strength an onset needs; strengthsDesc is sorted loudest first.
    inline double rankThreshold (double sens, const std::vector<double>& strengthsDesc)
    {
        if (strengthsDesc.empty())
            return 0.0;
        const auto n = (std::int64_t) strengthsDesc.size();
        const auto k = std::min<std::int64_t> (n, 1 + (std::int64_t) std::llround (clampSens (sens) * (double) (n - 1)));
        return strengthsDesc[(size_t) (k - 1)];
    }

    inline std::int64_t suppressRadius (double sampleRate)
    {
        return std::max<std::int64_t> (1, (std::int64_t) std::llround (kSuppressSeconds * (sampleRate > 0.0 ? sampleRate : 48000.0)));
    }

    inline bool isSuppressed (const State& st, std::int64_t frame, double sampleRate)
    {
        const auto r = suppressRadius (sampleRate);
        for (auto f : st.suppressed)
            if (std::llabs (f - frame) <= r)
                return true;
        return false;
    }

    inline bool nearAny (const std::vector<Slice>& v, std::int64_t frame, std::int64_t gap)
    {
        for (const auto& m : v)
            if (std::llabs (m.src - frame) < gap)
                return true;
        return false;
    }

    // Rebuild the detected markers for a sensitivity. Pinned markers are kept as they
    // are; an onset is skipped when it is suppressed, outside 0..length, or closer than
    // kMinGapFrames to a marker already kept. Onsets are taken loudest first, so of two
    // close onsets the stronger one wins. The result is sorted.
    inline void applySensitivity (State& st, double sens, const std::vector<Onset>& onsets,
                                  std::int64_t length, double sampleRate)
    {
        st.sens = clampSens (sens);
        std::vector<Slice> kept;
        if constexpr (kMutant != 4)
            for (const auto& m : st.s)
                if (m.pinned)
                    kept.push_back (m);

        // The mapping looks at every usable onset, suppressed or not, so removing a marker
        // never shifts what the other markers need at a given sensitivity.
        double mx = 0.0;
        std::vector<double> ranked;
        for (const auto& o : onsets)
            if (o.frame >= 0 && o.frame < length && std::isfinite (o.strength))
            {
                mx = std::max (mx, o.strength);
                ranked.push_back (o.strength);
            }
        std::sort (ranked.begin(), ranked.end(), [] (double a, double b) { return a > b; });
        double thr = rankThreshold (st.sens, ranked);
        if constexpr (kMutant == 10)
            thr = thresholdFor (st.sens, mx);

        std::vector<Onset> order;
        for (const auto& o : onsets)
            if (o.frame >= 0 && o.frame < length && std::isfinite (o.strength)
                && (kMutant == 1 || (mx > 0.0 && o.strength >= thr))
                && ! isSuppressed (st, o.frame, sampleRate))
                order.push_back (o);
        std::stable_sort (order.begin(), order.end(),
                          [] (const Onset& a, const Onset& b) { return a.strength > b.strength; });
        for (const auto& o : order)
            if (! nearAny (kept, o.frame, kMinGapFrames))
                kept.push_back ({ o.frame, false });

        std::sort (kept.begin(), kept.end(), [] (const Slice& a, const Slice& b) { return a.src < b.src; });
        st.s = std::move (kept);
    }

    // The user adds a marker: pinned. Refused (false) outside 0..length or closer than
    // kMinGapFrames to an existing marker.
    inline bool add (State& st, std::int64_t frame, std::int64_t length)
    {
        if (frame < 0 || frame >= length || nearAny (st.s, frame, kMinGapFrames))
            return false;
        auto it = std::lower_bound (st.s.begin(), st.s.end(), frame,
                                    [] (const Slice& m, std::int64_t f) { return m.src < f; });
        st.s.insert (it, { frame, true });
        return true;
    }

    // Drag marker i to a frame, clamped to stay kMinGapFrames inside its neighbours and
    // inside 0..length-1. A moved marker becomes pinned. Returns the frame it ended on,
    // or -1 for a bad index.
    inline std::int64_t moveTo (State& st, int i, std::int64_t frame, std::int64_t length)
    {
        if (i < 0 || i >= (int) st.s.size())
            return -1;
        if constexpr (kMutant != 3)
        {
            const std::int64_t lo = i > 0 ? st.s[(size_t) i - 1].src + kMinGapFrames : 0;
            const std::int64_t hi = (i + 1 < (int) st.s.size() ? st.s[(size_t) i + 1].src - kMinGapFrames : length - 1);
            frame = std::min (frame, hi);
            frame = std::max (frame, lo);
        }
        st.s[(size_t) i].src = frame;
        st.s[(size_t) i].pinned = true;
        return frame;
    }

    // Mono mix of planar channels (the same average the MIDI export uses). Null channels
    // count as silence. numCh <= 0 or numSamples == 0: empty.
    inline std::vector<float> monoMix (const float* const* ch, int numCh, std::size_t numSamples)
    {
        std::vector<float> mono (numCh > 0 ? numSamples : 0, 0.0f);
        if (mono.empty())
            return mono;
        const float k = 1.0f / (float) numCh;
        for (int c = 0; c < numCh; ++c)
            if (ch[c] != nullptr)
                for (std::size_t i = 0; i < numSamples; ++i)
                    mono[i] += ch[c][i] * k;
        return mono;
    }

    // Detection: TempoMeasure::onsets on a mono mix, as {source frame, strength}, sorted by
    // frame. Heavy (tenths of a second per few minutes of audio): worker thread only. The
    // caller caches the list and drops it when the take changes; abort comes from the
    // panel's close flag.
    inline std::vector<Onset> detect (const float* mono, std::size_t numSamples, double sampleRate,
                                      const TempoMeasure::AbortFn& shouldAbort = {})
    {
        std::vector<Onset> out;
        if constexpr (kMutant != 5)
            for (const auto& o : TempoMeasure::onsets (mono, numSamples, sampleRate, shouldAbort))
            {
                const double f = (kMutant == 6) ? o.sec : o.sec * sampleRate;
                out.push_back ({ (std::int64_t) std::llround (f), o.strength });
            }
        std::stable_sort (out.begin(), out.end(), [] (const Onset& a, const Onset& b) { return a.frame < b.frame; });
        return out;
    }

    inline bool sameState (const State& a, const State& b)
    {
        if (a.sens != b.sens || a.s.size() != b.s.size() || a.suppressed != b.suppressed)
            return false;
        for (size_t i = 0; i < a.s.size(); ++i)
            if (a.s[i].src != b.s[i].src || a.s[i].pinned != b.s[i].pinned)
                return false;
        return true;
    }

    // Undo history of one take's slice state, the model behind the panel's UndoSnapshot
    // field. One gesture is one step: the caller commits once, when the gesture ends (a
    // sensitivity slider drag commits on mouse up, with the state from before the drag).
    // Capped at kUndoCap, the oldest step dropped first; a new step clears the redo list;
    // an unchanged state pushes nothing. Export is not undoable and is not in here.
    struct History
    {
        static constexpr int kUndoCap = 100; // same as TakeEditorPanel::kUndoCap
        std::vector<State> undoStack, redoStack;

        bool commit (const State& before, const State& after)
        {
            if constexpr (kMutant != 9)
                if (sameState (before, after))
                    return false;
            undoStack.push_back (before);
            if constexpr (kMutant != 8)
                if ((int) undoStack.size() > kUndoCap)
                    undoStack.erase (undoStack.begin());
            if constexpr (kMutant != 7)
                redoStack.clear();
            return true;
        }
        bool undo (State& cur)
        {
            if (undoStack.empty())
                return false;
            redoStack.push_back (cur);
            cur = undoStack.back();
            undoStack.pop_back();
            return true;
        }
        bool redo (State& cur)
        {
            if (redoStack.empty())
                return false;
            undoStack.push_back (cur);
            cur = redoStack.back();
            redoStack.pop_back();
            return true;
        }
    };

    // Slice 3: the sidecar text of one take's slice state, no JUCE so it is tested here.
    //   S1|<sens>|<src>:<pinned>,...|<frame>,...
    // Markers then suppressed frames. decode refuses (false, state untouched) anything that
    // is not exactly this shape, a marker list that does not rise by at least kMinGapFrames
    // from 0 or exceeds the sane cap, and clamps sens into 0..1.
    constexpr std::size_t kMaxStoredMarkers = 4096;

    inline std::string encode (const State& st)
    {
        char buf[64];
        std::snprintf (buf, sizeof buf, "S1|%.17g|", clampSens (st.sens));
        std::string out = buf;
        for (std::size_t i = 0; i < st.s.size(); ++i)
        {
            bool pin = st.s[i].pinned;
            if constexpr (kMutant == 11)
                pin = false;
            out += (i ? "," : "") + std::to_string ((long long) st.s[i].src) + (pin ? ":1" : ":0");
        }
        out += '|';
        for (std::size_t i = 0; i < st.suppressed.size(); ++i)
            out += (i ? "," : "") + std::to_string ((long long) st.suppressed[i]);
        return out;
    }

    inline bool decode (const std::string& text, State& out)
    {
        std::vector<std::string> f;
        std::size_t from = 0;
        for (;;)
        {
            const auto p = text.find ('|', from);
            f.push_back (text.substr (from, p == std::string::npos ? p : p - from));
            if (p == std::string::npos)
                break;
            from = p + 1;
        }
        if (f.size() != 4 || f[0] != "S1")
            return false;
        char* end = nullptr;
        const double sens = std::strtod (f[1].c_str(), &end);
        if (f[1].empty() || end != f[1].c_str() + f[1].size() || ! std::isfinite (sens))
            return false;

        auto items = [] (const std::string& s)
        {
            std::vector<std::string> v;
            std::size_t a = 0;
            while (! s.empty())
            {
                const auto p = s.find (',', a);
                v.push_back (s.substr (a, p == std::string::npos ? p : p - a));
                if (p == std::string::npos)
                    break;
                a = p + 1;
            }
            return v;
        };
        auto num = [] (const std::string& s, long long& v)
        {
            if (s.empty())
                return false;
            char* e = nullptr;
            v = std::strtoll (s.c_str(), &e, 10);
            return e == s.c_str() + s.size();
        };

        State st;
        st.sens = clampSens (sens);
        const auto marks = items (f[2]), sup = items (f[3]);
        if (marks.size() > kMaxStoredMarkers || sup.size() > kMaxStoredMarkers)
            return false;
        for (const auto& m : marks)
        {
            const auto c = m.find (':');
            long long src = 0, pin = 0;
            if (c == std::string::npos || ! num (m.substr (0, c), src) || ! num (m.substr (c + 1), pin) || (pin != 0 && pin != 1))
                return false;
            st.s.push_back ({ (std::int64_t) src, pin == 1 });
        }
        for (const auto& m : sup)
        {
            long long fr = 0;
            if (! num (m, fr))
                return false;
            st.suppressed.push_back ((std::int64_t) fr);
        }
        if constexpr (kMutant != 12)
            for (std::size_t i = 0; i < st.s.size(); ++i)
                if (st.s[i].src < 0 || (i > 0 && st.s[i].src - st.s[i - 1].src < kMinGapFrames))
                    return false;
        out = std::move (st);
        return true;
    }

    // Row B: the slice state of a derived take. mapFrame (source frame, out) appends every result
    // frame the source position lands on: none when its audio is not in the result, several when a
    // loop repeats it. Pinned flags and the sensitivity ride along; so do the suppressed frames
    // (mapped the same way, a mirror reverses their order, so they are sorted too). The markers
    // are kept inside 0 .. outLength, in rising order (a mirror reverses them), and a marker
    // closer than kMinGapFrames to the one before it is dropped (the first wins), so the result
    // always decodes. No markers left: an empty state. mutant (tests only): 10 = no range filter,
    // 11 = no sort, 12 = no minimum gap.
    template <class Map>
    inline State carried (const State& in, Map&& mapFrame, std::int64_t outLength, int mutant = 0)
    {
        auto mapAll = [&] (const std::vector<std::int64_t>& src, const std::vector<bool>& pins)
        {
            std::vector<Slice> v;
            std::vector<std::int64_t> hit;
            for (std::size_t i = 0; i < src.size(); ++i)
            {
                hit.clear();
                mapFrame (src[i], hit);
                for (const auto f : hit)
                    if (mutant == 10 || (f >= 0 && f < outLength))
                        v.push_back ({ f, pins[i] });
            }
            if (mutant != 11)
                std::stable_sort (v.begin(), v.end(), [] (const Slice& l, const Slice& r) { return l.src < r.src; });
            return v;
        };
        State out;
        out.sens = in.sens;
        std::vector<std::int64_t> pos;
        std::vector<bool> pins;
        for (const auto& m : in.s)
        {
            pos.push_back (m.src);
            pins.push_back (m.pinned);
        }
        for (const auto& m : mapAll (pos, pins))
        {
            if (out.s.size() >= kMaxStoredMarkers)
                break;
            if (mutant != 12 && ! out.s.empty() && m.src - out.s.back().src < kMinGapFrames)
                continue;
            out.s.push_back (m);
        }
        if (out.s.empty())
            return State();
        const std::vector<bool> none (in.suppressed.size(), false);
        for (const auto& m : mapAll (in.suppressed, none))
            if (out.suppressed.empty() || m.src != out.suppressed.back())
                out.suppressed.push_back (m.src);
        if (out.suppressed.size() > kMaxStoredMarkers)
            out.suppressed.resize (kMaxStoredMarkers);
        return out;
    }

    // Remove marker i. A detected one is remembered as suppressed (so it stays gone when
    // the sensitivity changes); a pinned one just goes.
    inline bool removeAt (State& st, int i)
    {
        if (i < 0 || i >= (int) st.s.size())
            return false;
        if (! st.s[(size_t) i].pinned && kMutant != 2)
            st.suppressed.push_back (st.s[(size_t) i].src);
        st.s.erase (st.s.begin() + i);
        return true;
    }

    // ---- Export (slice 4a) ----------------------------------------------------------------
    // Each marker starts a slice that runs to the next marker; the last one runs to the end of
    // the kept region. Audio before the first marker is not a slice. Slices follow the take's
    // crop: one outside the crop is skipped, one that straddles a crop edge is cut to it, and a
    // piece under kMinGapFrames is dropped. Numbers are given left to right after that.
    // Mutants 13: the end is one frame short. 14: the crop is ignored. 15: the number is always
    // two digits. 16: an existing name is reused. 17: the cap is never reported. 18: tiny pieces
    // are kept.
    constexpr double kExportFadeMs = 2.0;          // fixed fade at both ends of every slice
    constexpr int kExportCap = 128;                // more slices than this: warn

    struct Bounds { std::int64_t start = 0, end = 0; };   // [start, end) in source frames

    // lo and hi: the kept region (crop start and end; a negative lo is 0, a negative hi or one
    // past lengthFrames is lengthFrames).
    inline std::vector<Bounds> boundsForExport (const State& st, std::int64_t lo, std::int64_t hi,
                                                std::int64_t lengthFrames)
    {
        std::vector<Bounds> out;
        if (lengthFrames <= 0)
            return out;
        if (lo < 0 || kMutant == 14)
            lo = 0;
        if (hi < 0 || hi > lengthFrames || kMutant == 14)
            hi = lengthFrames;
        if (hi <= lo)
            return out;
        for (std::size_t i = 0; i < st.s.size(); ++i)
        {
            std::int64_t a = st.s[i].src;
            std::int64_t b = i + 1 < st.s.size() ? st.s[i + 1].src : hi;
            a = std::max (a, lo);
            b = std::min (b, hi);
            if constexpr (kMutant == 13)
                --b;
            if (b - a < (kMutant == 18 ? 1 : kMinGapFrames))
                continue;
            out.push_back ({ a, b });
        }
        return out;
    }

    // "<stem>_s01.wav": the take name without its extension, then _s and the number, two digits
    // (three from 100 slices on, so the names sort). index is 1 based.
    inline std::string sliceFileName (const std::string& takeName, int index, int count)
    {
        const std::size_t dot = takeName.find_last_of ('.');
        const std::string stem = (dot == std::string::npos || dot == 0) ? takeName : takeName.substr (0, dot);
        char num[16];
        std::snprintf (num, sizeof (num), (count >= 100 && kMutant != 15) ? "%03d" : "%02d", index);
        return stem + "_s" + num + ".wav";
    }

    // The name to use: sliceFileName, and when exists says that name is taken, a -2, -3 ...
    // before the extension. Never an existing name (kMutant 16 skips the check).
    inline std::string freeSliceName (const std::string& takeName, int index, int count,
                                      const std::function<bool (const std::string&)>& exists)
    {
        const std::string base = sliceFileName (takeName, index, count);
        if (! exists || ! exists (base) || kMutant == 16)
            return base;
        const std::string stem = base.substr (0, base.size() - 4);
        for (int n = 2; n < 10000; ++n)
        {
            const std::string c = stem + "-" + std::to_string (n) + ".wav";
            if (! exists (c))
                return c;
        }
        return base;
    }

    // True when more slices than the cap would be made (warn before exporting).
    inline bool overCap (std::size_t sliceCount)
    {
        return kMutant != 17 && sliceCount > (std::size_t) kExportCap;
    }
}
