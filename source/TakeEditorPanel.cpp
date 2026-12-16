// HOT-STEP LINK -- TakeEditorPanel.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
#include "TakeEditorPanel.h"
#include "TakeStretch.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
    // The HslinkLook set (PluginEditor.cpp).
    const juce::Colour kBg (0xff0b0e16), kPanel (0xff111521), kAccent (0xfff472b6), kText (0xffd6dbe8);
    const juce::Colour kBright (0xfff3f5fa), kDim (0xff7c859d), kField (0xff0a0d16), kEdge (0x38a0aac8);
    const juce::Colour kAmber (0xffffb347), kRed (0xffff6b6b), kGreen (0xff6fd08c);
    constexpr int kPad = 12;
    constexpr int kPlayheadOverlayW = 150; // the playhead readout box in the title row, left of Undo (clear of the ruler and markers)
    constexpr int kAboveWave = 117; // D2: ruler 18 + overview 13 + warp 22 + loop 20 above the wave
    constexpr int kAxisH = 14;      // D2: the seconds axis under the waveform
    // v5b R2a: the waveform height comes from the bottom-anchored stack in resized()
    constexpr int kCardGap = 6; // D1c: Widescreen UI Standard V1 S4.2 line 173 (4-8 px between adjacent buttons)
    constexpr juce::uint32 kWarpLimitFadeMs = 1500; // R2: the marker limit cue fades over this
    enum Tone { toneMade = 0, toneNothing = 1, toneFailed = 2, toneHint = 3, toneSeam = 4, toneSeamStrong = 5 };
}

//==============================================================================
namespace TakeEditorMath
{
#if defined (HSLINK_TEST_HOOKS)
    std::atomic<int> testMutant { mutNone };
#endif

    View wholeTake (juce::int64 length, int widthPx)
    {
        View v;
        v.length = juce::jmax ((juce::int64) 0, length);
        v.widthPx = juce::jmax (1, widthPx);
        v.framesPerPixel = v.length > 0 ? (double) v.length / (double) v.widthPx : 1.0;
        return v;
    }

    double maxZoom (juce::int64 length, int widthPx)
    {
        const double whole = length > 0 ? (double) length / (double) juce::jmax (1, widthPx) : 1.0;
        if (teMutant (mutZoomNoCap))
            return juce::jmax (1.0, whole * 4.0);
        return juce::jmax (1.0, whole / kMinFramesPerPixel);
    }

    juce::int64 clampViewStart (juce::int64 length, int widthPx, double zoom, juce::int64 start)
    {
        juce::ignoreUnused (widthPx);
        if (teMutant (mutZoomNoClamp))
            return start;
        const auto visible = (juce::int64) std::llround ((double) juce::jmax ((juce::int64) 0, length) / juce::jmax (1.0, zoom));
        return juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, length - visible), start);
    }

    View zoomedView (juce::int64 length, int widthPx, double zoom, juce::int64 start)
    {
        auto v = wholeTake (length, widthPx);
        const double z = juce::jlimit (1.0, maxZoom (length, widthPx), zoom);
        v.framesPerPixel /= z;
        v.firstFrame = clampViewStart (length, widthPx, z, start);
        return v;
    }

    void zoomAround (juce::int64 length, int widthPx, double& zoom, juce::int64& start, double anchorX, double factor)
    {
        const auto before = zoomedView (length, widthPx, zoom, start);
        const double anchorFrame = (double) before.firstFrame + anchorX * before.framesPerPixel;
        zoom = juce::jlimit (1.0, maxZoom (length, widthPx), zoom * factor);
        const auto after = zoomedView (length, widthPx, zoom, 0);
        if (teMutant (mutZoomNoAnchor))
            return; // the start stays: the frame under the pointer moves
        start = clampViewStart (length, widthPx, zoom, (juce::int64) std::llround (anchorFrame - anchorX * after.framesPerPixel));
    }

    juce::int64 frameAtX (const View& v, double x)
    {
        if (teMutant (mutPixelOff))
            x += 1.0;
        return juce::jlimit ((juce::int64) 0, v.length, v.firstFrame + (juce::int64) std::llround (x * v.framesPerPixel));
    }

    double xOfFrame (const View& v, juce::int64 frame)
    {
        return v.framesPerPixel > 0.0 ? (double) (frame - v.firstFrame) / v.framesPerPixel : 0.0;
    }

    bool frameInView (const View& v, juce::int64 frame)
    {
        const double x = xOfFrame (v, frame);
        return x >= -0.5 && x <= (double) v.widthPx + 0.5;
    }

    juce::int64 minCropLength (double sampleRate)
    {
        return juce::jmax ((juce::int64) 2, (juce::int64) std::llround (0.020 * sampleRate));
    }

    void clampCrop (juce::int64& start, juce::int64& end, juce::int64 length, juce::int64 minLen, bool movedEnd)
    {
        if (length <= minLen)
        {
            start = 0;
            end = juce::jmax ((juce::int64) 0, length);
            return;
        }
        if (movedEnd)
        {
            start = juce::jlimit ((juce::int64) 0, length - minLen, start);
            end = juce::jlimit (start + minLen, length, end);
        }
        else
        {
            end = juce::jlimit (minLen, length, end);
            start = juce::jlimit ((juce::int64) 0, teMutant (mutClampPass) ? length : end - minLen, start);
        }
    }

    TakeEdit::EditData toEditData (juce::int64 start, juce::int64 end, juce::int64 length, const TakeEdit::EditData& base)
    {
        auto e = base;
        e.cropStart = start <= 0 ? -1 : start;
        e.cropEnd = end >= length ? -1 : end;
        return e;
    }

    void fromEditData (const TakeEdit::EditData& edit, juce::int64 length, juce::int64& start, juce::int64& end)
    {
        start = edit.cropStart < 0 ? 0 : juce::jmin (edit.cropStart, length);
        end = edit.cropEnd < 0 ? length : juce::jmin (edit.cropEnd, length);
        if (end <= start)
        {
            start = 0;
            end = length;
        }
    }

    Handle pickHandle (double xStart, double xEnd, double x)
    {
        const double ds = std::abs (x - xStart), de = std::abs (x - xEnd);
        const bool s = ds <= kGrabPx, e = de <= kGrabPx;
        if (s && e)
        {
            if (ds != de)
                return ds < de ? handleStart : handleEnd;
            return x < 0.5 * (xStart + xEnd) ? handleStart : handleEnd;
        }
        return s ? handleStart : e ? handleEnd : handleNone;
    }

    void loopFromEditData (const TakeEdit::EditData& edit, juce::int64 length, juce::int64& start, juce::int64& end)
    {
        start = end = -1;
        if (! edit.hasLoop() || length <= 0)
            return;
        start = juce::jmin (edit.loopStart, length);
        end = juce::jmin (edit.loopEnd, length);
        if (end <= start)
            start = end = -1;
    }

    bool exportLoopRange (juce::int64 cropStart, juce::int64 cropEnd, juce::int64 loopStart, juce::int64 loopEnd,
                          juce::int64 length, juce::int64& start, juce::int64& end)
    {
        start = end = -1;
        if (length <= 0)
            return false;
        if (loopStart >= 0 && loopEnd > loopStart)
        {
            start = loopStart;
            end = loopEnd;
            return true;
        }
        if (teMutant (mutExportLoopOnly))
            return false; // the old rule: the loop bar only
        const auto s = juce::jlimit ((juce::int64) 0, length, cropStart), e = juce::jlimit ((juce::int64) 0, length, cropEnd);
        if (e <= s || (s == 0 && e == length))
            return false; // no section framed: the whole take is not a loop
        start = s;
        end = e;
        return true;
    }

    TakeEdit::EditData withLoop (TakeEdit::EditData e, juce::int64 start, juce::int64 end)
    {
        const bool ok = start >= 0 && end > start;
        e.loopStart = ok ? start : -1;
        e.loopEnd = ok ? end : -1;
        return e;
    }

    void loopAtClick (juce::int64 frame, juce::int64 length, juce::int64 minLen, juce::int64& start, juce::int64& end)
    {
        const auto len = juce::jmax (minLen, length / 8);
        start = juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, length - len), frame);
        end = juce::jmin (length, start + len);
    }

    LanePress lanePress (bool popup, bool left, bool right, bool middle, bool dragOn)
    {
        const int mut = teMutantId();
        const bool leftAlone = left && ! right && ! middle;
        if (mut == mutStrictRight)
            return right && ! left && ! middle ? laneClear : leftAlone ? laneTake : laneNothing;
        // popup without the right button is Ctrl + left on macOS. Left and right together
        // and anything with the middle button stay "nothing", as on every platform.
        if (popup)
            return (dragOn && mut != mutClearMidDrag) || middle || (left && right) ? laneNothing : laneClear;
        return leftAlone ? laneTake : laneNothing;
    }

    bool gridUsable (const Grid& grid, double sampleRate)
    {
        return (grid.measured || grid.fallback) && TakeEdit::gridUsable (grid.bpm, grid.downbeatSec) && sampleRate > 0.0 && std::isfinite (sampleRate);
    }

    juce::int64 beatFrame (const Grid& grid, double sampleRate, double k)
    {
        // The same terms in the same order as TakeEdit::snapToGrid, so a beat found here
        // is a point that function gives back unchanged.
        const double beat = sampleRate * 60.0 / grid.bpm, origin = grid.downbeatSec * sampleRate;
        return (juce::int64) std::llround (origin + k * beat);
    }

    std::vector<juce::int64> gridLineFrames (const Grid& grid, double sampleRate, juce::int64 length, double stepBeats)
    {
        std::vector<juce::int64> out;
        if (! gridUsable (grid, sampleRate) || length <= 0 || ! (stepBeats > 0.0) || ! std::isfinite (stepBeats))
            return out;
        // The first line at or after frame 0: the step count below the downbeat, then walk up.
        const double stepFrames = sampleRate * 60.0 / grid.bpm * stepBeats;
        double k = std::floor (-(grid.downbeatSec * sampleRate) / stepFrames) * stepBeats;
        for (int guard = 0; guard < 4000000; ++guard, k += stepBeats)
        {
            const auto f = beatFrame (grid, sampleRate, k);
            if (f >= length)
                break;
            if (f >= 0 && (out.empty() || f > out.back()))
                out.push_back (f);
        }
        return out;
    }

    juce::int64 snapCropPoint (juce::int64 frame, juce::int64 other, bool movedEnd, const Grid& grid, double sampleRate,
                               juce::int64 length, juce::int64 minLen, double stepBeats)
    {
        const int mut = teMutantId();
        if (mut == mutSnapOff || ! gridUsable (grid, sampleRate))
            return frame;
        if ((frame <= 0 || frame >= length) && mut != mutSnapNoEnds)
            return frame; // a file end is a point of its own: it is always reached
        const double beat = sampleRate * 60.0 / grid.bpm, origin = grid.downbeatSec * sampleRate;
        if (stepBeats != 1.0)
        {
            // Another step (the one the ruler draws): the same rules on lines stepBeats beats apart.
            const double st = beat * clampStepBeats (stepBeats);
            auto atS = [origin, st] (double j) { return (juce::int64) std::llround (origin + j * st); };
            double j = std::round (((double) frame - origin) / st);
            if (movedEnd && atS (j) < other + minLen)
                j = std::ceil (((double) (other + minLen) - origin) / st);
            else if (! movedEnd && atS (j) > other - minLen)
                j = std::floor (((double) (other - minLen) - origin) / st);
            return juce::jlimit ((juce::int64) 0, length, atS (j));
        }
        double k = std::round (((double) frame - origin) / beat);
        // The nearest beat would come closer than minLen to the other point: one beat on.
        if (movedEnd && beatFrame (grid, sampleRate, k) < other + minLen)
            k = std::ceil (((double) (other + minLen) - origin) / beat);
        else if (! movedEnd && beatFrame (grid, sampleRate, k) > other - minLen)
            k = std::floor (((double) (other - minLen) - origin) / beat);
        return juce::jlimit ((juce::int64) 0, length, beatFrame (grid, sampleRate, k));
    }

    bool snapLoopBeats (juce::int64& start, juce::int64& end, bool movedEnd, const Grid& grid, double sampleRate, juce::int64 length)
    {
        if (teMutant (mutSnapOff) || ! gridUsable (grid, sampleRate) || length <= 0)
            return false;
        const double beat = sampleRate * 60.0 / grid.bpm, origin = grid.downbeatSec * sampleRate;
        auto at = [&grid, sampleRate] (double k) { return beatFrame (grid, sampleRate, k); };
        auto beats = [beat] (double n) { return (juce::int64) std::llround (n * beat); };
        // The first beat inside the file, found as the render finds it.
        double kMin = std::ceil (-origin / beat);
        if (at (kMin) < 0)
            kMin += 1.0;
        double k = 0.0, n = 0.0;
        if (movedEnd)
        {
            k = juce::jmax (kMin, std::round (((double) start - origin) / beat));
            n = std::round ((double) (end - at (k)) / beat);
        }
        else
        {
            const double kEnd = std::round (((double) end - origin) / beat);
            k = juce::jmax (kMin, juce::jmin (std::round (((double) start - origin) / beat), kEnd - 1.0));
            n = kEnd - k;
        }
        n = juce::jmax (1.0, n);
        if (at (k) + beats (n) > length)
        {
            n = std::floor ((double) (length - at (k)) / beat) + 1.0;
            if (n >= 1.0 && at (k) + beats (n) > length)
                n -= 1.0;
            if (n < 1.0)
            {
                // Not one beat fits after this start: the last start that leaves one.
                n = 1.0;
                k = std::floor (((double) length - origin) / beat) - 1.0;
                if (at (k) + beats (1.0) > length)
                    k -= 1.0;
                if (k < kMin)
                    return false;
            }
        }
        start = at (k);
        end = start + beats (n);
        return true;
    }

    Grid effectiveGrid (const Grid& detected, const TakeEdit::GridEdit& hand)
    {
        if (teMutant (mutGridEditIgnored) || ! hand.set || ! TakeEdit::gridUsable (hand.bpm, hand.downbeatSec))
            return detected;
        Grid g;
        g.bpm = hand.bpm;
        g.downbeatSec = hand.downbeatSec;
        g.measured = true;
        g.fallback = false;
        return g;
    }

    static bool bpmInRange (double bpm) { return std::isfinite (bpm) && bpm >= TakeEdit::kMinBpm && bpm <= TakeEdit::kMaxBpm; }

    double wrapDownbeat (double sec, double bpm)
    {
        if (teMutant (mutGridNoWrap) || ! bpmInRange (bpm) || ! std::isfinite (sec))
            return sec;
        const double bar = kBeatsPerBar * 60.0 / bpm;
        const double w = sec - bar * std::floor (sec / bar);
        return w >= bar ? 0.0 : w; // rounding at an exact bar line
    }

    TakeEdit::GridEdit gridWithDownbeat (const Grid& g, double sec)
    {
        TakeEdit::GridEdit e;
        if (! bpmInRange (g.bpm) || ! std::isfinite (sec))
            return e;
        e.bpm = g.bpm;
        e.downbeatSec = wrapDownbeat (sec, g.bpm);
        e.set = TakeEdit::gridUsable (e.bpm, e.downbeatSec);
        return e;
    }

    namespace
    {
        struct QuantizeChoice { const char* name; double beats; };
        const QuantizeChoice kQuantizeChoices[] = {
            { "1/64T", 1.0 / 24.0 }, { "1/64", 1.0 / 16.0 }, { "1/32T", 1.0 / 12.0 }, { "1/32", 1.0 / 8.0 },
            { "1/16T", 1.0 / 6.0 },  { "1/16", 1.0 / 4.0 },  { "1/8T", 1.0 / 3.0 },   { "1/8", 1.0 / 2.0 },
            { "1/4T", 2.0 / 3.0 },   { "1/4", 1.0 },         { "1/2T", 4.0 / 3.0 },   { "1/2", 2.0 },
            { "1 bar", (double) kBeatsPerBar } };
    }

    int quantizeChoiceCount() { return (int) (sizeof (kQuantizeChoices) / sizeof (kQuantizeChoices[0])); }
    juce::String quantizeChoiceName (int c) { return c >= 0 && c < quantizeChoiceCount() ? juce::String (kQuantizeChoices[c].name) : juce::String(); }
    double quantizeChoiceBeats (int c) { return c >= 0 && c < quantizeChoiceCount() ? kQuantizeChoices[c].beats : 0.0; }

    int quantizeMarkers (std::vector<WarpMarkers::Marker>& m, const std::vector<bool>& selected, const Grid& grid, double sampleRate,
                         juce::int64 length, double stepBeats, double strengthPct)
    {
        if (! gridUsable (grid, sampleRate) || ! (stepBeats > 0.0) || length <= 0 || ! std::isfinite (strengthPct))
            return 0;
        const double k = teMutant (mutQuantNoStrength) ? 1.0 : juce::jlimit (0.0, 1.0, strengthPct / 100.0);
        const double stepFrames = stepBeats * 60.0 / grid.bpm * sampleRate;
        if (! (stepFrames >= 1.0))
            return 0;
        const double origin = (double) beatFrame (grid, sampleRate, 0.0);
        std::vector<juce::int64> before, want;
        for (std::size_t i = 0; i < m.size(); ++i)
        {
            before.push_back (m[i].dstFrame);
            const double d = (double) m[i].dstFrame;
            const double line = origin + std::round ((d - origin) / stepFrames) * stepFrames;
            const auto target = juce::jlimit ((juce::int64) 0, length, (juce::int64) std::llround (line));
            want.push_back (m[i].dstFrame + (juce::int64) std::llround ((double) (target - m[i].dstFrame) * k));
        }
        // Markers moving the same way can block each other in one pass (the later one has
        // not left yet); a few passes, every other one from the right, settle them.
        for (int pass = 0; pass < 4; ++pass)
        {
            bool changed = false;
            for (std::size_t n = 0; n < m.size(); ++n)
            {
                const std::size_t i = (pass & 1) != 0 ? m.size() - 1 - n : n;
                if (i >= selected.size() || ! selected[i] || m[i].dstFrame == want[i])
                    continue;
                const auto was = m[i].dstFrame;
                WarpMarkers::moveTo (m, i, want[i], length);
                changed = changed || m[i].dstFrame != was;
            }
            if (! changed)
                break;
        }
        int moved = 0;
        for (std::size_t i = 0; i < m.size(); ++i)
            moved += m[i].dstFrame != before[i] ? 1 : 0;
        return moved;
    }

    TakeEdit::GridEdit gridShifted (const Grid& g, double deltaSec)
    {
        if (! std::isfinite (g.downbeatSec) || ! std::isfinite (deltaSec))
            return {};
        return gridWithDownbeat (g, g.downbeatSec + deltaSec);
    }

    TakeEdit::GridEdit gridWithBpm (const Grid& g, double bpm)
    {
        TakeEdit::GridEdit e;
        if (! std::isfinite (bpm) || bpm <= 0.0 || ! std::isfinite (g.downbeatSec))
            return e;
        e.bpm = juce::jlimit (TakeEdit::kMinBpm, TakeEdit::kMaxBpm, std::round (bpm * 1000.0) / 1000.0);
        // The downbeat stays where it is (the lines around it stretch); kept wrapped.
        e.downbeatSec = teMutant (mutGridBpmMovesDownbeat) ? 0.0 : wrapDownbeat (g.downbeatSec, e.bpm);
        e.set = TakeEdit::gridUsable (e.bpm, e.downbeatSec);
        return e;
    }

    TakeEdit::GridEdit gridScaled (const Grid& g, double factor)
    {
        const double b = g.bpm * factor;
        if (! bpmInRange (g.bpm) || ! bpmInRange (b))
            return {};
        return gridWithBpm (g, b);
    }

    juce::String gridBpmText (double bpm)
    {
        return bpmInRange (bpm) ? juce::String (bpm, 2) : juce::String();
    }

    juce::String confPercentText (double confidence)
    {
        if (! std::isfinite (confidence))
            return {};
        return juce::String (juce::roundToInt (juce::jlimit (0.0, 1.0, confidence) * 100.0)) + "%";
    }

    double clampStepBeats (double stepBeats)
    {
        return std::isfinite (stepBeats) && stepBeats > 0.0 ? juce::jlimit (kMinSnapStepBeats, 1.0e12, stepBeats) : 1.0;
    }

    juce::int64 snapLoopPoint (juce::int64 x, const Grid& grid, double sampleRate, juce::int64 length, double stepBeats, int dir)
    {
        // dir 0: the nearest target; -1: the largest target below x; +1: the smallest
        // above x (-1 when there is none). Targets: the grid lines inside the file, 0 and length.
        const double st = sampleRate * 60.0 / grid.bpm * clampStepBeats (stepBeats), origin = grid.downbeatSec * sampleRate;
        auto at = [origin, st] (double j) { return (juce::int64) std::llround (origin + j * st); };
        if (dir == 0)
        {
            juce::int64 best = 0;
            auto consider = [&best, x, length] (juce::int64 c)
            {
                c = juce::jlimit ((juce::int64) 0, length, c);
                if (std::abs (c - x) < std::abs (best - x))
                    best = c;
            };
            consider (length);
            const double j = std::round (((double) x - origin) / st);
            consider (at (j - 1.0));
            consider (at (j));
            consider (at (j + 1.0));
            return best;
        }
        if (dir < 0)
        {
            if (x <= 0)
                return -1;
            double j = std::floor (((double) x - origin) / st);
            while (at (j) >= x)
                j -= 1.0;
            return juce::jmax ((juce::int64) 0, at (j));
        }
        if (x >= length)
            return -1;
        double j = std::ceil (((double) x - origin) / st);
        while (at (j) <= x)
            j += 1.0;
        return juce::jmin (length, at (j));
    }

    bool snapLoop (juce::int64& start, juce::int64& end, bool movedEnd, const Grid& grid, double sampleRate, juce::int64 length,
                   double stepBeats, bool keepOther)
    {
        const int mut = teMutantId();
        if (mut == mutSnapOff || ! gridUsable (grid, sampleRate) || length <= 0)
            return false;
        if (mut == mutLoopSnapBeats)
            return snapLoopBeats (start, end, movedEnd, grid, sampleRate, length);
        // Each handle to its nearest target (a grid line, 0 or the file end). When the two
        // meet, the dragged one moves one target away; with no room there, the fixed one.
        auto near = [&] (juce::int64 p) { return snapLoopPoint (juce::jlimit ((juce::int64) 0, length, p), grid, sampleRate, length, stepBeats, 0); };
        if (keepOther && mut != mutLoopMovesOther)
        {
            // B1: a handle drag on an existing loop: only the dragged handle snaps, the
            // other one stays exactly where it is (also when the start snaps to 0).
            auto keep = [&] (juce::int64 p) { return juce::jlimit ((juce::int64) 0, length, p); };
            juce::int64 s = movedEnd ? keep (start) : near (start), e = movedEnd ? near (end) : keep (end);
            if (e <= s)
            {
                if (movedEnd)
                    e = snapLoopPoint (s, grid, sampleRate, length, stepBeats, 1);
                else
                    s = snapLoopPoint (e, grid, sampleRate, length, stepBeats, -1);
                if (s < 0 || e < 0 || e <= s)
                    return false;
            }
            if (! movedEnd)
            {
                // Start flag drag: an end that sits on a grid line stays on that line, but the
                // length is re-measured as whole steps from the new start (the render's count).
                const double st = sampleRate * 60.0 / grid.bpm * clampStepBeats (stepBeats), origin = grid.downbeatSec * sampleRate;
                const double js = std::round (((double) s - origin) / st), je = std::round (((double) e - origin) / st);
                auto at = [origin, st] (double j) { return (juce::int64) std::llround (origin + j * st); };
                const auto e2 = s + (juce::int64) std::llround ((je - js) * st);
                if (at (js) == s && at (je) == e && je > js && e2 <= length)
                    e = e2;
            }
            start = s;
            end = e;
            return true;
        }
        juce::int64 s = near (start), e = near (end);
        if (e <= s)
        {
            const auto s0 = s, e0 = e;
            if (movedEnd)
                e = snapLoopPoint (s0, grid, sampleRate, length, stepBeats, 1);
            else
                s = snapLoopPoint (e0, grid, sampleRate, length, stepBeats, -1);
            if (s < 0 || e <= s)
            {
                s = s0;
                e = e0;
                if (movedEnd)
                    s = snapLoopPoint (e0, grid, sampleRate, length, stepBeats, -1);
                else
                    e = snapLoopPoint (s0, grid, sampleRate, length, stepBeats, 1);
                if (s < 0 || e < 0 || e <= s)
                    return false;
            }
        }
        // Both on grid lines: the length is a whole number of steps measured from the start,
        // the way the render counts it, so a render with the grid snap moves nothing.
        {
            const double st = sampleRate * 60.0 / grid.bpm * clampStepBeats (stepBeats), origin = grid.downbeatSec * sampleRate;
            const double js = std::round (((double) s - origin) / st), je = std::round (((double) e - origin) / st);
            auto at = [origin, st] (double j) { return (juce::int64) std::llround (origin + j * st); };
            const auto e2 = s + (juce::int64) std::llround ((je - js) * st);
            if (at (js) == s && at (je) == e && je > js && e2 <= length)
                e = e2;
        }
        start = s;
        end = e;
        return true;
    }

    double gridStepBeats (const View& v, const Grid& grid, double sampleRate, int resolution)
    {
        // The step of beatLines (the finest division the ruler draws), as a number of beats.
        if (! gridUsable (grid, sampleRate) || ! (v.framesPerPixel > 0.0))
            return 1.0;
        const double pxPerBeat = sampleRate * 60.0 / grid.bpm / v.framesPerPixel;
        const int mut = teMutantId();
        double step = 1.0;
        if (pxPerBeat < kMinBeatPx)
            for (step = (double) kBeatsPerBar; step * pxPerBeat < kMinBeatPx && step < 1.0e12; step *= 2.0) {}
        if (resolution != 0)
            step = juce::jmax (mut == mutGridFloorBeat ? 1.0 : kMinSnapStepBeats, std::ldexp (step, juce::jlimit (-kMaxResolutionStep, kMaxResolutionStep, resolution)));
        if (pxPerBeat >= kMinTagPx)
        {
            double tagStep = 1.0;
            for (int n = 0; n < kMaxTagHalvings && 0.5 * tagStep * pxPerBeat >= (mut == mutTagTight ? 0.5 * kMinTagPx : kMinTagPx); ++n)
                tagStep *= 0.5;
            step = juce::jmin (step, tagStep);
        }
        return step;
    }

    bool cropOnGrid (const TakeEdit::EditData& edit, const Grid& grid, double sampleRate, juce::int64 length)
    {
        if (! gridUsable (grid, sampleRate))
            return false;
        auto stays = [&grid, sampleRate, length] (juce::int64 p)
        {
            return p < 0 || juce::jlimit ((juce::int64) 0, length, TakeEdit::snapToGrid (p, sampleRate, grid.bpm, grid.downbeatSec)) == p;
        };
        return stays (edit.cropStart) && stays (edit.cropEnd);
    }

    bool loopOnGrid (juce::int64 start, juce::int64 end, const Grid& grid, double sampleRate, juce::int64 length)
    {
        if (! (start >= 0 && end > start))
            return false;
        auto s = start, e = end;
        return snapLoopBeats (s, e, true, grid, sampleRate, length) && s == start && e == end;
    }

    bool scaleLoop (juce::int64& start, juce::int64& end, juce::int64 length, juce::int64 minLen, bool doubleIt)
    {
        if (! (start >= 0 && end > start && end <= length))
            return false;
        const auto len = end - start;
        const auto newEnd = doubleIt ? start + 2 * len : start + len / 2;
        if (newEnd - start < juce::jmax ((juce::int64) 1, minLen) || newEnd > length)
            return false;
        end = newEnd;
        return true;
    }

    void beatLines (const View& v, const Grid& grid, double sampleRate, std::vector<BeatLine>& out, int resolution)
    {
        out.clear();
        if (! gridUsable (grid, sampleRate) || v.length <= 0 || v.widthPx < 1 || ! (v.framesPerPixel > 0.0))
            return;
        const double beat = sampleRate * 60.0 / grid.bpm, origin = grid.downbeatSec * sampleRate, pxPerBeat = beat / v.framesPerPixel;
        const bool all = teMutant (mutBeatsNoThin);
        double step = 1.0, labelBars = 1.0; // beats from line to line, bars from number to number
        if (! all && pxPerBeat < kMinBeatPx)
            for (step = (double) kBeatsPerBar; step * pxPerBeat < kMinBeatPx && step < 1.0e12; step *= 2.0) {}
        if (! all && resolution != 0)
        {
            step = std::ldexp (step, juce::jlimit (-kMaxResolutionStep, kMaxResolutionStep, resolution));
            step = juce::jmax (teMutant (mutGridFloorBeat) ? 1.0 : kMinSnapStepBeats, step);
        }
        if (! all)
            while (labelBars * kBeatsPerBar * pxPerBeat < (teMutant (mutBarLabel20) ? 20.0 : kMinBarLabelPx) && labelBars < 1.0e12)
                labelBars *= 2.0;
        // bar.beat labels when one beat is at least kMinTagPx wide; halved while the half
        // is wide enough too (bar.beat.part). The lines follow the labels down.
        double tagStep = 0.0;
        if (! all && pxPerBeat >= kMinTagPx)
        {
            tagStep = 1.0;
            for (int n = 0; n < kMaxTagHalvings && 0.5 * tagStep * pxPerBeat >= (teMutant (mutTagTight) ? 0.5 * kMinTagPx : kMinTagPx); ++n)
                tagStep *= 0.5;
            step = juce::jmin (step, tagStep);
        }
        const double first = (double) v.firstFrame;
        const double last = juce::jmin ((double) v.length, first + (double) v.widthPx * v.framesPerPixel);
        const size_t most = all ? (size_t) 100000 : (size_t) juce::jmin ((double) v.widthPx / juce::jmin (kMinBeatPx, step * pxPerBeat), 4000.0) + 4; // by the width, never by the length
        out.reserve (juce::jmin (most, (size_t) 4096));
        for (double k = std::ceil ((first - origin) / beat / step) * step; out.size() < most; k += step)
        {
            const auto f = beatFrame (grid, sampleRate, k);
            if ((double) f > last)
                break;
            if (f < v.firstFrame)
                continue;
            BeatLine b;
            b.x = xOfFrame (v, f);
            b.beat = (juce::int64) k;
            const double barIndex = std::floor (k / (double) kBeatsPerBar);
            b.bar = barIndex * (double) kBeatsPerBar == k;
            if (b.bar && barIndex >= 0.0 && barIndex < 2.0e9 && std::fmod (barIndex, labelBars) == 0.0)
                b.label = (int) barIndex + 1;
            else if (tagStep > 0.0 && ! b.bar && barIndex >= 0.0 && barIndex < 2.0e9 && std::fmod (k, tagStep) == 0.0)
            {
                const double inBar = k - barIndex * (double) kBeatsPerBar, whole = std::floor (inBar);
                b.tagBar = (int) barIndex + 1;
                b.tagBeat = (int) whole + 1;
                b.tagPart = inBar > whole ? (int) std::lround ((inBar - whole) / tagStep) + 1 : 0;
            }
            out.push_back (b);
        }
    }

    juce::String snapNote (bool snapGrid, bool zeroCrossing, bool gridIsUsable)
    {
        // Order when both are on: the beat first (while dragging), then the zero crossing
        // (by the render, crop points only), as in TakeEdit::EditOptions.
        if (snapGrid && ! gridIsUsable)
            return zeroCrossing ? juce::String ("No valid tempo, grid snap is off. Apply crop moves cuts to a zero crossing.")
                                : juce::String (noTempoNote());
        if (snapGrid)
            return zeroCrossing ? "Beats first; Apply crop then moves each cut to a zero crossing (up to 3 ms)."
                                : "Dragged points snap to the beats of the take.";
        return zeroCrossing ? "Apply crop moves each cut to the nearest zero crossing, up to 3 ms away." : "";
    }

    int snapNoteTone (bool snapGrid, bool gridIsUsable)
    {
        return snapGrid && ! gridIsUsable ? 1 : 0;
    }

    int seamLevel (const TakeEdit::EditResult& result)
    {
        if (teMutant (mutSeamLoose))
            return result.seamCorrelation <= kSeamStrong ? 2 : ! (result.seamCorrelation > kSeamWarn) ? 1 : 0;
        if (result.seamFadeSamples <= 0 || std::isnan (result.seamCorrelation))
            return 0; // no crossfade was made: nothing was measured
        return result.seamCorrelation < kSeamStrong ? 2 : result.seamCorrelation < kSeamWarn ? 1 : 0;
    }

    double fitTempo (double typed)
    {
        return std::isfinite (typed) && typed > 0.0 ? juce::jlimit (TakeEdit::kMinBpm, TakeEdit::kMaxBpm, typed) : 0.0;
    }

    juce::String playheadText (juce::int64 frame, double sampleRate, const Grid& grid)
    {
        if (frame < 0 || ! (sampleRate > 0.0))
            return {};
        const double sec = (double) frame / sampleRate;
        juce::String t = juce::String (sec, 3) + " s";
        if (! gridUsable (grid, sampleRate))
            return t;
        // C6b: a detected downbeat a fraction of a ms after 0 (header shows "0 ms") must not
        // put frame 0 into bar 0, so offsets under 1 ms before the downbeat count as on it.
        const double rel = sec - grid.downbeatSec;
        const double beats = (rel < 0.0 && rel > -0.001 ? 0.0 : rel) * grid.bpm / 60.0;
        if (! std::isfinite (beats))
            return t;
        // C6b: frames before the downbeat (frame 0 when the detected downbeat is > 0) count
        // back into bar 0 with floor division instead of falling back to seconds only.
        auto floorDiv = [] (juce::int64 a, juce::int64 b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
        const auto sixteenths = (juce::int64) std::floor (beats * 4.0 + 1.0e-9);
        const auto beat = floorDiv (sixteenths, 4);
        const auto bar = floorDiv (beat, (juce::int64) kBeatsPerBar);
        // C6: spec order is bar.beat.tick | seconds (v5b mock-up).
        return juce::String (bar + 1) + "." + juce::String (beat - bar * kBeatsPerBar + 1)
                 + "." + juce::String (sixteenths - beat * 4 + 1) + " | " + t;
    }

    juce::String fitReadout (juce::int64 regionFrames, double sampleRate, double bpm)
    {
        const auto fit = TakeEdit::fitBars (regionFrames, sampleRate, bpm, kBeatsPerBar);
        if (teMutant (mutFitReadoutLoose))
            return juce::String (fit.bars) + " bars, " + juce::String (fit.leftoverMs, 1) + " ms";
        if (fit.bars <= 0)
            return "-";
        return juce::String (fit.bars) + (fit.bars == 1 ? " bar, " : " bars, ") + (fit.leftoverMs >= 0.0 ? "+" : "") + juce::String (fit.leftoverMs, 1) + " ms";
    }

    double warpPreviewRatio (double targetBpm, double gridBpm)
    {
        const double t = fitTempo (targetBpm), g = fitTempo (gridBpm);
        return t > 0.0 && g > 0.0 ? t / g : 0.0;
    }

    juce::String warpRatioText (double ratio)
    {
        return ratio > 0.0 && std::isfinite (ratio) ? "ratio " + juce::String (ratio, 3) : juce::String();
    }

    double fitTempoFromHost (double hostBpm)
    {
        const double host = fitTempo (hostBpm);
#if defined (HSLINK_TEETH_NO_TEMPO_GATE)
        return host > 0.0 ? host : 120.0; // teeth: before round 15
#else
        return host;
#endif
    }

    juce::String fitFieldText (double bpm)
    {
#if ! defined (HSLINK_TEETH_NO_TEMPO_GATE)
        if (! (bpm > 0.0))
            return {};
#endif
        return juce::String (bpm, 2);
    }

    juce::String fitBarsText (juce::int64 regionFrames, double sampleRate, double bpm)
    {
#if ! defined (HSLINK_TEETH_NO_TEMPO_GATE)
        if (! (bpm > 0.0))
            return noHostTempoText();
#endif
        return fitReadout (regionFrames, sampleRate, bpm);
    }

    bool fitApplyAllowed (bool fitOn, double bpm)
    {
#if defined (HSLINK_TEETH_NO_TEMPO_GATE)
        juce::ignoreUnused (fitOn, bpm);
        return true; // teeth: before round 15
#else
        return ! fitOn || bpm > 0.0;
#endif
    }

    double stretchFromBpm (juce::int64 regionFrames, double sampleRate, double leftoverMs, double fitBpm)
    {
        if (regionFrames <= 0 || ! (sampleRate > 0.0) || ! std::isfinite (leftoverMs) || fitTempo (fitBpm) != fitBpm)
            return 0.0;
        const double leftover = leftoverMs * sampleRate / 1000.0;
        if (std::abs (leftover) < 0.5)
            return 0.0; // whole bars already
        const double from = fitBpm * ((double) regionFrames - leftover) / (double) regionFrames;
        return from >= TakeEdit::kMinBpm && from <= TakeEdit::kMaxBpm ? from : 0.0;
    }

    bool hardStretch (double fromBpm, double toBpm)
    {
        if (! (fromBpm > 0.0) || ! (toBpm > 0.0) || ! std::isfinite (fromBpm) || ! std::isfinite (toBpm))
            return false;
        const double ratio = toBpm / fromBpm;
        const bool hard = ratio > 1.0 + kHardStretch || ratio < 1.0 - kHardStretch;
        return teMutant (mutFitWarnWrong) ? ! hard : hard;
    }

    int stretchPercent (double fromBpm, double toBpm)
    {
        if (! (fromBpm > 0.0) || ! (toBpm > 0.0) || ! std::isfinite (fromBpm) || ! std::isfinite (toBpm))
            return 0;
        return (int) std::lround (std::abs (toBpm / fromBpm - 1.0) * 100.0);
    }

    juce::String fitWarning (juce::int64 regionFrames, double sampleRate, double bpm)
    {
        const auto fit = TakeEdit::fitBars (regionFrames, sampleRate, bpm, kBeatsPerBar);
        if (fit.bars <= 0)
            return {};
        const double from = stretchFromBpm (regionFrames, sampleRate, fit.leftoverMs, bpm);
        if (! hardStretch (from, bpm))
            return {};
        const auto percent = juce::String (stretchPercent (from, bpm));
        if (teMutant (mutFitWarnWrong))
            return ", far from whole bars (stretch " + percent + " %)";
        return "\nfar off: stretch " + percent + " %";
    }

    juce::String shortName (const juce::String& name)
    {
        return name.length() > 24 ? name.substring (0, 10) + "..." + name.getLastCharacters (10) : name;
    }

    juce::String readout (juce::int64 cropStart, juce::int64 cropEnd, juce::int64 loopStart, juce::int64 loopEnd, juce::int64 length, double sampleRate)
    {
        if (length <= 0 || ! (loopStart >= 0 && loopEnd > loopStart))
            return cropReadout (cropStart, cropEnd, length, sampleRate);
        juce::String t;
        if (cropStart <= 0 && cropEnd >= length)
            t << "Crop: whole take";
        else
            t << "Crop " << timeText (cropStart, sampleRate) << " to " << timeText (cropEnd, sampleRate) << " (" << timeText (cropEnd - cropStart, sampleRate) << ")";
        t << "   Loop " << timeText (loopStart, sampleRate) << " to " << timeText (loopEnd, sampleRate) << " (" << timeText (loopEnd - loopStart, sampleRate) << ")";
        return t;
    }

    juce::String timeText (juce::int64 frames, double sampleRate)
    {
        if (! (sampleRate > 0.0))
            return "-";
        const double s = (double) frames / sampleRate;
        if (s < 60.0)
            return juce::String (s, 3) + " s";
        const int m = (int) (s / 60.0);
        return juce::String (m) + ":" + juce::String (s - 60.0 * m, 3).paddedLeft ('0', 6);
    }

    juce::String cropReadout (juce::int64 start, juce::int64 end, juce::int64 length, double sampleRate)
    {
        if (length <= 0)
            return {};
        if (start <= 0 && end >= length)
            return "Crop: whole take, " + timeText (length, sampleRate);
        return "Crop " + timeText (start, sampleRate) + " to " + timeText (end, sampleRate)
             + ", length " + timeText (end - start, sampleRate) + " (" + juce::String (end - start) + " frames)";
    }

    int resultTone (const HotStepLinkProcessor::TakeEditReport& report)
    {
        return ! report.ok ? toneFailed : report.newName.isEmpty() ? toneNothing : toneMade;
    }

    int resultToneFor (const HotStepLinkProcessor::TakeEditReport& report, const TakeEdit::EditOptions& asked)
    {
        const int tone = resultTone (report);
        if (tone != toneMade || asked.loopRepeats < 1)
            return tone;
        const int level = seamLevel (report.result);
        return level == 1 ? (int) toneSeam : level == 2 ? (int) toneSeamStrong : tone;
    }

    juce::String resultText (const HotStepLinkProcessor::TakeEditReport& report, const TakeEdit::EditOptions& asked)
    {
        if (! report.ok)
            return report.result.error.isNotEmpty() ? report.result.error : juce::String ("The edit failed.");
        if (report.newName.isEmpty())
            return "Nothing was made: a take with this exact edit exists already.";
        if (asked.loopRepeats >= 1)
        {
            juce::String l ("Loop made: " + report.newName);
            const int level = seamLevel (report.result);
            if (level > 0 && teMutant (mutSeamLongWords))
                l << (level == 1 ? ". Ends do not join cleanly (" : ". Ends join badly, the level dips (")
                  << juce::String (report.result.seamCorrelation, 2) << "); try moving a flag.";
            else if (level > 0)
                l << (level == 1 ? ". Seam not clean (" : ". Bad seam, level dips (")
                  << juce::String (report.result.seamCorrelation, 2) << "), move a flag";
            else if (report.result.sampleRate > 0.0)
                l << ", " << asked.loopRepeats << " x "
                  << juce::String ((double) report.result.outSamples / (double) asked.loopRepeats / report.result.sampleRate, 3) << " s";
            return l;
        }
        juce::String t ("Made " + report.newName);
        if (report.result.sampleRate > 0.0)
            t << ", " << juce::String ((double) report.result.outSamples / report.result.sampleRate, 3) << " s";
        if (asked.fitBars && report.result.bars > 0)
            t << ", " << report.result.bars << (report.result.bars == 1 ? " bar, " : " bars, ")
              << (report.result.leftoverMs >= 0.0 ? "+" : "") << juce::String (report.result.leftoverMs, 1) << " ms";
        const auto moved = zeroMoveText (report.result);
        if (moved.isNotEmpty())
            t << ", " << moved;
        return t;
    }

    juce::String resultTipText (const HotStepLinkProcessor::TakeEditReport& report, const TakeEdit::EditOptions& asked)
    {
        if (! report.ok || report.newName.isEmpty() || asked.loopRepeats < 1)
            return {};
        const int level = seamLevel (report.result);
        if (level == 0)
            return {};
        return "Loop made: " + report.newName + (level == 1 ? ". Ends do not join cleanly (" : ". Ends join badly, the level dips (")
                 + juce::String (report.result.seamCorrelation, 2) + "); try moving a flag.";
    }

    juce::String zeroMoveText (const TakeEdit::EditResult& result)
    {
        if (! result.zeroSnapped || ! (result.sampleRate > 0.0) || teMutant (mutZeroMoveHidden))
            return {};
        auto ms = [&result] (juce::int64 frames)
        {
            const double v = (double) frames * 1000.0 / result.sampleRate;
            return (v >= 0.0 ? juce::String ("+") : juce::String()) + juce::String (v, 1) + " ms";
        };
        return "cuts moved: start " + ms (result.zeroMoveStart) + ", end " + ms (result.zeroMoveEnd);
    }
}

