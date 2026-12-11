#pragma once
// Retroactive capture, slice 1: the pure model. A rolling tail of the last few seconds of
// the track audio, kept in memory by the audio thread, plus the bar arithmetic that turns
// "grab the last 4 bars" into a frame range. No JUCE types, so the tests can drive it with
// exact numbers. Nothing here writes a file or touches the UI; the processor wiring and the
// button are later slices.
//
// Threads: exactly one writer (push, audio thread) and one reader at a time (grab, message
// thread). push never allocates or locks. grab copies, then checks whether the writer
// reached the copied range meanwhile and trims whatever may have been overwritten, so the
// returned frames are always exactly what was pushed.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace RollingTail
{
    // Frames in `bars` bars. quartersPerBar is the bar length in quarter notes (4 for 4/4,
    // 3 for 3/4, 3 for 6/8). 0 when any input is unusable (no host tempo, bad length).
    // mutant (tests only): 1 = assumes 4 quarters per bar, 2 = ignores the tempo (120).
    inline std::int64_t barsToFrames (int bars, double quartersPerBar, double bpm, double rate, int mutant = 0)
    {
        if (mutant == 1)
            quartersPerBar = 4.0;
        if (mutant == 2)
            bpm = 120.0;
        if (bars < 1 || quartersPerBar <= 0.0 || bpm <= 0.0 || rate <= 0.0)
            return 0;
        const double sec = (double) bars * quartersPerBar * 60.0 / bpm;
        return (std::int64_t) std::llround (sec * rate);
    }

    // Frames from the last bar line up to the playhead (ppq in quarter notes, may be
    // negative during a count-in). Grabbing from "now" minus this ends the take on a bar line.
    // mutant (tests only): 3 = always 0.
    inline std::int64_t framesSinceBarLine (double ppq, double quartersPerBar, double bpm, double rate, int mutant = 0)
    {
        if (mutant == 3 || quartersPerBar <= 0.0 || bpm <= 0.0 || rate <= 0.0)
            return 0;
        double into = std::fmod (ppq, quartersPerBar);
        if (into < 0.0)
            into += quartersPerBar;
        return (std::int64_t) std::llround (into * 60.0 / bpm * rate);
    }

    class Tail
    {
    public:
        struct Grab
        {
            std::int64_t firstFrame = 0; // absolute index (frames pushed since prepare/clear) of out[ch][0]
            int frames = 0;              // frames returned per channel
            bool trimmed = false;        // the writer got into the range during the copy; the oldest part was dropped
        };

        // Message thread, writer stopped. guardFrames keeps one in-flight block of the
        // writer out of reach: the reader never trusts the newest `capacity - guard` frames
        // less than that.
        void prepare (int numChannels, std::int64_t capacityFrames, int guardFrames = 8192)
        {
            channels = std::max (1, std::min (numChannels, 2));
            cap = std::max<std::int64_t> (16, capacityFrames);
            guard = std::max<std::int64_t> (0, std::min<std::int64_t> (guardFrames, cap / 2));
            ring.assign ((size_t) channels, std::vector<float> ((size_t) cap, 0.0f));
            written_.store (0, std::memory_order_release);
        }

        // Message thread, writer stopped.
        void clear() { written_.store (0, std::memory_order_release); }

        // Audio thread. A mono input fills every ring channel; extra input channels are ignored.
        void push (const float* const* in, int numIn, int n) noexcept
        {
            if (n <= 0 || numIn <= 0 || ring.empty())
                return;
            const std::int64_t w = written_.load (std::memory_order_relaxed);
            // A block longer than the ring only keeps its newest `cap` frames.
            const int skip = n > cap ? (int) (n - cap) : 0;
            const int keep = n - skip;
            std::int64_t pos = (w + skip) % cap;
            for (int ch = 0; ch < channels; ++ch)
            {
                const float* src = in[ch < numIn ? ch : 0] + skip;
                float* dst = ring[(size_t) ch].data();
                const int first = (int) std::min<std::int64_t> (keep, cap - pos);
                std::memcpy (dst + pos, src, sizeof (float) * (size_t) first);
                if (first < keep)
                    std::memcpy (dst, src + first, sizeof (float) * (size_t) (keep - first));
            }
            written_.store (w + n, std::memory_order_release);
        }

        std::int64_t written() const { return written_.load (std::memory_order_acquire); }
        int numChannels() const { return channels; }
        // Most frames a grab can return.
        std::int64_t usable() const { return cap - guard; }

        // Message thread. The `frames` frames that end `skipNewest` frames before the newest
        // one, clamped to what exists. out is resized to [channels][result frames].
        // midCopy runs between the two halves of the copy (tests use it to push meanwhile).
        // mutant (tests only): 11 = no re-check, 12 = skipNewest ignored.
        template <class F>
        Grab grab (std::vector<std::vector<float>>& out, std::int64_t frames, std::int64_t skipNewest,
                   F&& midCopy, int mutant = 0) const
        {
            Grab g;
            out.assign ((size_t) channels, {});
            if (ring.empty())
                return g;
            const std::int64_t limit = usable();
            const std::int64_t w0 = written_.load (std::memory_order_acquire);
            const std::int64_t avail = std::min (w0, limit);
            const std::int64_t skip = mutant == 12 ? 0 : std::max<std::int64_t> (0, std::min (skipNewest, avail));
            const std::int64_t want = std::max<std::int64_t> (0, std::min (frames, avail - skip));
            if (want <= 0)
                return g;
            const std::int64_t first = w0 - skip - want;
            for (auto& c : out)
                c.assign ((size_t) want, 0.0f);

            // Newest half first, then the oldest half after midCopy: the oldest frames are the
            // ones a running writer reaches first, so this order is what the re-check must catch.
            const std::int64_t half = want / 2;
            copyRange (out, first, half, want - half, half);          // frames [half, want)
            midCopy();
            copyRange (out, first, 0, half, 0);                       // frames [0, half)

            std::int64_t keepFrom = 0;
            if (mutant != 11)
            {
                const std::int64_t w1 = written_.load (std::memory_order_acquire);
                const std::int64_t oldestSafe = w1 - usable();
                keepFrom = std::max<std::int64_t> (0, std::min (want, oldestSafe - first));
            }
            if (keepFrom > 0)
            {
                for (auto& c : out)
                    c.erase (c.begin(), c.begin() + (std::ptrdiff_t) keepFrom);
                g.trimmed = true;
            }
            g.firstFrame = first + keepFrom;
            g.frames = (int) (want - keepFrom);
            return g;
        }

        Grab grab (std::vector<std::vector<float>>& out, std::int64_t frames, std::int64_t skipNewest = 0) const
        {
            return grab (out, frames, skipNewest, [] {});
        }

    private:
        // Copies `count` frames starting at absolute frame first + offset into out[ch][dstOffset...].
        void copyRange (std::vector<std::vector<float>>& out, std::int64_t first, std::int64_t offset,
                        std::int64_t count, std::int64_t dstOffset) const
        {
            if (count <= 0)
                return;
            const std::int64_t pos = (first + offset) % cap;
            const std::int64_t a = std::min (count, cap - pos);
            for (int ch = 0; ch < channels; ++ch)
            {
                const float* src = ring[(size_t) ch].data();
                float* dst = out[(size_t) ch].data() + dstOffset;
                std::memcpy (dst, src + pos, sizeof (float) * (size_t) a);
                if (a < count)
                    std::memcpy (dst + a, src, sizeof (float) * (size_t) (count - a));
            }
        }

        std::vector<std::vector<float>> ring;
        int channels = 2;
        std::int64_t cap = 16;
        std::int64_t guard = 0;
        std::atomic<std::int64_t> written_ { 0 };
    };
}
