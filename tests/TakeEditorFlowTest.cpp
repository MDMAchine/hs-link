// HOT-STEP LINK -- TakeEditorFlowTest.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// The take editor panel's Apply flow with callback fakes (no processor, no window).
// Checks the EditOptions sent by Apply warp and Apply crop with Fit to bars, that a
// success report shows the made take, that a rejected report or a whyNot shows the
// error and leaves the take unchanged, and that no host tempo (onHostBpm 0) gives an
// empty tempo field with Apply blocked.
// Writes only under <cwd>/takeflow_scratch and removes it at the end.
#include "PluginProcessor.h"
#include "TestSettingsRedirect.h"
#include "TakeEditorPanel.h"
#include "PluginEditor.h"
#include "TakeEdit.h"
#include "WarpMarkers.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
int failures = 0, passes = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    (ok ? passes : failures)++;
}

bool writeWav (const juce::File& f, double sr, int frames)
{
    f.deleteFile();
    f.getParentDirectory().createDirectory();
    juce::AudioBuffer<float> b (2, frames);
    for (int i = 0; i < frames; ++i)
        for (int c = 0; c < 2; ++c)
            b.setSample (c, i, (float) (0.3 * std::sin (6.283185307179586 * 220.0 * (double) i / sr)));
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
    if (os == nullptr)
        return false;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, 2, 24, {}, 0));
    if (w == nullptr)
        return false;
    os.release();
    return w->writeFromAudioSampleBuffer (b, 0, frames);
}

struct Fakes
{
    int applyCalls = 0, setEditCalls = 0;
    TakeEdit::EditOptions sent;
    juce::uint64 nextTicket = 7;
    juce::String why;
    bool reportReady = false;
    HotStepLinkProcessor::TakeEditReport report;
    double hostBpm = 100.0;

    void wire (TakeEditorPanel& p)
    {
        p.onSetEdit = [this] (const juce::File&, const TakeEdit::EditData&) { ++setEditCalls; return true; };
        p.onApply = [this] (const juce::File&, const TakeEdit::EditData&, const TakeEdit::EditOptions& o, juce::String& w)
        {
            ++applyCalls;
            sent = o;
            w = why;
            return nextTicket;
        };
        p.onReport = [this] (juce::uint64 t, HotStepLinkProcessor::TakeEditReport& r)
        {
            if (! reportReady)
                return false;
            r = report;
            r.ticket = t;
            return true;
        };
        p.onJobState = [] (juce::uint64) { return HotStepLinkProcessor::TakeEditState::running; };
        p.onHostBpm = [this] { return hostBpm; };
        p.onStretch = [] (const juce::String&, double, double) { return true; };
    }
};

bool openAndWait (TakeEditorPanel& p, const juce::File& f, double bpm)
{
    TakeEditorPanel::Take take;
    take.temp = f;
    take.name = "take one";
    take.grid.bpm = bpm;
    take.grid.downbeatSec = 0.0;
    take.grid.measured = bpm > 0.0;
    p.open (take);
    for (int i = 0; i < 500 && ! p.peaksReadyForTest() && ! p.peaksFailedForTest(); ++i)
    {
        juce::Thread::sleep (10);
        p.tick();
    }
    return p.peaksReadyForTest();
}
} // namespace