//==============================================================================
TakeEditorPanel::TakeEditorPanel()
{
    setOpaque (true);
    titleLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, kBright);
    titleLabel.setMinimumHorizontalScale (1.0f);
    for (auto* l : { &infoLabel, &readoutLabel, &resultLabel })
    {
        l->setFont (juce::FontOptions (11.0f));
        l->setMinimumHorizontalScale (1.0f);
    }
    infoLabel.setColour (juce::Label::textColourId, kDim);
    infoLabel.setFont (juce::FontOptions (10.0f)); // C3b: one header line
    repeatsLabel.setText ("Repeats", juce::dontSendNotification);
    repeatsLabel.setFont (juce::FontOptions (11.0f));
    repeatsLabel.setMinimumHorizontalScale (1.0f);
    repeatsLabel.setColour (juce::Label::textColourId, kDim);
    noteLabel.setFont (juce::FontOptions (10.0f));
    noteLabel.setMinimumHorizontalScale (1.0f); // two rows of words, never squeezed
    noteLabel.setColour (juce::Label::textColourId, kDim);
    snapGridButton.setTooltip ("A dragged crop handle or loop flag jumps from beat to beat of the take's measured tempo. Needs a take with a valid tempo.");
    zeroButton.setTooltip ("Apply crop moves each cut to the nearest zero crossing within 3 ms, so the cut does not click. Done when the take is made; loop points are not moved.");
    snapGridButton.onClick = [this] { snapChanged(); };
    zeroButton.onClick = [this] { snapChanged(); };
    addAndMakeVisible (snapGridButton);
    // v5b R2b: the former check boxes are lit buttons; a click flips the state, onClick follows.
    for (auto* t : { &snapGridButton, &zeroButton, &fitButton, &loopButton, &warpButton, &clickButton })
        t->setClickingTogglesState (true);
    {
        // v5b R2b: TIMING Host BPM readout, REGION row A readouts, the GRID EDIT pad buttons, Cut / Splice.
        for (auto* l : { &hostBpmLabel, &regionStartLabel, &regionEndLabel, &regionLengthLabel, &regionFramesLabel })
        {
            l->setFont (juce::FontOptions (11.0f));
            l->setMinimumHorizontalScale (1.0f);
            l->setJustificationType (juce::Justification::centred);
            l->setColour (juce::Label::textColourId, kText);
            l->setColour (juce::Label::backgroundColourId, kField);
            l->setColour (juce::Label::outlineColourId, kEdge);
            l->setBorderSize ({ 0, 2, 0, 2 });
            addAndMakeVisible (*l);
        }
        hostBpmLabel.setText ("--", juce::dontSendNotification);
        hostBpmLabel.setTooltip ("Host tempo in bpm (-- when the host does not say, e.g. Standalone)");
        regionStartLabel.setTooltip ("Crop start, seconds");
        regionEndLabel.setTooltip ("Crop end, seconds");
        regionLengthLabel.setTooltip ("Crop length, seconds");
        regionFramesLabel.setTooltip ("Crop length, frames");
        autoWarpButton.setTooltip ("Sets the grid to the measured tempo and downbeat and places warp markers on the tracked beats, each pulled to its line of the host (or Fit) tempo. Below medium confidence the markers stay on the grid. One undo step.");
        autoWarpButton.onClick = [this] { autoWarp(); };
        addAndMakeVisible (autoWarpButton);
        pinAddButton.setTooltip ("Pin the selected warp markers: AUTO-WARP and Quantize leave a pinned marker where it is. Pinned markers stay put on AUTO-WARP and Quantize; you can still drag them by hand; Warp to host scales them. Reset markers clears pins. One undo step.");
        pinRemoveButton.setTooltip ("Unpin the selected warp markers. One undo step.");
        pinAddButton.onClick = [this] { setPinSelected (true); };
        pinRemoveButton.onClick = [this] { setPinSelected (false); };
        cutSpliceButton.setTooltip ("Make a new take with the loop region cut out and the two ends joined by an equal power crossfade (Xf, at least 5 ms). This take is not changed.");
        cutSpliceButton.onClick = [this] { cutSplice(); };
        addAndMakeVisible (cutSpliceButton);
        for (auto* b : { &pinAddButton, &pinRemoveButton })
        {
            b->setEnabled (false);
            addAndMakeVisible (*b);
        }
    }
    addAndMakeVisible (zeroButton);
    // Slice 4: the fit row.
    fitButton.setTooltip ("Shows how many whole bars the crop is at the tempo in the field, and what is left over. Apply crop reports the same for the take it makes. Nothing is stretched by this.");
    fitButton.onClick = [this] { fitChanged(); };
    addAndMakeVisible (fitButton);
    tempoField.setFont (juce::FontOptions (12.0f));
    tempoField.setJustificationType (juce::Justification::centred);
    tempoField.setEditable (true, false, false); // one click edits; return or a click elsewhere takes the value
    tempoField.setColour (juce::Label::backgroundColourId, kField);
    tempoField.setColour (juce::Label::outlineColourId, kEdge);
    tempoField.setColour (juce::Label::textColourId, kText);
    tempoField.setColour (juce::Label::backgroundWhenEditingColourId, kField);
    tempoField.setColour (juce::Label::textWhenEditingColourId, kBright);
    tempoField.setColour (juce::Label::outlineWhenEditingColourId, kAccent);
    tempoField.setTooltip ("Tempo for Fit to bars in bpm, 30 to 300. Starts at the host tempo.");
    tempoField.placeholder = TakeEditorMath::noHostTempoText();
    tempoField.setText (TakeEditorMath::fitFieldText (fitBpm), juce::dontSendNotification);
    tempoField.onTextChange = [this] { tempoTyped(); };
    addAndMakeVisible (tempoField);
    hostPill.setClickingTogglesState (false); // the state is hostFollow, set in code
    hostPill.setTooltip ("On: Target BPM follows the host tempo live. Off: the tempo typed in the field is kept. Typing a tempo turns HOST off.");
    hostPill.onClick = [this] { hostPillClicked(); };
    hostPill.setEnabled (false);
    addAndMakeVisible (hostPill);
    warpRatioLabel.setFont (juce::FontOptions (9.0f, juce::Font::bold));
    warpRatioLabel.setJustificationType (juce::Justification::centredLeft);
    warpRatioLabel.setMinimumHorizontalScale (1.0f);
    warpRatioLabel.setColour (juce::Label::textColourId, kDim);
    warpRatioLabel.setTooltip ("Live warp preview: Target BPM / Grid BPM, the stretch the warp applies to the whole take.");
    warpRatioLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (warpRatioLabel);
    barsLabel.setFont (juce::FontOptions (11.0f));
    barsLabel.setMinimumHorizontalScale (1.0f);
    barsLabel.setColour (juce::Label::textColourId, kText);
    stretchButton.setTooltip ("After an Apply crop with Fit to bars on: makes one more take, the new one stretched (pitch kept) to exactly the whole bars it was reported as, at the tempo in the field.");
    stretchButton.onClick = [this] { stretchToFit(); };
    addAndMakeVisible (stretchButton);
    // The playhead readout (Mock-up B): a small right-aligned box in the title row,
    // dim text on a kBg box. It takes no row of the layout.
    playheadValue.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 11.0f, juce::Font::plain));
    playheadValue.setColour (juce::Label::backgroundColourId, kBg);
    playheadValue.setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    playheadValue.setColour (juce::Label::textColourId, kDim);
    playheadValue.setMinimumHorizontalScale (1.0f);
    playheadValue.setInterceptsMouseClicks (false, false);
    playheadValue.setBorderSize (juce::BorderSize<int> (0, 4, 0, 4));
    playheadValue.setJustificationType (juce::Justification::centredRight);
    addChildComponent (playheadValue);
    for (auto* l : { &titleLabel, &infoLabel, &readoutLabel, &resultLabel, &repeatsLabel, &noteLabel, &barsLabel })
    {
        l->setJustificationType (juce::Justification::centredLeft);
        l->setBorderSize (juce::BorderSize<int>());
        l->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (*l);
    }
    closeButton.setTooltip ("Close the take editor. The crop points stay with the take.");
    resetButton.setTooltip ("Put both crop handles back at the ends of the take and clear the loop");
    exportButton.setTooltip ("Make a new take that plays the part between the two loop flags as many times as Repeats says. This take is not changed.");
    exportButton.onClick = [this] { exportLoop(); };
    repeatsBox.onValueChange = [this] { updateExportText(); };
    repeatsBox.setSliderStyle (juce::Slider::IncDecButtons);
    repeatsBox.setIncDecButtonsMode (juce::Slider::incDecButtonsNotDraggable);
    repeatsBox.setRange ((double) TakeEditorMath::kMinRepeats, (double) TakeEditorMath::kMaxRepeats, 1.0);
    repeatsBox.setValue ((double) TakeEditorMath::kDefaultRepeats, juce::dontSendNotification);
    repeatsBox.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 34, 28);
    repeatsBox.setTooltip ("How many times the loop is played in the exported take (1 to 64)");
    addAndMakeVisible (repeatsBox);
    updateExportText();
    cancelButton.setTooltip ("Close and put the crop points back as they were when the editor was opened");
    applyButton.setTooltip ("Make a new take from what is set: the part between the two handles, a warp (rendered in), the grid and the fades or gain. This take is not changed.");
    applyButton.setComponentID ("pink");
    closeButton.onClick = [this] { close (false); };
    cancelButton.onClick = [this] { close (true); };
    resetButton.onClick = [this] { resetCrop(); };
    applyButton.onClick = [this] { sendToTakes(); };
    for (auto* b : { &closeButton, &resetButton, &cancelButton, &applyButton, &exportButton })
        addAndMakeVisible (*b);
    // Audition: the left end of the zoom row.
    playButton.setTooltip ("Play the part between the two loop flags (the whole take while no loop is set). The host transport does not have to run.");
    stopButton.setTooltip ("Stop the audition");
    loopButton.setTooltip ("On: the audition repeats until Stop. Off: it plays once.");
    loopButton.setToggleState (true, juce::dontSendNotification);
    playButton.onClick = [this] { auditionPlay(); };
    stopButton.onClick = [this] { auditionStop(); };
    loopButton.onClick = [this] { if (onAuditionLoop) onAuditionLoop (loopButton.getToggleState()); };
    addAndMakeVisible (playButton);
    addAndMakeVisible (stopButton);
    addAndMakeVisible (loopButton);
    abButton.setClickingTogglesState (true);
    abButton.setTooltip ("A/B (Ctrl+B): lit = B, the untouched take at the same spot, level-matched to the edit. Play turns it back to A.");
    abButton.onClick = [this] { showCompare (abButton.getToggleState()); if (onAuditionCompare) onAuditionCompare (abButton.getToggleState()); };
    addAndMakeVisible (abButton);
    // Phase 2: loop length jump and manual grid resolution, in the middle of the zoom row.
    loopHalfButton.setTooltip ("Halve the loop length; the loop start stays.");
    loopDoubleButton.setTooltip ("Double the loop length; the loop start stays. Off when it would run past the end of the take.");
    gridResBox.setSliderStyle (juce::Slider::IncDecButtons);
    gridResBox.setIncDecButtonsMode (juce::Slider::incDecButtonsNotDraggable);
    gridResBox.setRange ((double) -TakeEditorMath::kMaxResolutionStep, (double) TakeEditorMath::kMaxResolutionStep, 1.0);
    gridResBox.setValue (0.0, juce::dontSendNotification);
    gridResBox.setTextBoxStyle (juce::Slider::TextBoxLeft, true, 30, 28);
    gridResBox.textFromValueFunction = [] (double v)
    {
        const int n = juce::roundToInt (v);
        return n == 0 ? juce::String ("A") : (n > 0 ? "x" : "/") + juce::String (1 << std::abs (n));
    };
    gridResBox.setTooltip ("Grid resolution by hand: A = automatic, x2 x4... = fewer grid lines, /2 /4... = more (down to 1/64 beat); drags snap to the grid drawn");
    gridResBox.onValueChange = [this] { stepResolution (juce::roundToInt (gridResBox.getValue()) - gridResolution); };
    loopHalfButton.onClick = [this] { scaleLoopLength (false); };
    loopDoubleButton.onClick = [this] { scaleLoopLength (true); };
    for (auto* b : { (juce::Component*) &loopHalfButton, (juce::Component*) &loopDoubleButton, (juce::Component*) &gridResBox })
        addAndMakeVisible (*b);
    // Warp (Mock-up B, round 3): the middle of the zoom row, Apply warp at the right end of the bottom row.
    warpButton.setTooltip ("On: Play previews the take with the warp markers applied. Off: the plain take.");
    warpButton.setToggleState (true, juce::dontSendNotification);
    warpButton.onClick = [this] { refreshButtons(); };
    warpHostButton.setTooltip ("Move the warp markers so the whole take plays at the host tempo (the Fit to bars tempo when there is no host).");
    warpHostButton.onClick = [this] { warpToHost(); };
    warpResetButton.setTooltip ("Put every warp marker back where it was placed automatically.");
    warpResetButton.onClick = [this] { resetMarkers(); };
    applyWarpButton.setTooltip ("Make a new take with the warp rendered in (pitch kept), tagged with the tempo it now plays at. Only the part between the two handles (S/E) is kept; audio outside them is left out. This take is not changed.");
    applyWarpButton.setComponentID ("pink");
    applyWarpButton.onClick = [this] { applyWarp(); };
    for (auto* b : { (juce::Button*) &warpButton, (juce::Button*) &warpHostButton, (juce::Button*) &warpResetButton, (juce::Button*) &applyWarpButton })
        addAndMakeVisible (*b);
    // Slicing (slice 4c): the SLICE toggle puts the warp lane in slice mode (click adds a marker,
    // drag moves it, Alt + click removes it), Sens filters the detected onsets, Export slices
    // writes one file per slice (new takes, or the WAV files only).
    sliceButton.setClickingTogglesState (true);
    sliceButton.setTooltip ("Slice mode: the warp lane places slice markers. Click adds one, drag moves it, Alt + click removes it. The markers start from the transients found in the take.");
    sliceButton.onClick = [this] { sliceModeChanged(); };
    sliceSensBox.setSliderStyle (juce::Slider::LinearBar);
    sliceSensBox.setRange (0.0, 100.0, 1.0);
    sliceSensBox.setValue (SliceMarkers::kDefaultSens * 100.0, juce::dontSendNotification);
    sliceSensBox.setTextValueSuffix ("% sens");
    sliceSensBox.setTextBoxIsEditable (true);
    sliceSensBox.setColour (juce::Slider::trackColourId, juce::Colours::transparentBlack);
    sliceSensBox.setTooltip ("Slice sensitivity: more of the detected transients become markers as it goes up. Markers you placed or moved stay.");
    sliceSensBox.onDragStart = [this] { beginGesture(); };
    sliceSensBox.onDragEnd = [this] { endGesture(); };
    sliceSensBox.onValueChange = [this] { setSliceSens (sliceSensBox.getValue() / 100.0); };
    sliceBeatButton.setTooltip ("Slice on the beat grid: replaces the slice markers with a pinned marker on every beat line of the take's grid (the hand grid if set, else the measured one). One undo step.");
    sliceBarButton.setTooltip ("Slice on the beat grid: replaces the slice markers with a pinned marker on every bar line (every 4th beat from the downbeat). One undo step.");
    sliceBeatButton.onClick = [this] { sliceByGrid (1.0); };
    sliceBarButton.onClick = [this] { sliceByGrid ((double) TakeEditorMath::kBeatsPerBar); };
    sliceWavButton.setClickingTogglesState (true);
    sliceWavButton.setTooltip ("On: write the slice files only (next to the derived takes) and do not list them as takes. Off: list every slice as a new take.");
    sliceExportButton.setTooltip ("Make one file per slice from the take's slice markers, with the take's gain and reverse and a 2 ms fade at both ends of each.");
    sliceExportButton.setComponentID ("pink");
    sliceExportButton.onClick = [this] { exportSlices(); };
    for (auto* b : { (juce::Component*) &sliceButton, (juce::Component*) &sliceSensBox, (juce::Component*) &sliceBeatButton, (juce::Component*) &sliceBarButton,
                     (juce::Component*) &sliceWavButton, (juce::Component*) &sliceExportButton })
        addAndMakeVisible (*b);
    // R3: marker selection and quantize (their own row under the warp row).
    warpSelLoopButton.setTooltip ("Select every warp marker inside the loop. Click a marker to select it, Shift + click to add or remove one, drag a box in the marker lane to select several.");
    warpSelLoopButton.onClick = [this] { selectWarpInLoop(); };
    for (int c = 0; c < TakeEditorMath::quantizeChoiceCount(); ++c)
        quantizeBox.addItem (TakeEditorMath::quantizeChoiceName (c), c + 1);
    quantizeBox.setSelectedItemIndex (TakeEditorMath::kQuantizeDefaultChoice, juce::dontSendNotification);
    quantizeBox.setTooltip ("Quantize grid: the note value the selected markers move to, on the take's grid (as edited in the Grid row)");
    // Round C1 (v5b deviation): no +/- steppers; the box keeps drag and type.
    quantizeStrengthBox.setSliderStyle (juce::Slider::LinearBar);
    quantizeStrengthBox.setRange (0.0, 100.0, 5.0);
    quantizeStrengthBox.setValue (100.0, juce::dontSendNotification);
    quantizeStrengthBox.setTextValueSuffix ("%");
    quantizeStrengthBox.setTextBoxIsEditable (true);
    quantizeStrengthBox.setColour (juce::Slider::trackColourId, juce::Colours::transparentBlack);
    quantizeStrengthBox.setTooltip ("Quantize strength: 100 % puts the markers exactly on the grid, 50 % half way, 0 % leaves them");
    quantizeButton.setTooltip ("Move the selected warp markers to the nearest grid line (each stays between its neighbours)");
    quantizeButton.onClick = [this] { quantizeSelected(); };
    for (auto* b : { (juce::Component*) &warpSelLoopButton, (juce::Component*) &quantizeBox, (juce::Component*) &quantizeStrengthBox, (juce::Component*) &quantizeButton })
        addAndMakeVisible (*b);
    // The quantize row words: "To" before the note value, "Strength" before the percent (tooltips name them in full).
    for (auto* l : { &quantizeToLabel, &quantizeStrengthLabel })
    {
        l->setFont (juce::FontOptions (12.0f));
        l->setColour (juce::Label::textColourId, kDim);
        l->setJustificationType (juce::Justification::centredRight);
        l->setBorderSize ({ 0, 0, 0, 2 });
        addAndMakeVisible (*l);
    }
    quantizeToLabel.setText ("To", juce::dontSendNotification);
    quantizeToLabel.setTooltip ("Quantize to: the note value the selected markers move to");
    quantizeStrengthLabel.setText ("Strength", juce::dontSendNotification);
    quantizeStrengthLabel.setTooltip ("Strength: how far the markers move toward the grid");
    // F1: the level row. Every change is one undo step and goes to the processor (writeEdit).
    {
        struct L { juce::Label* label; const char* text; const char* tip; };
        for (const auto& l : { L { &fadeInLabel, "In", "Fade in (ms): a sine fade at the start of the crop" },
                               L { &fadeOutLabel, "Out", "Fade out (ms): a sine fade at the end of the crop" },
                               L { &xfadeLabel, "Xf", "Loop crossfade (ms): an equal power crossfade at the loop seam" },
                               L { &gainLabel, "Gain", "Gain (dB) on the whole take" } })
        {
            l.label->setText (l.text, juce::dontSendNotification);
            l.label->setTooltip (l.tip);
            l.label->setFont (juce::FontOptions (12.0f));
            l.label->setColour (juce::Label::textColourId, kDim);
            l.label->setJustificationType (juce::Justification::centredRight);
            l.label->setBorderSize ({ 0, 0, 0, 2 });
            addAndMakeVisible (*l.label);
        }
        struct B { juce::Slider* box; double lo, hi, step; const char* tip; double TakeEdit::EditData::* field; };
        for (const auto& b : { B { &fadeInBox, 0.0, TakeEdit::kMaxUserFadeMs, 1.0, "Fade in, ms (0 to 2000)", &TakeEdit::EditData::fadeInMs },
                               B { &fadeOutBox, 0.0, TakeEdit::kMaxUserFadeMs, 1.0, "Fade out, ms (0 to 2000)", &TakeEdit::EditData::fadeOutMs },
                               B { &xfadeBox, 0.0, TakeEdit::kMaxLoopXfadeMs, 1.0, "Loop crossfade, ms (0 to 500)", &TakeEdit::EditData::loopXfadeMs },
                               B { &gainBox, TakeEdit::kMinGainDb, TakeEdit::kMaxGainDb, 0.1, "Gain, dB (-24 to +24)", &TakeEdit::EditData::gainDb } })
        {
            // F1 polish: a readable value box with the unit and stacked - / + buttons, as
            // Warp res; no thumb over the text. Typing a number works too.
            b.box->setSliderStyle (juce::Slider::IncDecButtons);
            b.box->setIncDecButtonsMode (juce::Slider::incDecButtonsNotDraggable);
            b.box->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 46, 28);
            b.box->setRange (b.lo, b.hi, b.step);
            const bool isGain = b.box == &gainBox;
            b.box->textFromValueFunction = [isGain] (double v)
            {
                return isGain ? (v > 0.0 ? "+" : "") + juce::String (v, 1) : juce::String (juce::roundToInt (v)); // F4c: unit in the caption
            };
            b.box->valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("+-.0123456789").getDoubleValue(); };
            b.box->updateText();
            b.box->setValue (0.0, juce::dontSendNotification);
            b.box->setTooltip (b.tip);
            b.box->setDoubleClickReturnValue (true, 0.0);
            auto* box = b.box;
            const auto field = b.field;
            b.box->onValueChange = [this, box, field] { setLevelField (field, box->getValue()); };
            addAndMakeVisible (*b.box);
        }
        normalizeButton.setTooltip ("Set the gain so the peak of the cropped take is -1 dBFS");
        normalizeButton.onClick = [this] { normalizeGain(); };
        addAndMakeVisible (normalizeButton);
        reverseButton.setClickingTogglesState (false);
        reverseButton.setTooltip ("Reverse: play the cropped take backwards (audition, Apply crop and Export loop)");
        reverseButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a6ea5));
        reverseButton.onClick = [this] { setReverse (! take.edit.reverse); };
        addAndMakeVisible (reverseButton);
        peakLabel.setFont (juce::FontOptions (12.0f));
        peakLabel.setColour (juce::Label::textColourId, kDim);
        peakLabel.setTooltip ("Peak of the cropped take after the gain, dBFS");
        addAndMakeVisible (peakLabel);
    }
    // R1b beatgrid editing: the grid row (Set 1, nudge, bpm, half and double, Reset grid).
    gridLabel.setText ("Grid", juce::dontSendNotification);
    gridLabel.setFont (juce::FontOptions (12.0f));
    gridLabel.setColour (juce::Label::textColourId, kDim);
    addAndMakeVisible (gridLabel);
    gridBpmField.setFont (juce::FontOptions (12.0f));
    gridBpmField.setJustificationType (juce::Justification::centred);
    gridBpmField.setEditable (true, false, false);
    gridBpmField.owner = this;
    gridBpmField.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    gridBpmField.setColour (juce::Label::backgroundColourId, kField);
    gridBpmField.setColour (juce::Label::outlineColourId, kEdge);
    gridBpmField.setColour (juce::Label::textColourId, kText);
    gridBpmField.setColour (juce::Label::backgroundWhenEditingColourId, kField);
    gridBpmField.setColour (juce::Label::textWhenEditingColourId, kBright);
    gridBpmField.setColour (juce::Label::outlineWhenEditingColourId, kAccent);
    gridBpmField.setTooltip ("Grid tempo in bpm (30 to 300). Type a value; the downbeat stays. Not the Fit to bars tempo.");
    gridBpmField.onTextChange = [this] { gridBpmTyped(); };
    addAndMakeVisible (gridBpmField);
    gridSetButton.setTooltip ("Set 1: put the downbeat at the playhead, or at the last click on the ruler or waveform. Alt + click on the ruler does it there.");
    gridBpmUnit.setText ("BPM", juce::dontSendNotification);
    gridBpmUnit.setFont (juce::FontOptions (11.0f));
    gridBpmUnit.setJustificationType (juce::Justification::centredLeft);
    gridBpmUnit.setColour (juce::Label::textColourId, kText);
    gridBpmUnit.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (gridBpmUnit);
    for (auto* l : { &tempoUnit, &gridResLabel })
    {
        l->setFont (juce::FontOptions (11.0f));
        l->setColour (juce::Label::textColourId, kText);
        l->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (*l);
    }
    tempoUnit.setText ("BPM", juce::dontSendNotification);
    tempoUnit.setJustificationType (juce::Justification::centredLeft);
    gridResLabel.setText ("Warp res", juce::dontSendNotification);
    gridResLabel.setTooltip ("Warp resolution: the grid step markers snap to and quantize on");
    gridResLabel.setJustificationType (juce::Justification::centredRight);
    gridEarlierButton.setTooltip ("Nudge: shift the grid 1 ms earlier (Shift: 10 ms). Ctrl + drag on the ruler drags the grid.");
    gridLaterButton.setTooltip ("Nudge: shift the grid 1 ms later (Shift: 10 ms). Ctrl + drag on the ruler drags the grid.");
    gridHalfButton.setTooltip ("Grid /2: half the grid tempo (not the loop length)");
    gridDoubleButton.setTooltip ("Grid x2: double the grid tempo (not the loop length)");
    gridResetButton.setTooltip ("Back to the detected grid");
    auto shiftDown = [] { return juce::ModifierKeys::getCurrentModifiers().isShiftDown(); };
    gridSetButton.onClick = [this] { setGridDownbeat (gridSetFrame()); };
    gridEarlierButton.onClick = [this, shiftDown] { applyGridEdit (TakeEditorMath::gridShifted (take.grid, -(shiftDown() ? TakeEditorMath::kGridNudgeShiftSec : TakeEditorMath::kGridNudgeSec))); };
    gridLaterButton.onClick = [this, shiftDown] { applyGridEdit (TakeEditorMath::gridShifted (take.grid, shiftDown() ? TakeEditorMath::kGridNudgeShiftSec : TakeEditorMath::kGridNudgeSec)); };
    gridHalfButton.onClick = [this] { applyGridEdit (TakeEditorMath::gridScaled (take.grid, 0.5)); };
    gridDoubleButton.onClick = [this] { applyGridEdit (TakeEditorMath::gridScaled (take.grid, 2.0)); };
    gridResetButton.onClick = [this] { resetGrid(); };
    addAndMakeVisible (clickButton);
    clickButton.setTooltip ("Metronome on the audition, on the grid beats (never in a render)");
    clickButton.onClick = [this] { sendClick(); };
    for (auto* b : { &gridSetButton, &gridEarlierButton, &gridLaterButton,
                     &gridHalfButton, &gridDoubleButton, &gridResetButton })
        addAndMakeVisible (*b);
    // readouts2: the grid offset since Set 1 / Reset grid / open, and the warp marker line.
    for (auto* l : { &gridOffsetLabel, &warpInfoLabel })
    {
        l->setFont (juce::FontOptions (11.0f));
        l->setColour (juce::Label::textColourId, kText);
        l->setInterceptsMouseClicks (false, false);
        l->setBorderSize ({ 0, 2, 0, 2 });
        addAndMakeVisible (*l);
    }
    gridOffsetLabel.setJustificationType (juce::Justification::centredLeft);
    gridOffsetLabel.setTooltip ("Grid offset from the first-beat position set by Set 1, Reset grid or opening the take");
    warpInfoLabel.setJustificationType (juce::Justification::centredLeft);
    // Horizontal zoom: -, +, Fit at the right of the scroll bar row. Not persisted.
    zoomOutButton.setTooltip ("Zoom out (the mouse wheel over the waveform zooms about the pointer; Shift + wheel scrolls)");
    zoomInButton.setTooltip ("Zoom in (the mouse wheel over the waveform zooms about the pointer; Shift + wheel scrolls)");
    zoomFitButton.setTooltip ("Show the whole take");
    zoomOutButton.onClick = [this] { zoomBy (1.0 / (1.25 * 1.25), 0.5 * waveArea.getWidth()); };
    zoomInButton.onClick = [this] { zoomBy (1.25 * 1.25, 0.5 * waveArea.getWidth()); };
    zoomFitButton.onClick = [this] { zoom = 1.0; viewStart = 0; zoomChanged(); };
    zoomLoopButton.setTooltip ("Zoom to the loop (or the crop when there is no loop)");
    zoomLoopButton.onClick = [this] { zoomToLoop(); };
    for (auto* b : { &zoomOutButton, &zoomInButton, &zoomFitButton, &zoomLoopButton })
        addAndMakeVisible (*b);
    zoomOutButton.setComponentID ("zoomglyph"); // R40: glyph in kText at full alpha, state on the body
    zoomInButton.setComponentID ("zoomglyph");
    scrollBar.setAutoHide (false);
    scrollBar.addListener (this);
    addChildComponent (scrollBar);
    // R4: undo and redo, at the right of the title row next to Close.
    undoButton.setTooltip ("Undo the last edit (Ctrl+Z)");
    redoButton.setTooltip ("Redo (Ctrl+Y or Ctrl+Shift+Z)");
    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);
