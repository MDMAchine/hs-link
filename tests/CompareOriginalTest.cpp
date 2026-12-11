// HOT-STEP LINK -- CompareOriginalTest.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// SPEC-7 slice 1: take editor A/B, the untouched take vs the edit, in EditorAudition.
// A 10 s take (quiet 220 Hz bed, a loud burst at 4.0 s) is warped so the burst lands at
// 4.5 s. Switching to the original while the edit plays must continue at the same
// musical spot (dst -> src through the markers), at the edit's level, and switching
// back must return to the edit timeline. Env HSLINK_COMPARE_MUTANT=1|2|3 injects a
// fault (1 no playhead map, 2 no level match, 3 inverted match) for the teeth run.
// Scratch: <cwd>/compare_scratch (the caller removes it).
#include "PluginProcessor.h"
#include "TakeEditorPanel.h"
#include "TestSettingsRedirect.h"
#include <cstdio>
#include <cstdlib>

namespace
{
int failures = 0, passes = 0;
void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    (ok ? passes : failures)++;
}
constexpr double sr = 48000.0;
constexpr juce::int64 kFrames = 10 * 48000;
constexpr int kBurst = 4 * 48000, kBurstDst = 4 * 48000 + 24000;

struct FakePlayHead : juce::AudioPlayHead
{
    juce::AudioPlayHead::PositionInfo info;
    juce::Optional<PositionInfo> getPosition() const override { return info; }
};

// twoLevel: a quiet first half (0.05) and a loud second half (0.5) instead of the bed and burst.
juce::File writeTake (const juce::File& f, bool twoLevel = false)
{
    juce::AudioBuffer<float> b (2, (int) kFrames);
    for (int i = 0; i < (int) kFrames; ++i)
    {
        float v = 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr);
        if (twoLevel)
            v = (i < (int) kFrames / 2 ? 0.05f : 0.5f) * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr);
        else if (i >= kBurst && i < kBurst + 960)
            v = 0.9f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * i / sr);
        b.setSample (0, i, v);
        b.setSample (1, i, v);
    }
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32)
                                          .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (w != nullptr)
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

struct Rig
{
    FakePlayHead ph;
    std::unique_ptr<HotStepLinkProcessor> p;
    std::vector<float> out;
    Rig (const juce::File& dir, const char* tag)
    {
        p = std::make_unique<HotStepLinkProcessor>();
        p->setStableRoot (dir.getChildFile (juce::String (tag) + "_stable"));
        p->setCollectionRoot (dir.getChildFile (juce::String (tag) + "_coll"));
        p->setPlayHead (&ph);
        p->prepareToPlay (sr, 256);
    }
    ~Rig() { p->editorAudition.stop(); p->releaseResources(); }
    EditorAudition& ea() { return p->editorAudition; }
    void run (int n)
    {
        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        for (int done = 0; done < n; done += 256)
        {
            ph.info = juce::AudioPlayHead::PositionInfo();
            ph.info.setBpm (120.0);
            buf.clear();
            p->processBlock (buf, midi);
            out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 256);
        }
    }
    bool waitPublish (int before)
    {
        for (int i = 0; i < 500; ++i)
        {
            if (ea().ownedCountForTest() > before)
                return true;
            juce::Thread::sleep (10);
        }
        return false;
    }
    bool start (const juce::File& f, const std::vector<WarpMarkers::Marker>& warp)
    {
        ea().setWarp (warp);
        ea().setLevel (0, kFrames, kFrames, 0.0, 0.0, 0.0, -12.0);
        ea().play (f, 0, kFrames, kFrames, false);
        for (int i = 0; i < 2000 && ea().getState() == EditorAudition::loading; ++i)
            juce::Thread::sleep (5);
        return ea().getState() == EditorAudition::playing;
    }
    juce::int64 posNow() const { return (juce::int64) std::llround (p->editorAudition.getPlayFraction() * (double) kFrames); }
    int onsetFrom (int from) const
    {
        for (int i = juce::jmax (0, from); i < (int) out.size(); ++i)
            if (std::abs (out[(size_t) i]) > 0.2f)
                return i;
        return -1;
    }
    double rmsDb (int a, int b) const
    {
        double s = 0.0;
        for (int i = a; i < b; ++i)
            s += (double) out[(size_t) i] * out[(size_t) i];
        return juce::Decibels::gainToDecibels (std::sqrt (s / juce::jmax (1, b - a)), -200.0);
    }
};
}