int main()
{
    HslinkTestSettingsRedirect settingsRedirect ("takeeditorflow"); // never the real user settings; first, before any processor
    juce::ScopedJuceInitialiser_GUI juceInit;
    {
        // Ruler clip: a label near the right edge must not run under the playhead overlay.
        const int rulerX = 10, rulerW = 600, rulerR = rulerX + rulerW, overlayW = 126;
        const int lim = TakeEditorPanel::rulerClipRight (rulerR, rulerW, overlayW);
        const int x = rulerR - overlayW - 20; // a tick 20 px left of the overlay, its 44 px label reaches past it
        const bool drawn = x + 3 + 44 <= lim;
        std::printf ("ruler clip: right=%d overlayL=%d limit=%d labelX=%d labelEnd=%d drawn=%d%c",
                     rulerR, rulerR - overlayW, lim, x + 3, x + 3 + 44, (int) drawn, 10);
        check (lim <= rulerR - overlayW, "ruler clip: limit at or left of the overlay");
        check (! drawn, "ruler clip: label overlapping the overlay is skipped");
        check (TakeEditorPanel::rulerClipRight (rulerR, 80, overlayW) >= rulerX, "ruler clip: overlay wider than ruler keeps limit >= ruler left");
    }
    {
        using CS = SourceWaveView::CaptureState;
        const juce::Colour dim (0xff7c859d);
        const auto rec = SourceWaveView::headerStyleFor (CS::recording);
        const auto idl = SourceWaveView::headerStyleFor (CS::idle);
        const auto cap = SourceWaveView::headerStyleFor (CS::captured);
        std::printf ("header rec r=%.3f g=%.3f dot=%d | idle %08x dot=%d | captured %08x dot=%d\n",
                     rec.text.getFloatRed(), rec.text.getFloatGreen(), (int) rec.dot,
                     (unsigned) idl.text.getARGB(), (int) idl.dot, (unsigned) cap.text.getARGB(), (int) cap.dot);
        check (rec.dot && rec.text.getFloatRed() > 0.7f && rec.text.getFloatGreen() < 0.4f, "header: recording shows red dot and red text");
        check (! idl.dot && idl.text == dim, "header: idle unchanged (kDim, no dot)");
        check (! cap.dot && cap.text != dim, "header: captured no dot, not kDim");
    }
    const auto root = juce::File::getCurrentWorkingDirectory().getChildFile ("takeflow_scratch");
    root.deleteRecursively();
    const double sr = 48000.0;
    const auto wavFile = root.getChildFile ("take.wav");
    check (writeWav (wavFile, sr, 4 * 48000), "setup: 4 s stereo WAV written");

    // A: Apply warp sends the warp markers, warpBpm and a plain (non loop) render.
    {
        TakeEditorPanel panel;
        panel.setSize (900, 500);
        Fakes fk;
        fk.wire (panel);
        check (openAndWait (panel, wavFile, 120.0), "A: peaks ready");
        panel.setWarpForTest (true);
        const auto before = panel.warpMarkersForTest();
        std::printf ("  A: markers %d\n", (int) before.size());
        check (before.size() >= 3, "A: auto-placed markers on the 120 BPM grid");
        const juce::int64 movedDst = before.size() >= 3 ? before[1].dstFrame + 2400 : 0;
        if (before.size() >= 3)
            panel.dragWarpForTest (1, movedDst);
        // Pull the last marker in by a quarter beat so the marker span (and so the implied
        // tempo) really changes: a middle-only drag leaves the result tempo at 120.
        const juce::int64 lastDst = before.size() >= 3 ? before.back().dstFrame - 6000 : 0;
        if (before.size() >= 3)
            panel.dragWarpForTest ((int) before.size() - 1, lastDst);
        const auto markers = panel.warpMarkersForTest();
        const double expectBpm = before.size() >= 3
            ? 120.0 * (double) (before.back().srcFrame - before.front().srcFrame) / (double) (lastDst - before.front().dstFrame)
            : 0.0;
        std::printf ("  A: last src %lld dst %lld\n", (long long) (markers.empty() ? -1 : markers.back().srcFrame), (long long) (markers.empty() ? -1 : markers.back().dstFrame));
        check (markers.size() >= 3 && markers.back().dstFrame == lastDst, "A: last marker dragged in");
        check (std::abs (expectBpm - 120.0) > 1.0, "A: dragged markers imply a non 120 tempo");
        panel.clickApplyWarpForTest();
        std::printf ("  A: applyCalls %d warp %d loopRepeats %d warpBpm %.4f expect %.4f fitBars %d dst1 %lld expect %lld\n",
                     fk.applyCalls, (int) fk.sent.warp.size(), fk.sent.loopRepeats, fk.sent.warpBpm, expectBpm,
                     (int) fk.sent.fitBars, fk.sent.warp.size() > 1 ? (long long) fk.sent.warp[1].dstFrame : -1LL, (long long) movedDst);
        check (fk.applyCalls == 1, "A: one onApply call");
        check (fk.sent.warp.size() == markers.size() && ! fk.sent.warp.empty(), "A: warp markers sent (warp on)");
        check (fk.sent.warp.size() > 1 && fk.sent.warp[1].dstFrame == movedDst, "A: moved marker dst sent as dragged");
        check (fk.sent.loopRepeats == 0, "A: loopRepeats 0");
        check (fk.sent.warpBpm > 0.0 && std::abs (fk.sent.warpBpm - expectBpm) < 0.01, "A: warpBpm is the dragged-marker tempo (not 120)");
        check (! fk.sent.fitBars, "A: no fit asked by warp");
        check (panel.waitingForTest() && panel.waitTicketForTest() == 7, "A: waits on ticket 7");
    }

    // A2: a real tempo change. Warp to host 120 -> 90, then Apply warp: warpBpm is the
    // target and the warped span is 120/90 = 1.333x the source span.
    {
        TakeEditorPanel panel;
        panel.setSize (900, 500);
        Fakes fk;
        fk.hostBpm = 90.0;
        fk.wire (panel);
        // Since 133d6a4 Warp to host reads the real host tempo (onWarpHostBpm) only, never onHostBpm.
        panel.onWarpHostBpm = [&fk] { return fk.hostBpm; };
        check (openAndWait (panel, wavFile, 120.0), "A2: peaks ready");
        panel.setWarpForTest (true);
        panel.clickWarpToHostForTest();
        panel.clickApplyWarpForTest();
        const auto& w = fk.sent.warp;
        const double s = w.size() >= 2 ? (double) (w.back().srcFrame - w.front().srcFrame) : 0.0;
        const double d = w.size() >= 2 ? (double) (w.back().dstFrame - w.front().dstFrame) : 0.0;
        const double ratio = s > 0.0 ? d / s : 0.0;
        std::printf ("  A2: applyCalls %d warp %d warpBpm %.4f target 90.0000 source 120.0000 span ratio %.4f expect 1.3333\n",
                     fk.applyCalls, (int) w.size(), fk.sent.warpBpm, ratio);
        check (fk.applyCalls == 1, "A2: one onApply call");
        check (std::abs (fk.sent.warpBpm - 90.0) < 0.01, "A2: warpBpm is the 90 BPM target, not the 120 source");
        check (std::abs (ratio - 120.0 / 90.0) < 0.02 * (120.0 / 90.0), "A2: warped span is 1.333x the source (within 2%)");
    }

    // B: Apply crop with Fit to bars at host 100 BPM, then a success report.
    {
        TakeEditorPanel panel;
        panel.setSize (900, 500);
        Fakes fk;
        fk.wire (panel);
        check (openAndWait (panel, wavFile, 0.0), "B: peaks ready");
        std::printf ("  B: tempo field '%s' fitBpm %.3f\n", panel.tempoFieldTextForTest().toRawUTF8(), panel.getFitBpmForTest());
        check (std::abs (panel.getFitBpmForTest() - 100.0) < 1e-9, "B: tempo starts from host 100");
        panel.beginDragForTest (TakeEditorMath::handleEnd);
        panel.dragToFrameForTest (3 * 48000);
        panel.endDragForTest();
        panel.setFitBarsForTest (true);
        check (panel.applyEnabledForTest(), "B: Apply on with fit and a tempo");
        panel.clickApplyForTest();
        std::printf ("  B: applyCalls %d loopRepeats %d fitBars %d fitBpm %.3f beatsPerBar %d warp %d\n",
                     fk.applyCalls, fk.sent.loopRepeats, (int) fk.sent.fitBars, fk.sent.fitBpm, fk.sent.fitBeatsPerBar, (int) fk.sent.warp.size());
        check (fk.applyCalls == 1, "B: one onApply call");
        check (fk.sent.fitBars && std::abs (fk.sent.fitBpm - 100.0) < 1e-9 && fk.sent.fitBeatsPerBar == 4, "B: fitBars on at 100 BPM, 4 beats a bar");
        check (fk.sent.loopRepeats == 0 && fk.sent.warp.empty(), "B: crop only, no warp");
        // 3 s at 100 BPM = 5 beats = 1 bar + 600 ms.
        fk.report.ok = true;
        fk.report.newName = "take one crop";
        fk.report.result.ok = true;
        fk.report.result.sampleRate = sr;
        fk.report.result.outSamples = 3 * 48000;
        fk.report.result.bars = 1;
        fk.report.result.leftoverMs = 600.0;
        fk.reportReady = true;
        for (int i = 0; i < 20 && panel.waitingForTest(); ++i)
            panel.tick();
        const auto text = panel.resultTextForTest();
        std::printf ("  B: result '%s' error %d stretch %d\n", text.toRawUTF8(), (int) panel.resultIsErrorForTest(), (int) panel.stretchEnabledForTest());
        check (! panel.waitingForTest(), "B: wait ended by the report");
        check (text == "Made take one crop, 3.000 s, 1 bar, +600.0 ms", "B: result line shows the made take with its bars");
        check (! panel.resultIsErrorForTest(), "B: not in the error colour");
        check (panel.stretchEnabledForTest(), "B: Stretch to fit on for the made take");
    }

    // C: a rejected report, then a whyNot at start: error shown, take unchanged.
    {
        TakeEditorPanel panel;
        panel.setSize (900, 500);
        Fakes fk;
        fk.wire (panel);
        check (openAndWait (panel, wavFile, 0.0), "C: peaks ready");
        panel.beginDragForTest (TakeEditorMath::handleEnd);
        panel.dragToFrameForTest (2 * 48000);
        panel.endDragForTest();
        const auto cs = panel.getCropStartForTest(), ce = panel.getCropEndForTest();
        const int writes = fk.setEditCalls;
        fk.report.ok = false;
        fk.report.result.error = "The source take is gone.";
        fk.reportReady = true;
        panel.clickApplyForTest();
        for (int i = 0; i < 20 && panel.waitingForTest(); ++i)
            panel.tick();
        std::printf ("  C1: result '%s' error %d crop %lld..%lld (was %lld..%lld) writes %d->%d stretch %d\n",
                     panel.resultTextForTest().toRawUTF8(), (int) panel.resultIsErrorForTest(),
                     (long long) panel.getCropStartForTest(), (long long) panel.getCropEndForTest(), (long long) cs, (long long) ce,
                     writes, fk.setEditCalls, (int) panel.stretchEnabledForTest());
        check (panel.resultTextForTest() == "The source take is gone.", "C1: rejected report shows its error text");
        check (panel.resultIsErrorForTest(), "C1: in the error colour");
        check (panel.getCropStartForTest() == cs && panel.getCropEndForTest() == ce && ce == 2 * 48000, "C1: crop unchanged");
        check (fk.setEditCalls == writes, "C1: no point write from the failed Apply");
        check (! panel.stretchEnabledForTest(), "C1: no Stretch to fit after a failure");

        fk.nextTicket = 0;
        fk.why = "The take is not final yet.";
        panel.clickApplyForTest();
        std::printf ("  C2: result '%s' error %d waiting %d crop %lld..%lld\n", panel.resultTextForTest().toRawUTF8(),
                     (int) panel.resultIsErrorForTest(), (int) panel.waitingForTest(),
                     (long long) panel.getCropStartForTest(), (long long) panel.getCropEndForTest());
        check (fk.applyCalls == 2, "C2: onApply asked again");
        check (panel.resultTextForTest() == "The take is not final yet." && panel.resultIsErrorForTest(), "C2: whyNot shown as an error");
        check (! panel.waitingForTest() && panel.waitTicketForTest() == 0, "C2: nothing waited for");
        check (panel.getCropStartForTest() == cs && panel.getCropEndForTest() == ce, "C2: crop unchanged");
    }

    // D: no host tempo (onHostBpm 0): empty field, Fit to bars blocks Apply.
    {
        TakeEditorPanel panel;
        panel.setSize (900, 500);
        Fakes fk;
        fk.hostBpm = 0.0;
        fk.wire (panel);
        check (openAndWait (panel, wavFile, 0.0), "D: peaks ready");
        panel.beginDragForTest (TakeEditorMath::handleEnd);
        panel.dragToFrameForTest (3 * 48000);
        panel.endDragForTest();
        const bool applyNoFit = panel.applyEnabledForTest();
        panel.setFitBarsForTest (true);
        std::printf ("  D: field '%s' fitBpm %.3f apply(no fit) %d apply(fit) %d bars '%s'\n",
                     panel.tempoFieldTextForTest().toRawUTF8(), panel.getFitBpmForTest(), (int) applyNoFit,
                     (int) panel.applyEnabledForTest(), panel.fitTextForTest().toRawUTF8());
        check (panel.tempoFieldTextForTest().isEmpty(), "D: tempo field empty");
        check (panel.getFitBpmForTest() == 0.0, "D: fit tempo not set (never 120)");
        check (applyNoFit, "D: Apply on without Fit to bars");
        check (! panel.applyEnabledForTest(), "D: Apply off with Fit to bars and no tempo");
        panel.clickApplyForTest();
        check (fk.applyCalls == 0, "D: clicking Apply sends nothing");
    }

    // E: backlog GUI fix. Reset markers follows a real mouse drag in the warp lane:
    // on once a marker is moved by hand, off again once the double-click puts it back.
    {
        TakeEditorPanel panel;
        panel.setSize (900, 500);
        Fakes fk;
        fk.wire (panel);
        check (openAndWait (panel, wavFile, 120.0), "E: peaks ready");
        panel.setWarpForTest (true);
        const bool offAtStart = panel.resetMarkersEnabledForTest();
        const auto lane = panel.warpLaneForTest();
        juce::Point<int> from (-1, -1);
        for (int x = lane.getX(); x < lane.getRight() && from.x < 0; ++x)
            if (panel.warpMarkerAtForTest ({ x, lane.getCentreY() }) == 1)
                from = { x, lane.getCentreY() };
        const juce::Point<int> to (from.x + 30, from.y);
        auto mev = [&] (juce::Point<int> pos, juce::Point<int> down, bool dragged, int clicks, bool shift = false)
        {
            const auto t = juce::Time::getCurrentTime();
            const auto mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0));
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos.toFloat(), mods,
                                     juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                     juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &panel, &panel, t, down.toFloat(), t, clicks, dragged);
        };
        auto& comp = static_cast<juce::Component&> (panel);
        // Plain drag: snaps (4eed68e) to the visible grid, down to 1/64 beat since 5607926, so a
        // nudge under half the drawn step falls back on marker 1's own line.
        const juce::Point<int> nudge (from.x + 2, from.y);
        comp.mouseDown (mev (from, from, false, 1));
        comp.mouseDrag (mev (nudge, from, true, 1));
        comp.mouseUp (mev (nudge, from, true, 1));
        const int movedAfterSnapDrag = WarpMarkers::movedCount (panel.warpMarkersForTest());
        std::printf ("  E: plain +2 px drag moved=%d (want 0, snapped back to its beat)\n", movedAfterSnapDrag);
        check (movedAfterSnapDrag == 0, "E: plain drag snaps to the beat grid");
        // Shift held: free placement under the pointer.
        comp.mouseDown (mev (from, from, false, 1, true));
        comp.mouseDrag (mev (to, from, true, 1, true));
        comp.mouseUp (mev (to, from, true, 1, true));
        const int movedAfterDrag = WarpMarkers::movedCount (panel.warpMarkersForTest());
        const bool onAfterDrag = panel.resetMarkersEnabledForTest();
        const bool applyOnAfterDrag = panel.applyWarpEnabledForTest();
        const int at = panel.warpMarkerAtForTest (to);
        const auto countBefore = panel.warpMarkersForTest().size();
        comp.mouseDoubleClick (mev (to, to, false, 2));
        const auto countAfter = panel.warpMarkersForTest().size();
        const int movedAfterReset = WarpMarkers::movedCount (panel.warpMarkersForTest());
        const bool onAfterReset = panel.resetMarkersEnabledForTest();
        std::printf ("  E: lane marker 1 at x %d; start enabled=%d (want 0); after drag moved=%d enabled=%d applyWarp=%d (want >=1 1 1); marker under drop=%d; after double-click moved=%d enabled=%d (want 0 1)\n",
                     from.x, (int) offAtStart, movedAfterDrag, (int) onAfterDrag, (int) applyOnAfterDrag, at, movedAfterReset, (int) onAfterReset);
        check (from.x >= 0, "E: marker 1 found in the warp lane");
        check (! offAtStart, "E: Reset markers off with no moved marker");
        check (movedAfterDrag >= 1 && onAfterDrag, "E: Reset markers on right after a hand drag");
        check (applyOnAfterDrag, "E: Apply warp on right after a hand drag");
        // Since 4eed68e a double-click removes an interior marker; Reset stays on (the set was edited).
        std::printf ("  E: double-click marker count %d -> %d (want one fewer)\n", (int) countBefore, (int) countAfter);
        check (at == 1 && countAfter + 1 == countBefore && movedAfterReset == 0 && onAfterReset, "E: double-click removes the dropped marker; Reset markers stays on");
    }

    // G (card link-take-editor-send-autowarp-1215-r1): Send to takes follows the real dirty state, and
    // AUTO-WARP never overwrites a known file tempo with a different measured one.
    {
        const auto loopFile = root.getChildFile ("loop88.wav");
        check (writeWav (loopFile, sr, 8 * 48000), "G: setup 8 s WAV written");
        auto fakeTempo = [] (double bpm, double conf, TempoMeasure::Level lvl, double downbeat, double onsetBpm, double lenSec)
        {
            TempoMeasure::Result r;
            r.valid = lvl >= TempoMeasure::Level::medium;
            r.bpm = bpm;
            r.confidence = conf;
            r.level = lvl;
            r.downbeatSec = downbeat;
            r.downbeatSnappedSec = downbeat;
            for (double t = 0.0; t < lenSec - 0.2; t += 60.0 / onsetBpm)
                r.topOnsets.push_back ({ t, 1.0 });
            return r;
        };
        auto openTake = [&] (TakeEditorPanel& p, double gridBpm, double fileBpm, const TempoMeasure::Result& t)
        {
            TakeEditorPanel::Take take;
            take.temp = loopFile;
            take.name = "punchy_drum_loop_88bpm";
            take.grid.bpm = gridBpm;
            take.grid.downbeatSec = 0.0;
            take.grid.measured = gridBpm > 0.0;
            take.takeBpm = gridBpm;
            take.fileBpm = fileBpm;
            take.tempo = t;
            p.open (take);
            for (int i = 0; i < 500 && ! p.peaksReadyForTest() && ! p.peaksFailedForTest(); ++i)
            {
                juce::Thread::sleep (10);
                p.tick();
            }
            return p.peaksReadyForTest();
        };
        const auto strongAt88 = fakeTempo (88.0, 0.9, TempoMeasure::Level::high, 0.0, 88.0, 8.0);

        // G1: AUTO-WARP, then Target BPM 116 (Warp to host): Send to takes is on at once and bakes the warp.
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.hostBpm = 116.0;
            fk.wire (panel);
            panel.onWarpHostBpm = [&fk] { return fk.hostBpm; };
            check (openTake (panel, 88.0, 88.0, strongAt88), "G1: peaks ready");
            const int placed = panel.autoWarpForTest();
            panel.clickWarpToHostForTest();
            const bool on = panel.applyEnabledForTest();
            const auto hint = panel.resultTextForTest();
            panel.clickApplyForTest();
            const auto& w = fk.sent.warp;
            const double s = w.size() >= 2 ? (double) (w.back().srcFrame - w.front().srcFrame) : 0.0;
            const double d = w.size() >= 2 ? (double) (w.back().dstFrame - w.front().dstFrame) : 0.0;
            const double ratio = d > 0.0 ? s / d : 0.0;
            std::printf ("  G1: markers placed=%d moved=%d sendEnabled=%d (want 1) hint='%s' applyCalls=%d (want 1) warp=%d warpBpm=%.3f (want 116) src/dst=%.4f (want 1.3182)\n",
                         placed, WarpMarkers::movedCount (panel.warpMarkersForTest()), (int) on, hint.toRawUTF8(), fk.applyCalls, (int) w.size(), fk.sent.warpBpm, ratio);
            check (on, "G1: Send to takes enabled after AUTO-WARP + Target BPM 116");
            check (hint != "Move a handle first", "G1: the hint no longer says Move a handle first while a warp is pending");
            check (fk.applyCalls == 1 && ! w.empty() && std::abs (fk.sent.warpBpm - 116.0) < 0.01, "G1: Send to takes bakes the pending warp (no Apply warp step), tagged 116");
            check (std::abs (ratio - 116.0 / 88.0) < 0.02 * (116.0 / 88.0), "G1: baked stretch ratio is 116/88 = 1.318 within 2%");
        }
        // G2: a fade or gain change alone marks the editor dirty.
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.wire (panel);
            check (openTake (panel, 88.0, 88.0, strongAt88), "G2: peaks ready");
            const bool offAtStart = ! panel.applyEnabledForTest();
            const auto hintAtStart = panel.resultTextForTest();
            panel.setLevelForTest (0.0, 0.0, 0.0, 3.0);
            const bool on = panel.applyEnabledForTest();
            const auto hint = panel.resultTextForTest();
            panel.clickApplyForTest();
            std::printf ("  G2: clean: sendEnabled=%d (want 0) hint='%s'; after +3 dB: sendEnabled=%d (want 1) hint='%s'; applyCalls=%d (want 1)\n",
                         (int) ! offAtStart, hintAtStart.toRawUTF8(), (int) on, hint.toRawUTF8(), fk.applyCalls);
            check (offAtStart && hintAtStart == "Move a handle first", "G2: a clean take keeps Send to takes off with the old hint");
            check (on, "G2: a gain change enables Send to takes");
            check (hint != "Move a handle first", "G2: the hint reflects the level change");
            check (fk.applyCalls == 1, "G2: Send to takes sends the level edit");
        }

        // G3: AUTO-WARP on a loop whose file tempo is 88 and whose measurement says 130 (88 * 1.5) at 55%.
        for (double target : { 116.0, 100.0 })
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.hostBpm = target;
            fk.wire (panel);
            panel.onWarpHostBpm = [&fk] { return fk.hostBpm; };
            check (openTake (panel, 88.0, 88.0, fakeTempo (130.0, 0.55, TempoMeasure::Level::medium, 0.23, 88.0, 8.0)), "G3: peaks ready");
            const int placed = panel.autoWarpForTest();
            const double gridBpm = panel.gridForTest().bpm;
            std::printf ("  G3: target %.0f: grid bpm after AUTO-WARP=%.3f (want 88 +-0.5) markers=%d\n", target, gridBpm, placed);
            check (std::abs (gridBpm - 88.0) <= 0.5, "G3: Grid BPM stays 88 (the file tempo) against a 3:2 measurement, whatever the Target BPM");
            check (placed >= 4 && std::abs (panel.lastAutoWarpForTest().bpm - 88.0) <= 0.5, "G3: markers are placed on the 88 grid");
            if (target == 116.0 && placed >= 4)
            {
                const auto& m = panel.warpMarkersForTest();
                const double ratio = (double) (m[m.size() - 2].srcFrame - m[1].srcFrame) / (double) (m[m.size() - 2].dstFrame - m[1].dstFrame);
                std::printf ("  G3: src/dst over the tracked beats=%.4f (want 1.3182)\n", ratio);
                check (std::abs (ratio - 116.0 / 88.0) < 0.02 * (116.0 / 88.0), "G3: stretch ratio 116/88 = 1.318 within 2%");
            }
        }
        // G4: an octave of the file tempo (176) is anchored on the file tempo too.
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.wire (panel);
            check (openTake (panel, 88.0, 88.0, fakeTempo (176.0, 0.8, TempoMeasure::Level::high, 0.0, 88.0, 8.0)), "G4: peaks ready");
            panel.autoWarpForTest();
            const double gridBpm = panel.gridForTest().bpm;
            std::printf ("  G4: measured 176 vs file 88: grid bpm=%.3f (want 88 +-0.5)\n", gridBpm);
            check (std::abs (gridBpm - 88.0) <= 0.5, "G4: octave of the file tempo is anchored on the file tempo");
        }
        // G5: a measurement that agrees with the file tempo is still taken (no over-reach), and with no file tempo the measurement stands.
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.wire (panel);
            check (openTake (panel, 88.0, 88.0, fakeTempo (88.03, 0.9, TempoMeasure::Level::high, 0.0, 88.03, 8.0)), "G5: peaks ready");
            panel.autoWarpForTest();
            const double agree = panel.gridForTest().bpm;
            TakeEditorPanel bare;
            bare.setSize (900, 500);
            Fakes fk2;
            fk2.wire (bare);
            check (openTake (bare, 0.0, 0.0, fakeTempo (130.0, 0.9, TempoMeasure::Level::high, 0.0, 130.0, 8.0)), "G5: peaks ready (no file tempo)");
            bare.autoWarpForTest();
            const double noFile = bare.gridForTest().bpm;
            std::printf ("  G5: agreeing measurement grid=%.3f (want 88.03 +-0.02); no file tempo, measured 130: grid=%.3f (want 130 +-0.05)\n", agree, noFile);
            check (std::abs (agree - 88.03) <= 0.02, "G5: a measurement that agrees with the file tempo is taken as measured");
            check (std::abs (noFile - 130.0) <= 0.05, "G5: with no file tempo the measurement is taken as before");
        }
        // G6: below the pull threshold AUTO-WARP says so on screen instead of doing nothing.
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.wire (panel);
            check (openTake (panel, 88.0, 88.0, fakeTempo (130.0, 0.2, TempoMeasure::Level::low, 0.23, 88.0, 8.0)), "G6: peaks ready");
            const int placed = panel.autoWarpForTest();
            const auto text = panel.resultTextForTest();
            const double gridBpm = panel.gridForTest().bpm;
            std::printf ("  G6: low confidence: markers=%d grid=%.3f (want 88) badge='%s'\n", placed, gridBpm, text.toRawUTF8());
            check (std::abs (gridBpm - 88.0) <= 0.5, "G6: the file Grid BPM is kept at low confidence");
            check (text.containsIgnoreCase ("auto-warp") && text.isNotEmpty(), "G6: an on-screen note says AUTO-WARP placed nothing and why");
        }

        // H (card link-take-editor-host-bpm-1215-r2): the HOST pill beside Target BPM, and the live warp ratio.
        // H1: hosted at 116, HOST on by default: Target BPM is the host tempo (not the take's 130), live.
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.hostBpm = 116.0;
            fk.wire (panel);
            panel.onWarpHostBpm = [&fk] { return fk.hostBpm; };
            check (openTake (panel, 130.0, 130.0, strongAt88), "H1: peaks ready");
            const double at0 = panel.getFitBpmForTest();
            const auto text0 = panel.tempoFieldTextForTest();
            const bool pill0 = panel.hostPillOnForTest(), en0 = panel.hostPillEnabledForTest();
            fk.hostBpm = 121.5;
            panel.tick();
            const double at1 = panel.getFitBpmForTest();
            const auto text1 = panel.tempoFieldTextForTest();
            std::printf ("  H1: host 116 -> Target %.2f '%s' (want 116.00) pill=%d enabled=%d (want 1 1); host 121.5 + tick -> Target %.2f '%s' (want 121.50)\n",
                         at0, text0.toRawUTF8(), (int) pill0, (int) en0, at1, text1.toRawUTF8());
            check (std::abs (at0 - 116.0) < 0.005 && text0 == "116.00", "H1: HOST on at open: Target BPM is the host tempo 116.00, not the hardcoded 130.00");
            check (pill0 && en0, "H1: the HOST pill is on and enabled whenever hosted with a valid tempo");
            check (std::abs (at1 - 121.5) < 0.005 && text1 == "121.50", "H1: HOST on tracks a host tempo change live");
        }
        // H2: typing a value turns HOST off and keeps the typed tempo; the pill turns it back on.
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.hostBpm = 116.0;
            fk.wire (panel);
            panel.onWarpHostBpm = [&fk] { return fk.hostBpm; };
            check (openTake (panel, 130.0, 130.0, strongAt88), "H2: peaks ready");
            panel.setFitBpmForTest ("100");
            const bool pillAfterType = panel.hostPillOnForTest();
            fk.hostBpm = 125.0;
            panel.tick();
            const double keeps = panel.getFitBpmForTest();
            panel.clickHostPillForTest();
            const double back = panel.getFitBpmForTest();
            const bool pillBack = panel.hostPillOnForTest();
            std::printf ("  H2: typed 100: pill=%d (want 0); host moves to 125: Target %.2f (want 100.00); click pill: Target %.2f pill=%d (want 125.00 1)\n",
                         (int) pillAfterType, keeps, back, (int) pillBack);
            check (! pillAfterType, "H2: typing a Target BPM turns HOST off");
            check (std::abs (keeps - 100.0) < 0.005, "H2: with HOST off the typed value stays while the host tempo moves");
            check (pillBack && std::abs (back - 125.0) < 0.005, "H2: clicking the pill turns HOST on and snaps Target BPM to the host tempo");
        }
        // H3: the HOST state is saved in the plugin state.
        {
            HotStepLinkProcessor a;
            const bool def = a.getTakeHostFollow();
            a.setTakeHostFollow (false);
            juce::MemoryBlock mb;
            a.getStateInformation (mb);
            HotStepLinkProcessor b;
            b.setStateInformation (mb.getData(), (int) mb.getSize());
            const bool offBack = b.getTakeHostFollow();
            b.setTakeHostFollow (true);
            juce::MemoryBlock mb2;
            b.getStateInformation (mb2);
            HotStepLinkProcessor c;
            c.setStateInformation (mb2.getData(), (int) mb2.getSize());
            const bool onBack = c.getTakeHostFollow();
            std::printf ("  H3: default=%d (want 1); off saved+reloaded=%d (want 0); on saved+reloaded=%d (want 1)\n", (int) def, (int) offBack, (int) onBack);
            check (def, "H3: HOST defaults to on");
            check (! offBack, "H3: HOST off survives a save and reload");
            check (onBack, "H3: HOST on survives a save and reload");
        }
        // H4: with WARP active the preview ratio Target BPM / Grid BPM follows any Target or host tempo change at once.
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.hostBpm = 116.0;
            fk.wire (panel);
            panel.onWarpHostBpm = [&fk] { return fk.hostBpm; };
            check (openTake (panel, 130.0, 130.0, strongAt88), "H4: peaks ready");
            panel.setWarpForTest (true);
            panel.tick();
            const double r0 = panel.warpRatioForTest();
            const auto t0 = panel.warpRatioTextForTest();
            fk.hostBpm = 130.0;
            panel.tick();
            const double r1 = panel.warpRatioForTest();
            panel.setFitBpmForTest ("104");
            const double r2 = panel.warpRatioForTest();
            const auto t2 = panel.warpRatioTextForTest();
            panel.setWarpForTest (false);
            panel.tick();
            const auto tOff = panel.warpRatioTextForTest();
            std::printf ("  H4: host 116 grid 130: ratio %.4f '%s' (want 0.8923); host 130: %.4f (want 1.0000); typed 104: %.4f '%s' (want 0.8000); WARP off text '%s' (want empty)\n",
                         r0, t0.toRawUTF8(), r1, r2, t2.toRawUTF8(), tOff.toRawUTF8());
            check (std::abs (r0 - 116.0 / 130.0) < 0.0005 && t0.contains ("0.892"), "H4: ratio is Target 116 / Grid 130 = 0.892 while WARP is on");
            check (std::abs (r1 - 1.0) < 0.0005, "H4: a host tempo change updates the ratio at once (130/130 = 1.000)");
            check (std::abs (r2 - 0.8) < 0.0005 && t2.contains ("0.800"), "H4: a typed Target BPM updates the ratio at once (104/130 = 0.800)");
            check (tOff.isEmpty(), "H4: no ratio text while WARP is off");
        }
        // H5: no host tempo (Standalone, or the host gives none): the pill cannot act, the take's tempo is kept.
        {
            TakeEditorPanel panel;
            panel.setSize (900, 500);
            Fakes fk;
            fk.hostBpm = 0.0;
            fk.wire (panel);
            panel.onWarpHostBpm = [&fk] { return fk.hostBpm; };
            check (openTake (panel, 130.0, 130.0, strongAt88), "H5: peaks ready");
            const bool en = panel.hostPillEnabledForTest();
            const double fit = panel.getFitBpmForTest();
            std::printf ("  H5: no host tempo: pill enabled=%d (want 0), Target %.2f (want 130.00)\n", (int) en, fit);
            check (! en, "H5: the HOST pill is disabled without a host tempo");
            check (std::abs (fit - 130.0) < 0.005, "H5: without a host tempo the take's tempo is the Target BPM as before");
        }
    }

    // Opt-in screenshots of the take editor (HSLINK_SHOT_DIR = an existing folder): HOST on at 116, HOST off with a typed
    // tempo, and no host tempo. Never part of a normal run.
    {
        const auto shotDir = juce::SystemStats::getEnvironmentVariable ("HSLINK_SHOT_DIR", {});
        if (shotDir.isNotEmpty() && juce::File (shotDir).isDirectory())
        {
            struct Shot { const char* name; double host; const char* typed; };
            const Shot shots[] = { { "host_on_116.png", 116.0, nullptr }, { "host_off_typed_100.png", 116.0, "100" }, { "no_host.png", 0.0, nullptr } };
            for (const auto& sh : shots)
            {
                HslinkLook look; // the plugin's own look, so a lit pill shows as it does in the editor
                TakeEditorPanel panel;
                panel.setLookAndFeel (&look);
                panel.setSize (1182, 640);
                Fakes fk;
                fk.hostBpm = sh.host;
                fk.wire (panel);
                panel.onWarpHostBpm = [&fk] { return fk.hostBpm; };
                openAndWait (panel, wavFile, 130.0);
                panel.setWarpForTest (true);
                if (sh.typed != nullptr)
                    panel.setFitBpmForTest (sh.typed);
                panel.tick();
                const auto img = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
                const auto out = juce::File (shotDir).getChildFile (sh.name);
                out.deleteFile();
                juce::FileOutputStream os (out);
                juce::PNGImageFormat png;
                const bool ok = os.openedOk() && png.writeImageToStream (img, os);
                std::printf ("shot %s: %dx%d ok=%d\n", sh.name, img.getWidth(), img.getHeight(), (int) ok);
                panel.setLookAndFeel (nullptr);
            }
        }
    }

    root.deleteRecursively();
    std::printf ("\n%d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