#if defined (HSLINK_TEST_HOOKS)
    const bool noFocusGrab = testNoFocusGrab.load();
#else
    const bool noFocusGrab = false;
#endif
    setWantsKeyboardFocus (! noFocusGrab); // teeth NO_FOCUS_GRAB: the panel takes no focus at all
    addMouseListener (&focusGrabber, true);
    styleLcdValues();
    zoomChanged();
    refreshButtons();
    refreshAudition();
}

// Round C2: value text in the v5b LCD colours; the well itself is painted behind the
// component (paintLayoutFrame), so the components draw no box of their own.
void TakeEditorPanel::styleLcdValues()
{
    const juce::Colour ink (0xffe8d5ff), clear = juce::Colours::transparentBlack;
    for (juce::Label* l : { (juce::Label*) &gridBpmField, &gridOffsetLabel, &hostBpmLabel, (juce::Label*) &tempoField, &peakLabel,
                            &regionStartLabel, &regionEndLabel, &regionLengthLabel, &regionFramesLabel })
    {
        l->setColour (juce::Label::backgroundColourId, clear);
        l->setColour (juce::Label::outlineColourId, clear);
        l->setColour (juce::Label::textColourId, ink);
        l->setJustificationType (juce::Justification::centredRight);
        l->setMinimumHorizontalScale (1.0f);
    }
    for (juce::Slider* sl : std::initializer_list<juce::Slider*> { &fadeInBox, &fadeOutBox, &xfadeBox, &gainBox, &gridResBox, &quantizeStrengthBox, &repeatsBox, &sliceSensBox })
    {
        sl->setColour (juce::Slider::textBoxBackgroundColourId, clear);
        sl->setColour (juce::Slider::textBoxOutlineColourId, clear);
        sl->setColour (juce::Slider::textBoxTextColourId, ink);
    }
    quantizeBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff070a14));
    quantizeBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff05070c));
    quantizeBox.setColour (juce::ComboBox::textColourId, ink);
}

//==============================================================================
// R4 undo
#if defined (HSLINK_TEST_HOOKS)
std::atomic<bool> TakeEditorPanel::testNormOff { false }, TakeEditorPanel::testLevelNotInUndo { false }, TakeEditorPanel::testOldLevelLayout { false };
std::atomic<int> TakeEditorPanel::testSliceMutant { 0 };
static int sliceMutant() { return TakeEditorPanel::testSliceMutant.load(); }
#else
static constexpr int sliceMutant() { return 0; }
#endif

bool TakeEditorPanel::UndoSnapshot::sameEdit (const UndoSnapshot& o) const
{
    if (! SliceMarkers::sameState (slices, o.slices))
        return false;
    if (cropStart != o.cropStart || cropEnd != o.cropEnd || loopStart != o.loopStart || loopEnd != o.loopEnd
        || gridEdit != o.gridEdit || markersEdited != o.markersEdited || warpTagBpm != o.warpTagBpm
        || markers.size() != o.markers.size()
        || fadeInMs != o.fadeInMs || fadeOutMs != o.fadeOutMs || loopXfadeMs != o.loopXfadeMs || gainDb != o.gainDb
        || reverse != o.reverse)
        return false;
    for (std::size_t i = 0; i < markers.size(); ++i)
        if (markers[i].srcFrame != o.markers[i].srcFrame || markers[i].dstFrame != o.markers[i].dstFrame
            || markers[i].pinned != o.markers[i].pinned)
            return false;
    return true;
}

TakeEditorPanel::UndoSnapshot TakeEditorPanel::takeSnapshot() const
{
    ensureWarp();
    UndoSnapshot s;
    s.cropStart = cropStart;
    s.cropEnd = cropEnd;
    s.loopStart = loopStart;
    s.loopEnd = loopEnd;
    s.gridEdit = take.gridEdit;
    s.markers = warpMarkers;
    s.markersEdited = markersEdited;
    s.warpTagBpm = warpTagBpm;
    s.fadeInMs = take.edit.fadeInMs;
    s.fadeOutMs = take.edit.fadeOutMs;
    s.loopXfadeMs = take.edit.loopXfadeMs;
    s.gainDb = take.edit.gainDb;
    s.reverse = take.edit.reverse;
    if (sliceMutant() != 1)
        s.slices = slices;
    return s;
}

void TakeEditorPanel::beginGesture()
{
    if (restoring || ! opened)
        return;
    if (! autoWarpOpening)
        autoWarpPending = false; // the user got there first: no automatic warp over their edit
    gestureBefore = takeSnapshot();
    gestureOpen = true;
}

void TakeEditorPanel::endGesture()
{
    if (! gestureOpen)
        return;
    gestureOpen = false;
    if (! opened || gestureBefore.sameEdit (takeSnapshot()))
        return; // a still click, or an edit that changed nothing: no step
    undoStack.push_back (std::move (gestureBefore));
    if ((int) undoStack.size() > kUndoCap)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
    storeWarp();
    storeSlices();
    refreshButtons();
}

void TakeEditorPanel::storeWarp()
{
    if (! onSetWarp || ! opened)
        return;
    const bool any = markersEdited || warpTagBpm > 0.0 || WarpMarkers::movedCount (warpMarkers) > 0;
    onSetWarp (take.temp, any ? warpMarkers : std::vector<WarpMarkers::Marker> {}, any && markersEdited, any ? warpTagBpm : 0.0);
}

std::string TakeEditorPanel::slicesTextOf (const SliceMarkers::State& st) const
{
    return SliceMarkers::sameState (st, SliceMarkers::State {}) ? std::string() : SliceMarkers::encode (st);
}

void TakeEditorPanel::storeSlices()
{
    if (! onSetSlices || ! opened || sliceMutant() == 2)
        return;
    onSetSlices (take.temp, slicesTextOf (slices));
}

void TakeEditorPanel::clearHistory()
{
    undoStack.clear();
    redoStack.clear();
    gestureOpen = false;
}

void TakeEditorPanel::saveHistory (bool cancelled)
{
    endGesture();
    if (! take.temp.existsAsFile())
    {
        histories.erase (historyKey (take.temp)); // a deleted take keeps nothing
        return;
    }
    auto& h = histories[historyKey (take.temp)];
    if (cancelled)
        h = openedHistory; // Cancel undoes the visit, its steps go with it
    else
    {
        h.undo = undoStack;
        h.redo = redoStack;
    }
    h.used = ++historyClock;
    if (h.undo.empty() && h.redo.empty())
        histories.erase (historyKey (take.temp));
    while ((int) histories.size() > kHistoryTakes)
    {
        auto oldest = histories.begin();
        for (auto it = histories.begin(); it != histories.end(); ++it)
            if (it->second.used < oldest->second.used)
                oldest = it;
        histories.erase (oldest);
    }
}

void TakeEditorPanel::loadHistory()
{
    clearHistory();
    openedHistory = {};
#if defined (HSLINK_TEST_HOOKS)
    if (testUndoClearedOnOpen.load())
        return;
#endif
    const auto it = histories.find (historyKey (take.temp));
    if (it == histories.end())
        return;
    openedHistory = it->second;
    undoStack = it->second.undo;
    redoStack = it->second.redo;
}

void TakeEditorPanel::forgetHistory (const juce::File& takeFile)
{
    histories.erase (historyKey (takeFile));
    if (opened && take.temp == takeFile)
    {
        clearHistory();
        openedHistory = {};
        refreshButtons();
    }
}

void TakeEditorPanel::restoreSnapshot (const UndoSnapshot& s)
{
    restoring = true;
    cropStart = s.cropStart;
    cropEnd = s.cropEnd;
    loopStart = s.loopStart;
    loopEnd = s.loopEnd;
    if (s.gridEdit != take.gridEdit && ! TakeEditorMath::teMutant (TakeEditorMath::mutUndoSkipsGrid))
        storeGridEdit (s.gridEdit); // stores it on the take (onSetGrid) and redraws
    warpMarkers = s.markers; // after the grid: the grid change may have placed them again
    warpBuilt = ! warpMarkers.empty();
    markersEdited = s.markersEdited;
    warpTagBpm = s.warpTagBpm;
#if defined (HSLINK_TEST_HOOKS)
    const bool levelNotInUndo = testLevelNotInUndo.load();
#else
    const bool levelNotInUndo = false;
#endif
    if (! levelNotInUndo)
    {
        take.edit.fadeInMs = s.fadeInMs;
        take.edit.fadeOutMs = s.fadeOutMs;
        take.edit.loopXfadeMs = s.loopXfadeMs;
        take.edit.gainDb = s.gainDb;
        take.edit.reverse = s.reverse;
    }
    syncLevelBoxes();
    gridBpmField.setText (TakeEditorMath::gridBpmText (take.grid.bpm), juce::dontSendNotification);
    if (! waiting)
        resultHeld = false;
    slices = s.slices;
    sliceSensBox.setValue (slices.sens * 100.0, juce::dontSendNotification);
    writeEdit();
    storeWarp();
    storeSlices();
    refreshTexts();
    refreshButtons();
    repaint();
    restoring = false;
    sendAuditionWarp(); // live warp: an undo/redo of the markers is heard at once
}

bool TakeEditorPanel::undo()
{
    endGesture(); // a drag still open is a step of its own first
    if (! opened || waiting || undoStack.empty() || dragging != TakeEditorMath::handleNone || warpDrag >= 0)
        return false;
    redoStack.push_back (takeSnapshot());
    const auto s = undoStack.back();
    undoStack.pop_back();
    restoreSnapshot (s);
    return true;
}

bool TakeEditorPanel::redo()
{
    endGesture();
    if (! opened || waiting || redoStack.empty() || dragging != TakeEditorMath::handleNone || warpDrag >= 0)
        return false;
    undoStack.push_back (takeSnapshot());
    const auto s = redoStack.back();
    redoStack.pop_back();
    restoreSnapshot (s);
    return true;
}

bool TakeEditorPanel::keyPressed (const juce::KeyPress& k)
{
    const auto m = k.getModifiers();
    if (! m.isCommandDown() || m.isAltDown())
        return false;
    int c = k.getKeyCode();
    // Real Windows input: with Ctrl held JUCE delivers the control character (Ctrl+Z = 0x1A),
    // not 'Z'. Map Ctrl+A..Ctrl+Z control codes back to their letters.
#if defined (HSLINK_TEST_HOOKS)
    const bool noCtrlCharMap = testNoCtrlCharMap.load();
#else
    const bool noCtrlCharMap = false;
#endif
    if (c >= 1 && c <= 26 && ! noCtrlCharMap)
        c += 'A' - 1;
    if (c == 'Z' || c == 'z')
    {
        if (m.isShiftDown())
            redo();
        else
            undo();
        return true;
    }
    if ((c == 'Y' || c == 'y') && ! m.isShiftDown())
    {
        redo();
        return true;
    }
#if defined (HSLINK_TEST_HOOKS)
    const bool abKeyOff = abMutantForTest.load() == 1;
#else
    const bool abKeyOff = false;
#endif
    if ((c == 'B' || c == 'b') && ! m.isShiftDown() && ! abKeyOff)
    {
        toggleCompare();
        return true;
    }
    return false;
}

#if defined (HSLINK_TEST_HOOKS)
void TakeEditorPanel::loopBodyDragForTest (juce::int64 pressFrame, juce::int64 nowFrame)
{
    if (! hasLoop())
        return;
    endGesture();
    beginGesture();
    dragging = TakeEditorMath::handleStart;
    dragLoop = loopBodyDrag = true;
    loopBodyOffset = pressFrame - loopStart;
    loopBodyFrom = loopStart;
    grabOffset = 0.0;
    loopBodyMoveTo (nowFrame);
    releaseDrag();
}
#endif

double TakeEditorPanel::warpTargetBpm() const
{
    // HOST on: the host tempo, live. HOST off: the tempo in the field; the host tempo only while none is set.
    const double host = hostTempoNow();
    if (hostFollow && host > 0.0)
        return host;
    const double typed = TakeEditorMath::fitTempo (fitBpm);
    return typed > 0.0 ? typed : host;
}

void TakeEditorPanel::warpToHost()
{
    ensureWarp();
    const double hostBpm = onWarpHostBpm ? TakeEditorMath::fitTempoFromHost (onWarpHostBpm()) : 0.0;
    if (opened && ! (hostBpm > 0.0))
    {
        // B1: no host tempo (Standalone, or the host did not say): leave the markers alone and say why.
        warpHostNote = "No host tempo: Warp to host needs a DAW";
        syncFooterLine();
        repaint();
        return;
    }
    warpHostNote = {};
    syncFooterLine();
    const double to = hostBpm; // Warp to host always goes to the host tempo, whatever the HOST pill says
    if (! opened || waiting || warpMarkers.size() < 2 || ! (to > 0.0) || ! gridIsUsable())
        return;
    const Step step (*this);
    warpMarkers = WarpMarkers::scaleToTempo (warpMarkers, take.grid.bpm, to);
    warpTagBpm = to;
    gridResBox.setValue ((double) gridResolution, juce::dontSendNotification);
    refreshButtons();
    repaint();
    sendAuditionWarp();
}

void TakeEditorPanel::maybeAutoWarpOnOpen()
{
    // Waits until the take's length (header) and its measurement are both in; either may
    // come last. Below medium confidence the take stays Raw, as AUTO-WARP itself does.
    if (! autoWarpPending || ! opened || waiting || length <= 0 || ! (sampleRate > 0.0))
        return;
    // No fire-time look at warpBuilt: the editor builds grid markers of its own while it
    // draws, which says nothing about the user. Pending is set only for a take that opened
    // with no warp of its own and cleared by the first user gesture (beginGesture).
    bool certain = take.tempo.level >= TempoMeasure::Level::medium && TakeEdit::gridUsable (take.tempo.bpm, take.tempo.downbeatSec);
#if defined (HSLINK_TEST_HOOKS)
    if (testAutoOpenNoGate.load())
        certain = true; // teeth: no confidence gate
#endif
    if (! certain)
        return; // not measured yet, or too unsure: stay pending, markers untouched
    autoWarpPending = false;
    ++autoWarpOpenCalls;
    autoWarpOpening = true;
    autoWarp();
    autoWarpOpening = false;
}

int TakeEditorPanel::autoWarp()
{
    // F1: the grid from the take's measurement (bpm + downbeat, only at level medium or
    // up, the measuredCertain gate), then warp markers on the beats tracked from its
    // onsets, each pulled to its line of the target tempo. One Step: one undo entry.
    if (! opened || waiting || length <= 0 || ! (sampleRate > 0.0))
        return 0;
    const auto& r = take.tempo;
    const Step step (*this);
    ensureWarp();
    const auto pinnedBefore = warpMarkers; // F3: pinned markers survive the new placement
    const bool hasPins = WarpMarkers::pinnedCount (pinnedBefore) > 0;
    AutoWarpInfo info;
    info.level = (int) r.level;
    info.confidence = r.confidence;
    const bool certain = r.level >= TempoMeasure::Level::medium && TakeEdit::gridUsable (r.bpm, r.downbeatSec);
    // A tempo the take is known by from outside (file name, the asked generator tempo) anchors the octave
    // and the 3:2 choice: a measurement that is not that tempo or an octave of it is not taken as the grid.
    // The Target BPM never enters here: it only places the markers, below.
    const double fileBpm = take.fileBpm > 0.0 && TakeEdit::gridUsable (take.fileBpm, 0.0) ? take.fileBpm : 0.0;
    bool anchored = false;
    double useBpm = r.bpm, useDownbeat = r.downbeatSec, useSnapped = r.downbeatSnappedSec;
    if (certain && fileBpm > 0.0)
    {
        const double ratio = r.bpm / fileBpm;
        const double oct = std::round (std::log2 (ratio));
        const double octRatio = ratio / std::pow (2.0, oct);
        const bool octaveOfFile = std::abs (octRatio - 1.0) <= TempoMeasure::kHintOctaveTol;
        // 3:2, 4:3 and their inverses at any octave (folded into 1..2): the false locks of a swung or triplet pulse
        const double folded = ratio / std::pow (2.0, std::floor (std::log2 (ratio)));
        const bool metrical = std::abs (folded / 1.5 - 1.0) <= TempoMeasure::kHintOctaveTol || std::abs (folded / (4.0 / 3.0) - 1.0) <= TempoMeasure::kHintOctaveTol;
        if (octaveOfFile && oct == 0.0)
        {
            // agrees with the file tempo: the measurement is the more exact figure, as before
        }
        else if (octaveOfFile)
        {
            anchored = true; // an octave of the file tempo: the file tempo's octave, the measured downbeat stands
            useBpm = fileBpm;
        }
        else if (metrical || r.level < TempoMeasure::Level::high)
        {
            anchored = true; // 3:2 or another tempo that is not the file's, not certain enough to replace it
            useBpm = fileBpm;
            useDownbeat = useSnapped = take.grid.downbeatSec >= 0.0 ? take.grid.downbeatSec : 0.0;
        }
    }
    info.fileBpm = fileBpm;
    info.measuredBpm = r.bpm;
    info.anchored = anchored;
    std::vector<double> beats;
    if (certain)
    {
        TakeEdit::GridEdit e;
        e.set = true;
        e.bpm = useBpm;
        e.downbeatSec = useDownbeat;
        // Anchored on the file tempo: the grid already at that tempo is left as it is (no stored copy of a guess).
        const bool leaveGrid = anchored && take.grid.bpm > 0.0 && std::abs (take.grid.bpm / useBpm - 1.0) <= 0.005;
        if (! leaveGrid && e != take.gridEdit)
            storeGridEdit (e);
        std::vector<double> on, st;
        on.reserve (r.topOnsets.size());
        st.reserve (r.topOnsets.size());
        for (const auto& o : r.topOnsets)
        {
            on.push_back (o.sec);
            st.push_back (o.strength);
        }
        if (! on.empty())
            beats = WarpMarkers::trackBeats (on, st, useBpm, useSnapped, (double) length / sampleRate);
    }
    info.bpm = take.grid.bpm;
    info.downbeatSec = take.grid.downbeatSec;
    const double target = warpTargetBpm();
    info.hostBpm = target > 0.0 ? target : take.grid.bpm;
    info.beats = (int) beats.size();
    auto m = WarpMarkers::autoPlaceFromBeats (length, sampleRate, beats, info.hostBpm, (double) r.level, TempoResolve::kDownbeatConfidence);
    warpHostNote = {};
    syncFooterLine();
    if (m.size() > 2)
    {
        warpMarkers = WarpMarkers::keepPinned (pinnedBefore, m);
        warpBuilt = true;
        markersEdited = true;
        warpTagBpm = info.hostBpm;
        info.markers = (int) warpMarkers.size();
    }
    else
    {
        // Raw: no certain beats, the markers go back to the grid's bar starts.
        warpBuilt = false;
        markersEdited = false;
        warpTagBpm = 0.0;
        ensureWarp();
        if (hasPins)
        {
            warpMarkers = WarpMarkers::keepPinned (pinnedBefore, warpMarkers);
            warpBuilt = true;
            markersEdited = true;
        }
    }
    if (! autoWarpOpening)
    {
        // Never a silent no-op: say on screen what AUTO-WARP did, in the status line.
        const auto pct = juce::String ((int) std::lround (r.confidence * 100.0)) + "%";
        if (info.markers == 0)
            setResult (certain ? "AUTO-WARP: no beats tracked at " + juce::String (info.bpm, 2) + " bpm, markers stay on the grid"
                               : "AUTO-WARP: tempo confidence " + pct + " is too low, markers stay on the grid",
                       toneNothing);
        else if (anchored)
            setResult ("AUTO-WARP kept " + juce::String (info.bpm, 2) + " bpm (file), the measured " + juce::String (r.bpm, 2) + " bpm disagreed", toneHint);
    }
    lastAutoWarp = info;
    refreshButtons();
    repaint();
    sendAuditionWarp(); // one send for the whole AUTO-WARP, either branch
    return info.markers;
}

void TakeEditorPanel::resetMarkers()
{
    if (! opened)
        return;
    const Step step (*this);
    warpBuilt = false;
    markersEdited = false;
    warpTagBpm = 0.0;
    warpHostNote = {};
    syncFooterLine();
    ensureWarp();
    refreshButtons();
    repaint();
    sendAuditionWarp();
}

void TakeEditorPanel::gridChanged (const TakeEditorMath::Grid& before)
{
    // Warp markers still on their auto places follow the new bar starts; markers moved,
    // added or removed by hand stay (Reset markers then places them on this grid).
    if ((before.bpm != take.grid.bpm || before.downbeatSec != take.grid.downbeatSec)
        && ! TakeEditorMath::teMutant (TakeEditorMath::mutGridMarkersStale)
        && (TakeEditorMath::teMutant (TakeEditorMath::mutGridDropsHand)
            || (! markersEdited && WarpMarkers::movedCount (warpMarkers) == 0)))
    {
        warpBuilt = false;
        warpMarkers.clear();
        warpTagBpm = 0.0;
        ensureWarp();
    }
    gridBpmField.setText (TakeEditorMath::gridBpmText (take.grid.bpm), juce::dontSendNotification);
    refreshTexts();
    refreshButtons();
    repaint();
}

void TakeEditorPanel::storeGridEdit (const TakeEdit::GridEdit& e)
{
    const auto before = take.grid;
    take.gridEdit = e;
    if (onSetGrid && ! TakeEditorMath::teMutant (TakeEditorMath::mutGridNotStored))
        onSetGrid (take.temp, take.gridEdit);
    take.grid = TakeEditorMath::effectiveGrid (detectedGrid, take.gridEdit);
    gridChanged (before);
    refreshReadouts2();
}

void TakeEditorPanel::applyGridEdit (const TakeEdit::GridEdit& e)
{
    // A result that is not set (out of range, no tempo) changes nothing.
    if (! opened || waiting || ! e.set)
        return;
    const Step step (*this);
    storeGridEdit (e);
}

juce::int64 TakeEditorPanel::gridSetFrame() const
{
    return playheadFrame >= 0 ? playheadFrame : lastClickFrame;
}

void TakeEditorPanel::setGridDownbeat (juce::int64 frame)
{
    if (frame < 0 || ! (sampleRate > 0.0))
        return;
    applyGridEdit (TakeEditorMath::gridWithDownbeat (take.grid, (double) frame / sampleRate));
    if (! TakeEditorMath::teMutant (TakeEditorMath::mutR2OffsetNoReset))
        gridAnchorSec = take.grid.downbeatSec; // readouts2: Set 1 is the new zero
    refreshReadouts2();
}

void TakeEditorPanel::BpmDragLabel::mouseDown (const juce::MouseEvent& e)
{
    dragActive = false;
    startBpm = owner != nullptr ? owner->take.grid.bpm : 0.0;
    juce::Label::mouseDown (e);
}

void TakeEditorPanel::BpmDragLabel::mouseDrag (const juce::MouseEvent& e)
{
    if (owner == nullptr || TakeEditorMath::teMutant (TakeEditorMath::mutNoBpmDrag) || isBeingEdited())
        return;
    const int dy = e.getDistanceFromDragStartY();
    if (! dragActive)
    {
        if (std::abs (dy) < 4 || ! (startBpm > 0.0))
            return;
        dragActive = true;
        owner->endGesture();
        owner->beginGesture();
    }
    const double perPx = e.mods.isShiftDown() ? 0.01 : 0.1;
    const double bpm = juce::jlimit (TakeEdit::kMinBpm, TakeEdit::kMaxBpm, startBpm - (double) dy * perPx);
    if (bpm != owner->take.grid.bpm)
        owner->applyGridEdit (TakeEditorMath::gridWithBpm (owner->take.grid, bpm));
}

void TakeEditorPanel::BpmDragLabel::mouseUp (const juce::MouseEvent& e)
{
    if (dragActive)
    {
        dragActive = false;
        if (owner != nullptr)
            owner->endGesture();
        return; // a drag never opens the text editor
    }
    juce::Label::mouseUp (e);
}

void TakeEditorPanel::gridBpmStep (double delta)
{
    applyGridEdit (TakeEditorMath::gridWithBpm (take.grid, take.grid.bpm + delta));
}

void TakeEditorPanel::gridBpmTyped()
{
    const auto text = gridBpmField.getText().trim().replaceCharacter (',', '.');
    const double v = text.getDoubleValue();
    if (text.isNotEmpty() && text.containsOnly ("0123456789.") && v >= TakeEdit::kMinBpm && v <= TakeEdit::kMaxBpm)
        applyGridEdit (TakeEditorMath::gridWithBpm (take.grid, v));
    gridBpmField.setText (TakeEditorMath::gridBpmText (take.grid.bpm), juce::dontSendNotification); // a bad value reverts
}

void TakeEditorPanel::resetGrid()
{
    if (! opened || waiting || ! take.gridEdit.set)
        return;
    const Step step (*this);
    storeGridEdit (TakeEdit::GridEdit());
    gridAnchorSec = take.grid.downbeatSec; // readouts2: back to the detected first beat
    refreshReadouts2();
}

#if defined (HSLINK_TEST_HOOKS)
void TakeEditorPanel::gridRulerDragForTest (juce::int64 pressFrame, juce::int64 nowFrame)
{
    gridDragFrom = take.grid;
    if (sampleRate > 0.0)
        applyGridEdit (TakeEditorMath::gridShifted (gridDragFrom, (double) (nowFrame - pressFrame) / sampleRate));
}
#endif

void TakeEditorPanel::applyWarp()
{
    ensureWarp();
    if (! opened || waiting || length <= 0 || peakError.isNotEmpty() || WarpMarkers::movedCount (warpMarkers) == 0)
        return;
    TakeEdit::EditOptions options;
    options.loopRepeats = 0;
    options.warp = warpMarkers;
    options.warpBpm = warpTagBpm > 0.0 ? warpTagBpm : WarpMarkers::resultTempo (warpMarkers, take.grid.bpm);
    startJob (currentEdit(), options, "Making the warped take...");
}

void TakeEditorPanel::cutSplice()
{
    // F2: the loop region out, the ends spliced; a new take as every render edit.
    if (! opened || waiting || length <= 0 || peakError.isNotEmpty() || ! hasLoop())
        return;
    TakeEdit::EditOptions options;
    options.loopRepeats = 0;
    options.cutSplice = true;
    startJob (currentEdit(), options, "Making the cut take...");
}

void TakeEditorPanel::auditionPlay()
{
    if (! opened || length <= 0 || ! onAuditionPlay)
        return;
    const bool loop = hasLoop();
    if (onAuditionWarp)
    {
        ensureWarp();
        onAuditionWarp (warpButton.getToggleState() && WarpMarkers::movedCount (warpMarkers) > 0 ? warpMarkers : std::vector<WarpMarkers::Marker> {});
    }
    sentRegionStart = loop ? loopStart : 0;
    sentRegionEnd = loop ? loopEnd : length;
    sendAuditionLevel();
    onAuditionPlay (take.temp, sentRegionStart, sentRegionEnd, length, loopButton.getToggleState());
    refreshAudition();
}

void TakeEditorPanel::sendAuditionWarp()
{
    if (! opened || length <= 0 || ! onAuditionWarp || ! onAuditionState)
        return;
    const int st = onAuditionState();
    if (st == 1)
    {
        auditionPlay(); // the decode in flight has the old markers
        return;
    }
    if (st != 2)
        return;
    onAuditionWarp (warpButton.getToggleState() && WarpMarkers::movedCount (warpMarkers) > 0 ? warpMarkers : std::vector<WarpMarkers::Marker> {});
}

void TakeEditorPanel::auditionStop()
{
    if (onAuditionStop)
        onAuditionStop();
    refreshAudition();
}

int TakeEditorPanel::playheadX() const
{
    if (playheadFrame < 0 || length <= 0)
        return -1;
    const double x = TakeEditorMath::xOfFrame (view(), playheadFrame);
    if (! (x >= 0.0) || x > (double) waveArea.getWidth())
        return -1;
    return juce::jmin (waveArea.getRight() - 1, waveArea.getX() + (int) std::floor (x));
}

void TakeEditorPanel::setPlayhead (juce::int64 frame)
{
    if (frame == playheadFrame)
        return;
    const int oldX = playheadX();
    playheadFrame = frame;
    const int newX = playheadX();
    playheadValue.setText (TakeEditorMath::playheadText (juce::jmax ((juce::int64) 0, frame), sampleRate, take.grid), juce::dontSendNotification);
    playheadValue.setVisible (playheadValue.getText().isNotEmpty());
    const int top = rulerArea.getY(), h = waveArea.getBottom() - top;
    if (oldX >= 0)
        repaint (oldX - 6, top, 13, h);
    if (newX >= 0)
        repaint (newX - 6, top, 13, h);
}

void TakeEditorPanel::toggleCompare()
{
    const bool on = ! abButton.getToggleState();
    showCompare (on);
    if (onAuditionCompare)
        onAuditionCompare (on);
}

void TakeEditorPanel::showCompare (bool on)
{
    compareShown = on ? 1 : 0;
    abButton.setToggleState (on, juce::dontSendNotification);
    abButton.setButtonText (on ? "B: Orig" : "A: Edit");
}

void TakeEditorPanel::refreshAudition()
{
#if defined (HSLINK_TEST_HOOKS)
    const bool abSyncOff = abMutantForTest.load() == 2;
#else
    const bool abSyncOff = false;
#endif
    if (onAuditionComparing && ! abSyncOff)
    {
        const int cmp = onAuditionComparing() ? 1 : 0; // play() turns A/B off in the processor
        if (cmp != compareShown)
            showCompare (cmp == 1);
    }
    const int state = onAuditionState ? onAuditionState() : 0;
    if (state == auditionShown)
        return;
    auditionShown = state;
    playButton.setButtonText (state == 1 ? "Loading" : state == 2 ? "Playing" : "Play");
    playButton.setToggleState (state != 0, juce::dontSendNotification);
    stopButton.setEnabled (state != 0);
}

void TakeEditorPanel::FocusGrabber::mouseDown (const juce::MouseEvent& e)
{
    // A text field (or anything inside one) keeps its own focus and its own Ctrl+Z.
    for (auto* c = e.eventComponent; c != nullptr && c != &panel; c = c->getParentComponent())
        if (dynamic_cast<juce::TextEditor*> (c) != nullptr)
            return;
#if defined (HSLINK_TEST_HOOKS)
    const bool noFocusGrab = testNoFocusGrab.load();
#else
    const bool noFocusGrab = false;
#endif
    if (! noFocusGrab)
        panel.grabFocusIfShowing();
}

void TakeEditorPanel::grabFocusIfShowing()
{
    if (isShowing() && ! hasKeyboardFocus (false))
        grabKeyboardFocus();
}

void TakeEditorPanel::visibilityChanged()
{
    if (isVisible())
        grabFocusIfShowing();
}

TakeEditorPanel::~TakeEditorPanel()
{
    removeMouseListener (&focusGrabber);
    if (onAuditionStop)
        onAuditionStop();
    cancelBuild();
    pool.removeAllJobs (true, 2000);
}

#if defined (HSLINK_TEST_HOOKS)
std::atomic<bool> TakeEditorPanel::testMatchByName { false };
std::atomic<bool> TakeEditorPanel::testNoTimeout { false };
std::atomic<bool> TakeEditorPanel::testKeepExpiredTicket { false };
std::atomic<bool> TakeEditorPanel::testNoFocusGrab { false };
std::atomic<bool> TakeEditorPanel::testOpenWipesWarp { false };
std::atomic<bool> TakeEditorPanel::testAutoOpenIgnoresMode { false };
std::atomic<bool> TakeEditorPanel::testAutoOpenNoGate { false };
std::atomic<bool> TakeEditorPanel::testAutoOpenOverStored { false };
std::atomic<bool> TakeEditorPanel::testUndoClearedOnOpen { false };
std::atomic<bool> TakeEditorPanel::testNoCtrlCharMap { false };
std::atomic<bool> TakeEditorPanel::testClockAtClick { false };
#endif

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::resultIsWarningForTest() const
{
    return resultLabel.findColour (juce::Label::textColourId) == kAmber;
}
#endif

float TakeEditorPanel::textWidthOf (const juce::String& t, const juce::Font& f)
{
    juce::AttributedString as;
    as.append (t, f);
    juce::TextLayout tl;
    tl.createLayout (as, 100000.0f);
    return tl.getWidth();
}

void TakeEditorPanel::tipWhenClipped (juce::Label& l, const juce::String& baseTip) const
{
    // F4: a clipped readout is drawn elided (JUCE fitted text, scale 1.0 adds "...");
    // the full text then lives in the tooltip.
    l.setTooltip (textFits (l) || l.getText().isEmpty() ? baseTip : l.getText().replace (juce::String::charToString (10), "  "));
}

void TakeEditorPanel::refreshClipTips()
{
    if (! TakeEditorMath::teMutant (TakeEditorMath::mutFitNoClipTip))
        tipWhenClipped (barsLabel, {});
    else
        barsLabel.setTooltip ({});
    tipWhenClipped (readoutLabel, {});
    if (resultTip.isNotEmpty())
        resultLabel.setTooltip (resultTip);
    else
        tipWhenClipped (resultLabel, {});
}

bool TakeEditorPanel::textFits (const juce::Label& l) const
{
    juce::AttributedString as;
    as.append (l.getText(), l.getFont());
    juce::TextLayout tl;
    tl.createLayout (as, 100000.0f);
    return tl.getWidth() <= (float) l.getWidth();
}

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::fitIsAmberForTest() const
{
    return barsLabel.findColour (juce::Label::textColourId) == kAmber;
}
#endif

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::fitInsideForTest (int& widest, int& lines, int& labelW) const
{
    const auto text = barsLabel.getText();
    const auto parts = juce::StringArray::fromLines (text);
    float w = 0.0f;
    for (const auto& part : parts)
    {
        juce::AttributedString as;
        as.append (part, barsLabel.getFont());
        juce::TextLayout tl;
        tl.createLayout (as, 100000.0f);
        w = juce::jmax (w, tl.getWidth());
    }
    const auto inside = barsLabel.getBorderSize().subtractedFrom (barsLabel.getLocalBounds());
    widest = (int) std::ceil (w);
    lines = parts.size();
    labelW = inside.getWidth();
    return w <= (float) inside.getWidth() && (float) lines * barsLabel.getFont().getHeight() <= (float) inside.getHeight();
}
#endif

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::noteIsAmberForTest() const
{
    return noteLabel.findColour (juce::Label::textColourId) == kAmber;
}
#endif

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::noteFitsForTest() const
{
    if (noteLabel.getText().isEmpty())
        return true;
    juce::AttributedString as;
    as.append (noteLabel.getText(), noteLabel.getFont());
    juce::TextLayout tl;
    tl.createLayout (as, (float) noteLabel.getWidth());
    return tl.getHeight() <= (float) noteLabel.getHeight() && tl.getWidth() <= (float) noteLabel.getWidth();
}
#endif