int main()
{
    HslinkTestSettingsRedirect settingsRedirect ("compare");
    juce::ScopedJuceInitialiser_GUI juceInit;
    if (const char* m = std::getenv ("HSLINK_COMPARE_MUTANT"))
        EditorAudition::compareMutantForTest.store (std::atoi (m));
    if (const char* m = std::getenv ("HSLINK_AB_MUTANT"))
        TakeEditorPanel::abMutantForTest.store (std::atoi (m));
    std::printf ("ab mutant %d\n", TakeEditorPanel::abMutantForTest.load());
    std::printf ("mutant %d\n", EditorAudition::compareMutantForTest.load());
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile ("compare_scratch");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto file = writeTake (dir.getChildFile ("take.wav"));
    const std::vector<WarpMarkers::Marker> warp { { 0, 0 }, { kBurst, kBurstDst }, { kFrames, kFrames } };

    // C1 pure: dst 4.5 s is src 4.0 s; dst 3.0 s is src 2.667 s.
    {
        const auto a = EditorAudition::compareSrcFrame (warp, kBurstDst), b = EditorAudition::compareSrcFrame (warp, 3 * 48000);
        std::printf ("      C1: dst %d -> src %lld (want %d); dst 144000 -> src %lld (want 128000)\n", kBurstDst, (long long) a, kBurst, (long long) b);
        check (a == kBurst && b == 128000, "C1 playhead map dst -> src through the markers");
    }
    // C2 pure: edit at 0.5 vs original at 0.25 -> x2 (+6.02 dB); silence -> 1; clamp at +24 dB.
    {
        juce::AudioBuffer<float> e (2, 4800), o (2, 4800), z (2, 4800), t (2, 4800);
        z.clear();
        for (int i = 0; i < 4800; ++i)
            for (int c = 0; c < 2; ++c)
            {
                const float s = (float) std::sin (0.05 * i);
                e.setSample (c, i, 0.5f * s);
                o.setSample (c, i, 0.25f * s);
                t.setSample (c, i, 0.0001f * s);
            }
        const float g = EditorAudition::levelMatchGain (e, 0, 4800, o, 0, 4800);
        const float gz = EditorAudition::levelMatchGain (e, 0, 4800, z, 0, 4800);
        const float gt = EditorAudition::levelMatchGain (e, 0, 4800, t, 0, 4800);
        std::printf ("      C2: gain %.4f (%.2f dB, want +6.02); silent orig %.3f (want 1); tiny orig %.2f dB (want +24.00)\n", (double) g,
                     juce::Decibels::gainToDecibels ((double) g), (double) gz, juce::Decibels::gainToDecibels ((double) gt));
        check (std::abs (g - 2.0f) < 0.01f && gz == 1.0f && std::abs (juce::Decibels::gainToDecibels ((double) gt) - 24.0) < 0.05,
               "C2 level-match gain = RMS ratio, 1 on silence, +-24 dB clamp");
    }
    // C3: A/B on at dst 3.0 s: the burst is heard after 4.0 - 2.667 = 1.333 s (no map: 1.0 s, edit: 1.5 s).
    {
        Rig r (dir, "on");
        const bool ok = r.start (file, warp);
        r.run (3 * 48000);
        const auto dst = r.posNow();
        const auto src = EditorAudition::compareSrcFrame (warp, dst);
        const int before = r.ea().ownedCountForTest();
        r.ea().setCompareOriginal (true);
        const bool pub = r.waitPublish (before);
        const int at = (int) r.out.size();
        r.run (2 * 48000);
        const int on = r.onsetFrom (at);
        const double gotMs = on >= 0 ? (on - at) * 1000.0 / sr : -1.0, wantMs = (kBurst - src) * 1000.0 / sr;
        const double noMapMs = (kBurst - dst) * 1000.0 / sr;
        std::printf ("      C3: play ok %d, published %d, comparing %d; switch at dst %lld (src %lld): burst after %.1f ms (want %.1f +-15, no-map would be %.1f)\n",
                     (int) ok, (int) pub, (int) r.ea().isComparingOriginal(), (long long) dst, (long long) src, gotMs, wantMs, noMapMs);
        check (ok && pub && r.ea().isComparingOriginal() && std::abs (gotMs - wantMs) <= 15.0, "C3 original continues at the same musical spot");
        // C4: the original after the switch sits at the edit's level (-12 dB take gain kept), bed vs bed.
        const double edDb = r.rmsDb (at - 24000, at - 480), orDb = r.rmsDb (at + 960, at + 24000);
        std::printf ("      C4: edit bed %.2f dB, original bed %.2f dB, diff %.2f dB (want <= 1.0)\n", edDb, orDb, std::abs (edDb - orDb));
        check (std::abs (edDb - orDb) <= 1.0, "C4 original level-matched to the edit");
    }
    // C4b: C4 cannot fail without the level match (that warp leaves the loudness alone, gain 1.0 either way),
    // so this take has a quiet half (0.05) and a loud half (0.5) and a warp that squeezes the loud half from 5 s
    // to 2 s. The edit's power over the take is 0.8 * quiet + 0.2 * loud = 0.026, the original's 0.5 * quiet + 0.5 * loud
    // = 0.0631: the original is 3.85 dB louder overall, so the matched original plays 3.85 dB DOWN, and its quiet half
    // sits 3.85 dB under the edit's quiet half (same 0.05 in both). Off: 0 dB. Inverted: +3.85 dB. Both fail.
    {
        const auto file2 = writeTake (dir.getChildFile ("take2.wav"), true);
        const std::vector<WarpMarkers::Marker> warp2 { { 0, 0 }, { 5 * 48000, 8 * 48000 }, { kFrames, kFrames } };
        Rig r (dir, "match");
        const bool ok = r.start (file2, warp2);
        r.run (48000);
        const int before = r.ea().ownedCountForTest();
        r.ea().setCompareOriginal (true);
        const bool pub = r.waitPublish (before);
        const int at = (int) r.out.size();
        r.run (48000);
        const double edDb = r.rmsDb (at - 24000, at - 480), orDb = r.rmsDb (at + 960, at + 24000);
        const double wantDb = 10.0 * std::log10 ((0.8 * 0.00125 + 0.2 * 0.125) / (0.5 * 0.00125 + 0.5 * 0.125));
        std::printf ("      C4b: play ok %d, published %d, comparing %d; quiet half: edit %.2f dB, original %.2f dB, original minus edit %.2f dB (want %.2f +-0.7; off would be 0, inverted %.2f)\n",
                     (int) ok, (int) pub, (int) r.ea().isComparingOriginal(), edDb, orDb, orDb - edDb, wantDb, -wantDb);
        check (ok && pub && r.ea().isComparingOriginal() && std::abs ((orDb - edDb) - wantDb) <= 0.7,
               "C4b the original is level-matched to the edit by the RMS ratio over the region (3.85 dB down on a take the warp makes quieter)");
    }
    // C5: on at dst 1.0 s, off 1.0 s later: back on the edit timeline, burst at dst 4.5 s.
    {
        Rig r (dir, "off");
        const bool ok = r.start (file, warp);
        r.run (48000);
        int before = r.ea().ownedCountForTest();
        r.ea().setCompareOriginal (true);
        const bool p1 = r.waitPublish (before);
        r.run (48000);
        const auto src = r.posNow();
        const auto dst = (juce::int64) WarpMarkers::mapFrame (warp, src, true);
        before = r.ea().ownedCountForTest();
        r.ea().setCompareOriginal (false);
        const bool p2 = r.waitPublish (before);
        const int at = (int) r.out.size();
        r.run (4 * 48000);
        const int on = r.onsetFrom (at);
        const double gotMs = on >= 0 ? (on - at) * 1000.0 / sr : -1.0, wantMs = (kBurstDst - dst) * 1000.0 / sr;
        std::printf ("      C5: play ok %d, published %d %d, comparing %d; off at src %lld (dst %lld): burst after %.1f ms (want %.1f +-15, no-map would be %.1f)\n",
                     (int) ok, (int) p1, (int) p2, (int) r.ea().isComparingOriginal(), (long long) src, (long long) dst, gotMs, wantMs,
                     (kBurstDst - src) * 1000.0 / sr);
        check (ok && p1 && p2 && ! r.ea().isComparingOriginal() && std::abs (gotMs - wantMs) <= 15.0, "C5 switch back returns to the edit timeline");
        // C6: Play turns the comparison off.
        r.ea().setCompareOriginal (true);
        r.ea().play (file, 0, kFrames, kFrames, false);
        check (! r.ea().isComparingOriginal(), "C6 Play resets A/B to the edit");
    }
    // C7 slice 2: the A/B button and Ctrl+B drive the processor flag; the button shows the
    // processor state (Play turning A/B off in the processor turns the button back to A).
    {
        TakeEditorPanel panel;
        int sent = -1;
        bool procOn = false;
        panel.onAuditionCompare = [&] (bool on) { sent = on ? 1 : 0; procOn = on; };
        panel.onAuditionComparing = [&] { return procOn; };
        panel.refreshAuditionForTest();
        const auto t0 = panel.abTextForTest();
        const bool k1 = panel.keyPressed (juce::KeyPress ('B', juce::ModifierKeys::ctrlModifier, 0));
        const int s1 = sent; const auto t1 = panel.abTextForTest(); const bool l1 = panel.abLitForTest();
        procOn = false; // the processor's play() reset
        panel.refreshAuditionForTest();
        const auto t2 = panel.abTextForTest(); const bool l2 = panel.abLitForTest();
        panel.clickAbForTest();
        const int s3 = sent; const auto t3 = panel.abTextForTest();
        const bool k4 = panel.keyPressed (juce::KeyPress (2, juce::ModifierKeys::ctrlModifier, 0)); // real Windows Ctrl+B = 0x02
        const int s4 = sent; const auto t4 = panel.abTextForTest();
        std::printf ("      C7: start '%s'; Ctrl+B handled %d sent %d '%s' lit %d; after play reset '%s' lit %d; click sent %d '%s'; Ctrl+B(0x02) handled %d sent %d '%s'\n",
                     t0.toRawUTF8(), (int) k1, s1, t1.toRawUTF8(), (int) l1, t2.toRawUTF8(), (int) l2, s3, t3.toRawUTF8(), (int) k4, s4, t4.toRawUTF8());
        check (t0 == "A: Edit" && k1 && s1 == 1 && t1 == "B: Orig" && l1, "C7a Ctrl+B switches to B and the button shows it");
        check (t2 == "A: Edit" && ! l2, "C7b the button follows the processor back to A after Play");
        check (s3 == 1 && t3 == "B: Orig" && k4 && s4 == 0 && t4 == "A: Edit", "C7c button click and Ctrl+B (control code) toggle both ways");
    }
    // C8: the A/B button overlaps no other control and stays inside the panel at the narrowest
    // take-editor width (1182 - 2 x 295 side plates = 592, also the default) and two wider ones. HSLINK_SHOT_SCRATCH
    // (absolute dir) also writes a PNG per width for the eyeball check.
    {
        const auto shotDir = juce::SystemStats::getEnvironmentVariable ("HSLINK_SHOT_SCRATCH", {});
        bool allOk = true;
        for (const int w : { 592, 800, 1300 })
        {
            TakeEditorPanel panel;
            panel.setSize (w, 760);
            const auto ab = panel.abBoundsForTest();
            int hits = 0, outside = 0;
            for (auto* ch : panel.getChildren())
            {
                const auto b = ch->getBounds();
                if (b.isEmpty()) continue;
                if (b.getRight() > w) ++outside;
                if (b != ab && b.intersects (ab)) ++hits;
            }
            const bool ok = ! ab.isEmpty() && ab.getX() >= 0 && ab.getRight() <= w && hits == 0 && outside == 0;
            std::printf ("      C8 w %d: A/B at %d,%d %dx%d, overlaps %d, past right edge %d\n", w, ab.getX(), ab.getY(), ab.getWidth(), ab.getHeight(), hits, outside);
            allOk = allOk && ok;
            if (shotDir.isNotEmpty())
            {
                const auto img = panel.createComponentSnapshot (panel.getLocalBounds());
                juce::File f (shotDir + "/ab_row_w" + juce::String (w) + ".png");
                f.deleteFile();
                juce::FileOutputStream os (f);
                juce::PNGImageFormat().writeImageToStream (img, os);
            }
        }
        check (allOk, "C8 A/B button clear of every control and inside the panel at 592 (min = default), 800, 1300");
    }
    std::printf ("\n%d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