#if defined (HSLINK_TEST_HOOKS)
std::vector<TakeEditorMath::BeatLine> TakeEditorPanel::beatLinesForTest() const
{
    std::vector<TakeEditorMath::BeatLine> lines;
    if (length > 0)
        TakeEditorMath::beatLines (view(), take.grid, sampleRate, lines, gridResolution);
    for (auto& l : lines)
        l.x += (double) waveArea.getX();
    return lines;
}
#endif

void TakeEditorPanel::snapChanged()
{
    refreshNote();
}

void TakeEditorPanel::setLiveGrid (const TakeEditorMath::Grid& g, const juce::String& tempoText)
{
    if (! opened || TakeEditorMath::teMutant (TakeEditorMath::mutGridStale))
        return;
    auto eq = [] (double a, double b) { return a == b || (std::isnan (a) && std::isnan (b)); };
    const bool sameGrid = g.measured == detectedGrid.measured && g.fallback == detectedGrid.fallback && eq (g.bpm, detectedGrid.bpm) && eq (g.downbeatSec, detectedGrid.downbeatSec);
    if (sameGrid && tempoText == take.tempoText)
        return;
    detectedGrid = g; // R1b: a hand grid of the take stays in force over a new detection
    take.grid = TakeEditorMath::effectiveGrid (detectedGrid, take.gridEdit);
    if (! take.gridEdit.set)
        gridAnchorSec = take.grid.downbeatSec; // readouts2: a new detection is the new zero
    gridBpmField.setText (TakeEditorMath::gridBpmText (take.grid.bpm), juce::dontSendNotification);
    take.tempoText = tempoText;
    refreshTexts(); // the info line and the snap note
    if (! sameGrid)
    {
        // C6: a grid that arrives after open() adds bar.beat.tick to POS.
        playheadValue.setText (TakeEditorMath::playheadText (juce::jmax ((juce::int64) 0, playheadFrame), sampleRate, take.grid), juce::dontSendNotification);
        playheadValue.setVisible (playheadValue.getText().isNotEmpty());
        refreshButtons(); // a grid that became usable enables the Warp row and grid resolution
        repaint();        // ruler and beat lines; the points stay where they are
    }
}

void TakeEditorPanel::refreshNote()
{
    // Before the header is read the rate is not known, so nothing is said about the grid yet.
    const bool known = opened && length > 0, usable = gridIsUsable();
    const bool grid = snapGridButton.getToggleState(), zero = zeroButton.getToggleState();
    noteTone = known ? TakeEditorMath::snapNoteTone (grid, usable) : 0;
    noteLabel.setColour (juce::Label::textColourId, noteTone == 1 ? kAmber : kDim);
    noteLabel.setText (known ? TakeEditorMath::snapNote (grid, zero, usable) : juce::String(), juce::dontSendNotification);
    {
        // v5b R2b: no row left for the snap note (TIMING row B slack holds the bars readout), so it
        // rides on the Snap and Zero-X tooltips.
        const auto note = noteLabel.getText();
        snapGridButton.setTooltip (juce::String ("A dragged crop handle or loop flag jumps from beat to beat of the take's measured tempo. Needs a take with a valid tempo.")
                                   + (note.isNotEmpty() ? "\n" + note : juce::String()));
        zeroButton.setTooltip (juce::String ("Send to takes moves each cut to the nearest zero crossing within 3 ms, so the cut does not click. Loop points are not moved.")
                               + (note.isNotEmpty() ? "\n" + note : juce::String()));
    }
}

void TakeEditorPanel::fitChanged()
{
    refreshTexts();
    refreshButtons(); // Apply is off while Fit to bars is on and the tempo is not set
}

// The placeholder of the empty tempo field ("no host tempo"), dim, in the field and in its editor.
void TakeEditorPanel::TempoLabel::paint (juce::Graphics& g)
{
    juce::Label::paint (g);
    if (getText().isEmpty() && ! isBeingEdited() && placeholder.isNotEmpty())
    {
        g.setColour (kDim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText (placeholder, getLocalBounds().reduced (2, 0), juce::Justification::centred, 1, 0.7f);
    }
}

void TakeEditorPanel::TempoLabel::editorShown (juce::TextEditor* ed)
{
    if (ed != nullptr)
        ed->setTextToShowWhenEmpty (placeholder, kDim);
    juce::Label::editorShown (ed);
}

void TakeEditorPanel::tempoTyped()
{
    const auto text = tempoField.getText().trim().replaceCharacter (',', '.');
    const double v = TakeEditorMath::fitTempo (text.containsAnyOf ("0123456789") ? text.getDoubleValue() : 0.0);
    if (TakeEditorMath::teMutant (TakeEditorMath::mutFitTempoLoose))
        fitBpm = tempoField.getText().getDoubleValue();
    else if (v > 0.0)
    {
        fitBpm = userBpm = v;
        tempoByUser = true;
        if (hostTempoNow() > 0.0)
            setHostFollow (false); // a typed tempo unlocks a custom Target BPM
    }
    // What is shown is what is used: the limited value, or the one before when the text was no tempo
    // (empty while no tempo is set: never 120 and never 0.00).
    tempoField.setText (TakeEditorMath::fitFieldText (fitBpm), juce::dontSendNotification);
    refreshHostPill();
    refreshTexts();
    refreshButtons();
}

double TakeEditorPanel::hostTempoNow() const
{
    return onWarpHostBpm ? TakeEditorMath::fitTempoFromHost (onWarpHostBpm()) : 0.0;
}

void TakeEditorPanel::setHostFollow (bool on)
{
    hostFollow = on;
    if (onSetHostFollow)
        onSetHostFollow (on);
    refreshHostPill();
}

void TakeEditorPanel::followHostNow()
{
    const double h = hostTempoNow();
    if (! (h > 0.0) || h == fitBpm)
        return;
    fitBpm = h;
    tempoField.setText (TakeEditorMath::fitFieldText (fitBpm), juce::dontSendNotification);
    refreshTexts();
    refreshButtons();
}

void TakeEditorPanel::hostPillClicked()
{
    if (! (hostTempoNow() > 0.0))
        return; // no host tempo: nothing to follow
    setHostFollow (! hostFollow);
    if (hostFollow)
        followHostNow();
    refreshWarpRatio();
}

void TakeEditorPanel::refreshHostPill()
{
    hostPill.setEnabled (opened && hostTempoNow() > 0.0);
    hostPill.setToggleState (hostFollowing(), juce::dontSendNotification);
}

double TakeEditorPanel::warpPreviewRatio() const
{
    return opened ? TakeEditorMath::warpPreviewRatio (warpTargetBpm(), take.grid.bpm) : 0.0;
}

void TakeEditorPanel::refreshWarpRatio()
{
    warpRatioLabel.setText (warpButton.getToggleState() ? TakeEditorMath::warpRatioText (warpPreviewRatio()) : juce::String(), juce::dontSendNotification);
}

void TakeEditorPanel::stretchToFit()
{
    if (! opened || waiting || stretchName.isEmpty() || ! (stretchFrom > 0.0))
        return;
    const bool wrong = TakeEditorMath::teMutant (TakeEditorMath::mutFitStretchWrong);
    const bool started = (onStretch && (wrong ? onStretch (stretchName, stretchTo, stretchFrom) : onStretch (stretchName, stretchFrom, stretchTo))) || wrong;
    if (started)
        setResult ("Stretching to " + juce::String (stretchBars) + (stretchBars == 1 ? " bar at " : " bars at ") + juce::String (wrong ? stretchFrom : stretchTo, 2)
                       + " bpm. The new take is listed when it is done.", toneHint);
    else
        setResult ("Could not start the stretch: the new take is no longer listed.", toneFailed);
    stretchName.clear(); // one stretch per Apply
    refreshButtons();
}

void TakeEditorPanel::gridOptions (TakeEdit::EditOptions& o, bool onGrid) const
{
    // The render is asked to snap only when it would move nothing: the toggle is on, the
    // grid usable and the points already on beats (a drag put them there). Points set
    // with the toggle off stay where they were set.
    o.snapToGrid = TakeEditorMath::teMutant (TakeEditorMath::mutSnapSendLoose) ? snapGridButton.getToggleState()
                                                                                         : snapActive() && onGrid && ! take.grid.fallback;
    if (o.snapToGrid)
    {
        o.gridBpm = take.grid.bpm;
        o.gridDownbeatSec = take.grid.downbeatSec;
    }
}

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::resultFitsForTest() const { return textFits (resultLabel); }
float TakeEditorPanel::resultTextPxForTest() const
{
    juce::AttributedString as;
    as.append (resultLabel.getText(), resultLabel.getFont());
    juce::TextLayout tl;
    tl.createLayout (as, 100000.0f);
    return tl.getWidth();
}
bool TakeEditorPanel::readoutFitsForTest() const { return textFits (readoutLabel); }
bool TakeEditorPanel::playheadFitsForTest (juce::Rectangle<int>* boundsOut) const
{
    const auto v = playheadValue.getBounds();
    if (boundsOut != nullptr)
        *boundsOut = v;
    const auto b = playheadValue.getBorderSize();
    juce::AttributedString as;
    as.append (playheadValue.getText(), playheadValue.getFont());
    juce::TextLayout tl;
    tl.createLayout (as, 100000.0f);
    const float phTextW = tl.getWidth();
    const auto marks = rulerArea.getUnion (warpLane).getUnion (loopLane).getUnion (waveArea);
    return playheadValue.isVisible() && ! v.intersects (marks) && ! v.intersects (titleLabel.getBounds())
        && ! v.intersects (undoButton.getBounds()) && getLocalBounds().contains (v) && phTextW <= (float) (v.getWidth() - b.getLeftAndRight());
}
#endif

void TakeEditorPanel::updateExportText()
{
    if (TakeEditorMath::teMutant (TakeEditorMath::mutExportTextStatic))
        return;
    exportButton.setButtonText ("Export loop x" + juce::String (repeats())); // F4c: owner's wording; the button is widened to fit x16
}

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::exportTextFitsForTest (float* textW, int* roomW) const
{
    juce::AttributedString as;
    as.append (exportButton.getButtonText(), juce::FontOptions (12.0f, juce::Font::bold)); // HslinkLook::drawButtonText
    juce::TextLayout tl;
    tl.createLayout (as, 100000.0f);
    const int room = exportButton.getWidth() - 8;
    if (textW != nullptr) *textW = tl.getWidth();
    if (roomW != nullptr) *roomW = room;
    return exportButton.getWidth() > 0 && tl.getWidth() <= (float) room;
}
#endif

int TakeEditorPanel::repeats() const
{
    return juce::jlimit (TakeEditorMath::kMinRepeats, TakeEditorMath::kMaxRepeats, (int) std::lround (repeatsBox.getValue()));
}

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::resultIsErrorForTest() const
{
    return resultLabel.findColour (juce::Label::textColourId) == kRed;
}
#endif

void TakeEditorPanel::cancelBuild()
{
    if (shared != nullptr)
        shared->cancel.store (true); // a late result lands in a block nobody reads
    shared.reset();
    seenGeneration = 0;
    seenPercent = -1;
}

void TakeEditorPanel::open (const Take& t)
{
    // A drag still on belongs to the take shown until now: it ends here, so its last
    // step (held back by the throttle) is written to that take, not dropped.
    if (opened && ! TakeEditorMath::teMutant (TakeEditorMath::mutOpenNoEndDrag))
        endDrag();
    if (opened)
        saveHistory (false); // C3: the take shown until now keeps its history
    auditionStop(); // the audition belongs to the take shown until now
    cancelBuild();
    grabFocusIfShowing(); // Ctrl+Z / Ctrl+Y work right after opening (hidden: visibilityChanged grabs)
    take = t;
    detectedGrid = t.grid;
    take.grid = TakeEditorMath::effectiveGrid (detectedGrid, take.gridEdit);
    gridAnchorSec = take.grid.downbeatSec; // readouts2: the offset counts from here
    gridBpmField.setText (TakeEditorMath::gridBpmText (take.grid.bpm), juce::dontSendNotification);
    lastClickFrame = gridDragFrame = -1;
    opened = true;
    openedEdit = t.edit;
    openedWarp = t;
    length = cropStart = cropEnd = 0;
    loopStart = loopEnd = -1;
    // C1: the take's stored warp (empty = place automatically from the grid).
    warpMarkers = t.warpMarkers;
#if defined (HSLINK_TEST_HOOKS)
    if (testOpenWipesWarp.load())
        warpMarkers.clear(); // teeth: the stored warp is dropped at open
#endif
    warpBuilt = ! warpMarkers.empty();
    markersEdited = t.warpMarkersEdited;
    {
        // Card 30374d77 step 2: Auto-Warp mode, and the take has no warp of its own yet.
        bool want = autoWarpMode;
        bool ownWarp = ! t.warpMarkers.empty() || t.warpMarkersEdited;
#if defined (HSLINK_TEST_HOOKS)
        if (testAutoOpenIgnoresMode.load())
            want = true; // teeth: Raw mode still auto-warps
        if (testAutoOpenOverStored.load())
            ownWarp = false; // teeth: a stored warp is overwritten
#endif
        autoWarpPending = want && ! ownWarp;
    }
    warpTagBpm = t.warpTagBpm;
    slices = SliceMarkers::State {};
    if (! t.slicesText.empty() && sliceMutant() != 3)
        if (! SliceMarkers::decode (t.slicesText, slices))
            slices = SliceMarkers::State {}; // stored text that does not decode: no slices
    sliceSensBox.setValue (slices.sens * 100.0, juce::dontSendNotification);
    onsetList.clear(); // slicing: the detection belongs to the take shown
    onsetsReady = onsetsStarted = false;
    seenOnsetGen = detectRuns = 0;
    sliceDrag = -1;
    sliceCapArmed = exportingSlices = false;
    sliceArmedCount = 0;
    sliceButton.setToggleState (false, juce::dontSendNotification);
    sliceWavButton.setToggleState (false, juce::dontSendNotification);
    warpDrag = -1;
    warpSelSrc.clear();
    warpBoxX0 = warpBoxX1 = -1;
    dragLoop = loopJustMade = runSeen = false;
    loopAnchor = -1;
    shownSeamLevel = 0;
    sampleRate = 0.0;
    channels = 0;
    peaks.reset();
    peakError.clear();
    syncLevelBoxes(); // F1: the take's level shaping
    dragging = TakeEditorMath::handleNone;
    writePending = waiting = resultHeld = false;
    waitTicket = 0; // an Apply of the take shown before is no longer waited for
    stretchName.clear();
    const double takeTempo = TakeEditorMath::teMutant (TakeEditorMath::mutFitIgnoresTakeBpm) ? 0.0 : TakeEditorMath::fitTempo (t.takeBpm);
    if (onGetHostFollow)
        hostFollow = onGetHostFollow(); // the saved choice; without a store the panel keeps its own across takes
    if (hostFollowing())
    {
        // HOST on with a host tempo: Target BPM is the host tempo (live in tick()), not the take's.
        fitBpm = hostTempoNow();
        tempoField.setText (TakeEditorMath::fitFieldText (fitBpm), juce::dontSendNotification);
    }
    else if (takeTempo > 0.0)
    {
        // The take has a tempo: the field starts from it; a typed tempo is kept for the next take.
        fitBpm = takeTempo;
        tempoField.setText (TakeEditorMath::fitFieldText (fitBpm), juce::dontSendNotification);
    }
    else if (tempoByUser && ! TakeEditorMath::teMutant (TakeEditorMath::mutFitTypedFollowsHost))
    {
        fitBpm = userBpm;
        tempoField.setText (TakeEditorMath::fitFieldText (fitBpm), juce::dontSendNotification);
    }
    else if (! TakeEditorMath::teMutant (TakeEditorMath::mutFitNoHost))
    {
        // The tempo field starts from the host tempo until a tempo was typed.
        // No usable host tempo = not set (0): the field is empty, never 120.
        fitBpm = TakeEditorMath::fitTempoFromHost (onHostBpm ? onHostBpm() : 0.0);
        tempoField.setText (TakeEditorMath::fitFieldText (fitBpm), juce::dontSendNotification);
    }
    refreshHostPill();
    loadHistory(); // R4: undo is per take; C3: kept across Close and reopen
    zoom = 1.0; // a new take opens whole
    viewStart = 0;
    zoomChanged();

    shared = std::make_shared<Shared>();
    // The job holds the shared block and the path, never the panel (it may be gone first).
    pool.addJob ([s = shared, file = take.temp]
    {
        auto d = TakePeaks::build (file, [s] { return s->cancel.load(); },
                                   [s] (double p) { s->percent.store ((int) (100.0 * p)); },
                                   [s] (const TakePeaks::Data& h)
                                   {
                                       {
                                           const std::lock_guard<std::mutex> g (s->lock);
                                           s->header = h;
                                       }
                                       s->generation.store (1);
                                   });
        auto done = std::make_shared<const TakePeaks::Data> (std::move (d));
        {
            const std::lock_guard<std::mutex> g (s->lock);
            s->done = done;
        }
        s->generation.store (2);
    });
    titleLabel.setText (take.name, juce::dontSendNotification);
    playheadValue.setText ({}, juce::dontSendNotification); // C3b: resized() refills POS for the new take
    resized();
    refreshTexts();
    refreshButtons();
    repaint();
}

void TakeEditorPanel::close (bool restore)
{
    if (! opened)
        return;
    endDrag();
    saveHistory (restore);
    if (restore && onSetWarp)
        onSetWarp (take.temp, openedWarp.warpMarkers, openedWarp.warpMarkersEdited, openedWarp.warpTagBpm);
    else
        storeWarp();
    if (restore && onSetSlices && sliceMutant() != 4)
        onSetSlices (take.temp, openedWarp.slicesText); // Cancel: the take's slices as opened
    else
        storeSlices();
    if (restore && onSetEdit && ! TakeEditorMath::teMutant (TakeEditorMath::mutCancelKeeps))
        onSetEdit (take.temp, openedEdit);
    auditionStop();
    cancelBuild();
    opened = waiting = false;
    waitTicket = 0;
    peaks.reset();
    waveImage = {};
    if (onClosed)
        onClosed();
}

void TakeEditorPanel::tick()
{
    if (! opened)
        return;
    if (warpLimitMarker >= 0)
    {
        // R2: the marker limit cue fades out (VBlank driven, no timer).
        if (juce::Time::getMillisecondCounter() - warpLimitMs > kWarpLimitFadeMs)
            warpLimitMarker = -1;
        repaint (warpLane);
        repaint (readoutLabel.getBounds()); // gap round 2: the cue lives on the readout line
    }
    refreshAudition();
    refreshHostBpm();
    if (hostFollowing() && ! tempoField.isBeingEdited())
        followHostNow(); // HOST on: a host tempo change is Target BPM at once
    refreshHostPill();
    refreshWarpRatio();
    if (onAuditionRegion && length > 0)
    {
        // A moved loop brace reaches the audition at the next tick, playing or not.
        const bool loop = hasLoop();
        const juce::int64 rs = loop ? loopStart : 0, re = loop ? loopEnd : length;
        if (rs != sentRegionStart || re != sentRegionEnd)
        {
            sentRegionStart = rs;
            sentRegionEnd = re;
            if (auditionShown != 0)
                onAuditionRegion (rs, re, length);
        }
    }
    {
        // The playhead follows the audition's own position (an atomic the audio thread
        // writes), only while it plays; stopped or loading = hidden.
        juce::int64 f = -1;
        if (auditionShown == 2 && onAuditionPosition && length > 0)
        {
            const double frac = onAuditionPosition();
            if (frac >= 0.0 && frac <= 1.0)
                f = juce::jlimit ((juce::int64) 0, length, (juce::int64) std::llround (frac * (double) length));
        }
        setPlayhead (f);
    }
    if (shared != nullptr)
    {
        const int g = shared->generation.load();
        if (g != seenGeneration)
        {
            seenGeneration = g;
            TakePeaks::Data h;
            std::shared_ptr<const TakePeaks::Data> done;
            {
                const std::lock_guard<std::mutex> lk (shared->lock);
                h = shared->header;
                done = shared->done;
            }
            if (length == 0 && h.length > 0)
            {
                // The header comes first: ruler and handles are right before the waveform is.
                length = h.length;
                sampleRate = h.sampleRate;
                channels = h.channels;
                TakeEditorMath::fromEditData (take.edit, length, cropStart, cropEnd);
                TakeEditorMath::clampCrop (cropStart, cropEnd, length, TakeEditorMath::minCropLength (sampleRate), true);
                TakeEditorMath::loopFromEditData (take.edit, length, loopStart, loopEnd);
                if (hasLoop())
                    TakeEditorMath::clampCrop (loopStart, loopEnd, length, TakeEditorMath::minCropLength (sampleRate), true);
                // open() ran zoomChanged() with length 0, which disabled -, + and Fit; the
                // real length is known only now, so the zoom state is refreshed here.
                zoomChanged();
                // C3d: POS needs the rate; resized() ran from open() while it was still 0.
                playheadValue.setText (TakeEditorMath::playheadText (juce::jmax ((juce::int64) 0, playheadFrame), sampleRate, take.grid), juce::dontSendNotification);
                playheadValue.setVisible (playheadValue.getText().isNotEmpty());
                maybeAutoWarpOnOpen(); // card 30374d77 step 2
            }
            if (g == 2 && done != nullptr)
            {
                if (done->ok)
                {
                    peaks = done;
                    refreshPeakLabel();
                }
                else
                    peakError = "Cannot read the take: " + done->error;
            }
            waveDirty = true;
            refreshTexts();
            refreshButtons();
            repaint();
        }
        else if (g < 2)
        {
            const int p = shared->percent.load();
            if (p != seenPercent)
            {
                seenPercent = p;
                repaint (waveArea);
            }
        }
    }
    if (shared != nullptr && onsetsStarted && ! onsetsReady)
    {
        // Slicing: the detection ran on the pool thread; its list is cached for the take.
        const int og = shared->onsetGen.load();
        if (og >= 2 && og != seenOnsetGen)
        {
            seenOnsetGen = og;
            if (og == 2)
            {
                {
                    const std::lock_guard<std::mutex> lk (shared->lock);
                    onsetList = shared->onsets;
                }
                onsetsReady = true;
                applyOnsets();
            }
            else
                setResult ("Could not find transients in this take", toneFailed);
            refreshButtons();
            repaint();
        }
    }
    if (dragging != TakeEditorMath::handleNone && writePending
        && nowMs() - lastWriteMs >= (juce::uint32) kWriteEveryMs)
        writeEdit();
#if defined (HSLINK_TEST_HOOKS)
    const bool keepExpiredTicket = testKeepExpiredTicket.load();
#else
    const bool keepExpiredTicket = false;
#endif
    if (waitTicket != 0 && (waiting || keepExpiredTicket))
    {
        // Only the report of this Apply's ticket ends the wait: another job's report
        // is never asked for, whatever take it was made from.
        HotStepLinkProcessor::TakeEditReport r;
#if defined (HSLINK_TEST_HOOKS)
        const bool matchByName = testMatchByName.load();
#else
        const bool matchByName = false;
#endif
        if (onReport && onReport (waitTicket, r) && r.ticket == waitTicket
            && (! matchByName || r.sourceName == take.name))
        {
            if (exportingSlices)
                showSliceReport (r);
            else
                showReport (r);
        }
        else if (waiting)
        {
            // No report yet. The 30 s count from the tick the job is first seen running:
            // a job that waits behind another one on the pool thread is not late.
            using State = HotStepLinkProcessor::TakeEditState;
#if defined (HSLINK_TEST_HOOKS)
            const bool clockAtClick = testClockAtClick.load();
#else
            const bool clockAtClick = false;
#endif
            const auto state = onJobState && ! clockAtClick ? onJobState (waitTicket) : State::running;
            if (state == State::unknown)
            {
                // No report and no job: it was dropped, or the plugin is closing.
                waiting = false;
                waitTicket = 0;
                exportingSlices = false;
                setResult (droppedText(), toneFailed);
                refreshButtons();
            }
            else
            {
                if (! runSeen && state != State::queued)
                {
                    runSeen = true;
                    waitStartMs = nowMs();
                    setResult (makingText, toneHint);
                }
                else if (! runSeen && nowMs() - waitStartMs >= (juce::uint32) kQueuedNoteAfterMs && resultLabel.getText() != queuedText())
                    setResult (queuedText(), toneHint); // not at once: every job is queued for a moment
#if defined (HSLINK_TEST_HOOKS)
                const bool noTimeout = testNoTimeout.load();
#else
                const bool noTimeout = false;
#endif
                if (runSeen && ! noTimeout && ! exportingSlices && nowMs() - waitStartMs >= (juce::uint32) kApplyTimeoutMs) // a slice export is one render per slice: no 30 s cut-off
                {
                    waiting = false;
                    if (! keepExpiredTicket)
                        waitTicket = 0; // a report that comes after this is not this panel's result
                    setResult (applyTimeoutText(), toneFailed);
                    refreshButtons();
                }
            }
        }
    }
}

//==============================================================================
TakeEditorMath::View TakeEditorPanel::view() const
{
    if (TakeEditorMath::teMutant (TakeEditorMath::mutZoomWhole))
        return TakeEditorMath::wholeTake (length, waveArea.getWidth());
    return TakeEditorMath::zoomedView (length, waveArea.getWidth(), zoom, viewStart);
}

TakeEditorMath::View TakeEditorPanel::sliceView() const
{
    if (sliceMutant() == 11)
        return TakeEditorMath::wholeTake (length, waveArea.getWidth()); // teeth: slice gestures ignore the zoom
    return view();
}

bool TakeEditorPanel::gripShown (juce::int64 frame) const
{
    return length > 0 && (TakeEditorMath::teMutant (TakeEditorMath::mutHandleEdgeClamp) || TakeEditorMath::frameInView (view(), frame));
}

void TakeEditorPanel::zoomBy (double factor, double anchorX)
{
    if (length <= 0)
        return;
    TakeEditorMath::zoomAround (length, waveArea.getWidth(), zoom, viewStart, anchorX, factor);
    zoomChanged();
}

void TakeEditorPanel::setViewStart (juce::int64 start)
{
    const auto s = TakeEditorMath::clampViewStart (length, waveArea.getWidth(), zoom, start);
    if (s == viewStart)
        return;
    viewStart = s;
    zoomChanged();
}

void TakeEditorPanel::zoomChanged()
{
    const bool zoomed = zoom > 1.0 + 1.0e-9 && length > 0;
    const auto v = view();
    scrollBar.setRangeLimits (0.0, (double) juce::jmax ((juce::int64) 1, length), juce::dontSendNotification);
    scrollBar.setCurrentRange ((double) v.firstFrame, v.framesPerPixel * (double) v.widthPx, juce::dontSendNotification);
    scrollBar.setVisible (false); // D2: no scroll strip (was: zoomed)
    juce::ignoreUnused (zoomed);
    zoomOutButton.setEnabled (zoomed);
    zoomFitButton.setEnabled (zoomed);
    zoomInButton.setEnabled (length > 0 && zoom < TakeEditorMath::maxZoom (length, waveArea.getWidth()) - 1.0e-9);
    zoomLoopButton.setEnabled (length > 0);
    waveDirty = true;
    repaint();
}

void TakeEditorPanel::zoomToFrames (juce::int64 first, juce::int64 end)
{
    if (length <= 0 || end <= first)
        return;
    const auto whole = TakeEditorMath::wholeTake (length, waveArea.getWidth());
    const double span = (double) (end - first);
    zoom = juce::jlimit (1.0, TakeEditorMath::maxZoom (length, waveArea.getWidth()), (whole.framesPerPixel * (double) whole.widthPx) / span);
    viewStart = TakeEditorMath::clampViewStart (length, waveArea.getWidth(), zoom, first);
    zoomChanged();
}

void TakeEditorPanel::zoomToLoop()
{
    const auto s = hasLoop() ? loopStart : cropStart, e = hasLoop() ? loopEnd : cropEnd;
    const auto pad = (e - s) / 20; // a little room either side for the handles
    zoomToFrames (juce::jmax ((juce::int64) 0, s - pad), juce::jmin (length, e + pad));
}

void TakeEditorPanel::overviewSeek (double xInOverview)
{
    if (length <= 0 || overviewArea.getWidth() < 1)
        return;
    const auto v = view();
    const double centre = juce::jlimit (0.0, 1.0, xInOverview / (double) overviewArea.getWidth()) * (double) length;
    setViewStart ((juce::int64) std::llround (centre - 0.5 * v.framesPerPixel * (double) v.widthPx));
}

void TakeEditorPanel::scrollBarMoved (juce::ScrollBar*, double newRangeStart)
{
    setViewStart ((juce::int64) std::llround (newRangeStart));
}

void TakeEditorPanel::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (length <= 0)
        return;
    const auto top = juce::Rectangle<int> (waveArea.getX(), rulerArea.getY(), waveArea.getWidth(), waveArea.getBottom() - rulerArea.getY());
    if (! top.contains (e.getPosition()))
        return;
    const float dy = std::abs (w.deltaY) >= std::abs (w.deltaX) ? w.deltaY : -w.deltaX;
    if (dy == 0.0f)
        return;
    // The wheel zooms 1.25x per notch about the pointer (with or without Ctrl / Cmd);
    // Shift + wheel or a horizontal swipe scrolls, as in most DAWs.
    const bool pan = e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY);
    if (! pan)
    {
        const double notches = (double) dy / 0.25; // about 0.25 per wheel notch
        zoomBy (std::pow (1.25, juce::jlimit (-4.0, 4.0, notches)), (double) e.position.x - waveArea.getX());
        return;
    }
    if (zoom <= 1.0 + 1.0e-9)
        return;
    const auto v = view();
    // A notch pans an eighth of the view.
    setViewStart (v.firstFrame - (juce::int64) std::llround ((double) dy / 0.25 * 0.125 * v.framesPerPixel * v.widthPx));
}

TakeEdit::EditData TakeEditorPanel::currentEdit() const
{
    return length > 0 ? TakeEditorMath::withLoop (TakeEditorMath::toEditData (cropStart, cropEnd, length, take.edit), loopStart, loopEnd) : take.edit;
}

TakeEditorMath::Handle TakeEditorPanel::handleAt (juce::Point<int> p) const
{
    using namespace TakeEditorMath;
    if (length <= 0 || (! waveArea.contains (p) && ! teMutant (mutFlagAnywhere)))
        return handleNone; // crop handles live in the waveform only
    const auto v = view();
    double xs = waveArea.getX() + xOfFrame (v, cropStart), xe = waveArea.getX() + xOfFrame (v, cropEnd);
    if (teMutant (mutHandleEdgeClamp))
        xe = juce::jmin ((double) waveArea.getRight(), xe); // the old clamp: picked at the edge
    else if (! gripShown (cropStart) || ! gripShown (cropEnd))
    {
        // A handle off the view is not picked; the one in it is, by its own grab rule.
        const bool sIn = gripShown (cropStart), eIn = gripShown (cropEnd);
        const bool tabS = sIn && p.y < waveArea.getY() + kTabPx && p.x >= xs && p.x < xs + kTabPx;
        const bool tabE = eIn && p.y >= waveArea.getBottom() - kTabPx && p.x > xe - kTabPx && p.x <= xe;
        if (tabS || (sIn && std::abs (p.x - xs) <= kGrabPx))
            return handleStart;
        if (tabE || (eIn && std::abs (p.x - xe) <= kGrabPx))
            return handleEnd;
        return handleNone;
    }
    const bool inStartTab = p.y < waveArea.getY() + kTabPx && p.x >= xs && p.x < xs + kTabPx;
    const bool inEndTab = p.y >= waveArea.getBottom() - kTabPx && p.x > xe - kTabPx && p.x <= xe;
    if (inStartTab != inEndTab)
        return inStartTab ? handleStart : handleEnd;
    return pickHandle (xs, xe, (double) p.x);
}

TakeEditorMath::Handle TakeEditorPanel::flagAt (juce::Point<int> p) const
{
    using namespace TakeEditorMath;
    if (length <= 0 || ! hasLoop() || (! loopLane.contains (p) && ! teMutant (mutFlagAnywhere)))
        return handleNone; // loop flags live in the loop lane only
    const auto v = view();
    double xs = loopLane.getX() + xOfFrame (v, loopStart), xe = loopLane.getX() + xOfFrame (v, loopEnd);
    if (teMutant (mutHandleEdgeClamp))
        xe = juce::jmin ((double) loopLane.getRight(), xe);
    else if (! gripShown (loopStart) || ! gripShown (loopEnd))
    {
        const bool sIn = gripShown (loopStart), eIn = gripShown (loopEnd);
        if (sIn && ((p.x >= xs && p.x < xs + kTabPx) || std::abs (p.x - xs) <= kGrabPx))
            return handleStart;
        if (eIn && ((p.x > xe - kTabPx && p.x <= xe) || std::abs (p.x - xe) <= kGrabPx))
            return handleEnd;
        return handleNone;
    }
    const bool inStartTab = p.x >= xs && p.x < xs + kTabPx, inEndTab = p.x > xe - kTabPx && p.x <= xe;
    if (inStartTab != inEndTab)
        return inStartTab ? handleStart : handleEnd;
    return pickHandle (xs, xe, (double) p.x);
}

void TakeEditorPanel::createLoopAt (juce::int64 frame)
{
    if (length <= 0)
        return;
    TakeEditorMath::loopAtClick (frame, length, TakeEditorMath::minCropLength (sampleRate), loopStart, loopEnd);
    if (snapActive())
        TakeEditorMath::snapLoop (loopStart, loopEnd, true, take.grid, sampleRate, length, snapStepBeats()); // the visible grid, 0 and the end
    loopAnchor = juce::jlimit ((juce::int64) 0, length, frame); // the click itself, not the start loopAtClick may move back
    dragging = TakeEditorMath::handleEnd; // a drag on from here moves the end
    dragLoop = loopJustMade = true;
    grabOffset = 0.0;
    if (! waiting)
        resultHeld = false;
    writePending = true; // written on the mouse up, or by the throttle when the drag goes on
    refreshTexts();
    refreshButtons();
    repaint (loopLane.getUnion (waveArea));
}

void TakeEditorPanel::scaleLoopLength (bool doubleIt)
{
    if (! opened || length <= 0 || dragging != TakeEditorMath::handleNone)
        return;
    const Step step (*this);
    if (! TakeEditorMath::scaleLoop (loopStart, loopEnd, length, TakeEditorMath::minCropLength (sampleRate), doubleIt))
        return;
    if (! waiting)
        resultHeld = false;
    writeEdit();
    refreshTexts();
    refreshButtons();
    repaint (loopLane.getUnion (waveArea));
}

double TakeEditorPanel::snapStepBeats() const
{
    return TakeEditorMath::gridStepBeats (view(), take.grid, sampleRate, gridResolution);
}

juce::int64 TakeEditorPanel::snapToStep (juce::int64 frame) const
{
    // The nearest grid line snapStepBeats() apart (the step the ruler draws). One beat
    // is TakeEdit::snapToGrid itself, the numbers the render uses.
    const double step = TakeEditorMath::clampStepBeats (snapStepBeats());
    if (step == 1.0 || ! gridIsUsable())
        return TakeEdit::snapToGrid (frame, sampleRate, take.grid.bpm, take.grid.downbeatSec);
    const double st = sampleRate * 60.0 / take.grid.bpm * step, origin = take.grid.downbeatSec * sampleRate;
    return (juce::int64) std::llround (origin + std::round (((double) frame - origin) / st) * st);
}

void TakeEditorPanel::stepResolution (int delta)
{
    gridResolution = juce::jlimit (-TakeEditorMath::kMaxResolutionStep, TakeEditorMath::kMaxResolutionStep, gridResolution + delta);
    refreshButtons();
    repaint();
}

void TakeEditorPanel::clearLoop()
{
    if (! opened || ! hasLoop())
        return;
    const Step step (*this);
    loopStart = loopEnd = -1;
    if (dragLoop)
        dragging = TakeEditorMath::handleNone;
    dragLoop = loopJustMade = false;
    loopAnchor = -1;
    if (! waiting)
        resultHeld = false;
    writeEdit();
    refreshTexts();
    repaint (loopLane.getUnion (waveArea));
}

juce::Rectangle<int> TakeEditorPanel::handleStrip (juce::int64 frame) const
{
    const int x = waveArea.getX() + (int) std::floor (TakeEditorMath::xOfFrame (view(), frame));
    return juce::Rectangle<int> (x - TakeEditorMath::kTabPx - 2, waveArea.getY(), 2 * TakeEditorMath::kTabPx + 4, waveArea.getHeight());
}

void TakeEditorPanel::moveHandleTo (juce::int64 frame)
{
    using namespace TakeEditorMath;
    if (dragging == handleNone || length <= 0)
        return;
    if (dragLoop && ! hasLoop())
        return;
    // A loop flag moves by the rules of a crop handle: the same clamp, the same minimum.
    auto& a = dragLoop ? loopStart : cropStart;
    auto& b = dragLoop ? loopEnd : cropEnd;
    const bool end = dragging == handleEnd;
    const auto oldA = a, oldB = b;
    // Snap first, clamp after: the handle jumps from beat to beat, and the file ends
    // and the minimum length still have the last word.
    const bool snap = snapActive();
    if (snap && ! dragLoop)
        frame = snapCropPoint (frame, end ? a : b, end, take.grid, sampleRate, length, minCropLength (sampleRate), snapStepBeats());
    (end ? b : a) = frame;
    if (snap && dragLoop)
        snapLoop (a, b, end, take.grid, sampleRate, length, snapStepBeats(), true); // B1: the other flag stays put
    if (! (dragLoop && teMutant (mutLoopNoClamp)))
        clampCrop (a, b, length, minCropLength (sampleRate), end);
    if (a == oldA && b == oldB)
        return;
    const auto before = end ? oldB : oldA, after = end ? b : a;
    if ((end ? a : b) != (end ? oldA : oldB))
        repaint (loopLane.getUnion (waveArea).expanded (1)); // a snapped loop: the flag that was not dragged went to its beat too
    else
    {
        // Only the span between the old and the new line (shading and handle) is repainted;
        // for a loop flag the same span of the loop lane too.
        const auto span = handleStrip (before).getUnion (handleStrip (after));
        repaint ((dragLoop ? span.withTop (loopLane.getY()) : span).getIntersection (loopLane.getUnion (waveArea).expanded (1)));
    }
    pointsMoved();
}

void TakeEditorPanel::pointsMoved()
{
    using namespace TakeEditorMath;
    if (! waiting)
        resultHeld = false;
    refreshTexts();
    writePending = true;
    if (nowMs() - lastWriteMs >= (juce::uint32) kWriteEveryMs || teMutant (mutNoThrottle))
        writeEdit();
    else
        refreshButtons();
    if (teMutant (mutDragStepPerMove) && gestureOpen)
    {
        endGesture(); // teeth: one undo step per drag move
        beginGesture();
    }
}

void TakeEditorPanel::writeEdit()
{
    if (onSetEdit && length > 0)
        onSetEdit (take.temp, currentEdit()); // a lock and one write in the processor, no file IO
    sendAuditionLevel();
    writePending = false;
    lastWriteMs = nowMs();
    refreshButtons();
}

void TakeEditorPanel::sendAuditionLevel()
{
    if (onAuditionLevel && length > 0)
        onAuditionLevel (cropStart, cropEnd, length, currentEdit());
    refreshPeakLabel();
}

void TakeEditorPanel::setReverse (bool on)
{
    if (! opened || take.edit.reverse == on)
        return;
    {
        Step step (*this);
        take.edit.reverse = on;
    }
    reverseButton.setToggleState (on, juce::dontSendNotification);
    writeEdit();
}

void TakeEditorPanel::setLevelField (double TakeEdit::EditData::* field, double value)
{
    if (! opened || take.edit.*field == value)
        return;
    {
        Step step (*this);
        take.edit.*field = value;
    }
    writeEdit();
}

void TakeEditorPanel::syncLevelBoxes()
{
    fadeInBox.setValue (take.edit.fadeInMs, juce::dontSendNotification);
    fadeOutBox.setValue (take.edit.fadeOutMs, juce::dontSendNotification);
    xfadeBox.setValue (take.edit.loopXfadeMs, juce::dontSendNotification);
    reverseButton.setToggleState (take.edit.reverse, juce::dontSendNotification);
    gainBox.setValue (take.edit.gainDb, juce::dontSendNotification);
    refreshPeakLabel();
}

double TakeEditorPanel::previewPeakDb() const
{
    if (peaks == nullptr || ! peaks->ok || length <= 0)
        return -300.0;
    const juce::int64 s = juce::jlimit<juce::int64> (0, length, cropStart);
    const juce::int64 e = juce::jlimit<juce::int64> (0, length, cropEnd > 0 ? cropEnd : length);
    const juce::int64 b0 = s / TakePeaks::kBucketFrames, b1 = (e + TakePeaks::kBucketFrames - 1) / TakePeaks::kBucketFrames;
    float pk = 0.0f;
    for (size_t lane = 0; lane < peaks->maxs.size() && lane < peaks->mins.size(); ++lane)
    {
        const auto& mx = peaks->maxs[lane];
        const auto& mn = peaks->mins[lane];
        for (juce::int64 b = b0; b < b1 && b < (juce::int64) mx.size() && b < (juce::int64) mn.size(); ++b)
            pk = juce::jmax (pk, std::abs (mx[(size_t) b]), std::abs (mn[(size_t) b]));
    }
    return pk > 0.0f ? 20.0 * std::log10 ((double) pk) : -300.0;
}

void TakeEditorPanel::refreshPeakLabel()
{
    const double raw = previewPeakDb();
    peakLabel.setText (raw <= -200.0 ? juce::String ("--") : juce::String (raw + take.edit.gainDb, 1) + " dB", juce::dontSendNotification);
    normalizeButton.setEnabled (opened && raw > -200.0);
}

void TakeEditorPanel::normalizeGain()
{
    const double raw = previewPeakDb();
#if defined (HSLINK_TEST_HOOKS)
    const bool normOff = testNormOff.load();
#else
    const bool normOff = false;
#endif
    if (! opened || raw <= -200.0 || normOff)
        return;
    // Rounded DOWN to the 0.1 dB step, so the peak never lands above -1 dBFS.
    const double g = juce::jlimit (TakeEdit::kMinGainDb, TakeEdit::kMaxGainDb, std::floor ((-1.0 - raw) * 10.0 + 1.0e-9) / 10.0);
    setLevelField (&TakeEdit::EditData::gainDb, g);
    gainBox.setValue (take.edit.gainDb, juce::dontSendNotification);
    refreshPeakLabel();
}

void TakeEditorPanel::endDrag()
{
    endGesture(); // R4: the step of a drag is pushed when it ends (state is final here)
    if (dragging == TakeEditorMath::handleNone)
        return;
    const bool bodyStill = loopBodyDrag && loopStart == loopBodyFrom;
    dragging = TakeEditorMath::handleNone;
    dragLoop = loopJustMade = loopBodyDrag = false;
    loopAnchor = -1;
    if (bodyStill && ! TakeEditorMath::teMutant (TakeEditorMath::mutLoopBodyStillWrites))
        return; // R2: a plain click on the loop bar: nothing moved, nothing written
    if (TakeEditorMath::teMutant (TakeEditorMath::mutNoUpWrite))
        return;
    writeEdit(); // always on mouse up, whatever the throttle did
}

namespace
{
    // Only the left button alone makes or drags a flag or a handle.
    bool leftOnly (const juce::ModifierKeys& m)
    {
        return m.isLeftButtonDown() && ! m.isRightButtonDown() && ! m.isMiddleButtonDown();
    }
}

void TakeEditorPanel::mouseDown (const juce::MouseEvent& e)
{
    using namespace TakeEditorMath;
    const bool anyButton = teMutant (mutNoButtonCheck);
    const bool dragOn = dragging != handleNone;
    if (! anyButton)
        endDrag(); // a press while a drag is still on (a second button) ends it with its write
    endGesture();
    beginGesture(); // R4: whatever this press and its drag change is one undo step, pushed on the mouse up
    dragLoop = loopJustMade = false;
    overviewDrag = false;
    if (overviewArea.contains (e.getPosition()) && length > 0)
    {
        overviewDrag = true;
        overviewSeek ((double) e.position.x - overviewArea.getX());
        return;
    }
    loopAnchor = -1;
    dragging = handleNone;
    warpDrag = -1;
    gridDragFrame = -1;
    if (length > 0 && (rulerArea.contains (e.getPosition()) || waveArea.contains (e.getPosition())))
    {
        // R1b: the last click is where Set 1 puts the downbeat (when no playhead shows).
        lastClickFrame = juce::jlimit ((juce::int64) 0, length, frameAtX (view(), (double) e.position.x - waveArea.getX()));
        refreshButtons();
        if (rulerArea.contains (e.getPosition()) && leftOnly (e.mods))
        {
            if (e.mods.isAltDown()) // Alt + click on the ruler: the downbeat here
            {
                setGridDownbeat (lastClickFrame);
                return;
            }
            if (e.mods.isCommandDown() && gridIsUsable()) // Ctrl/Cmd + drag on the ruler: drag the grid
            {
                gridDragFrame = lastClickFrame;
                gridDragFrom = take.grid;
                return;
            }
        }
    }
    if (warpLane.contains (e.getPosition()) && sliceMode())
    {
        // Slice mode: the lane places slice markers instead of warp markers. A click on a
        // flag takes it (Alt + click removes it); a click on empty lane adds a pinned marker.
        sliceDrag = -1;
        if (leftOnly (e.mods) && length > 0)
        {
            const int hit = sliceMarkerAt (e.getPosition());
            if (e.mods.isAltDown())
                removeSlice (hit);
            else if (hit >= 0)
            {
                sliceDrag = hit;
                sliceDownX = e.getPosition().x;
                sliceMoved = false;
            }
            else
                addSliceAt (frameAtX (sliceView(), (double) e.position.x - waveArea.getX()));
        }
        return;
    }
    if (warpLane.contains (e.getPosition()))
    {
        // The warp lane: a left press takes the marker under the pointer. Nothing else here.
        if (leftOnly (e.mods) && length > 0)
        {
            // Alt + click (Option on macOS) removes the marker under the pointer.
            const int hit = warpMarkerAt (e.getPosition());
            if (e.mods.isAltDown())
                removeWarpMarker (hit);
            else if (hit >= 0)
            {
                // R3: a click selects the marker (only it, unless it is selected already:
                // then the selection stays); Shift + click adds or removes it. The press
                // still takes the marker for a drag (Shift: free drag).
                if (e.mods.isShiftDown())
                    selectWarpMarker (hit, true);
                else if (! warpSelectedAt (hit))
                    selectWarpMarker (hit, false);
                warpDrag = hit;
            }
            else
            {
                // R3: empty lane: a box select starts (a still click clears the selection).
                warpBoxX0 = warpBoxX1 = e.getPosition().x;
                warpBoxAdd = e.mods.isShiftDown();
            }
        }
        return;
    }
    const bool inLane = loopLane.contains (e.getPosition());
    // A context click in the loop lane (right button, Ctrl + left on macOS) clears the
    // loop. It never starts a drag, and a press that ended a drag does not clear.
    LanePress act = laneTake;
    if (anyButton)
        act = inLane && e.mods.isPopupMenu() ? laneClear : laneTake;
    else if (inLane)
        act = lanePress (e.mods.isPopupMenu(), e.mods.isLeftButtonDown(), e.mods.isRightButtonDown(), e.mods.isMiddleButtonDown(), dragOn);
    else
        act = leftOnly (e.mods) ? laneTake : laneNothing;
    if (act == laneClear)
    {
        if (length > 0)
            clearLoop();
        return;
    }
    if (act == laneNothing)
        return; // middle button, right button outside the lane, two buttons at once: nothing
    if (inLane)
    {
        // The loop lane: a flag is taken, and a click while no loop is set makes one
        // there. Crop handles are never taken here.
        if (length <= 0)
            return;
        if (! hasLoop())
        {
            createLoopAt (frameAtX (view(), (double) e.position.x - loopLane.getX()));
            return;
        }
        dragging = flagAt (e.getPosition());
        if (dragging == handleNone && loopBodyAt (e.getPosition()))
        {
            // R2: the bar between the flags: the whole loop moves, its length kept.
            dragging = handleStart;
            dragLoop = loopBodyDrag = true;
            loopBodyOffset = frameAtX (view(), (double) e.position.x - loopLane.getX()) - loopStart;
            loopBodyFrom = loopStart;
            grabOffset = 0.0;
            return;
        }
        if (dragging == handleNone)
            return;
        dragLoop = true;
        const auto lf = dragging == handleEnd ? loopEnd : loopStart;
        grabOffset = e.position.x - (float) (loopLane.getX() + xOfFrame (view(), lf));
        return;
    }
    dragging = handleAt (e.getPosition());
    if (dragging == handleNone)
        return;
    const auto f = dragging == handleEnd ? cropEnd : cropStart;
    grabOffset = e.position.x - (float) (waveArea.getX() + xOfFrame (view(), f));
}

void TakeEditorPanel::mouseDrag (const juce::MouseEvent& e)
{
    using namespace TakeEditorMath;
    if (overviewDrag)
    {
        overviewSeek ((double) e.position.x - overviewArea.getX());
        return;
    }
    if (gridDragFrame >= 0)
    {
        // R1b: Ctrl/Cmd + drag on the ruler moves the grid with the pointer (from the grid at the press).
        const auto now = frameAtX (view(), (double) e.position.x - waveArea.getX());
        if (sampleRate > 0.0)
            applyGridEdit (gridShifted (gridDragFrom, (double) (now - gridDragFrame) / sampleRate));
        if (teMutant (mutDragStepPerMove) && gestureOpen)
        {
            endGesture();
            beginGesture();
        }
        return;
    }
    if (sliceDrag >= 0)
    {
        // A press that stays inside a few pixels is a click (it auditions the slice on release),
        // not a drag: the marker does not budge until the pointer has really moved.
        if (! sliceMoved && std::abs (e.getPosition().x - sliceDownX) < kSliceClickPx)
            return;
        sliceMoved = true;
        sliceDragMove (sliceDrag, frameAtX (sliceView(), (double) e.position.x - waveArea.getX()));
        return;
    }
    if (warpBoxX0 >= 0)
    {
        warpBoxX1 = juce::jlimit (warpLane.getX(), warpLane.getRight(), e.getPosition().x);
        repaint (warpLane);
        return;
    }
    if (warpDrag >= 0)
    {
        warpDragMove (frameAtX (view(), (double) e.position.x - waveArea.getX()), e.mods.isShiftDown());
        return;
    }
    if (dragging == handleNone)
        return;
    if (! leftOnly (e.mods) && ! teMutant (mutNoButtonCheck))
    {
        endDrag(); // the buttons changed under the drag: it ends here, nothing stays taken
        return;
    }
    if (loopBodyDrag)
    {
        loopBodyMoveTo (frameAtX (view(), (double) e.position.x - loopLane.getX()));
        return;
    }
    const auto frame = frameAtX (view(), (double) e.position.x - grabOffset - waveArea.getX());
    if (dragLoop && loopAnchor >= 0)
    {
        // The loop made by this mouse down stays as it is until the pointer has moved
        // 3 px. From then on the click frame is one end and the pointer the other,
        // either way round, for the whole drag; minimum length and file end still hold.
        if (loopJustMade && std::abs (e.getDistanceFromDragStartX()) < 3)
            return;
        loopJustMade = false;
        const auto minLen = minCropLength (sampleRate);
        if (teMutant (mutOldAnchor))
        {
            loopAnchor = -1; // as before o133: fixed at the start loopAtClick left, on the first step only
            if (frame < loopStart)
            {
                loopEnd = juce::jmax (loopStart, minLen);
                dragging = handleStart;
                repaint (loopLane.getUnion (waveArea));
            }
        }
        else
        {
            const bool leftward = frame < loopAnchor;
            const auto oldStart = loopStart, oldEnd = loopEnd;
            loopStart = leftward ? frame : loopAnchor;
            loopEnd = leftward ? loopAnchor : frame;
            dragging = leftward ? handleStart : handleEnd;
            if (snapActive())
                snapLoop (loopStart, loopEnd, ! leftward, take.grid, sampleRate, length, snapStepBeats());
            clampCrop (loopStart, loopEnd, length, minLen, ! leftward);
            if (loopStart != oldStart || loopEnd != oldEnd)
            {
                repaint (loopLane.getUnion (waveArea));
                pointsMoved();
            }
            return;
        }
    }
    moveHandleTo (frame);
}

void TakeEditorPanel::loopBodyMoveTo (juce::int64 pointerFrame)
{
    using namespace TakeEditorMath;
    const auto len = loopEnd - loopStart;
    auto s = pointerFrame - loopBodyOffset;
    if (snapActive() && ! teMutant (mutLoopBodyNoSnap))
    {
        auto se = s + len;
        snapLoop (s, se, false, take.grid, sampleRate, length, snapStepBeats()); // the start snaps: grid, 0, file end
    }
    s = juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, length - len), s);
    if (s != loopStart)
    {
        loopStart = s;
        loopEnd = teMutant (mutLoopBodyNoKeep) ? juce::jmax (loopEnd, s + 1) : s + len;
        repaint (loopLane.getUnion (waveArea));
        pointsMoved();
    }
}

void TakeEditorPanel::mouseUp (const juce::MouseEvent&)
{
    if (sliceDrag >= 0)
        sliceReleased (sliceDrag, sliceMoved);
    releaseDrag();
}

void TakeEditorPanel::releaseDrag()
{
    overviewDrag = false;
    gridDragFrame = -1;
    sliceDrag = -1;
    const bool warpMoved = warpDrag >= 0;
    warpDrag = -1;
    if (warpBoxX0 >= 0)
    {
        // R3: the box select ends: the markers whose pennant is inside it.
        const auto v = view();
        const int a = juce::jmin (warpBoxX0, warpBoxX1), b = juce::jmax (warpBoxX0, warpBoxX1);
        const bool add = warpBoxAdd;
        warpBoxX0 = warpBoxX1 = -1;
        if (b - a < 3)
            selectWarpInFrames (1, 0, add); // a still click: clear (Shift: keep)
        else
            selectWarpInFrames (TakeEditorMath::frameAtX (v, (double) (a - warpLane.getX())), TakeEditorMath::frameAtX (v, (double) (b - warpLane.getX())), add);
        repaint (warpLane);
    }
    if (warpMoved)
        refreshButtons(); // a hand move turns Reset markers and Apply warp on at once
    // Live warp: a marker let go while the preview plays renders the warp again (on
    // the audition's job) and swaps it in at the play position. Once per drag.
    if (warpMoved)
        sendAuditionWarp();
    endDrag();
    endGesture(); // endDrag does it too; this covers a press that took no drag
}

bool TakeEditorPanel::removeWarpMarker (int i)
{
    if (i < 0 || (std::size_t) i >= warpMarkers.size())
        return false;
    const Step step (*this);
    const auto src = warpMarkers[(std::size_t) i].srcFrame;
    if (! WarpMarkers::removeAt (warpMarkers, (std::size_t) i))
        return false;
    warpSelSrc.erase (std::remove (warpSelSrc.begin(), warpSelSrc.end(), src), warpSelSrc.end());
    markersEdited = true;
    warpTagBpm = 0.0;
    refreshButtons();
    repaint (warpLane.getUnion (waveArea));
    sendAuditionWarp();
    return true;
}

int TakeEditorPanel::addWarpMarkerAtX (double xInWave)
{
    ensureWarp();
    if (! warpButton.getToggleState() || length <= 0 || warpMarkers.size() < 2)
        return -1;
    const Step step (*this);
    // x is a warped position (the markers are drawn at dst): back to the source frame.
    auto src = WarpMarkers::mapFrame (warpMarkers, TakeEditorMath::frameAtX (view(), xInWave), false);
    if (snapGridButton.getToggleState() && gridIsUsable())
        src = juce::jlimit ((juce::int64) 0, length, snapToStep (src));
    const int at = WarpMarkers::insertAt (warpMarkers, src);
    if (at >= 0)
    {
        markersEdited = true;
        refreshButtons();
        repaint (warpLane.getUnion (waveArea));
        sendAuditionWarp();
    }
    else
        noteWarpAddRefused (src);
    return at;
}

//==============================================================================
// Slicing (slice 4c). Slice markers are frames of the file; the lane in slice mode and the
// lines through the wave show them where the file has them (no warp).
void TakeEditorPanel::sliceModeChanged()
{
    if (sliceMode())
        startOnsets(); // once per take; the list is cached and a slider move never runs it again
    refreshButtons();
    syncFooterLine(); // the warp lane cue goes in slice mode: the readout line gets its width back (and again on leaving)
    repaint();
}

void TakeEditorPanel::startOnsets()
{
    if (! opened || shared == nullptr || onsetsStarted)
        return;
    onsetsStarted = true;
    ++detectRuns;
    shared->onsetGen.store (1);
    pool.addJob ([s = shared, file = take.temp]
    {
        std::vector<SliceMarkers::Onset> out;
        bool ok = false;
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (file));
            constexpr juce::int64 kMaxFrames = 60000000; // about 21 min at 48 kHz: a longer take is not scanned
            if (rd != nullptr && rd->lengthInSamples > 0 && rd->numChannels > 0 && rd->sampleRate > 0.0 && rd->lengthInSamples <= kMaxFrames)
            {
                const auto n = (std::size_t) rd->lengthInSamples;
                const int nch = (int) juce::jmin (rd->numChannels, 2u); // left and right, averaged
                std::vector<float> mono (n, 0.0f);
                juce::AudioBuffer<float> block (nch, 65536);
                bool aborted = false;
                for (std::size_t at = 0; at < n && ! aborted; at += 65536)
                {
                    const int todo = (int) juce::jmin ((std::size_t) 65536, n - at);
                    rd->read (&block, 0, todo, (juce::int64) at, true, nch > 1);
                    for (int c = 0; c < nch; ++c)
                        for (int i = 0; i < todo; ++i)
                            mono[at + (std::size_t) i] += block.getSample (c, i) / (float) nch;
                    aborted = s->cancel.load();
                }
                if (! aborted)
                {
                    out = SliceMarkers::detect (mono.data(), n, rd->sampleRate, [s] { return s->cancel.load(); });
                    ok = ! s->cancel.load();
                }
            }
        }
        {
            const std::lock_guard<std::mutex> g (s->lock);
            s->onsets = std::move (out);
        }
        s->onsetGen.store (ok ? 2 : 3);
    });
}

void TakeEditorPanel::applyOnsets()
{
    // The first detection of a take that has no markers yet: the default sensitivity places
    // them (one undo step). A take that has markers keeps them; the list only feeds the slider.
    if (length <= 0 || ! (sampleRate > 0.0) || onsetList.empty())
        return;
    if (! SliceMarkers::sameState (slices, SliceMarkers::State {}))
        return;
    const Step step (*this);
    SliceMarkers::applySensitivity (slices, slices.sens, onsetList, length, sampleRate);
    repaint (warpLane.getUnion (waveArea));
}

void TakeEditorPanel::setSliceSens (double sens)
{
    if (! opened || length <= 0)
        return;
    const Step step (*this);
    if (sliceMutant() == 10)
    {
        onsetsStarted = onsetsReady = false; // teeth: every slider step runs detection again
        startOnsets();
    }
    if (onsetsReady && sliceMutant() != 7)
        SliceMarkers::applySensitivity (slices, sens, onsetList, length, sampleRate);
    else
        slices.sens = SliceMarkers::clampSens (sens);
    refreshButtons();
    repaint (warpLane.getUnion (waveArea));
}

int TakeEditorPanel::sliceMarkerAt (juce::Point<int> p) const
{
    if (! warpLane.contains (p) || length <= 0)
        return -1;
    const auto v = sliceView();
    int best = -1, bestD = 7;
    for (std::size_t i = 0; i < slices.s.size(); ++i)
    {
        const int x = warpLane.getX() + (int) std::floor (TakeEditorMath::xOfFrame (v, slices.s[i].src));
        const int d = std::abs (x - p.x);
        if (d < bestD)
        {
            bestD = d;
            best = (int) i;
        }
    }
    return best;
}

// Slice preview: a press on a flag that is let go without moving plays that slice once, from its
// marker to the next marker (or the crop end). Teeth (testSliceMutant): 12 = a drag plays it too,
// 13 = it plays to the end of the take, ignoring the next marker.
void TakeEditorPanel::sliceReleased (int i, bool moved)
{
    if (moved && sliceMutant() != 12)
        return;
    auditionSlice (i);
}

bool TakeEditorPanel::auditionSlice (int i)
{
    if (! opened || length <= 0 || ! onAuditionPlay || i < 0 || (std::size_t) i >= slices.s.size())
        return false;
    const juce::int64 lo = juce::jmax<juce::int64> (0, cropStart);
    const juce::int64 hi = (cropEnd > 0 && cropEnd <= length) ? cropEnd : length;
    const juce::int64 a = juce::jmax (slices.s[(std::size_t) i].src, lo);
    const juce::int64 nextAt = (std::size_t) i + 1 < slices.s.size() ? slices.s[(std::size_t) i + 1].src : hi;
    const juce::int64 b = sliceMutant() == 13 ? length : juce::jmin (nextAt, hi);
    if (b - a < 1)
        return false;
    if (onAuditionWarp)
        onAuditionWarp ({}); // the slice is a span of the source: no warp
    sentRegionStart = a;
    sentRegionEnd = b;
    sendAuditionLevel();
    onAuditionPlay (take.temp, a, b, length, false);
    refreshAudition();
    return true;
}

bool TakeEditorPanel::addSliceAt (juce::int64 frame)
{
    if (! opened || length <= 0 || sliceMutant() == 9)
        return false;
    const Step step (*this);
    const bool added = SliceMarkers::add (slices, frame, length);
    if (added)
    {
        refreshButtons();
        repaint (warpLane.getUnion (waveArea));
    }
    return added;
}

// Slice by grid: the markers become pinned markers on every stepBeats-th line of the take's grid
// (the hand grid if set, else the measured one), as one undo step. The old markers (detected,
// hand placed, suppressed) are replaced: the button says what it does and Undo brings them back.
// No usable grid: nothing changes and the result line says so. Returns the marker count, 0 when refused.
// Teeth (testSliceMutant): 16 = markers not pinned, 17 = the old markers stay, 18 = the bar button
// uses beats, 19 = no grid check (a made-up 120 bpm grid), 20 = one undo step per marker.
int TakeEditorPanel::sliceByGrid (double stepBeats)
{
    if (! opened || length <= 0 || waiting || sliceMutant() == 21) // 21 = the code before the row: the buttons do nothing
        return 0;
    auto grid = take.grid;
    if (! gridIsUsable())
    {
        if (sliceMutant() != 19)
        {
            setResult ("No beat grid to slice on. Set the grid first (Grid BPM and Set 1)", toneHint);
            return 0;
        }
        grid = { 120.0, 0.0, true, false };
    }
    if (sliceMutant() == 18)
        stepBeats = 1.0;
    const auto lines = TakeEditorMath::gridLineFrames (grid, sampleRate, length, stepBeats);
    if (lines.empty())
    {
        setResult ("The grid has no line inside the take", toneHint);
        return 0;
    }
    int placed = 0;
    if (sliceMutant() == 20)
    {
        {
            const Step step (*this);
            slices = SliceMarkers::State();
        }
        for (auto f : lines)
            placed += addSliceAt (f) ? 1 : 0;
    }
    else
    {
        SliceMarkers::State next;
        if (sliceMutant() == 17)
            next = slices;
        next.sens = slices.sens;
        for (auto f : lines)
            SliceMarkers::add (next, f, length);
        if (sliceMutant() == 16)
            for (auto& m : next.s)
                m.pinned = false;
        placed = (int) next.s.size();
        const Step step (*this);
        slices = std::move (next);
    }
    refreshButtons();
    repaint (warpLane.getUnion (waveArea));
    setResult (juce::String (placed) + (placed == 1 ? " marker" : " markers") + " on the grid", toneMade);
    return placed;
}

bool TakeEditorPanel::removeSlice (int i)
{
    if (! opened || i < 0 || (std::size_t) i >= slices.s.size())
        return false;
    const Step step (*this);
    const bool gone = SliceMarkers::removeAt (slices, i);
    refreshButtons();
    repaint (warpLane.getUnion (waveArea));
    return gone;
}

void TakeEditorPanel::sliceDragMove (int i, juce::int64 frame)
{
    if (! opened || length <= 0)
        return;
    SliceMarkers::moveTo (slices, i, frame, length);
    repaint (warpLane.getUnion (waveArea));
}

void TakeEditorPanel::exportSlices()
{
    if (! opened || waiting || length <= 0 || peakError.isNotEmpty() || slices.s.empty() || ! onExportSlices || ! onPlanSlices)
        return;
    storeSlices(); // the processor reads the markers the take holds: hand it these first
    const auto plan = onPlanSlices (take.temp);
    if (plan.count <= 0)
    {
        setResult (plan.why.isNotEmpty() ? plan.why : juce::String ("No slices to export"), toneFailed);
        refreshButtons();
        return;
    }
    if (plan.overCap && sliceMutant() != 5 && ! (sliceCapArmed && sliceArmedCount == plan.count))
    {
        // More than the cap: ask once. The same button, pressed again for the same count, goes ahead.
        sliceCapArmed = true;
        sliceArmedCount = plan.count;
        sliceArmedMarkers = (int) slices.s.size();
        setResult (juce::String (plan.count) + " slices is more than " + juce::String (SliceMarkers::kExportCap)
                       + ". Press Export again to make them all", toneHint);
        refreshButtons();
        return;
    }
    sliceCapArmed = false;
    const bool asTakes = sliceMutant() == 6 ? true : ! sliceWavButton.getToggleState();
    askedOptions = TakeEdit::EditOptions();
    makingText = "Making " + juce::String (plan.count) + (plan.count == 1 ? " slice..." : " slices...");
    stretchName.clear();
    juce::String whyNot;
    waitTicket = onExportSlices (take.temp, asTakes, whyNot);
    waiting = waitTicket != 0;
    exportingSlices = waiting;
    waitStartMs = nowMs();
    runSeen = ! onJobState;
    if (waiting)
        setResult (makingText, toneHint);
    else
        setResult (whyNot.isNotEmpty() ? whyNot : juce::String ("Could not start: the take is no longer listed or not final."), toneFailed);
    refreshButtons();
}

void TakeEditorPanel::showSliceReport (const HotStepLinkProcessor::TakeEditReport& r)
{
    waiting = false;
    waitTicket = 0;
    exportingSlices = false;
    juce::String text;
    int tone = toneMade;
    if (! r.ok || r.sliceWritten <= 0)
    {
        text = r.result.error.isNotEmpty() ? r.result.error : juce::String ("No slice was made");
        tone = toneFailed;
    }
    else
    {
        const juce::String of = r.sliceWritten < r.sliceCount ? " of " + juce::String (r.sliceCount) : juce::String();
        text = r.sliceAsTakes ? "Made " + juce::String (r.sliceWritten) + of + " slices as new takes"
                              : "Wrote " + juce::String (r.sliceWritten) + of + " slice files, not listed as takes";
        if (r.sliceOverCap)
            text << " (over " << SliceMarkers::kExportCap << ")";
        if (r.sliceWritten < r.sliceCount)
            tone = toneNothing;
    }
    setResult (text, tone);
    refreshButtons();
}

void TakeEditorPanel::paintSlices (juce::Graphics& g) const
{
    // Lines through the wave: green, solid for a pinned marker, fainter for a detected one.
    if (length <= 0 || slices.s.empty())
        return;
    const auto v = view();
    const juce::Colour green (0xff4ade80);
    for (const auto& m : slices.s)
    {
        const int x = waveArea.getX() + (int) std::floor (TakeEditorMath::xOfFrame (v, m.src));
        if (x < waveArea.getX() || x > waveArea.getRight())
            continue;
        g.setColour (green.withAlpha (m.pinned ? 0.85f : 0.55f));
        g.fillRect (juce::jmin (waveArea.getRight() - 1, x), waveArea.getY(), 1, waveArea.getHeight());
    }
}

void TakeEditorPanel::paintSliceLane (juce::Graphics& g) const
{
    // Flags in the warp lane: a pennant per marker, green, with a white dot on a pinned one.
    if (length <= 0 || (slices.s.empty() && ! sliceMode()))
        return;
    const auto v = view();
    const juce::Colour green (0xff4ade80);
    if (sliceMode())
    {
        g.setColour (green.withAlpha (0.10f));
        g.fillRect (warpLane);
        g.setColour (green.withAlpha (0.55f));
        g.fillRect (warpLane.getX(), warpLane.getY(), warpLane.getWidth(), 1);
    }
    const float y = (float) warpLane.getY() + 3.0f, hh = (float) warpLane.getHeight() - 6.0f;
    for (const auto& m : slices.s)
    {
        const double mx = TakeEditorMath::xOfFrame (v, m.src);
        if (mx < -5.0 || mx > (double) warpLane.getWidth() + 5.0)
            continue;
        const float x = (float) juce::jlimit (warpLane.getX() + 5, warpLane.getRight() - 5, warpLane.getX() + (int) std::floor (mx));
        juce::Path tag;
        tag.startNewSubPath (x - 4.0f, y);
        tag.lineTo (x + 4.0f, y);
        tag.lineTo (x + 4.0f, y + hh * 0.6f);
        tag.lineTo (x, y + hh);
        tag.lineTo (x - 4.0f, y + hh * 0.6f);
        tag.closeSubPath();
        g.setColour (green.withAlpha (m.pinned ? 1.0f : 0.75f));
        g.fillPath (tag);
        g.setColour (kBg);
        g.strokePath (tag, juce::PathStrokeType (1.0f));
        if (m.pinned)
        {
            g.setColour (kBright);
            g.fillEllipse (x - 1.5f, y + 1.5f, 3.0f, 3.0f);
        }
    }
}

void TakeEditorPanel::mouseDoubleClick (const juce::MouseEvent& e)
{
    const bool inLane = warpLane.contains (e.getPosition());
    if (inLane && sliceMode())
        return; // slice mode: the lane is not the warp lane
    if (! inLane && ! waveArea.contains (e.getPosition()))
        return;
    const int i = inLane ? warpMarkerAt (e.getPosition()) : -1;
    if (i < 0)
    {
        // Empty space with Warp on: a new marker there.
        addWarpMarkerAtX ((double) e.position.x - waveArea.getX());
        return;
    }
    warpMarkerDoubleClicked (i);
}

void TakeEditorPanel::warpMarkerDoubleClicked (int i)
{
    if (i < 0 || (std::size_t) i >= warpMarkers.size())
        return;
    const Step step (*this);
    if (! TakeEditorMath::teMutant (TakeEditorMath::mutDblClickResets) && removeWarpMarker (i)) // double-click removes a marker; the end anchors reset instead
        return;
    WarpMarkers::resetOne (warpMarkers, (std::size_t) i);
    warpTagBpm = 0.0;
    refreshButtons(); // Reset markers / Apply warp follow the moved count
    repaint (warpLane.getUnion (waveArea));
    sendAuditionWarp();
}

void TakeEditorPanel::setWarpLimitCue (int marker, const juce::String& text)
{
    warpLimitMarker = marker;
    warpLimitText = text;
    warpLimitMs = juce::Time::getMillisecondCounter();
    repaint (warpLane);
    repaint (readoutLabel.getBounds());
}

// Round A (card 5f6c3a3d): the renderer stretches a segment only inside 0.5x..2x; past it the
// segment is resampled and its pitch moves. Say so while the drag is there. The worse of the two
// segments next to marker i (the farther from the range, as a factor) names itself.
bool TakeEditorPanel::noteWarpRatio (std::size_t i)
{
    if (TakeEditorMath::teMutant (TakeEditorMath::mutWarpRatioNever) || i >= warpMarkers.size())
        return false;
    double worst = 1.0, worstFactor = 1.0;
    int issue = 0;
    for (std::size_t k = (i > 0 ? i - 1 : i); k <= i && k + 1 < warpMarkers.size(); ++k)
    {
        double ratio = 1.0;
        const int is = TakeStretch::segmentRatioIssue (warpMarkers[k + 1].srcFrame - warpMarkers[k].srcFrame,
                                                       warpMarkers[k + 1].dstFrame - warpMarkers[k].dstFrame, &ratio);
        const double factor = is < 0 ? 1.0 / ratio : ratio; // how far past the range, always >= 1 when is != 0
        if (is != 0 && factor > worstFactor)
        {
            worstFactor = factor;
            worst = ratio;
            issue = is;
        }
    }
    if (issue == 0)
        return false;
    setWarpLimitCue ((int) i, juce::String ("Stretch ") + juce::String (worst, 2) + "x: past "
                                  + (issue < 0 ? "0.5x" : "2x") + ", pitch moves");
    return true;
}

void TakeEditorPanel::noteWarpAddRefused (juce::int64 src)
{
    if (TakeEditorMath::teMutant (TakeEditorMath::mutWarpAddNoCue))
        return;
    for (std::size_t i = 0; i + 1 < warpMarkers.size(); ++i)
    {
        if (! (src >= warpMarkers[i].srcFrame && src <= warpMarkers[i + 1].srcFrame))
            continue;
        const auto dst = WarpMarkers::mapFrame (warpMarkers, src, true);
        const bool nearPrev = src - warpMarkers[i].srcFrame < WarpMarkers::kMinGapFrames || dst - warpMarkers[i].dstFrame < WarpMarkers::kMinGapFrames;
        const std::size_t who = nearPrev ? i : i + 1;
        const bool edge = who == 0 || who + 1 >= warpMarkers.size();
        setWarpLimitCue ((int) who, juce::String ("Marker not added: too close to ")
                                       + (edge ? (who == 0 ? "take start" : "take end") : (nearPrev ? "previous marker" : "next marker")));
        return;
    }
}

void TakeEditorPanel::warpDragMove (juce::int64 frame, bool shiftDown)
{
    // Horizontal only: dstFrame follows the pointer, clamped between the neighbours.
    const auto before = warpMarkers[(std::size_t) warpDrag].dstFrame;
    const auto target = warpDragTarget (frame, shiftDown);
    WarpMarkers::moveTo (warpMarkers, (std::size_t) warpDrag, target, length);
    warpTagBpm = 0.0; // a hand move: the tag tempo comes from the markers
    const auto now = warpMarkers[(std::size_t) warpDrag].dstFrame;
    if (now != target && ! TakeEditorMath::teMutant (TakeEditorMath::mutWarpLimitNever))
    {
        // R2: the drag hit its limit: the marker turns red and the lane says which.
        const bool left = target < now;
        const bool edge = left ? warpDrag == 0 : (std::size_t) warpDrag + 1 >= warpMarkers.size();
        setWarpLimitCue (warpDrag, juce::String ("Marker limit: ") + (edge ? (left ? "take start" : "take end") : (left ? "previous marker" : "next marker")));
    }
    else if (now != before)
        noteWarpRatio ((std::size_t) warpDrag);
    if (now != before)
        repaint (warpLane.getUnion (waveArea));
    if (TakeEditorMath::teMutant (TakeEditorMath::mutDragStepPerMove) && gestureOpen)
    {
        endGesture(); // teeth: one undo step per drag move
        beginGesture();
    }
}

bool TakeEditorPanel::warpSelectedAt (int i) const
{
    if (i < 0 || (std::size_t) i >= warpMarkers.size())
        return false;
    return std::find (warpSelSrc.begin(), warpSelSrc.end(), warpMarkers[(std::size_t) i].srcFrame) != warpSelSrc.end();
}

std::vector<bool> TakeEditorPanel::warpSelectionMask() const
{
    std::vector<bool> out (warpMarkers.size(), false);
    for (std::size_t i = 0; i < warpMarkers.size(); ++i)
        out[i] = warpSelectedAt ((int) i);
    return out;
}

void TakeEditorPanel::selectWarpMarker (int i, bool toggle)
{
    if (i < 0 || (std::size_t) i >= warpMarkers.size())
        return;
    const auto src = warpMarkers[(std::size_t) i].srcFrame;
    const bool was = warpSelectedAt (i);
    if (! toggle)
        warpSelSrc.clear();
    if (toggle && was)
        warpSelSrc.erase (std::remove (warpSelSrc.begin(), warpSelSrc.end(), src), warpSelSrc.end());
    else
        warpSelSrc.push_back (src);
    refreshButtons();
    repaint (warpLane.getUnion (waveArea));
}

int TakeEditorPanel::selectWarpInFrames (juce::int64 d0, juce::int64 d1, bool add)
{
    // Every marker with dst inside d0..d1 (d1 < d0 selects none); add keeps the others.
    if (! add)
        warpSelSrc.clear();
    int n = 0;
    for (std::size_t i = 0; i < warpMarkers.size(); ++i)
        if (warpMarkers[i].dstFrame >= d0 && warpMarkers[i].dstFrame <= d1)
        {
            if (! warpSelectedAt ((int) i))
                warpSelSrc.push_back (warpMarkers[i].srcFrame);
            ++n;
        }
    refreshButtons();
    repaint (warpLane.getUnion (waveArea));
    return n;
}

int TakeEditorPanel::selectWarpInLoop()
{
    ensureWarp();
    if (! hasLoop())
        return 0;
    if (TakeEditorMath::teMutant (TakeEditorMath::mutSelLoopNoBounds))
        return selectWarpInFrames (0, length, false);
    return selectWarpInFrames (loopStart, loopEnd, false);
}

int TakeEditorPanel::setPinSelected (bool pin)
{
    // F3: +PIN / -PIN on the selected markers, one undo step (stored on the step's end).
    ensureWarp();
    if (! opened || waiting)
        return 0;
    const Step undoStep (*this);
    int n = 0;
    for (std::size_t i = 0; i < warpMarkers.size(); ++i)
        if (warpSelectedAt ((int) i) && warpMarkers[i].pinned != pin)
        {
            warpMarkers[i].pinned = pin;
            ++n;
        }
    if (n > 0)
    {
        if (pin)
        {
            warpBuilt = true;
            markersEdited = true; // a pin is a hand edit: grid changes no longer replace the markers
        }
        refreshButtons();
        repaint (warpLane.getUnion (waveArea));
    }
    return n;
}

int TakeEditorPanel::quantizeSelected()
{
    // R3: the selected markers to the Quantize grid on the take's grid in effect (take.grid
    // follows the Grid row edits), at the strength in the box.
    ensureWarp();
    if (waiting || length <= 0)
        return 0;
    const Step undoStep (*this);
    const double step =TakeEditorMath::quantizeChoiceBeats (quantizeBox.getSelectedItemIndex());
    auto mask = warpSelectionMask();
    for (std::size_t i = 0; i < mask.size(); ++i)
        if (warpMarkers[i].pinned)
            mask[i] = false; // F3: a pinned marker stays put
    const int moved = TakeEditorMath::quantizeMarkers (warpMarkers, mask, TakeEditorMath::teMutant (TakeEditorMath::mutQuantDetectedGrid) ? detectedGrid : take.grid, sampleRate, length, step, quantizeStrengthBox.getValue());
    if (moved > 0)
    {
        warpTagBpm = 0.0; // a hand move: the tag tempo comes from the markers
        refreshButtons();
        repaint (warpLane.getUnion (waveArea));
        sendAuditionWarp();
    }
    return moved;
}

juce::String TakeEditorPanel::quantizeHint() const
{
    return "Shift: free drag";
}

bool TakeEditorPanel::shotDragWarp (int marker, double dstSec, bool snap)
{
    // Dev shot hook: press on the marker, one drag step to dstSec, release, as the mouse does.
    ensureWarp();
    if (length <= 0 || marker < 0 || (std::size_t) marker >= warpMarkers.size())
        return false;
    endGesture();
    beginGesture(); // as a mouse down: the drag is one undo step
    warpDrag = marker;
    warpDragMove ((juce::int64) std::llround (dstSec * sampleRate), ! snap);
    releaseDrag();
    return true;
}

void TakeEditorPanel::shotZoom (double startSec, double endSec)
{
    zoomToFrames ((juce::int64) std::llround (startSec * sampleRate), (juce::int64) std::llround (endSec * sampleRate));
}

juce::int64 TakeEditorPanel::warpDragTarget (juce::int64 dst, bool shiftDown) const
{
    // Snap to the take's beat grid (fixed, from the measured tempo); Shift is free.
    if (! shiftDown && gridIsUsable())
        dst = juce::jlimit ((juce::int64) 0, length, snapToStep (dst));
    return dst;
}

juce::int64 TakeEditorPanel::columnSource (juce::int64 d) const
{
    // A warped frame back to the source frame under it while a warp is in effect.
    const bool on = warpButton.getToggleState() && WarpMarkers::movedCount (warpMarkers) > 0; // = effectiveWarp(), no copy
    return on ? WarpMarkers::mapFrame (warpMarkers, d, false) : d;
}

void TakeEditorPanel::ensureWarp() const
{
    if (warpBuilt || length <= 0 || ! gridIsUsable())
        return;
    warpMarkers = WarpMarkers::autoPlace (length, sampleRate, take.grid.bpm, take.grid.downbeatSec, TakeEditorMath::kBeatsPerBar);
    warpBuilt = true;
}

int TakeEditorPanel::warpMarkerAt (juce::Point<int> p) const
{
    ensureWarp();
    if (! warpLane.contains (p) || length <= 0)
        return -1;
    const auto v = view();
    int best = -1, bestD = 7; // within 6 px of the handle centre
    for (std::size_t i = 0; i < warpMarkers.size(); ++i)
    {
        const int x = warpLane.getX() + (int) std::floor (TakeEditorMath::xOfFrame (v, warpMarkers[i].dstFrame));
        const int d = std::abs (p.x - x);
        if (d < bestD)
        {
            bestD = d;
            best = (int) i;
        }
    }
    return best;
}

juce::String TakeEditorPanel::warpLabelText (double pct, int room)
{
    // F4: the speed label is drawn whole or not at all: one decimal, else whole percent, else nothing.
    auto t = juce::String (pct, 1) + "%";
    if (textWidthOf (t, juce::FontOptions (10.0f)) > (float) room)
        t = juce::String (juce::roundToInt (pct)) + "%";
    // F4d: then the bare number (the hover tooltip carries the full percent), else nothing.
    if (textWidthOf (t, juce::FontOptions (10.0f)) > (float) room && ! TakeEditorMath::teMutant (TakeEditorMath::mutWarpNoFallback))
        t = juce::String (juce::roundToInt (pct));
    return textWidthOf (t, juce::FontOptions (10.0f)) <= (float) room ? t : juce::String();
}

juce::String TakeEditorPanel::warpTipAt (int x) const
{
    ensureWarp();
    if (length <= 0 || warpMarkers.empty() || TakeEditorMath::teMutant (TakeEditorMath::mutWarpNoTip))
        return {};
    const auto v = view();
    auto xAt = [&] (juce::int64 f) { return waveArea.getX() + (int) std::floor (TakeEditorMath::xOfFrame (v, f)); };
    for (std::size_t i = 0; i + 1 < warpMarkers.size(); ++i)
    {
        const double pct = WarpMarkers::regionPercent (warpMarkers, i);
        if (std::abs (pct - 100.0) < 0.05)
            continue;
        if (x >= xAt (warpMarkers[i].dstFrame) && x < xAt (warpMarkers[i + 1].dstFrame))
            return juce::String (juce::roundToInt (pct)) + "%";
    }
    return {};
}

std::vector<juce::Rectangle<int>> TakeEditorPanel::cropFlagRects() const
{
    std::vector<juce::Rectangle<int>> out;
    if (length <= 0)
        return out;
    using namespace TakeEditorMath;
    const auto v = view();
    auto at = [&] (juce::int64 f) { return waveArea.getX() + (int) std::floor (juce::jlimit (-1.0, (double) waveArea.getWidth() + 1.0, xOfFrame (v, f))); };
    const int xs = at (cropStart);
    const int xe = teMutant (mutHandleEdgeClamp) ? juce::jmin (waveArea.getRight(), at (cropEnd)) : at (cropEnd);
    if (gripShown (cropStart))
        out.push_back ({ xs, waveArea.getY(), kTabPx, kTabPx });
    if (gripShown (cropEnd))
        out.push_back ({ xe - kTabPx, waveArea.getBottom() - kTabPx, kTabPx, kTabPx });
    return out;
}

juce::String TakeEditorPanel::warpLabelFor (double pct, int x0, int x1, juce::Rectangle<int>& rect) const
{
    // F4e: no label within 0.5 % of 100 (the tooltip still gives the percent).
    rect = {};
    // (The flag mutant also turns this off: in the pinned shot only a near-100 region sits under the S flag.)
    const auto mut = TakeEditorMath::teMutantId();
    if (std::abs (pct - 100.0) < 0.5 && mut != TakeEditorMath::mutWarpNoNear100Skip && mut != TakeEditorMath::mutWarpNoFlagClear)
        return {};
    const auto cropFlags = cropFlagRects();
    const auto plate = [&] (const juce::String& t, int room)
    {
        const int tw = (int) std::ceil (textWidthOf (t, juce::FontOptions (10.0f)));
        return juce::Rectangle<int> (x0 + 2, waveArea.getY() + 2, juce::jmin (room + 2, tw + 4), 14);
    };
    const auto hitsFlag = [&] (juce::Rectangle<int> r)
    {
        for (const auto& f : cropFlags)
            if (r.intersects (f))
                return true;
        return false;
    };
    // F4e: a label under the S / E flag tries the shorter forms, else is skipped.
    int room = juce::jmax (0, x1 - x0 - 6);
    auto t = warpLabelText (pct, room);
    while (t.isNotEmpty() && hitsFlag (plate (t, room)) && ! TakeEditorMath::teMutant (TakeEditorMath::mutWarpNoFlagClear))
    {
        const auto bare = juce::String (juce::roundToInt (pct));
        const auto whole = bare + "%";
        const auto next = t.containsChar ('.') ? whole : t == whole ? bare : juce::String();
        t = next.isNotEmpty() && textWidthOf (next, juce::FontOptions (10.0f)) <= (float) room ? next : juce::String();
    }
    if (t.isNotEmpty())
        rect = plate (t, room);
    return t;
}

#if defined (HSLINK_TEST_HOOKS)
std::vector<TakeEditorPanel::WarpLabel> TakeEditorPanel::warpLabelsForTest() const
{
    // The same walk as paintWarp: every region label it would draw, with its column.
    std::vector<WarpLabel> out;
    ensureWarp();
    if (length <= 0 || warpMarkers.empty())
        return out;
    const auto v = view();
    auto xAt = [&] (juce::int64 f) { return waveArea.getX() + (int) std::floor (TakeEditorMath::xOfFrame (v, f)); };
    for (std::size_t i = 0; i + 1 < warpMarkers.size(); ++i)
    {
        const double pct = WarpMarkers::regionPercent (warpMarkers, i);
        if (std::abs (pct - 100.0) < 0.05)
            continue;
        const int x0 = xAt (warpMarkers[i].dstFrame), x1 = juce::jmin (waveArea.getRight(), xAt (warpMarkers[i + 1].dstFrame));
        const int room = juce::jmax (0, x1 - x0 - 6);
        juce::Rectangle<int> r;
        const auto t = warpLabelFor (pct, x0, x1, r);
        bool hit = false;
        for (const auto& f : cropFlagRects())
            hit = hit || (t.isNotEmpty() && r.intersects (f));
        out.push_back ({ (int) i, pct, t, t.isNotEmpty() ? textWidthOf (t, juce::FontOptions (10.0f)) : 0.0f, room, x0 + 4, warpTipAt ((x0 + x1) / 2), r, hit });
    }
    return out;
}
#endif

void TakeEditorPanel::paintWarp (juce::Graphics& g) const
{
    // Regions between markers, shaded by speed (blue faster, amber slower), with the
    // percent at the top left; then a line per marker through the waveform.
    ensureWarp();
    if (length <= 0 || warpMarkers.empty() || sliceMode())
        return;
    const auto v = view();
    const juce::Colour blue (0xff60a5fa);
    auto xAt = [&] (juce::int64 f) { return waveArea.getX() + (int) std::floor (TakeEditorMath::xOfFrame (v, f)); };
    g.setFont (juce::FontOptions (10.0f));
    for (std::size_t i = 0; i + 1 < warpMarkers.size(); ++i)
    {
        const double pct = WarpMarkers::regionPercent (warpMarkers, i);
        if (std::abs (pct - 100.0) < 0.05)
            continue;
        const int x0 = xAt (warpMarkers[i].dstFrame), x1 = juce::jmin (waveArea.getRight(), xAt (warpMarkers[i + 1].dstFrame));
        const auto c = pct > 100.0 ? blue : kAmber;
        g.setColour (c.withAlpha (0.16f));
        g.fillRect (x0, waveArea.getY(), x1 - x0, waveArea.getHeight());
    }
    if (TakeEditorMath::teMutant (TakeEditorMath::mutWarpLabelsUnderDim))
        paintWarpLabels (g); // teeth: the old order, labels under the out-of-crop dim
    for (const auto& m : warpMarkers)
    {
        const int x = xAt (m.dstFrame);
        if (x < waveArea.getX() || x > waveArea.getRight())
            continue; // out of the zoomed view
        ++warpLinesDrawn;
        g.setColour ((m.moved() ? kAmber : kAccent).withAlpha (0.45f));
        g.fillRect (juce::jmin (waveArea.getRight() - 1, x), waveArea.getY(), 1, waveArea.getHeight());
    }
}

void TakeEditorPanel::paintWarpLabels (juce::Graphics& g) const
{
    // F4f: the speed labels, painted after the out-of-crop dim so a label outside S..E keeps full contrast.
    ensureWarp();
    if (length <= 0 || warpMarkers.empty() || sliceMode())
        return;
    const auto v = view();
    auto xAt = [&] (juce::int64 f) { return waveArea.getX() + (int) std::floor (TakeEditorMath::xOfFrame (v, f)); };
    g.setFont (juce::FontOptions (10.0f));
    for (std::size_t i = 0; i + 1 < warpMarkers.size(); ++i)
    {
        const double pct = WarpMarkers::regionPercent (warpMarkers, i);
        if (std::abs (pct - 100.0) < 0.05)
            continue;
        const int x0 = xAt (warpMarkers[i].dstFrame), x1 = juce::jmin (waveArea.getRight(), xAt (warpMarkers[i + 1].dstFrame));
        // F4: the label is drawn whole or not at all: one decimal, else whole percent, else the bare number, else nothing.
        const int room = juce::jmax (0, x1 - x0 - 6);
        juce::Rectangle<int> plate;
        const auto t = warpLabelFor (pct, x0, x1, plate);
        if (t.isNotEmpty())
        {
            // F4d: kBright on a solid kBg plate (contrast 17.7:1), whatever the shading or waveform behind.
            g.setColour (kBg);
            g.fillRect (plate.reduced (0, 1));
            g.setColour (kBright);
            g.drawText (t, x0 + 4, waveArea.getY() + 2, room, 14, juce::Justification::centredLeft, false);
        }
    }
}

void TakeEditorPanel::mouseMove (const juce::MouseEvent& e)
{
    const bool onHandle = handleAt (e.getPosition()) != TakeEditorMath::handleNone || flagAt (e.getPosition()) != TakeEditorMath::handleNone
                          || warpMarkerAt (e.getPosition()) >= 0;
    setMouseCursor (onHandle ? juce::MouseCursor::LeftRightResizeCursor
                    : loopBodyAt (e.getPosition()) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

bool TakeEditorPanel::loopBodyAt (juce::Point<int> p) const
{
    // R2: the loop bar between the flags (not on a flag), where a drag moves the whole loop.
    if (length <= 0 || ! hasLoop() || ! loopLane.contains (p) || flagAt (p) != TakeEditorMath::handleNone)
        return false;
    const auto v = view();
    const double xs = loopLane.getX() + TakeEditorMath::xOfFrame (v, loopStart), xe = loopLane.getX() + TakeEditorMath::xOfFrame (v, loopEnd);
    return (double) p.x > xs && (double) p.x < xe;
}

juce::String TakeEditorPanel::getTooltip()
{
    if (length <= 0)
        return {};
    // v5b R2b: the warp lane and waveform helper texts are tooltips, not text rows.
    const auto m = getMouseXYRelative();
    if (warpLane.contains (m))
        return warpGestureHint();
    if (waveArea.contains (m))
    {
        // F4d: over a warped region the full speed percent, since its label may be a bare number or absent.
        const auto tip = warpTipAt (m.x);
        return tip.isNotEmpty() ? tip : quantizeHint();
    }
    if (! loopLane.contains (m))
        return {};
    return hasLoop() ? "Drag a flag to move the loop start or end, or the bar to move the whole loop. Right click here to clear the loop."
                     : "Click or drag here to set a loop";
}

//==============================================================================
bool TakeEditorPanel::sendDirty() const
{
    // Anything Send to takes can bake: a crop, a fade or gain, a warp with a marker moved (AUTO-WARP, a
    // drag, Warp to the Target BPM) or a hand-set grid. A loop alone is Export loop's job.
    if (! opened || length <= 0)
        return false;
    ensureWarp();
    return currentEdit().hasCrop() || take.edit.hasLevel() || WarpMarkers::movedCount (warpMarkers) > 0 || take.gridEdit.set;
}

juce::String TakeEditorPanel::sendHintText() const
{
    // The line under the waveform while nothing is framed: what Send to takes would bake, else the old nudge.
    if (! sendDirty())
        return "Move a handle first";
    juce::StringArray what;
    if (WarpMarkers::movedCount (warpMarkers) > 0)
        what.add ("warp");
    if (take.edit.hasLevel())
        what.add ("level");
    if (take.gridEdit.set)
        what.add ("grid");
    return what.isEmpty() ? juce::String ("Send to takes makes a new take") : "Send to takes bakes: " + what.joinIntoString (", ");
}

void TakeEditorPanel::sendToTakes()
{
    // One click commits whatever is pending. A pending warp is baked here (no hidden Apply warp step first);
    // otherwise the crop, level and grid edit go as one render.
    if (! opened || waiting || length <= 0 || peakError.isNotEmpty())
        return;
    ensureWarp();
    if (WarpMarkers::movedCount (warpMarkers) > 0)
    {
        applyWarp();
        return;
    }
    applyCrop();
}

void TakeEditorPanel::applyCrop()
{
    if (! opened || waiting || length <= 0 || peakError.isNotEmpty())
        return;
    const auto edit = currentEdit();
    if (! sendDirty())
        return;
    // Fit to bars with no tempo set (no host tempo, nothing typed): no Apply, never a fit at 120.
    if (! TakeEditorMath::fitApplyAllowed (fitButton.getToggleState(), fitBpm))
        return;
    TakeEdit::EditOptions options;
    options.loopRepeats = 0; // crop only
    gridOptions (options, TakeEditorMath::cropOnGrid (edit, take.grid, sampleRate, length));
    // The render moves the crop points (never the loop) to a zero crossing, after the grid.
    options.snapToZeroCrossing = zeroButton.getToggleState() && ! TakeEditorMath::teMutant (TakeEditorMath::mutZeroNotSent);
    if (fitButton.getToggleState() || TakeEditorMath::teMutant (TakeEditorMath::mutFitSendAlways))
    {
        // The render reports the whole bars of the crop it made at this tempo; nothing is stretched by it.
        options.fitBars = true;
        options.fitBpm = fitBpm;
        options.fitBeatsPerBar = TakeEditorMath::kBeatsPerBar;
    }
    startJob (edit, options, "Making the cropped take...");
}

void TakeEditorPanel::exportLoop()
{
    const bool loose = TakeEditorMath::teMutant (TakeEditorMath::mutExportLoose);
    juce::int64 xs = -1, xe = -1;
    const bool range = TakeEditorMath::exportLoopRange (cropStart, cropEnd, loopStart, loopEnd, length, xs, xe);
    if (! opened || length <= 0 || peakError.isNotEmpty() || ((waiting || ! range) && ! loose))
        return;
    if (! range)
    {
        xs = loopStart;
        xe = loopEnd;
    }
    TakeEdit::EditOptions options;
    options.loopRepeats = loose ? TakeEditorMath::kDefaultRepeats : repeats(); // a loop render: the loop region this many times
    gridOptions (options, TakeEditorMath::loopOnGrid (xs, xe, take.grid, sampleRate, length));
    if (TakeEditorMath::teMutant (TakeEditorMath::mutFitSendAlways))
    {
        options.fitBars = true;
        options.fitBpm = fitBpm;
    }
    // S/E framing without a loop bar: the framed section is the loop (render uses currentEdit's crop too)
    startJob (range ? TakeEditorMath::withLoop (currentEdit(), xs, xe) : currentEdit(), options, "Making the loop...");
}

// Apply crop and Export loop: one request by ticket, one wait, one result path.
void TakeEditorPanel::startJob (const TakeEdit::EditData& edit, const TakeEdit::EditOptions& options, const juce::String& making)
{
    askedOptions = options;
    makingText = making;
    stretchName.clear(); // Stretch to fit belongs to the Apply before this one
    juce::String whyNot;
    waitTicket = onApply ? onApply (take.temp, edit, askedOptions, whyNot) : 0;
    waiting = waitTicket != 0;
    waitStartMs = nowMs();
    // Without a job state every job counts as running from the click.
#if defined (HSLINK_TEST_HOOKS)
    const bool clockAtClick = testClockAtClick.load();
#else
    const bool clockAtClick = false;
#endif
    runSeen = ! onJobState || clockAtClick;
    if (waiting)
        setResult (making, toneHint);
    else
        setResult (whyNot.isNotEmpty() ? whyNot : juce::String ("Could not start: the take is no longer listed or not final."), toneFailed);
    refreshButtons();
}

void TakeEditorPanel::showReport (const HotStepLinkProcessor::TakeEditReport& r)
{
    waiting = false;
    waitTicket = 0;
    const int tone = TakeEditorMath::resultToneFor (r, askedOptions);
    const auto tip = TakeEditorMath::resultTipText (r, askedOptions);
    setResult (TakeEditorMath::resultText (r, askedOptions), tone);
    if (! textFits (resultLabel) && r.newName.isNotEmpty())
    {
        // One row: a long take name gives way before the words do.
        auto shorter = r;
        shorter.newName = TakeEditorMath::shortName (r.newName);
        setResult (TakeEditorMath::resultText (shorter, askedOptions), tone);
        // q3c: still too wide (a seam warning at the minimum width): only the name gives
        // way further, first k and last k characters around "...", the warning stays whole.
        // q3d: a name shorter than 2k+3 skips that k (it used to end the loop, so a 17 character
        // name never gave way and the line ran past the row).
        for (int k = 9; k >= 2 && ! textFits (resultLabel); --k)
        {
            if (r.newName.length() <= 2 * k + 3)
                continue;
            shorter.newName = r.newName.substring (0, k) + "..." + r.newName.substring (r.newName.length() - k);
            setResult (TakeEditorMath::resultText (shorter, askedOptions), tone);
        }
    }
    resultTip = tip;
    refreshClipTips();
    shownSeamLevel = tone == toneSeam ? 1 : tone == toneSeamStrong ? 2 : 0;
    // Stretch to fit: on after an Apply crop that reported a bar count and listed a new take.
    stretchName.clear();
    if (r.ok && r.newName.isNotEmpty() && askedOptions.loopRepeats == 0 && askedOptions.fitBars && r.result.bars > 0)
    {
        stretchFrom = TakeEditorMath::stretchFromBpm (r.result.outSamples, r.result.sampleRate, r.result.leftoverMs, askedOptions.fitBpm);
        stretchTo = askedOptions.fitBpm;
        stretchBars = r.result.bars;
        if (stretchFrom > 0.0)
            stretchName = r.newName;
    }
    refreshButtons();
}

void TakeEditorPanel::resetCrop()
{
    if (! opened || length <= 0)
        return;
    const Step step (*this);
    cropStart = 0;
    cropEnd = length;
    loopStart = loopEnd = -1; // Reset clears the loop too
    take.edit.fadeInMs = take.edit.fadeOutMs = take.edit.loopXfadeMs = take.edit.gainDb = 0.0; // and the level row
    take.edit.reverse = false;
    reverseButton.setToggleState (false, juce::dontSendNotification);
    if (! waiting)
        resultHeld = false;
    writeEdit();
    syncLevelBoxes();
    refreshTexts();
    repaint (loopLane.getUnion (waveArea).expanded (1));
}

void TakeEditorPanel::setResult (const juce::String& text, int tone)
{
    resultHeld = true;
    shownSeamLevel = 0;
    resultTip.clear();
    resultLabel.setColour (juce::Label::textColourId, tone == toneMade ? kGreen : tone == toneNothing || tone == toneSeam ? kAmber
                                                          : tone == toneFailed || tone == toneSeamStrong ? kRed : kDim);
    resultLabel.setText (text, juce::dontSendNotification);
    refreshClipTips();
    syncFooterLine();
    resultLabel.repaint();
}

void TakeEditorPanel::refreshTexts()
{
    juce::String info (take.tempoText);
    if (length > 0)
    {
        if (info.isNotEmpty())
            info << "  -  ";
        // Round C3d: sample rate and file length dropped from the header meta so it fits one
        // line beside POS (the length stays on the take card and in REGION & SPLICE).
        info << channels << " ch";
    }
    infoFull = info;
    infoLabel.setText (info, juce::dontSendNotification);
    fitHeaderMeta(); // r5: trailing parts dropped to fit, never cut
    readoutLabel.setText (TakeEditorMath::readout (cropStart, cropEnd, loopStart, loopEnd, length, sampleRate), juce::dontSendNotification);
    refreshRegionLabels();
    // The fit row: the whole bars of the crop region (what Apply crop renders) at the tempo of the field.
    // When Stretch to fit of that region would be a hard stretch the readout says so on a second line, in amber.
    const int fitMutant = TakeEditorMath::teMutantId();
    juce::String bars, fitWarn;
    if (fitMutant == TakeEditorMath::mutFitReadoutLoose)
        bars = TakeEditorMath::fitReadout (length, sampleRate, fitBpm);
    else if ((fitButton.getToggleState() || fitMutant == TakeEditorMath::mutFitWarnWrong) && length > 0)
    {
        bars = TakeEditorMath::fitBarsText (cropEnd - cropStart, sampleRate, fitBpm);
        fitWarn = TakeEditorMath::fitWarning (cropEnd - cropStart, sampleRate, fitBpm);
    }
    barsLabel.setColour (juce::Label::textColourId, fitWarn.isNotEmpty() ? kAmber : kText);
    barsLabel.setText (bars + fitWarn, juce::dontSendNotification);
    refreshClipTips();
    refreshNote();
}

void TakeEditorPanel::refreshButtons()
{
    refreshWarpRatio();
    autoWarpButton.setEnabled (opened && ! waiting && length > 0); // F1
    cutSpliceButton.setEnabled (opened && ! waiting && length > 0 && hasLoop()); // F2
    const bool crop = length > 0 && currentEdit().hasCrop();
    const bool loop = length > 0 && hasLoop();
    // Send to takes follows the real dirty state (a crop, a pending warp, a grid or level edit), not the crop alone.
    applyButton.setEnabled (opened && ! waiting && sendDirty() && peakError.isEmpty() && TakeEditorMath::fitApplyAllowed (fitButton.getToggleState(), fitBpm));
    {
        // D1a: Send to takes is solid pink while a region is framed (and it can be sent).
        const bool solid = applyButton.isEnabled() && loop; // framed = a loop region is set
        if ((bool) applyButton.getProperties().getWithDefault ("solid", false) != solid)
        {
            applyButton.getProperties().set ("solid", solid);
            applyButton.repaint();
        }
    }
    juce::int64 xs = -1, xe = -1;
    const bool section = TakeEditorMath::exportLoopRange (cropStart, cropEnd, loopStart, loopEnd, length, xs, xe);
    exportButton.setEnabled (opened && ! waiting && section && peakError.isEmpty()); // one job at a time: off while Apply waits too
    resetButton.setEnabled (opened && (crop || loop || (length > 0 && take.edit.hasLevel())));
    undoButton.setEnabled (opened && ! waiting && ! undoStack.empty());
    redoButton.setEnabled (opened && ! waiting && ! redoStack.empty());
    playButton.setEnabled (opened && length > 0 && peakError.isEmpty());
    {
        // R1b: the grid row needs a tempo inside the range (detected or by hand) and a known length.
        const bool g = opened && ! waiting && length > 0 && sampleRate > 0.0 && gridIsUsable();
        for (auto* b : { &gridEarlierButton, &gridLaterButton })
            b->setEnabled (g);
        gridHalfButton.setEnabled (g && take.grid.bpm * 0.5 >= TakeEdit::kMinBpm);
        gridDoubleButton.setEnabled (g && take.grid.bpm * 2.0 <= TakeEdit::kMaxBpm);
        gridSetButton.setEnabled (g); // a press with no playhead and no click does nothing
        gridBpmField.setEnabled (g);
        gridResetButton.setEnabled (opened && ! waiting && take.gridEdit.set);
    }
    {
        const auto minLen = TakeEditorMath::minCropLength (sampleRate);
        auto hs = loopStart, he = loopEnd, ds = loopStart, de = loopEnd;
        loopHalfButton.setEnabled (opened && loop && TakeEditorMath::scaleLoop (hs, he, length, minLen, false));
        loopDoubleButton.setEnabled (opened && loop && TakeEditorMath::scaleLoop (ds, de, length, minLen, true));
        gridResBox.setEnabled (opened && length > 0 && gridIsUsable());
    }
    {
        ensureWarp();
        const bool markers = opened && length > 0 && warpMarkers.size() >= 2 && peakError.isEmpty();
        const bool moved = markers && WarpMarkers::movedCount (warpMarkers) > 0;
        warpButton.setEnabled (markers);
        warpHostButton.setEnabled (markers && ! waiting && gridIsUsable() && warpTargetBpm() > 0.0);
        warpResetButton.setEnabled ((moved || (markers && markersEdited && ! TakeEditorMath::teMutant (TakeEditorMath::mutResetMovedOnly))) && ! waiting); // an added or removed marker counts too
        applyWarpButton.setEnabled (moved && ! waiting);
        bool anySel = false, selPinned = false, selUnpinned = false;
        for (std::size_t i = 0; i < warpMarkers.size(); ++i)
            if (warpSelectedAt ((int) i))
            {
                anySel = true;
                (warpMarkers[i].pinned ? selPinned : selUnpinned) = true;
            }
        pinAddButton.setEnabled (markers && selUnpinned && ! waiting); // F3
        pinRemoveButton.setEnabled (markers && selPinned && ! waiting);
        warpSelLoopButton.setEnabled (markers && hasLoop());
        // Slicing: SLICE needs a readable take; Sens waits for the detection; Export needs markers and no job.
        const bool readable = opened && length > 0 && peakError.isEmpty();
        sliceButton.setEnabled (readable);
        sliceSensBox.setEnabled (readable && sliceMode() && onsetsReady && ! waiting);
        sliceWavButton.setEnabled (readable);
        sliceBeatButton.setEnabled (readable && sliceMode() && ! waiting); // a take with no grid answers with a line, not a dead button
        sliceBarButton.setEnabled (readable && sliceMode() && ! waiting);
        sliceExportButton.setEnabled (readable && ! waiting && ! slices.s.empty());
        if (sliceCapArmed && sliceArmedMarkers != (int) slices.s.size())
            sliceCapArmed = false; // the markers changed after the question was asked: it is asked again
        sliceExportButton.setButtonText (sliceCapArmed ? "Export " + juce::String (sliceArmedCount) + "?" : juce::String ("Export slices"));
        quantizeBox.setEnabled (markers && gridIsUsable());
        quantizeStrengthBox.setEnabled (markers && gridIsUsable());
        quantizeButton.setEnabled (markers && anySel && gridIsUsable() && ! waiting);
        refreshReadouts2();
    }
    stretchButton.setEnabled (opened && ((! waiting && stretchName.isNotEmpty() && stretchFrom > 0.0) || TakeEditorMath::teMutant (TakeEditorMath::mutFitStretchLoose)));
    if (! resultHeld)
    {
        resultLabel.setColour (juce::Label::textColourId, kDim);
        resultLabel.setText (length > 0 && ! crop && ! loop && peakError.isEmpty() ? sendHintText() : juce::String(), juce::dontSendNotification);
        refreshClipTips();
        syncFooterLine();
    }
}

juce::String TakeEditorPanel::gridOffsetText() const
{
    // readouts2: the downbeat minus the anchor, wrapped to the nearest beat (the grid row
    // wraps the downbeat by whole beats and bars), in whole ms.
    if (! opened || ! gridIsUsable() || ! (take.grid.bpm > 0.0))
        return {};
    const double beat = 60.0 / take.grid.bpm;
    double d = take.grid.downbeatSec - gridAnchorSec;
    d -= beat * std::round (d / beat);
    const auto ms = (int) std::lround (d * 1000.0);
    if (ms == 0)
        return "0 ms";
    return juce::String (ms > 0 ? "+" : "") + juce::String (ms) + " ms";
}

juce::String TakeEditorPanel::warpKeepNote()
{
    // Apply warp renders only the S/E section (c97e894); this says so on the card, not only in the tooltip.
    if (TakeEditorMath::teMutant (TakeEditorMath::mutWarpKeepNoteGone))
        return {};
    return "Audio outside S/E is dropped";
}

juce::String TakeEditorPanel::warpGestureHint()
{
    // The real gestures: mouseDoubleClick (empty lane or wave adds; on a marker,
    // warpMarkerDoubleClicked removes it) and mouseDown in the warp lane (Alt + click removes).
    if (TakeEditorMath::teMutant (TakeEditorMath::mutR2HintWrong))
        return "Click to add a marker, right-click to remove";
    return "Double-click: add marker. Double-click or Alt + click a marker: remove";
}

juce::String TakeEditorPanel::warpInfoText() const
{
    if (! opened || length <= 0 || ! (sampleRate > 0.0))
        return {};
    int n = 0, first = -1;
    for (std::size_t i = 0; i < warpMarkers.size(); ++i)
        if (warpSelectedAt ((int) i))
        {
            if (first < 0)
                first = (int) i;
            ++n;
        }
    if (n == 0)
        return warpGestureHint();
    if (n == 1 || TakeEditorMath::teMutant (TakeEditorMath::mutR2CountAsOne))
        return "1 marker at " + juce::String ((double) warpMarkers[(std::size_t) first].dstFrame / sampleRate, 3) + " s";
    return juce::String (n) + " markers selected";
}

void TakeEditorPanel::sendClick()
{
    if (onAuditionClick)
        onAuditionClick (clickButton.getToggleState(), take.grid.bpm, take.grid.downbeatSec);
}

void TakeEditorPanel::refreshReadouts2()
{
    sendClick(); // the grid may have moved
    if (sampleRate > 0.0) // C6: a hand grid edit moves bar.beat.tick in POS
        playheadValue.setText (TakeEditorMath::playheadText (juce::jmax ((juce::int64) 0, playheadFrame), sampleRate, take.grid), juce::dontSendNotification);
    gridOffsetLabel.setText (gridOffsetText(), juce::dontSendNotification);
    warpInfoLabel.setText (warpInfoText(), juce::dontSendNotification);
    // v5b R2b: the warp marker line is the WARP button tooltip (card header).
    const auto info = warpInfoText();
    warpButton.setTooltip ("On: Play previews the take with the warp markers applied. Off: the plain take."
                           + (info.isNotEmpty() ? "\n" + info : juce::String()));
}

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::readouts2FitForTest() const
{
    // R2a/R2b (3aab088): the warp marker line has no row of its own; it rides on the WARP
    // tooltip. It counts as fitting when parked and carried whole by that tooltip.
    const bool warpOk = warpInfoLabel.getBounds().isEmpty()
                            ? const_cast<juce::TextButton&> (warpButton).getTooltip().contains (warpInfoLabel.getText())
                            : textFits (warpInfoLabel) && getLocalBounds().contains (warpInfoLabel.getBounds());
    return textFits (gridOffsetLabel) && ! gridOffsetLabel.getBounds().isEmpty() && getLocalBounds().contains (gridOffsetLabel.getBounds()) && warpOk;
}
#endif

#if defined (HSLINK_TEST_HOOKS)
std::vector<TakeEditorPanel::Area> TakeEditorPanel::areasForTest() const
{
    return { { "Title", titleLabel.getBounds(), false, false },      { "Close", closeButton.getBounds(), true, true },
             { "Undo", undoButton.getBounds(), true, true },         { "Redo", redoButton.getBounds(), true, true },
             { "Info line", infoLabel.getBounds(), false, false },   { "Time ruler", rulerArea, false, false },
             { "Warp lane + markers", warpLane, true, false },        { "Loop lane + loop flags", loopLane, true, false },
             { "Waveform + crop handles", waveArea, true, false },   { "Scroll bar", scrollArea, true, false },
             { "Zoom out", zoomOutButton.getBounds(), true, true },  { "Zoom in", zoomInButton.getBounds(), true, true },
             { "Zoom fit", zoomFitButton.getBounds(), true, true },     { "Zoom loop", zoomLoopButton.getBounds(), true, true },
             { "Readout", readoutLabel.getBounds(), false, false },  { "Snap to grid", snapGridButton.getBounds(), true, true },
             { "Zero crossing", zeroButton.getBounds(), true, true }, { "Snap note", noteLabel.getBounds(), false, false },
             { "Fit to bars", fitButton.getBounds(), true, true },   { "Tempo field", tempoField.getBounds(), true, true },
             { "Bars readout", barsLabel.getBounds(), false, false }, { "Stretch to fit", stretchButton.getBounds(), true, true },
             { "Play", playButton.getBounds(), true, true },         { "Stop", stopButton.getBounds(), true, true },
             { "Loop", loopButton.getBounds(), true, true },         { "A/B", abButton.getBounds(), true, true },
             { "Loop /2", loopHalfButton.getBounds(), true, true }, { "Loop x2", loopDoubleButton.getBounds(), true, true },
             { "Grid resolution", gridResBox.getBounds(), true, true },
             { "Grid resolution label", gridResLabel.getBounds(), false, false }, { "Tempo unit", tempoUnit.getBounds(), false, false },
             { "Zoom row (empty)", zoomRow, false, false },
             { "Fade in label", fadeInLabel.getBounds(), false, false }, { "Fade in", fadeInBox.getBounds(), true, true },
             { "Fade out label", fadeOutLabel.getBounds(), false, false }, { "Fade out", fadeOutBox.getBounds(), true, true },
             { "Loop xfade label", xfadeLabel.getBounds(), false, false }, { "Loop xfade", xfadeBox.getBounds(), true, true },
             { "Gain label", gainLabel.getBounds(), false, false }, { "Gain", gainBox.getBounds(), true, true },
             { "Normalize", normalizeButton.getBounds(), true, true }, { "Reverse", reverseButton.getBounds(), true, true }, { "Peak", peakLabel.getBounds(), false, false },
             { "Repeats label", repeatsLabel.getBounds(), false, false }, { "Repeats box", repeatsBox.getBounds(), true, true },
             { "Result line", resultLabel.getBounds(), false, false }, { "Reset", resetButton.getBounds(), true, true },
             { "Cancel", cancelButton.getBounds(), true, true },     { "Export loop", exportButton.getBounds(), true, true },
             { "Apply crop", applyButton.getBounds(), true, true },
             { "Warp", warpButton.getBounds(), true, true },          { "Warp to host", warpHostButton.getBounds(), true, true },
             { "Reset markers", warpResetButton.getBounds(), true, true }, { "Apply warp", applyWarpButton.getBounds(), true, true },
             { "Select in loop", warpSelLoopButton.getBounds(), true, true }, { "Quantize grid", quantizeBox.getBounds(), true, true },
             { "Quantize strength", quantizeStrengthBox.getBounds(), true, true }, { "Quantize", quantizeButton.getBounds(), true, true },
             { "Quantize to label", quantizeToLabel.getBounds(), false, false }, { "Quantize strength label", quantizeStrengthLabel.getBounds(), false, false },
             { "Grid label", gridLabel.getBounds(), false, false }, { "Grid Set 1", gridSetButton.getBounds(), true, true },
             { "Grid earlier", gridEarlierButton.getBounds(), true, true }, { "Grid later", gridLaterButton.getBounds(), true, true },
             { "Grid bpm field", gridBpmField.getBounds(), true, true },
             { "Grid half", gridHalfButton.getBounds(), true, true },
             { "Grid double", gridDoubleButton.getBounds(), true, true }, { "Reset grid", gridResetButton.getBounds(), true, true },
             { "Grid offset", gridOffsetLabel.getBounds(), false, false }, { "Warp marker line", warpInfoLabel.getBounds(), false, false }, // readouts2: +2 areas
             { "Click", clickButton.getBounds(), true, true },  // metronome: +1 area, a button
             { "Slice", sliceButton.getBounds(), true, true }, { "Slice sensitivity", sliceSensBox.getBounds(), true, true },
             { "Slice WAV only", sliceWavButton.getBounds(), true, true }, { "Export slices", sliceExportButton.getBounds(), true, true },  // slice 4c: +4 areas
             { "Slice by beat", sliceBeatButton.getBounds(), true, true }, { "Slice by bar", sliceBarButton.getBounds(), true, true } }; // slice by grid: +2 areas
}
#endif

//==============================================================================
juce::String TakeEditorPanel::fitHeaderMeta()
{
    // r5: the meta parts are separated by two spaces; drop trailing parts (and a dangling '-')
    // until the rest fits the meta width, so the line never ends in a cut '- ...'.
    const int metaW = infoLabel.getWidth();
    juce::StringArray parts; // groups split at runs of two or more spaces
    {
        juce::String cur;
        int spaces = 0;
        for (auto p = infoFull.getCharPointer(); ! p.isEmpty(); ++p)
        {
            const auto ch = *p;
            if (ch == ' ') { ++spaces; continue; }
            if (spaces >= 2 && cur.isNotEmpty()) { parts.add (cur); cur = {}; }
            else if (spaces == 1 && cur.isNotEmpty()) cur << ' ';
            spaces = 0;
            cur << juce::String::charToString (ch);
        }
        if (cur.isNotEmpty())
            parts.add (cur);
    }
    auto fits = [this, metaW] (const juce::String& t)
    {
        juce::GlyphArrangement mg;
        mg.addLineOfText (infoLabel.getFont(), t, 0.0f, 0.0f);
        return (int) std::ceil (mg.getBoundingBox (0, -1, true).getWidth()) + 6 <= metaW;
    };
    juce::String shown;
    for (int n = parts.size(); n > 0; --n)
    {
        juce::StringArray keep;
        for (int i = 0; i < n; ++i) keep.add (parts[i]);
        while (keep.size() > 0 && keep[keep.size() - 1] == "-")
            keep.remove (keep.size() - 1);
        const auto t = keep.joinIntoString ("  ");
        if (fits (t)) { shown = t; break; }
    }
    infoLabel.setText (shown, juce::dontSendNotification);
    return shown;
}

void TakeEditorPanel::resized()
{
    // Every bound derives from the panel size; the waveform takes the slack. Nothing
    // here touches a drag or the peak build (the editor calls resized() on refreshes).
    const auto c = getLocalBounds().reduced (kPad, 0);
    const int x = c.getX(), w = c.getWidth();
    const int phW = playheadOverlayW > 0 ? playheadOverlayW : kPlayheadOverlayW;
    // Round C3: one header line. Filename, then the meta (bpm, rate, ch, length) on the same
    // row, then the POS readout (playheadValue) left of Undo/Redo/Close.
    {
        // r5 header: [name][meta] ... [POS][readout] [Undo][Redo][Close]. The readout box takes the
        // width of its widest text, the name takes its full text width first, the meta gets the
        // rest and drops trailing parts (never a cut '...').
        const juce::Font mono (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 11.0f, juce::Font::plain));
        juce::GlyphArrangement pg;
        pg.addLineOfText (mono, "00.0.0 | 00.000 s", 0.0f, 0.0f);
        const int phBox = juce::jmin (phW, (int) std::ceil (pg.getBoundingBox (0, -1, true).getWidth()) + 10);
        const int undoX = c.getRight() - 88 - 8 - 56 - 4 - 56;
        const int posW = 20;
        // SPEC-7: the A/B button sits left of Undo (the zoom row has no spare width at the 1182 minimum).
        const int abX = undoX - 8 - 50;
        abButton.setBounds (abX, 14, 50, 24);
        playheadBoxBounds = { abX - 8 - phBox, 17, phBox, 18 };
        posCaption = { playheadBoxBounds.getX() - 4 - posW, 17, posW, 18 };
        const int headW = juce::jmax (80, posCaption.getX() - 8 - x);
        juce::GlyphArrangement ga;
        ga.addLineOfText (titleLabel.getFont(), titleLabel.getText(), 0.0f, 0.0f);
        const int textW = (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth()) + 8;
        const int nameW = juce::jmax (40, juce::jmin (textW, headW));
        titleLabel.setBounds (x, 12, nameW, 28);
        const int metaW = juce::jmax (0, headW - nameW - 8);
        infoLabel.setBounds (x + nameW + 8, 17, metaW, 18);
        const auto shown = fitHeaderMeta();
#if defined (HSLINK_TEST_HOOKS)
        if (std::getenv ("HSLINK_HEADER_DUMP") != nullptr)
            std::printf ("header: name %d (text %d), meta %d '%s', POS cap %d, readout %d, headW %d%c", nameW, textW, metaW,
                         shown.toRawUTF8(), posW, phBox, headW, 10);
#endif
    }
    closeButton.setBounds (c.getRight() - 88, 14, 88, 24); // C3d: 24 px like every other button (S4.2)
    redoButton.setBounds (c.getRight() - 88 - 8 - 56, 14, 56, 24);   // R4
    undoButton.setBounds (c.getRight() - 88 - 8 - 56 - 4 - 56, 14, 56, 24);
    // v5b R2a (inventory "Vertical frame", option B): the footer strip sits flush on the plate
    // bottom, the two card rows and the zoom row stack above it (gaps 8), the wave panel takes
    // the spare height. 818: waveform 290, 760: 232 (Round C1: cards 88 for value captions).
    const int padW = 112, padGap = 6, waveW = juce::jmax (40, w - padW - padGap);
    const int H = getHeight(), cardH = 88, zoomH = 30, gap = 8, footH = 24;
    const int sliceH = 30; // slice 4c: the slice row (SLICE, Sens, WAV only, Export slices) between the wave and the zoom row
    const int footY = H - footH, card2Y = footY - gap - cardH, card1Y = card2Y - gap - cardH, zoomY = card1Y - gap - zoomH;
    const int sliceY = zoomY - gap - sliceH;
    const int panelBottom = sliceY - gap;
    wavePanelFrame = { x, 44, waveW, juce::jmax (0, panelBottom - 44) };
    waveFrame = { x, kAboveWave, waveW, juce::jmax (0, panelBottom - kAxisH - kAboveWave) }; // D2: the seconds axis replaces overview + scroll strip
    zoomFrame = { x, zoomY, w, zoomH };
    sliceFrame = { x, sliceY, w, sliceH };
    footerFrame = { x, footY, w, footH };
    {
        const int t1 = 260, f1 = 280; // TIMING and FADES widths; the right card takes the rest
        cardFrames[0] = { x, card1Y, t1, cardH };
        cardFrames[1] = { x + t1 + gap, card1Y, w - t1 - gap, cardH };
        cardFrames[2] = { x, card2Y, f1, cardH };
        cardFrames[3] = { x + f1 + gap, card2Y, w - f1 - gap, cardH };
    }
    // Round C4: ruler, warp lane and loop lane butt together on the wave plate (no 2/4/2 gaps);
    // they stay three hit areas so their gestures are unchanged.
    rulerArea = { x, 44, waveW, 18 };
    // D2: the overview (seek + view drag) moved up beside the ruler.
    overviewArea = { x, 62, waveW, 13 };
    warpLane = { x, 75, waveW, 22 };   // slice 6
    loopLane = { x, 97, waveW, 20 };  // slice 2
    const auto oldWave = waveArea;
    waveArea = { x, kAboveWave, waveW, juce::jmax (40, waveFrame.getHeight()) };
    axisArea = { x, waveArea.getBottom(), waveW, kAxisH };
    scrollArea = {}; // D2: the mini scroll strip is gone; the overview box and Shift + wheel scroll
    scrollBar.setBounds (scrollArea);
    // D2a: the GRID EDIT card runs from the ruler top to the waveform bottom.
    gridPadFrame = { x + waveW + padGap, rulerArea.getY(), padW, juce::jmax (250, waveArea.getBottom() - rulerArea.getY()) };
    const juce::Rectangle<int> none;
    {
        // Zoom row: border 1 + padding 4, buttons 24 tall, centred in the 30 px row.
        int zx = zoomFrame.getX() + 5;
        const int zy = zoomFrame.getY() + 3;
        auto put = [&zx, zy] (juce::Component& c, int cw, int after) { c.setBounds (zx, zy, cw, 24); zx += cw + after; };
        put (playButton, 44, 4);      put (stopButton, 44, 10);
        put (loopButton, 38, 4);      put (loopHalfButton, 50, 4); put (loopDoubleButton, 50, 4); put (clickButton, 36, 8);
        put (snapGridButton, 38, 4);  put (zeroButton, 48, 8);
        put (zoomOutButton, 24, 4);   put (zoomInButton, 24, 4);   put (zoomFitButton, 36, 4); put (zoomLoopButton, 68, 0); // D2c: "Loop zoom"
    }
#if defined (HSLINK_TEST_HOOKS)
    if (abMutantForTest.load() == 3) // teeth: the slice-2 zoom-row slot (overlaps Loop at the minimum width)
        abButton.setBounds (zoomFrame.getX() + 5 + 44 + 4 + 44 + 10, zoomFrame.getY() + 3, 50, 24);
#endif
    // Card interiors (Round C1, 88 px): header 14 at +4, caption A 10 at +18, box A 24 at +28,
    // caption B 10 at +53, box B 24 at +63 (bottom 87); inner x = card x + 8.
    auto rowIn = [] (juce::Rectangle<int> card, int which) { return juce::Point<int> (card.getX() + 8, card.getY() + (which == 0 ? 28 : 63)); };
    cardCaptions.clear();
    lcdRects.clear();
    auto cap = [this] (juce::Rectangle<int> box, const char* text, int capW = 0)
    {
        cardCaptions.push_back ({ { box.getX(), box.getY() - 10, juce::jmax (capW, box.getWidth()), 10 }, text });
    };
    auto lcd = [this] (juce::Rectangle<int> r) { lcdRects.push_back (r); };
    using P = juce::Point<int>; // (width, gap after)
    auto lay = [] (juce::Point<int> p, std::initializer_list<std::pair<juce::Component*, juce::Point<int>>> items)
    {
        int cx = p.x;
        for (const auto& it : items)
        {
            it.first->setBounds (cx, p.y, it.second.x, 24);
            cx += it.second.x + it.second.y;
        }
    };
    {
        // TIMING & GRID. Row A: Grid BPM value box [80], Offset, Host BPM (R2b), Reset grid.
        // F4d: the - + steppers are gone (owner 2026-11-14): type, /2, x2 and Fit to bars set the tempo.
        const auto a = rowIn (cardFrames[0], 0);
        if (TakeEditorMath::teMutant (TakeEditorMath::mutBpmFieldNarrow))
            gridBpmField.setBounds (a.x + 16, a.y, 48, 24);
        else
            gridBpmField.setBounds (a.x, a.y, 80, 24);
        gridOffsetLabel.setBounds (a.x + 84, a.y, TakeEditorMath::teMutant (TakeEditorMath::mutR2Narrow) ? 20 : 48, 24);
        hostBpmLabel.setBounds (a.x + 136, a.y, 40, 24);
        gridResetButton.setBounds (a.x + 184, a.y, 60, 24);
        cap ({ a.x, a.y, 80, 24 }, "Grid BPM");
        lcd (gridBpmField.getBounds());
        cap (gridOffsetLabel.getBounds(), "Offset");
        lcd (gridOffsetLabel.getBounds());
        cap (hostBpmLabel.getBounds(), "Host BPM", 46);
        lcd (hostBpmLabel.getBounds());
        const auto b = rowIn (cardFrames[0], 1);
        tempoField.setBounds (b.x, b.y, 56, 24);
        fitButton.setBounds (b.x + 64, b.y, 60, 24);
        const bool tight = TakeEditorMath::teMutant (TakeEditorMath::mutFitRowTight);
        stretchButton.setBounds (b.x + 128 - (tight ? 100 : 0), b.y, 76, 24);
        barsLabel.setBounds (b.x + 204, b.y + 6, 40, 12); // F4b: one line (12 px), elided, full text as tooltip // the 40 px slack holds the bars readout
        cap (tempoField.getBounds(), "Target BPM", 60);
        lcd (tempoField.getBounds());
        // HOST pill and the live ratio sit in the caption strip of the Target BPM box (the card is full to its edge).
        hostPill.setBounds (b.x + 64, b.y - 11, 38, 11);
        warpRatioLabel.setBounds (b.x + 106, b.y - 11, 78, 11);
    }
    lay (rowIn (cardFrames[1], 0), { { &warpButton, P (40, 8) }, { &warpHostButton, P (70, 4) }, { &warpSelLoopButton, P (76, 8) }, { &warpResetButton, P (72, 0) } });
    {
        // Slice 4c: the slice row, like the zoom row: border 1 + padding 4, buttons 24 tall.
        lay ({ sliceFrame.getX() + 5, sliceFrame.getY() + 3 }, { { &sliceButton, P (52, 8) }, { &sliceSensBox, P (92, 8) }, { &sliceBeatButton, P (64, 4) }, { &sliceBarButton, P (56, 8) },
                                                                                       { &sliceWavButton, P (70, 4) }, { &sliceExportButton, P (96, 0) } });
        lcd (sliceSensBox.getBounds());
    }
    // D1c (owner 12:50): one horizontal gap between the bottom-card boxes and buttons, from the
    // Widescreen UI Standard V1 S4.2 (line 173: "Gap between adjacent buttons: 4-8px"); 6 so a
    // stepper + never reads as touching its neighbour, and the warp row still fits its card.
    const int cg = kCardGap;
    gridResBox.setTextBoxStyle (juce::Slider::TextBoxLeft, true, 48 - 2 * StepperSlider::kButtonW, 24);
    // Round C2: Strength has no steppers (full-width text), To is wide enough for "1/16".
    lay (rowIn (cardFrames[1], 1), { { &gridResBox, P (48, cg) }, { &quantizeStrengthBox, P (40, cg) }, { &quantizeBox, P (60, cg) },
                                     { &quantizeButton, P (52, cg) }, { &applyWarpButton, P (62, 0) } }); // C3d: To 60 for "1/16T"
    cap (gridResBox.getBounds(), "Warp res");
    lcd (gridResBox.getBounds().reduced (StepperSlider::kButtonW, 0));
    cap (quantizeStrengthBox.getBounds(), "Strength");
    lcd (quantizeStrengthBox.getBounds());
    cap (quantizeBox.getBounds(), "To");
    {
        // FADES & LEVEL: the boxes carry their value only (labels parked; R2b names them).
#if defined (HSLINK_TEST_HOOKS)
        const bool oldLevelLayout = testOldLevelLayout.load();
#else
        const bool oldLevelLayout = false;
#endif
        const bool old = oldLevelLayout; // teeth LF_OLD_LAYOUT
        juce::Slider* const boxes[] = { &fadeInBox, &fadeOutBox, &xfadeBox, &gainBox };
        const int bw[] = { 72, 72, 72, 76 };
        for (int i = 0; i < 4; ++i)
        {
            boxes[i]->setTextBoxStyle (juce::Slider::TextBoxLeft, false, old ? 46 : bw[i] - 2 * StepperSlider::kButtonW, 24); // [- 16][value][+ 16]
            if (! old) // F4c: thin side borders so 2000 and +24.0 fit (the box rebuilds its label on setTextBoxStyle)
                for (auto* child : boxes[i]->getChildren())
                    if (auto* l = dynamic_cast<juce::Label*> (child))
                        l->setBorderSize ({ 1, 1, 1, 1 });
        }
        lay (rowIn (cardFrames[2], 0), { { &fadeInBox, P (72, cg) }, { &fadeOutBox, P (72, cg) }, { &xfadeBox, P (72, 0) } });
        lay (rowIn (cardFrames[2], 1), { { &gainBox, P (76, cg) }, { &normalizeButton, P (58, cg) }, { &reverseButton, P (48, cg) }, { &peakLabel, P (64, 0) } });
        const char* const capN[] = { "In ms", "Out ms", "Xf ms", "Gain dB" };
        for (int i = 0; i < 4; ++i)
        {
            cap (boxes[i]->getBounds(), capN[i]);
            lcd (boxes[i]->getBounds().reduced (StepperSlider::kButtonW, 0));
        }
        cap (peakLabel.getBounds(), "Peak");
        lcd (peakLabel.getBounds());
    }
    {
        // REGION & SPLICE. Row A: Start, End, Length, Frames (60 each, gap 4); row B packed left.
        lay (rowIn (cardFrames[3], 0), { { &regionStartLabel, P (60, 4) }, { &regionEndLabel, P (60, 4) },
                                         { &regionLengthLabel, P (60, 4) }, { &regionFramesLabel, P (60, 0) } });
        const auto b = rowIn (cardFrames[3], 1);
        repeatsBox.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60 - 32, 24);
        repeatsBox.setBounds (b.x, b.y, 60, 24);
        const juce::Component* const rl[] = { &regionStartLabel, &regionEndLabel, &regionLengthLabel, &regionFramesLabel };
        const char* const rn[] = { "Start", "End", "Length", "Frames" };
        for (int i = 0; i < 4; ++i)
        {
            cap (rl[i]->getBounds(), rn[i]);
            lcd (rl[i]->getBounds());
        }
        cap (repeatsBox.getBounds(), "Repeats");
        lcd (repeatsBox.getBounds().reduced (StepperSlider::kButtonW, 0));
        cutSpliceButton.setBounds (b.x + 68, b.y, 66, 24);
        const int expW = TakeEditorMath::teMutant (TakeEditorMath::mutExportTextNarrow) ? 64 : juce::jmin (108, cardFrames[3].getRight() - 8 - (b.x + 138)); // F4c: into the free room on the right
        const int expShift = TakeEditorMath::teMutant (TakeEditorMath::mutButtonsOverlap) ? -72 : 0;
        exportButton.setBounds (b.x + 138 + expShift, b.y, expW, 24); // Cut / Splice (66) sits at +68 in R2b
    }
    {
        // GRID EDIT pad: title strip 24, BPM LCD 62 (painted, R2b), then the action rows.
        const int px = gridPadFrame.getX() + 6, py = gridPadFrame.getY();
        gridLabel.setBounds (none); // the pad title is painted
        // r5: the BPM block (62) and the five button rows (24 each) spread evenly over the card
        // body under the 24 px title strip: equal gaps above, between and below.
        const int bodyTop = py + 24, bodyH = gridPadFrame.getBottom() - bodyTop;
        const int gapY = juce::jmax (4, (bodyH - 62 - 5 * 24) / 7);
        gridLcdY = 24 + gapY;
        int ry = bodyTop + gapY + 62 + gapY;
        int rowY[5];
        for (int i = 0; i < 5; ++i) { rowY[i] = ry; ry += 24 + gapY; }
        autoWarpButton.setBounds (px, rowY[0], 100, 24);
        gridSetButton.setBounds (px, rowY[1], 100, 24);
        gridEarlierButton.setBounds (px, rowY[2], 48, 24);
        gridLaterButton.setBounds (px + 52, rowY[2], 48, 24);
        gridHalfButton.setBounds (px, rowY[3], 48, 24);
        gridDoubleButton.setBounds (px + 52, rowY[3], 48, 24);
        pinAddButton.setBounds (px, rowY[4], 48, 24);
#if defined (HSLINK_TEST_HOOKS)
        if (std::getenv ("HSLINK_HEADER_DUMP") != nullptr)
            std::printf ("gridpad: card y %d..%d (h %d), gap %d, LCD %d..%d, rows %d %d %d %d %d (bottom %d), wave h %d%c",
                         py, gridPadFrame.getBottom(), gridPadFrame.getHeight(), gapY, py + gridLcdY, py + gridLcdY + 62,
                         rowY[0], rowY[1], rowY[2], rowY[3], rowY[4], rowY[4] + 24, waveArea.getHeight(), 10);
#endif
        pinRemoveButton.setBounds (px + 52, rowY[4], 48, 24);
    }
    {
        // Footer strip (R2b places the text): Reset left, the readout line, Cancel, Send to takes.
        auto f = footerFrame;
        resetButton.setBounds (f.removeFromLeft (60));
        f.removeFromLeft (6);
        applyButton.setBounds (f.removeFromRight (100));
        f.removeFromRight (6);
        cancelButton.setBounds (f.removeFromRight (60));
        f.removeFromRight (6);
        footerTextFrame = f;
        syncFooterLine(); // F4b: the labels get the left slice, a lane cue the right slice
        warpInfoLabel.setBounds (none); // R2b: becomes the WARP tooltip
    }
    // Parked until R2b: these labels have no inventory home of their own.
    for (juce::Component* parked : { (juce::Component*) &noteLabel, (juce::Component*) &tempoUnit, (juce::Component*) &gridBpmUnit,
                                (juce::Component*) &repeatsLabel, (juce::Component*) &gridResLabel, (juce::Component*) &quantizeToLabel,
                                (juce::Component*) &quantizeStrengthLabel, (juce::Component*) &fadeInLabel, (juce::Component*) &fadeOutLabel,
                                (juce::Component*) &xfadeLabel, (juce::Component*) &gainLabel })
        parked->setBounds (none);
    snapRow = fitRow = zoomRow = none;
    // The playhead readout: in the title row, just left of Undo, so it never covers the
    // ruler, the warp markers or the loop flags (owner 2026-11-13: it was blocking the markers).
    playheadValue.setBounds (playheadBoxBounds);
    if (playheadValue.getText().isEmpty()) // C3b: POS shows 0 when no playhead is running
        playheadValue.setText (TakeEditorMath::playheadText (juce::jmax ((juce::int64) 0, playheadFrame), sampleRate, take.grid), juce::dontSendNotification);
    playheadValue.setVisible (playheadValue.getText().isNotEmpty());
    if (waveArea.getWidth() != oldWave.getWidth() || waveArea.getHeight() != oldWave.getHeight())
    {
        waveDirty = true;
        zoomChanged(); // the zoom cap and scroll range follow the width
    }
}

void TakeEditorPanel::renderWave()
{
    waveDirty = false;
    const int w = waveArea.getWidth(), h = waveArea.getHeight();
    if (peaks == nullptr || w < 1 || h < 1)
    {
        waveImage = {};
        return;
    }
    waveImage = juce::Image (juce::Image::ARGB, w, h, true);
    juce::Graphics g (waveImage);
    const auto v = view();
    const bool warpOn = ! effectiveWarp().empty();
    const int lanes = juce::jmax (1, peaks->lanes), gapPx = 2;
    const float laneH = (float) (h - gapPx * (lanes - 1)) / (float) lanes;
    // D2 (display only): the tallest peak of the take reaches kWavePeakFill of the lane half-height.
    float peakAbs = 0.0f;
    for (int lane = 0; lane < lanes; ++lane)
    {
        float lo = 0.0f, hi = 0.0f;
        if (TakePeaks::columnMinMax (*peaks, lane, 0, (double) juce::jmax ((juce::int64) 1, peaks->length), lo, hi))
            peakAbs = juce::jmax (peakAbs, std::abs (lo), std::abs (hi));
    }
    const float gain = peakAbs > 1.0e-4f ? juce::jlimit (0.25f, 32.0f, kWavePeakFill / peakAbs) : 1.0f;
    waveGain = gain;
    wavePeakAbs = peakAbs;
    for (int lane = 0; lane < lanes; ++lane)
    {
        const float top = (float) lane * (laneH + (float) gapPx), mid = top + 0.5f * laneH, half = 0.5f * laneH - 2.0f;
        g.setColour (kEdge);
        g.fillRect (0.0f, mid, (float) w, 1.0f);
        g.setColour (kText.withAlpha (0.9f));
        for (int px = 0; px < w; ++px)
        {
            float lo = 0.0f, hi = 0.0f;
            // The column covers warped frames [d0, d1); with a warp in effect the source
            // frames under it come back through the marker map, so the picture is what Play hears.
            const auto d0 = v.firstFrame + (juce::int64) std::llround (px * v.framesPerPixel);
            const auto s0 = columnSource (d0);
            double span = v.framesPerPixel;
            if (warpOn)
            {
                const auto d1 = v.firstFrame + (juce::int64) std::llround ((px + 1) * v.framesPerPixel);
                span = juce::jmax (1.0, (double) (columnSource (d1) - s0));
            }
            if (! TakePeaks::columnMinMax (*peaks, lane, s0, span, lo, hi))
                continue;
            const float y1 = mid - juce::jlimit (-1.0f, 1.0f, hi * gain) * half, y2 = mid - juce::jlimit (-1.0f, 1.0f, lo * gain) * half;
            g.fillRect ((float) px, y1, 1.0f, juce::jmax (1.0f, y2 - y1));
        }
    }
}

int TakeEditorPanel::rulerClipNow() const
{
    // Ticks and labels stop short of the playhead readout only while it is shown; with no
    // readout they run the full ruler width.
    // The readout moved out of the ruler (title row), so the ruler always runs full width.
    const bool overlay = TakeEditorMath::teMutant (TakeEditorMath::mutRulerAlwaysClip);
    return overlay ? rulerClipRight (rulerArea.getRight(), rulerArea.getWidth(), playheadOverlayW > 0 ? playheadOverlayW : kPlayheadOverlayW)
                   : rulerArea.getRight();
}

void TakeEditorPanel::paintRuler (juce::Graphics& g) const
{
    g.setColour (kEdge);
    g.fillRect (rulerArea.getX(), rulerArea.getBottom() - 1, rulerArea.getWidth(), 1);
    if (length <= 0 || ! (sampleRate > 0.0))
        return;
    const int clipR = rulerClipNow();
    if (! beatCache.empty())
    {
        // Beats: a short tick per beat, a longer one per bar, bar numbers thinned by beatLines.
        g.setFont (juce::FontOptions (10.0f));
        for (const auto& b : beatCache)
        {
            const int x = rulerBarX (b.x), th = b.bar ? 8 : 4;
            if (x >= clipR)
                continue;
            g.setColour (kDim.withAlpha (b.bar ? 0.9f : 0.55f));
            g.fillRect (x, rulerArea.getBottom() - th, 1, th);
            if (b.label > 0 && x + 3 + 30 <= clipR)
            {
                g.setColour (kDim);
                g.drawText (juce::String (b.label), x + 3, rulerArea.getY(), 30, rulerArea.getHeight() - 2, juce::Justification::centredLeft, false);
            }
            else if (b.tagBar > 0 && x + 3 + 40 <= clipR)
            {
                auto t = juce::String (b.tagBar) + "." + juce::String (b.tagBeat);
                if (b.tagPart > 0)
                    t << "." << b.tagPart;
                g.setColour (kDim.withAlpha (0.8f));
                g.drawText (t, x + 3, rulerArea.getY(), 40, rulerArea.getHeight() - 2, juce::Justification::centredLeft, false);
            }
        }
        return;
    }
    const auto rv = view();
    const double seconds = (double) length / sampleRate, pxPerSec = sampleRate / rv.framesPerPixel;
    const double t0 = (double) rv.firstFrame / sampleRate, t1 = t0 + (double) rulerArea.getWidth() / pxPerSec;
    double step = 600.0;
    for (double s : { 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0 })
        if (s * pxPerSec >= 56.0)
        {
            step = s;
            break;
        }
    g.setFont (juce::FontOptions (10.0f));
    for (int k = (int) std::ceil (t0 / step - 1.0e-9); k * step <= juce::jmin (seconds, t1) + 1.0e-9; ++k)
    {
        const double t = k * step;
        const int x = rulerArea.getX() + (int) std::lround ((t - t0) * pxPerSec);
        g.setColour (kDim.withAlpha (0.7f));
        if (x >= clipR)
            break;
        g.fillRect (x, rulerArea.getBottom() - 6, 1, 6);
        juce::String label;
        if (seconds >= 60.0)
            label = juce::String ((int) (t / 60.0)) + ":" + juce::String ((int) std::lround (t) % 60).paddedLeft ('0', 2);
        else
            label = juce::String (t, step < 0.1 ? 2 : step < 1.0 ? 1 : 0) + " s";
        if (x + 3 + 44 <= clipR) // a label that would run under the playhead overlay is left out
        {
            g.setColour (kDim);
            g.drawText (label, x + 3, rulerArea.getY(), 44, rulerArea.getHeight() - 2, juce::Justification::centredLeft, false);
        }
    }
}

// Ruler / seconds axis: one x rule for both, so bar 2 at 120 bpm sits on the 2 s tick.
// Both round to the nearest pixel from the same view (rulerArea and axisArea share x).
int TakeEditorPanel::rulerBarX (double beatX) const
{
    const int shift = TakeEditorMath::teMutant (TakeEditorMath::mutRulerShift8) ? 8 : 0;
    return rulerArea.getX() + (int) std::lround (beatX) + shift;
}

int TakeEditorPanel::axisTickX (double t, double t0, double pxPerSec) const
{
    return axisArea.getX() + (int) std::lround ((t - t0) * pxPerSec);
}

#if defined (HSLINK_TEST_HOOKS)
std::vector<std::pair<int, int>> TakeEditorPanel::rulerBarTicksForTest()
{
    std::vector<std::pair<int, int>> out;
    if (length > 0)
        TakeEditorMath::beatLines (view(), take.grid, sampleRate, beatCache, gridResolution);
    for (const auto& b : beatCache)
        if (b.bar)
            out.push_back ({ (int) (b.beat / TakeEditorMath::kBeatsPerBar) + 1, rulerBarX (b.x) });
    return out;
}
#endif

#if defined (HSLINK_TEST_HOOKS)
std::vector<std::pair<double, int>> TakeEditorPanel::axisTicksForTest() const
{
    std::vector<std::pair<double, int>> out;
    if (axisArea.isEmpty() || length <= 0 || ! (sampleRate > 0.0))
        return out;
    const auto rv = view();
    const double pxPerSec = sampleRate / rv.framesPerPixel, t0 = (double) rv.firstFrame / sampleRate;
    for (int s = 0; s <= (int) ((double) length / sampleRate); ++s)
        out.push_back ({ (double) s, axisTickX ((double) s, t0, pxPerSec) });
    return out;
}
#endif

// D2: a clean seconds axis under the waveform (ticks + labels in seconds, like the v5b mockup).
void TakeEditorPanel::paintSecondsAxis (juce::Graphics& g) const
{
    if (axisArea.isEmpty() || length <= 0 || ! (sampleRate > 0.0))
        return;
    const auto rv = view();
    const double seconds = (double) length / sampleRate, pxPerSec = sampleRate / rv.framesPerPixel;
    const double t0 = (double) rv.firstFrame / sampleRate, t1 = t0 + (double) axisArea.getWidth() / pxPerSec;
    double step = 600.0;
    for (double s : { 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0 })
        if (s * pxPerSec >= 56.0)
        {
            step = s;
            break;
        }
    g.setFont (juce::FontOptions (10.0f));
    for (int k = (int) std::ceil (t0 / step - 1.0e-9); k * step <= juce::jmin (seconds, t1) + 1.0e-9; ++k)
    {
        const double t = k * step;
        const int x = axisTickX (t, t0, pxPerSec);
        if (x >= axisArea.getRight())
            break;
        g.setColour (kDim.withAlpha (0.7f));
        g.fillRect (x, axisArea.getY(), 1, 4);
        juce::String label;
        if (seconds >= 60.0)
            label = juce::String ((int) (t / 60.0)) + ":" + juce::String ((int) std::lround (t) % 60).paddedLeft ('0', 2);
        else
            label = juce::String (t, step < 0.1 ? 2 : step < 1.0 ? 1 : 0) + " s";
        if (x + 3 + 44 <= axisArea.getRight())
        {
            g.setColour (kDim);
            g.drawText (label, x + 3, axisArea.getY() + 1, 44, axisArea.getHeight() - 1, juce::Justification::centredLeft, false);
        }
    }
}

void TakeEditorPanel::paint (juce::Graphics& g)
{
    warpFlagsDrawn = warpLinesDrawn = laneCuesDrawn = 0;
    g.fillAll (kPanel);
    g.setColour (kEdge);
    g.drawRect (getLocalBounds().expanded (1, 0), 1);
    // The beats in view (none without a usable grid: the ruler shows seconds then).
    if (length > 0)
        TakeEditorMath::beatLines (view(), take.grid, sampleRate, beatCache, gridResolution);
    else
        beatCache.clear();
    paintRuler (g);
    paintSecondsAxis (g);
    paintLayoutFrame (g);
    paintGridLcd (g);
    if (! posCaption.isEmpty() && playheadValue.isVisible())
    {
        g.setColour (kDim);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText ("POS", posCaption, juce::Justification::centredRight, false);
    }
    if (scrollBar.isVisible())
    {
        // The scroll track: JUCE draws only the thumb, so the track is shown here.
        g.setColour (kEdge.withAlpha (0.6f));
        g.fillRoundedRectangle (scrollArea.toFloat().reduced (0.5f), 4.0f);
    }
    if (! overviewArea.isEmpty())
    {
        // The overview: the whole take, the loop tinted, the view as a box to drag.
        g.setColour (kField);
        g.fillRect (overviewArea);
        if (peaks != nullptr && length > 0)
        {
            const auto ov = TakeEditorMath::wholeTake (length, overviewArea.getWidth());
            const float mid = (float) overviewArea.getCentreY(), half = 0.5f * (float) overviewArea.getHeight() - 1.0f;
            g.setColour (kDim);
            for (int px = 0; px < overviewArea.getWidth(); ++px)
            {
                float lo = 0.0f, hi = 0.0f;
                if (! TakePeaks::columnMinMax (*peaks, 0, (juce::int64) std::llround (px * ov.framesPerPixel), ov.framesPerPixel, lo, hi))
                    continue;
                const float y1 = mid - juce::jlimit (-1.0f, 1.0f, hi) * half, y2 = mid - juce::jlimit (-1.0f, 1.0f, lo) * half;
                g.fillRect ((float) (overviewArea.getX() + px), y1, 1.0f, juce::jmax (1.0f, y2 - y1));
            }
            if (hasLoop())
            {
                const float xs = (float) (overviewArea.getX() + TakeEditorMath::xOfFrame (ov, loopStart));
                const float xe = (float) (overviewArea.getX() + TakeEditorMath::xOfFrame (ov, loopEnd));
                g.setColour (kAccent.withAlpha (0.25f));
                g.fillRect (xs, (float) overviewArea.getY(), juce::jmax (1.0f, xe - xs), (float) overviewArea.getHeight());
            }
            const auto v = view();
            const float bx = (float) (overviewArea.getX() + TakeEditorMath::xOfFrame (ov, v.firstFrame));
            const float bw = juce::jmax (3.0f, (float) (v.framesPerPixel * (double) v.widthPx / ov.framesPerPixel));
            g.setColour (kText.withAlpha (0.12f));
            g.fillRect (bx, (float) overviewArea.getY(), bw, (float) overviewArea.getHeight());
            g.setColour (kText.withAlpha (0.8f));
            g.drawRect (juce::Rectangle<float> (bx, (float) overviewArea.getY(), bw, (float) overviewArea.getHeight()), 1.0f);
        }
    }

    // Loop lane: the two flags and the bar between them, or how to make a loop.
    // D2d: the loop lane is part of the plate: no separate field, the bar lines run through it.
    for (const auto& b : beatCache)
    {
        if (! b.bar)
            continue;
        g.setColour (kDim.withAlpha (0.30f));
        g.fillRect (juce::jmin (loopLane.getX() + (int) std::floor (b.x), loopLane.getRight() - 1), loopLane.getY(), 1, loopLane.getHeight());
    }
    int loopXs = -1, loopXe = -1;
    bool loopShowS = false, loopShowE = false;
    if (length > 0 && hasLoop())
    {
        using namespace TakeEditorMath;
        const auto v = view();
        juce::Graphics::ScopedSaveState clipLoop (g);
        g.reduceClipRegion (loopLane);
        const int y = loopLane.getY(), h = loopLane.getHeight();
        // A flag off the view is not drawn (the old clamp pinned it to the edge); the
        // band runs to the view edge.
        loopShowS = gripShown (loopStart);
        loopShowE = gripShown (loopEnd);
        loopXs = loopLane.getX() + (int) std::floor (juce::jlimit (-1.0, (double) loopLane.getWidth() + 1.0, xOfFrame (v, loopStart)));
        loopXe = loopLane.getX() + (int) std::floor (juce::jlimit (-1.0, (double) loopLane.getWidth() + 1.0, xOfFrame (v, loopEnd)));
        if (teMutant (mutHandleEdgeClamp))
            loopXe = juce::jmin (loopLane.getRight(), loopXe);
        g.setColour (kGreen.withAlpha (0.30f));
        g.fillRect (loopXs, y + 6, loopXe - loopXs, h - 12);
        g.setColour (kGreen);
        juce::Path pennants; // each flag points into the loop
        if (loopShowS)
        {
            g.fillRect (loopXs, y, 2, h);
            pennants.addTriangle ((float) loopXs, (float) y, (float) (loopXs + kTabPx), (float) y + 0.5f * (float) h, (float) loopXs, (float) (y + h));
        }
        if (loopShowE)
        {
            g.fillRect (loopXe - 2, y, 2, h);
            pennants.addTriangle ((float) loopXe, (float) y, (float) (loopXe - kTabPx), (float) y + 0.5f * (float) h, (float) loopXe, (float) (y + h));
        }
        g.fillPath (pennants);
    }
    g.setColour (kEdge);
    g.fillRect (loopLane.getX(), loopLane.getBottom() - 1, loopLane.getWidth(), 1);

    // Warp lane: a pennant per marker, pink, amber once moved.
    ensureWarp();
    if (length > 0 && ! warpMarkers.empty())
    {
        const auto v = view();
        const float y = (float) warpLane.getY() + 3.0f, hh = (float) warpLane.getHeight() - 6.0f;
        const float limitAlpha = warpLimitMarker >= 0
            ? 1.0f - juce::jlimit (0.0f, 1.0f, (float) (juce::Time::getMillisecondCounter() - warpLimitMs) / (float) kWarpLimitFadeMs) : 0.0f;
        for (size_t mi = 0; mi < warpMarkers.size() && ! sliceMode(); ++mi) // slice mode: the warp markers are kept but not drawn
        {
            const auto& m = warpMarkers[mi];
            const double mx = TakeEditorMath::xOfFrame (v, m.dstFrame);
            if (mx < -5.0 || mx > (double) warpLane.getWidth() + 5.0)
                continue; // out of the zoomed view
            const float x = (float) juce::jlimit (warpLane.getX() + 5, warpLane.getRight() - 5,
                                                  warpLane.getX() + (int) std::floor (TakeEditorMath::xOfFrame (v, m.dstFrame)));
            juce::Path tag;
            tag.startNewSubPath (x - 5.0f, y);
            tag.lineTo (x + 5.0f, y);
            tag.lineTo (x + 5.0f, y + hh * 0.6f);
            tag.lineTo (x, y + hh);
            tag.lineTo (x - 5.0f, y + hh * 0.6f);
            tag.closeSubPath();
            ++warpFlagsDrawn;
            const bool sel = warpSelectedAt ((int) mi);
            const auto base = sel ? kBright : (m.moved() ? kAmber : kAccent);
            g.setColour ((int) mi == warpLimitMarker ? base.interpolatedWith (juce::Colours::red, limitAlpha) : base);
            g.fillPath (tag);
            if (sel)
            {
                // R3: a selected marker: white with a ring in its own colour and a bar under it.
                g.setColour (m.moved() ? kAmber : kAccent);
                g.strokePath (tag, juce::PathStrokeType (1.5f));
                g.fillRect (x - 5.0f, (float) warpLane.getBottom() - 2.0f, 10.0f, 2.0f);
            }
            if (m.pinned)
            {
                // F3: a pinned marker: solid pink tag with a dark outline and a white pin dot.
                g.setColour (kAccent);
                g.fillPath (tag);
                g.setColour (kBg);
                g.strokePath (tag, juce::PathStrokeType (1.0f));
                g.setColour (kBright);
                g.fillEllipse (x - 2.0f, y + 1.5f, 4.0f, 4.0f);
                g.setColour (kBg);
                g.fillEllipse (x - 0.75f, y + 2.75f, 1.5f, 1.5f);
            }
        }
        if (warpBoxX0 >= 0 && warpBoxX1 != warpBoxX0)
        {
            const int a = juce::jmin (warpBoxX0, warpBoxX1), b = juce::jmax (warpBoxX0, warpBoxX1);
            const juce::Rectangle<int> box (a, warpLane.getY() + 1, b - a, warpLane.getHeight() - 2);
            g.setColour (kBright.withAlpha (0.12f));
            g.fillRect (box);
            g.setColour (kBright.withAlpha (0.6f));
            g.drawRect (box, 1);
        }
        // R3 fix: lane cues sit right-aligned inside the lane, clear of the end marker tag,
        // on a dark backing so they read over markers; the text is never clipped.
        lastCueBox = {};
        auto laneCue = [&] (const juce::String& text, juce::Colour colour, float alpha)
        {
            ++laneCuesDrawn;
            const juce::Font font (juce::FontOptions (11.0f, juce::Font::bold));
            juce::GlyphArrangement ga;
            ga.addLineOfText (font, text, 0.0f, 0.0f);
            const int tw = (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth()) + 2;
            // Gap round 2: right end of the crop/loop readout line under the waveform, so it
            // covers no marker and no ruler number (the left ruler end hid bar 1).
            // Footer overdraw fix: the readout/result label keeps only the slice left of the cue
            // (syncFooterLine), so the cue takes the slice of the whole footer text frame, never
            // the label's own (already shortened) bounds.
            auto area = (footerTextFrame.isEmpty() ? readoutLabel.getBounds() : footerTextFrame).reduced (0, 1);
            const int w = juce::jmin (area.getWidth() / 2 + 40, tw + 8);
            const auto box = TakeEditorMath::teMutant (TakeEditorMath::mutCueOnLane)
                                 ? warpLane.reduced (0, 2).withTrimmedRight (16).removeFromRight (w)
                                 : area.removeFromRight (w);
            lastCueBox = box;
            g.setColour (kBg.withAlpha (0.85f * alpha));
            g.fillRoundedRectangle (box.toFloat(), 3.0f);
            g.setColour (colour.withAlpha (alpha));
            g.setFont (font);
            g.drawText (text, box.reduced (4, 0), juce::Justification::centredLeft, true); // elided, never a hard cut
        };
        // Slice mode hides the warp markers and so their cues too (testSliceMutant 14 = the cue still draws).
        const bool cuesOn = ! sliceMode() || sliceMutant() == 14;
        if (cuesOn && ! (warpLimitMarker >= 0 && limitAlpha > 0.0f) && warpHostNote.isNotEmpty())
            laneCue (warpHostNote, juce::Colour (0xffffb040), 1.0f); // B1: Warp to host with no host tempo
        // v5b R2b: "Shift: free drag" is a waveform tooltip (getTooltip), not a cue on the footer line.
        if (cuesOn && warpLimitMarker >= 0 && limitAlpha > 0.0f)
            laneCue (warpLimitText, juce::Colour (0xffff5a5a), juce::jlimit (0.0f, 1.0f, 2.0f * limitAlpha)); // full opacity for the first half of the fade
    }

    paintSliceLane (g);

    // Waveform
    g.setColour (kField);
    g.fillRect (waveArea);
    {
        // A marker move, add, remove, reset or the Warp toggle redraws the wave in warped time.
        std::uint64_t sig = warpButton.getToggleState() ? 1u : 0u;
        if (sig != 0)
            for (const auto& m : warpMarkers)
                sig = sig * 1000003u + (std::uint64_t) m.srcFrame * 31u + (std::uint64_t) m.dstFrame;
        if (sig != waveWarpSig)
        {
            waveWarpSig = sig;
            waveDirty = true;
        }
    }
    if (waveDirty)
        renderWave();
    if (waveImage.isValid())
        g.drawImageAt (waveImage, waveArea.getX(), waveArea.getY());
    else
    {
        g.setColour (kEdge);
        g.fillRect (waveArea.getX(), waveArea.getCentreY(), waveArea.getWidth(), 1);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (peakError.isNotEmpty() ? kRed : kDim);
        const auto text = peakError.isNotEmpty() ? peakError
                                                 : "Reading take... " + juce::String (shared != nullptr ? shared->percent.load() : 0) + "%";
        g.drawFittedText (text, waveArea.reduced (10, 0).withTrimmedBottom (waveArea.getHeight() / 2 + 4), juce::Justification::centredBottom, 2);
    }
    g.saveState(); // a zoomed view draws handles and lines off the waveform: clip to it
    g.reduceClipRegion (waveArea);
    for (const auto& b : beatCache) // faint beat lines, bars a little stronger
    {
        g.setColour (kDim.withAlpha (b.bar ? 0.30f : 0.13f));
        g.fillRect (juce::jmin (waveArea.getX() + (int) std::floor (b.x), waveArea.getRight() - 1), waveArea.getY(), 1, waveArea.getHeight());
    }
    paintWarp (g);
    paintSlices (g);
    if (length > 0)
    {
        using namespace TakeEditorMath;
        const auto v = view();
        auto at =[&] (juce::int64 f) { return waveArea.getX() + (int) std::floor (juce::jlimit (-1.0, (double) waveArea.getWidth() + 1.0, xOfFrame (v, f))); };
        const int xs = at (cropStart);
        const int xe = teMutant (mutHandleEdgeClamp) ? juce::jmin (waveArea.getRight(), at (cropEnd)) : at (cropEnd);
        // Outside the crop: dimmed. A handle off the view is not drawn (the dimming runs to the edge).
        g.setColour (kBg.withAlpha (0.72f));
        g.fillRect (waveArea.withRight (juce::jlimit (waveArea.getX(), waveArea.getRight(), xs)));
        g.fillRect (waveArea.withLeft (juce::jlimit (waveArea.getX(), waveArea.getRight(), xe)));
        // D2b: a subtle pink wash between the S and E markers.
        {
            const int ts = juce::jlimit (waveArea.getX(), waveArea.getRight(), xs), te = juce::jlimit (waveArea.getX(), waveArea.getRight(), xe);
            g.setColour (kAccent.withAlpha (0.07f));
            g.fillRect (ts, waveArea.getY(), juce::jmax (0, te - ts), waveArea.getHeight());
        }
        if (! TakeEditorMath::teMutant (TakeEditorMath::mutWarpLabelsUnderDim))
            paintWarpLabels (g);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        if (gripShown (cropStart))
        {
            g.setColour (kAccent);
            g.fillRect (xs, waveArea.getY(), 2, waveArea.getHeight());
            g.fillRect (xs, waveArea.getY(), kTabPx, kTabPx);                        // start grip, top
            g.setColour (kBg);
            g.drawText ("S", xs, waveArea.getY(), kTabPx, kTabPx, juce::Justification::centred, false);
        }
        if (gripShown (cropEnd))
        {
            g.setColour (kAccent);
            g.fillRect (xe - 2, waveArea.getY(), 2, waveArea.getHeight());
            g.fillRect (xe - kTabPx, waveArea.getBottom() - kTabPx, kTabPx, kTabPx); // end grip, bottom
            g.setColour (kBg);
            g.drawText ("E", xe - kTabPx, waveArea.getBottom() - kTabPx, kTabPx, kTabPx, juce::Justification::centred, false);
        }
    }
    if (loopShowS || loopShowE)
    {
        // The loop points run down through the waveform as thin lines; they are grabbed in the lane only.
        g.setColour (kGreen.withAlpha (0.55f));
        if (loopShowS)
            g.fillRect (loopXs, waveArea.getY(), 1, waveArea.getHeight());
        if (loopShowE)
            g.fillRect (juce::jmax (loopXs, loopXe - 1), waveArea.getY(), 1, waveArea.getHeight());
    }
    g.restoreState();
    g.setColour (kEdge);
    g.drawRect (waveArea, 1);
    if (const int px = playheadX(); px >= 0)
    {
        // The playhead: a thin white line through the waveform, a small marker on the ruler.
        g.setColour (juce::Colours::white);
        g.fillRect (px, waveArea.getY(), 2, waveArea.getHeight());
        juce::Path head;
        head.addTriangle ((float) px - 4.0f, (float) rulerArea.getY(), (float) px + 6.0f, (float) rulerArea.getY(), (float) px + 1.0f, (float) rulerArea.getY() + 8.0f);
        g.fillPath (head);
    }
}

//==============================================================================
// v5b R1/R2a: card outlines with headers and the GRID EDIT pad outline.
void TakeEditorPanel::paintLayoutFrame (juce::Graphics& g) const
{
    const char* const names[] = { "TIMING & GRID", "WARP & QUANTIZE", "FADES & LEVEL", "REGION & SPLICE" };
    auto card = [&g] (juce::Rectangle<int> r, const char* title)
    {
        if (r.isEmpty())
            return;
        g.setColour (kBg.withAlpha (0.55f));
        g.fillRoundedRectangle (r.toFloat(), 5.0f);
        g.setColour (kEdge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 5.0f, 1.0f);
        g.setColour (kDim);
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText (title, r.reduced (8, 0).withTop (r.getY() + 4).withHeight (14), juce::Justification::centredLeft);
    };
    for (int i = 0; i < 4; ++i)
        card (cardFrames[i], names[i]);
    card (gridPadFrame, "GRID EDIT");
    if (! cardFrames[1].isEmpty() && warpKeepNote().isNotEmpty())
    {
        // Right of the card title: what Apply warp leaves out (only S/E is rendered).
        g.setColour (kDim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (warpKeepNote(), cardFrames[1].reduced (8, 0).withTop (cardFrames[1].getY() + 4).withHeight (14).withTrimmedLeft (112),
                    juce::Justification::centredRight);
    }
    // Round C2: v5b LCD wells (dark inset, near-black edge) behind the value text.
    for (const auto& r : lcdRects)
    {
        const auto f = r.toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff04060b), f.getX(), f.getY(), juce::Colour (0xff0a0f1c), f.getX(), f.getBottom(), false));
        g.fillRoundedRectangle (f, 3.0f);
        g.setColour (juce::Colour (0xff05070c));
        g.drawRoundedRectangle (f.reduced (0.5f), 3.0f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawHorizontalLine (r.getY() + 1, f.getX() + 2.0f, f.getRight() - 2.0f);
    }
    g.setColour (kDim);
    g.setFont (juce::FontOptions (10.0f));
    for (const auto& c : cardCaptions)
        g.drawText (c.second, c.first, juce::Justification::centredLeft, false);
    if (! gridPadFrame.isEmpty())
    {
        g.setColour (kEdge);
        g.drawHorizontalLine (gridPadFrame.getY() + 23, (float) gridPadFrame.getX() + 6.0f, (float) gridPadFrame.getRight() - 6.0f);
    }
    if (! zoomFrame.isEmpty())
    {
        g.setColour (kEdge);
        g.drawRoundedRectangle (zoomFrame.toFloat().reduced (0.5f), 4.0f, 1.0f);
    }
    if (! sliceFrame.isEmpty())
    {
        g.setColour (kEdge);
        g.drawRoundedRectangle (sliceFrame.toFloat().reduced (0.5f), 4.0f, 1.0f);
    }
}

#if defined (HSLINK_TEST_HOOKS)
std::vector<TakeEditorPanel::LayoutItem> TakeEditorPanel::layoutRowsForTest() const
{
    std::vector<LayoutItem> r;
    auto add = [&r] (const char* row, int group, const char* name, juce::Rectangle<int> b) { r.push_back ({ row, group, { name, b, false, false } }); };
    // The vertical stack, top to bottom (y, h matter).
    add ("stack", 0, "wave panel", wavePanelFrame);
    add ("stack", 1, "slice row", sliceFrame);
    add ("stack", 2, "zoom row", zoomFrame);
    add ("stack", 3, "card row 1", cardFrames[0].getUnion (cardFrames[1]));
    add ("stack", 4, "card row 2", cardFrames[2].getUnion (cardFrames[3]));
    add ("stack", 5, "footer", footerFrame);
    // Wave panel beside the pad (x, w matter).
    add ("wavepad", 0, "wave panel", wavePanelFrame);
    add ("wavepad", 1, "GRID EDIT", gridPadFrame);
    add ("zoom", 0, "zoom row", zoomFrame);
    {
        const juce::Component* const zc[] = { &playButton, &stopButton, &loopButton, &loopHalfButton, &loopDoubleButton, &clickButton,
                                              &snapGridButton, &zeroButton, &zoomOutButton, &zoomInButton, &zoomFitButton, &zoomLoopButton };
        const char* const zn[] = { "Play", "Stop", "Loop", "Loop /2", "Loop x2", "Click", "Snap", "Zero-X", "-", "+", "Fit", "Loop zoom" };
        const int zg[] = { 0, 0, 1, 1, 1, 1, 2, 2, 3, 3, 3, 3 };
        for (int i = 0; i < 12; ++i)
            add ("zoomctl", zg[i], zn[i], zc[i]->getBounds());
    }
    add ("cards1", 0, "TIMING & GRID", cardFrames[0]);
    add ("cards1", 1, "WARP & QUANTIZE", cardFrames[1]);
    add ("cards2", 0, "FADES & LEVEL", cardFrames[2]);
    add ("cards2", 1, "REGION & SPLICE", cardFrames[3]);
    add ("waveform", 0, "waveform (planned)", waveFrame);
    add ("waveform", 1, "waveform (current)", waveArea);
    add ("footer", 0, "footer", footerFrame);
    // Round C1: one caption per card value (10 px, above its box) and the LCD wells.
    for (const auto& c : cardCaptions)
        r.push_back ({ "caption", 0, { c.second, c.first, false, false } });
    for (const auto& l : lcdRects)
        add ("lcd", 0, "lcd", l);
    return r;
}
#endif

//==============================================================================
// v5b R2b: Host BPM readout, REGION row A, the shared footer line, the GRID EDIT LCD.
void TakeEditorPanel::refreshHostBpm()
{
    const double bpm = onWarpHostBpm ? onWarpHostBpm() : onHostBpm ? onHostBpm() : 0.0;
    const double shown = bpm > 0.0 && std::isfinite (bpm) ? std::round (bpm * 10.0) / 10.0 : -1.0;
    if (shown == hostBpmShown)
        return;
    hostBpmShown = shown;
    hostBpmLabel.setText (shown > 0.0 ? juce::String (shown, 1) : juce::String ("--"), juce::dontSendNotification);
}

void TakeEditorPanel::refreshRegionLabels()
{
    const bool ok = length > 0 && sampleRate > 0.0;
    const juce::int64 a = juce::jmax<juce::int64> (0, cropStart), b = juce::jmax<juce::int64> (a, cropEnd);
    auto sec = [this] (juce::int64 f) { return juce::String ((double) f / sampleRate, 3) + " s"; };
    regionStartLabel.setText (ok ? sec (a) : juce::String ("--"), juce::dontSendNotification);
    regionEndLabel.setText (ok ? sec (b) : juce::String ("--"), juce::dontSendNotification);
    regionLengthLabel.setText (ok ? sec (b - a) : juce::String ("--"), juce::dontSendNotification);
    regionFramesLabel.setText (ok ? juce::String (b - a) : juce::String ("--"), juce::dontSendNotification);
}

void TakeEditorPanel::syncFooterLine()
{
    const bool result = resultLabel.getText().isNotEmpty();
    resultLabel.setVisible (result);
    readoutLabel.setVisible (! result);
    // F4b: the lane cue (paint, right end of the footer line) and the label never overlap:
    // while a cue shows, the label keeps only the slice left of it, elided, full text as tooltip.
    auto area = footerTextFrame;
    if (warpHostNote.isNotEmpty() && (! sliceMode() || sliceMutant() == 15) && ! area.isEmpty())
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)), warpHostNote, 0.0f, 0.0f);
        const int cueW = (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth()) + 10;
        area.removeFromRight (juce::jmin (area.getWidth() / 2 + 40, cueW + 6));
    }
    readoutLabel.setBounds (area);
    resultLabel.setBounds (area);
    refreshClipTips();
}

void TakeEditorPanel::paintGridLcd (juce::Graphics& g) const
{
    // Inventory: LCD 62 px under the pad title: "BPM" caption 10, value 22, CONF bar 8, LED line 8.
    if (gridPadFrame.isEmpty())
        return;
    const auto lcd = juce::Rectangle<int> (gridPadFrame.getX() + 6, gridPadFrame.getY() + gridLcdY, 100, 62);
    g.setColour (kField);
    g.fillRoundedRectangle (lcd.toFloat(), 3.0f);
    g.setColour (kEdge);
    g.drawRoundedRectangle (lcd.toFloat().reduced (0.5f), 3.0f, 1.0f);
    const bool usable = gridIsUsable();
    g.setColour (kDim);
    g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
    g.drawText ("BPM", lcd.getX() + 4, lcd.getY() + 3, 40, 10, juce::Justification::centredLeft, false);
    g.setColour (usable ? kAccent : kDim);
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText (usable ? TakeEditorMath::gridBpmText (take.grid.bpm) : juce::String ("--"),
                lcd.getX() + 4, lcd.getY() + 16, 92, 22, juce::Justification::centred, false);
    // CONF line: bar fill shows the state; a measured grid also shows the tempo-measure confidence as NN%.
    const auto bar = juce::Rectangle<int> (lcd.getX() + 30, lcd.getY() + 41, 66, 8);
    g.setColour (kDim);
    g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
    g.drawText ("CONF", lcd.getX() + 4, bar.getY(), 26, 8, juce::Justification::centredLeft, false);
    g.setColour (kEdge);
    g.drawRect (bar, 1);
    if (usable)
    {
        g.setColour ((take.grid.measured ? kGreen : kAmber).withAlpha (0.8f));
        g.fillRect (bar.reduced (1).withWidth (take.grid.measured ? bar.getWidth() - 2 : (bar.getWidth() - 2) / 3));
    }
    const auto confText = confBarText();
    if (confText.isNotEmpty())
    {
        g.setColour (kText);
        g.setFont (juce::FontOptions (8.0f, juce::Font::bold));
        g.drawText (confText, bar, juce::Justification::centred, false);
    }
    // LEDs: AUTO = measured grid, RAW = usable but not measured or fallback, LOW = fallback tempo.
    const char* const names[] = { "AUTO", "RAW", "LOW" };
    const int state = ! usable ? -1 : take.grid.measured ? 0 : take.grid.fallback ? 2 : 1;
    for (int i = 0; i < 3; ++i)
    {
        const int lx = lcd.getX() + 4 + i * 32;
        const int ly = lcd.getY() + 51;
        g.setColour (i == state ? (i == 0 ? kGreen : kAmber) : kEdge);
        g.fillEllipse ((float) lx, (float) ly, 6.0f, 6.0f);
        g.setColour (i == state ? kText : kDim);
        g.setFont (juce::FontOptions (8.0f));
        g.drawText (names[i], lx + 8, ly - 1, 22, 8, juce::Justification::centredLeft, false);
    }
}

#if defined (HSLINK_TEST_HOOKS)
bool TakeEditorPanel::f4WidthsForTest()
{
    // F4 width table: every string at its worst case against the room it is drawn in.
    bool ok = true;
    auto row = [&ok] (const char* what, const juce::String& t, float w, float room, bool counts)
    {
        const bool fits = w <= room;
        std::printf ("  F4 %-28s '%s' text %.1f px in %.1f px: %s%c", what, t.toRawUTF8(), (double) w, (double) room,
                     fits ? "fits" : "CLIPS", 10);
        if (counts) ok = ok && fits;
    };
    const juce::Font bf (juce::FontOptions (12.0f, juce::Font::bold));
    const float expRoom = (float) exportButton.getWidth() - 8.0f;
    row ("export short x16", "Export x16", textWidthOf ("Export x16", bf), expRoom, false);
    for (const int n : { 16, 64 })
    {
        const auto t = "Export loop x" + juce::String (n);
        row ("export after", t, textWidthOf (t, bf), expRoom, true);
    }
    auto inner = [] (const juce::Label& l) { return (float) l.getBorderSize().subtractedFrom (l.getLocalBounds()).getWidth(); };
    const auto bpmT = TakeEditorMath::gridBpmText (300.0);
    row ("grid bpm field before 48", bpmT, textWidthOf (bpmT, gridBpmField.getFont()), 48.0f - (float) gridBpmField.getBorderSize().getLeftAndRight(), false);
    row ("grid bpm field now", bpmT, textWidthOf (bpmT, gridBpmField.getFont()), inner (gridBpmField), true);
    {
        // F4d: no steppers; the field must hold "300.00" whole with at least 12 px to spare.
        const float tw = textWidthOf (bpmT, gridBpmField.getFont()), room = inner (gridBpmField);
        const bool clean = room >= tw + 12.0f;
        std::printf ("  F4d grid bpm field box %d px, inner %.1f px, '300.00' %.1f px, spare %.1f px (want >= 12): %s%c",
                     gridBpmField.getWidth(), (double) room, (double) tw, (double) (room - tw), clean ? "clean" : "TIGHT", 10);
        ok = ok && clean;
    }
    const char* const names[] = { "In", "Out", "Xf", "Gain" };
    juce::Slider* const boxes[] = { &fadeInBox, &fadeOutBox, &xfadeBox, &gainBox };
    for (int i = 0; i < 4; ++i)
    {
        juce::Label* lab = nullptr;
        for (auto* c : boxes[i]->getChildren())
            if (auto* l = dynamic_cast<juce::Label*> (c))
                lab = l;
        if (lab == nullptr) { ok = false; continue; }
        juce::String worst;
        float ww = 0.0f;
        for (const double v : { boxes[i]->getMinimum(), boxes[i]->getMaximum(), -23.9, -18.8 })
        {
            if (v < boxes[i]->getMinimum() || v > boxes[i]->getMaximum()) continue;
            const auto t = boxes[i]->getTextFromValue (v);
            const float w = textWidthOf (t, lab->getFont());
            if (w > ww) { ww = w; worst = t; }
        }
        row ((juce::String ("stepper ") + names[i]).toRawUTF8(), worst, ww, inner (*lab), true); // F4c: number only, gated
    }
    for (const double pct : { 99.9, 133.3, 66.7 })
    {
        const auto before = juce::String (pct, 1) + " %", after = juce::String (pct, 1) + "%", whole = juce::String (juce::roundToInt (pct)) + "%";
        const juce::Font f (juce::FontOptions (10.0f));
        std::printf ("  F4 warp pct %.1f: before '%s' %.1f px, after '%s' %.1f px, whole '%s' %.1f px%c", pct, before.toRawUTF8(),
                     (double) textWidthOf (before, f), after.toRawUTF8(), (double) textWidthOf (after, f), whole.toRawUTF8(), (double) textWidthOf (whole, f), 10);
    }
    const auto barsT = barsLabel.getText();
    row ("fit readout", barsT.upToFirstOccurrenceOf ("\n", false, false), textWidthOf (barsT.upToFirstOccurrenceOf ("\n", false, false), barsLabel.getFont()), inner (barsLabel), false);
    std::printf ("  F4 fit readout tooltip '%s'; footer result tooltip '%s'%c", barsLabel.getTooltip().toRawUTF8(), resultLabel.getTooltip().toRawUTF8(), 10);
    return ok;
}
#endif
