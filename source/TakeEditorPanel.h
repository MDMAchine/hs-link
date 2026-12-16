// HOT-STEP LINK -- TakeEditorPanel.h
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <vector>
#include "PluginProcessor.h"
#include "TakePeaks.h"
#include "WarpMarkers.h"
#include "SliceMarkers.h"

// Pure helpers of the take editor (no GUI): pixel to frame mapping, the crop clamp,
// the handle pick rule and the result text. Tests call them directly.
namespace TakeEditorMath
{
    struct View
    {
        juce::int64 firstFrame = 0;   // the frame at x = 0
        double framesPerPixel = 1.0;
        int widthPx = 0;
        juce::int64 length = 0;       // frames of the take
    };
    // The whole take across widthPx (slice 1 has no zoom).
    View wholeTake (juce::int64 length, int widthPx);
    // Horizontal zoom. zoom 1 = the whole take; the view never leaves the take.
    // kMinFramesPerPixel caps the zoom (2 frames per pixel at the deepest: about 50 ms fills 1200 px at 48 kHz).
    constexpr double kMinFramesPerPixel = 2.0;
    double maxZoom (juce::int64 length, int widthPx);
    juce::int64 clampViewStart (juce::int64 length, int widthPx, double zoom, juce::int64 start);
    View zoomedView (juce::int64 length, int widthPx, double zoom, juce::int64 start);
    // Zoom by factor about the pixel anchorX (from the left of the view), keeping the
    // frame under it where it is. zoom and start are updated in place and clamped.
    void zoomAround (juce::int64 length, int widthPx, double& zoom, juce::int64& start, double anchorX, double factor);
    // clamp (firstFrame + llround (x * framesPerPixel), 0, length).
    juce::int64 frameAtX (const View& v, double x);
    double xOfFrame (const View& v, juce::int64 frame);
    // The frame is inside the view (x from 0 to widthPx). A crop handle or loop flag
    // whose frame is not is neither drawn nor picked.
    bool frameInView (const View& v, juce::int64 frame);

    // The shortest crop: max (2, round (0.020 * rate)) frames.
    juce::int64 minCropLength (double sampleRate);
    // Puts start and end in order inside 0..length with at least minLen between them.
    // movedEnd says which of the two gives way: false = the start was moved and is
    // limited to 0 .. end - minLen, true = the end is limited to start + minLen .. length.
    // A take shorter than minLen gives 0 and length.
    void clampCrop (juce::int64& start, juce::int64& end, juce::int64 length, juce::int64 minLen, bool movedEnd);
    // Handle frames to stored points and back: a start of 0 and an end of length are
    // stored as -1, so "no crop" stays an empty EditData. The loop points of base are kept.
    TakeEdit::EditData toEditData (juce::int64 start, juce::int64 end, juce::int64 length, const TakeEdit::EditData& base);
    void fromEditData (const TakeEdit::EditData& edit, juce::int64 length, juce::int64& start, juce::int64& end);

    // Which crop handle a pointer at x takes, from the x of the two lines. A handle is
    // taken within kGrabPx either side of its line. Both in reach: the nearer line; on
    // a tie the pointer left of the middle of the pair takes the start, else the end.
    enum Handle { handleNone = 0, handleStart = 1, handleEnd = 2 };
    constexpr double kGrabPx = 6.0;
    constexpr int kTabPx = 14; // grip tab: start at the top of the waveform, end at the bottom
    Handle pickHandle (double xStart, double xEnd, double x);

    // Loop flags (slice 2). The same frames, mapping and clamp as the crop handles
    // (clampCrop with minCropLength); -1 and -1 = no loop. loopFromEditData gives -1, -1
    // for an edit without a loop, else the two points inside 0..length.
    void loopFromEditData (const TakeEdit::EditData& edit, juce::int64 length, juce::int64& start, juce::int64& end);
    // e with these loop points; anything that is not start >= 0 and end > start stores -1, -1.
    TakeEdit::EditData withLoop (TakeEdit::EditData e, juce::int64 start, juce::int64 end);
    // The section Export loop renders: the loop bar when it is set, else the S/E crop when
    // it frames a section (narrower than the whole take, E > S). False when there is none,
    // and then Export loop is greyed.
    bool exportLoopRange (juce::int64 cropStart, juce::int64 cropEnd, juce::int64 loopStart, juce::int64 loopEnd,
                          juce::int64 length, juce::int64& start, juce::int64& end);
    // The loop a click at frame in the empty loop lane makes: from the click on, one
    // eighth of the take long (at least minLen), moved back when it would pass the end.
    void loopAtClick (juce::int64 frame, juce::int64 length, juce::int64 minLen, juce::int64& start, juce::int64& end);
    constexpr int kDefaultRepeats = 4, kMinRepeats = 1, kMaxRepeats = 64;
    // What a mouse press in the loop lane does (o135). popup is ModifierKeys::isPopupMenu
    // of the press: the right button, and on macOS Ctrl + left button as well. left, right
    // and middle are the buttons down, dragOn says a drag was still on at the press.
    // laneClear: a context click with no drag on (not with the middle button, not with
    // left and right together). laneTake: the left button alone and not a context click
    // (a flag is taken or a loop made). laneNothing: everything else; a context click
    // never takes a flag, and one that ends a drag does not clear.
    enum LanePress { laneNothing = 0, laneClear, laneTake };
    LanePress lanePress (bool popup, bool left, bool right, bool middle, bool dragOn);

    // Beat grid of the take (slice 3): beats at downbeatSec + k * 60 / bpm, in frames
    // llround (downbeatSec * rate + k * rate * 60 / bpm), the numbers of
    // TakeEdit::snapToGrid. measured = the take's tempo state is measured and its result
    // valid (the test of the processor before it snaps).
    struct Grid
    {
        double bpm = 0.0, downbeatSec = 0.0;
        bool measured = false;
        // The tempo is not the take's measurement: it comes from the file name or the
        // host (TempoResolve), downbeatSec 0. The grid is usable for the ruler and for
        // dragged points; the render is never asked to snap on it (its grid is the take's
        // own measurement), so the points are used as the drag left them.
        bool fallback = false;
    };
    // measured or fallback, TakeEdit::gridUsable (bpm, downbeatSec) and a positive finite rate.
    bool gridUsable (const Grid& grid, double sampleRate);
    // The frame of beat k. Only for a usable grid.
    juce::int64 beatFrame (const Grid& grid, double sampleRate, double k);
    // Slice by grid: the frames of every stepBeats-th beat from the downbeat (beat 0, +-step, ...),
    // each the beatFrame of its beat, inside 0..length-1, rising. Empty when the grid is not usable,
    // stepBeats is not positive and finite, or length is 0.
    std::vector<juce::int64> gridLineFrames (const Grid& grid, double sampleRate, juce::int64 length, double stepBeats);
    // A dragged crop point on the grid. frame at or outside a file end (<= 0, >= length)
    // stays: the file ends are always reached. Else the nearest beat; when that beat is
    // closer than minLen to other (the crop point that is not dragged), the next beat
    // away from it (earlier for a start, later for an end, movedEnd says which); a beat
    // outside the file gives the file end on that side. A grid that is not usable gives
    // frame back. The caller clamps after it (clampCrop), which then changes nothing
    // unless no beat was left between other and the file end.
    juce::int64 snapCropPoint (juce::int64 frame, juce::int64 other, bool movedEnd, const Grid& grid, double sampleRate,
                               juce::int64 length, juce::int64 minLen, double stepBeats = 1.0);
    // A loop on the grid, the way the render snaps one: the start on a beat inside the
    // file, the length a whole number of beats (at least one), the end inside the file.
    // movedEnd false: the start was dragged, the end is the fixed one (it goes to its
    // nearest beat, the start to its own, at least one beat before). true: the end was
    // dragged. A loop at the file end is cut down to the beats that fit; when not one
    // whole beat fits there the start moves back. Returns false and changes nothing when
    // the grid is not usable or no whole beat fits in the file at all.
    bool snapLoopBeats (juce::int64& start, juce::int64& end, bool movedEnd, const Grid& grid, double sampleRate, juce::int64 length);
    // The loop snap of a drag (R1 2026-11-11): each handle to its nearest target, where the
    // targets are the grid lines stepBeats beats apart (from the downbeat) inside the file
    // plus 0 and length, which are always legal. When the handles would meet, the dragged
    // one moves one target away (else the fixed one). false and nothing changed when the
    // grid is not usable or the file has no room. snapLoopBeats above is the render's rule
    // (whole beats from a beat) and is what loopOnGrid checks.
    bool snapLoop (juce::int64& start, juce::int64& end, bool movedEnd, const Grid& grid, double sampleRate, juce::int64 length,
                   double stepBeats = 1.0, bool keepOther = false);
    // keepOther (B1, handle drag on an existing loop): only the dragged handle snaps; the other stays.
    // One loop target (see snapLoop): dir 0 nearest, -1 the largest below x, +1 the smallest above x, -1 when none.
    juce::int64 snapLoopPoint (juce::int64 x, const Grid& grid, double sampleRate, juce::int64 length, double stepBeats, int dir);
    // R1b 2026-11-11, beatgrid editing (pure). The grid the panel draws and snaps on:
    // a hand grid that is set and usable (bpm and downbeat), measured true so the render
    // is asked to snap on it (the processor uses the same hand grid); else detected.
    Grid effectiveGrid (const Grid& detected, const TakeEdit::GridEdit& hand);
    // A downbeat moved to the first bar line at or after 0: sec - bar * floor (sec / bar),
    // bar = kBeatsPerBar * 60 / bpm. The grid lines are the same. sec back when bpm is
    // not inside TakeEdit::kMinBpm..kMaxBpm or sec is not finite.
    double wrapDownbeat (double sec, double bpm);
    // Set 1: the downbeat at sec (wrapped), the tempo of g. set false when g has no
    // tempo inside the range or sec is not finite.
    TakeEdit::GridEdit gridWithDownbeat (const Grid& g, double sec);
    // Nudge: the grid deltaSec later (negative = earlier), wrapped.
    TakeEdit::GridEdit gridShifted (const Grid& g, double deltaSec);
    // A new tempo, the downbeat kept: bpm rounded to 0.001 and clamped to
    // TakeEdit::kMinBpm..kMaxBpm. set false for a bpm that is not finite or not positive.
    TakeEdit::GridEdit gridWithBpm (const Grid& g, double bpm);
    // Half (factor 0.5) and double (2): set false when the result leaves the range.
    TakeEdit::GridEdit gridScaled (const Grid& g, double factor);
    constexpr double kGridNudgeSec = 0.001, kGridNudgeShiftSec = 0.010; // < > and Shift + < >
    constexpr double kGridBpmStep = 0.01, kGridBpmShiftStep = 0.1;     // - + and Shift + - +
    // The grid bpm field text: two decimals, "" for no tempo.
    juce::String gridBpmText (double bpm);
    // CONF bar text: tempo-measure confidence (0..1) as "NN%", "" when not finite.
    juce::String confPercentText (double confidence);
    // The finest snap step: 1/64 beat. A step that is not finite or not positive is 1 beat.
    constexpr double kMinSnapStepBeats = 1.0 / 64.0;
    double clampStepBeats (double stepBeats);
    // True when a render with snapToGrid on this grid would leave the points where they
    // are: every crop point that is set sits on a beat (cropOnGrid; an unset point is
    // never moved), the loop is one snapLoop gives back unchanged (loopOnGrid). The panel
    // asks for the grid snap of the render only then, so the render never moves a point
    // a second time.
    bool cropOnGrid (const TakeEdit::EditData& edit, const Grid& grid, double sampleRate, juce::int64 length);
    bool loopOnGrid (juce::int64 start, juce::int64 end, const Grid& grid, double sampleRate, juce::int64 length);
    // The beat lines of a view, visible beats only: at most one line per kMinBeatPx
    // pixels, whatever the length of the take. Every beat when beats are that far apart,
    // else every bar (4 beats), else every 2, 4, 8... bars. A bar line carries a number
    // (bar 1 starts at the downbeat) every 1, 2, 4... bars so that labels are at least
    // kMinBarLabelPx apart; beats before the downbeat have no number. out is cleared and
    // filled in rising x (x in pixels from the left of the view); nothing for a grid
    // that is not usable.
    struct BeatLine
    {
        double x = 0.0;
        juce::int64 beat = 0; // 0 = the downbeat
        bool bar = false;     // the first beat of a bar
        int label = 0;        // the bar number to print, 0 = none
        // Zoomed in far enough that bars are wide: a bar.beat (or bar.beat.part) label on
        // a line inside a bar. tagBar 0 = none; tagPart 0 = on the beat itself.
        int tagBar = 0, tagBeat = 0, tagPart = 0;
    };
    // kMinTagPx: the narrowest spacing of bar.beat labels. Beat labels come in once a beat
    // is that wide; each halving of the step needs the half to be that wide too, so the
    // labels never touch and are never further apart than 2 x kMinTagPx (two or more in
    // any view wider than that, up to the 64 frames per pixel cap).
    constexpr double kMinBeatPx = 7.0, kMinBarLabelPx = 34.0, kMinTagPx = 44.0;
    constexpr int kMaxTagHalvings = 10;
    constexpr int kBeatsPerBar = 4;
    // resolution (manual stepping, phase 2): 0 = the automatic density above; each step
    // up doubles the beats from line to line, each step down halves them, never finer
    // than kMinSnapStepBeats (1/64 beat). Clamped to -kMaxResolutionStep..kMaxResolutionStep.
    constexpr int kMaxResolutionStep = 6;
    // R3 2026-11-11, warp marker quantize (pure). The note values of the Quantize box,
    // finest first: 1/64T 1/64 1/32T 1/32 1/16T 1/16 1/8T 1/8 1/4T 1/4 1/2T 1/2 1 bar
    // (a quarter = one beat, a triplet = 2/3 of the straight value).
    int quantizeChoiceCount();
    juce::String quantizeChoiceName (int choice);
    double quantizeChoiceBeats (int choice); // beats from line to line; 0 for a choice out of range
    constexpr int kQuantizeDefaultChoice = 5; // 1/16
    // Moves every selected marker (selected[i], dst time) strengthPct percent (0..100,
    // 100 = exact) of the way to its nearest grid line stepBeats apart from the grid's
    // downbeat. Each move goes through WarpMarkers::moveTo, so the order and kMinGapFrames
    // hold (a target past a neighbour stops at the neighbour). The targets are worked out
    // from the dst before the call; a few passes let markers moving the same way settle.
    // Returns the number of markers whose dst changed. A grid that is not usable, a step
    // <= 0 or no selection: nothing moves.
    int quantizeMarkers (std::vector<WarpMarkers::Marker>& m, const std::vector<bool>& selected, const Grid& grid, double sampleRate,
                         juce::int64 length, double stepBeats, double strengthPct);
    void beatLines (const View& v, const Grid& grid, double sampleRate, std::vector<BeatLine>& out, int resolution = 0);
    // The beats from line to line of beatLines (its finest division) for this view and
    // resolution; the snap step of dragged points. 1 for a grid that is not usable.
    double gridStepBeats (const View& v, const Grid& grid, double sampleRate, int resolution = 0);
    // Loop length jump (phase 2): the loop start stays, the length halves (doubleIt false)
    // or doubles. false and the points unchanged when there is no loop, the half would be
    // shorter than minLen, or the double would run past length.
    bool scaleLoop (juce::int64& start, juce::int64& end, juce::int64 length, juce::int64 minLen, bool doubleIt);
    // The note of the snap row. tone 0 = plain, 1 = amber (grid snap asked for, no usable grid).
    juce::String snapNote (bool snapGrid, bool zeroCrossing, bool gridIsUsable);
    int snapNoteTone (bool snapGrid, bool gridIsUsable);
    inline const char* noTempoNote() { return "No valid tempo for this take. Grid snap is off; points are used as set."; }

    // Fit to bars (slice 4). The tempo of the fit row: what was typed, inside
    // TakeEdit::kMinBpm..kMaxBpm (30 to 300); a value that is not a positive number gives 0.
    double fitTempo (double typed);
    // The readout of the fit row from the pure TakeEdit::fitBars (regionFrames, rate,
    // bpm, kBeatsPerBar): "8 bars, +12.4 ms", "1 bar, -3.0 ms". "-" when no bar count
    // can be given (no region, no rate, a tempo outside the limits).
    juce::String fitReadout (juce::int64 regionFrames, double sampleRate, double bpm);
    // The playhead readout: "3.120 s 2.3.1" (seconds, then bar.beat.sixteenth from the
    // take's grid, kBeatsPerBar beats a bar, all 1-based); seconds only for a grid that
    // is not usable or a frame before the downbeat. Empty for frame < 0 or no rate.
    juce::String playheadText (juce::int64 frame, double sampleRate, const Grid& grid);
    // No host tempo (round 15): the fit row never acts as if the tempo were 120. All pure.
    // fitTempoFromHost: the tempo the field starts from, the value of onHostBpm inside
    // 30 to 300; 0 = not set (no callback value, 0, below 0, NaN, infinite).
    // fitFieldText: the text of the tempo field, "97.00"; empty while the tempo is not
    // set (the field then shows noHostTempoText() as its placeholder).
    // fitBarsText: the bars readout, fitReadout with a set tempo, else noHostTempoText().
    // fitApplyAllowed: Apply crop with Fit to bars on needs a set tempo; with the toggle
    // off Apply sends no fit options and is always allowed.
    inline const char* noHostTempoText() { return "no host tempo"; }
    double fitTempoFromHost (double hostBpm);
    juce::String fitFieldText (double bpm);
    juce::String fitBarsText (juce::int64 regionFrames, double sampleRate, double bpm);
    bool fitApplyAllowed (bool fitOn, double bpm);
    // The warp preview ratio, Target BPM / Grid BPM: 0 when either is not a usable tempo.
    // warpRatioText: "ratio 0.892" (3 places), empty for a ratio of 0.
    double warpPreviewRatio (double targetBpm, double gridBpm);
    juce::String warpRatioText (double ratio);
    // Stretch to fit: the tempo the made take counts as when its region is taken as the
    // whole bars the render reported, fitBpm * (regionLen - leftover) / regionLen with
    // the leftover in frames. A stretch from it to fitBpm makes the take exactly that
    // many bars long. 0 = no stretch: nothing to go on, a leftover under half a frame,
    // or a tempo outside 30 to 300.
    double stretchFromBpm (juce::int64 regionFrames, double sampleRate, double leftoverMs, double fitBpm);
    // Hard stretch warning of the fit row (o138). A stretch from fromBpm to toBpm is hard
    // when the tempo changes by strictly more than kHardStretch (10 %) either way: the
    // ratio toBpm / fromBpm is over 1.10 or under 0.90; the two limits themselves are not
    // hard. No stretch (a tempo that is not a positive number) is not hard.
    // stretchPercent is the size of that change in whole percent, 25 for 96 to 120.
    constexpr double kHardStretch = 0.10;
    bool hardStretch (double fromBpm, double toBpm);
    int stretchPercent (double fromBpm, double toBpm);
    // What the fit readout carries after its bars when Stretch to fit of that region
    // would be hard: a second line "far off: stretch 25 %" (with the line break in
    // front). Empty when the stretch is not hard or there is none.
    juce::String fitWarning (juce::int64 regionFrames, double sampleRate, double bpm);

    // Seam warning of a loop render, from the report alone. 0 = none, 1 = the loop end
    // and start do not join cleanly, 2 = they join badly. There is a warning only when a
    // crossfade was made (seamFadeSamples > 0); the signed seamCorrelation under
    // kSeamWarn gives 1, under kSeamStrong 2. A value that is not a number gives 0.
    constexpr double kSeamWarn = -0.30, kSeamStrong = -0.60;
    int seamLevel (const TakeEdit::EditResult& result);

    // The result line after an edit job. tone: 0 = made, 1 = nothing made, 2 = failed.
    // A loop render (asked.loopRepeats >= 1) reads "Loop made: <name>, 4 x 1.000 s", and
    // with a seam warning "Loop made: <name>. Ends do not join cleanly (-0.52); try moving
    // a flag." (level 1) or "... Ends join badly, the level dips (-0.75); try moving a
    // flag." (level 2).
    // q3c: those long seam words do not fit the footer at the minimum panel width, so the
    // line now reads "Loop made: <name>. Seam not clean (-0.52), move a flag" (level 1) or
    // "Loop made: <name>. Bad seam, level dips (-0.75), move a flag" (level 2); the long
    // words stay in the tooltip (resultTipText). mutSeamLongWords = the old long words.
    juce::String resultTipText (const HotStepLinkProcessor::TakeEditReport& report, const TakeEdit::EditOptions& asked);
    juce::String resultText (const HotStepLinkProcessor::TakeEditReport& report, const TakeEdit::EditOptions& asked);
    // zeromove: where Zero crossing moved the cuts, e.g. 'cuts moved: start +0.8 ms, end -1.2 ms'
    // (signed, + = later in the file). Empty when the snap was not asked or not applied.
    juce::String zeroMoveText (const TakeEdit::EditResult& result);
    int resultTone (const HotStepLinkProcessor::TakeEditReport& report);
    // As resultTone, and for a loop that was made with a seam warning: 4 = level 1
    // (amber), 5 = level 2 (the error colour).
    int resultToneFor (const HotStepLinkProcessor::TakeEditReport& report, const TakeEdit::EditOptions& asked);
    // A take name of more than 24 characters as its first 10, "..." and its last 10.
    juce::String shortName (const juce::String& name);
    // "0.500 s", and "1:02.500" from one minute on.
    juce::String timeText (juce::int64 frames, double sampleRate);
    // The readout row under the waveform.
    juce::String cropReadout (juce::int64 start, juce::int64 end, juce::int64 length, double sampleRate);
    // The readout row: cropReadout as it is while no loop is set, else the short form
    // "Crop 1.000 s to 2.000 s (1.000 s)   Loop 0.500 s to 1.500 s (1.000 s)".
    juce::String readout (juce::int64 cropStart, juce::int64 cropEnd, juce::int64 loopStart, juce::int64 loopEnd, juce::int64 length, double sampleRate);

    // Test hook (teeth), 0 in the plugin. One deliberate fault of the take editor at a
    // time, so the takeeditor test group can be shown failing: mutPixelOff = frameAtX
    // reads one pixel to the right; mutClampPass = a moved start may pass the end;
    // mutCancelKeeps = Cancel does not store the points of open again; mutNoThrottle =
    // every drag step writes; mutNoUpWrite = the mouse up does not write;
    // mutNoSelfClose = the editor keeps the panel open when its take left the list.
    // Slice 2 (takeloop group): mutLoopNoClamp = a dragged loop flag is not clamped;
    // mutFlagAnywhere = flags and crop handles are picked outside their own area too;
    // mutExportLoose = Export loop skips its guards (no loop, a job waiting) and sends
    // the default Repeats; mutSeamLoose = seamLevel ignores the fade length and takes
    // the two limits themselves (and a value that is not a number) as a warning;
    // mutButtonsOverlap = Export loop is laid out 28 px to the right, over Apply crop.
    // Slice 3 (o134): mutSnapOff = a dragged point is not snapped; mutSnapSendLoose =
    // a request sends snapToGrid as the toggle stands, usable grid or not, points on
    // the grid or not; mutZeroNotSent = Apply crop does not send snapToZeroCrossing;
    // mutBeatsNoThin = beatLines gives every beat and numbers every bar; mutSnapNoEnds =
    // a crop point dragged to a file end is snapped too.
    // o133 (takeloop group, item 8): mutNoButtonCheck = any mouse button takes and
    // drags a flag or a crop handle, as before o133; mutOldAnchor = a loop made by a
    // drag is fixed at the loop start that loopAtClick left, not at the click frame.
    // o135 (takeloop group, items 9 and 10): mutStrictRight = lanePress as before o135
    // (only the right button alone clears, Ctrl + left on macOS makes a loop, a right
    // press that ends a drag clears); mutClearMidDrag = lanePress ignores dragOn;
    // mutOpenNoEndDrag = open() does not end a drag of the take shown before.
    // R1 2026-11-11 (snap follows the grid): mutLoopSnapBeats = snapLoop uses the old
    // whole-beat rule (0 and the file end not targets, beats only); mutGridFloorBeat =
    // the grid resolution and the snap step stay at one beat or more.
    // R1b 2026-11-11 (beatgrid editing): mutGridEditIgnored = effectiveGrid gives the
    // detected grid (the hand grid is never drawn or snapped on); mutGridNoWrap =
    // wrapDownbeat gives sec back unwrapped; mutGridBpmMovesDownbeat = gridWithBpm keeps
    // the first beat after 0 in place of the downbeat, i.e. sets downbeat 0;
    // mutGridNotStored = the panel does not call onSetGrid (the hand grid is lost when the
    // editor closes); mutGridMarkersStale = an edited grid leaves untouched warp markers
    // on the old bar starts.
    // o135 round B (takesnap group, item 8): mutGridStale = setLiveGrid does nothing,
    // so the panel keeps the grid it was opened with.
    // o136 (takefit group): mutFitReadoutLoose = the bars readout is shown with the
    // toggle off too, counts the whole take instead of the crop, has no "+", no
    // singular and no "-"; mutFitTempoLoose = the tempo field takes the typed number
    // as it is (no limits, no comma, no revert) and does not count as typed;
    // mutFitNoHost = open() does not ask the host tempo; mutFitStretchLoose = Stretch
    // to fit is lit whenever a take is open; mutFitSendAlways = Apply crop and Export
    // loop send the fit options whatever the toggle says; mutFitStretchWrong = the
    // stretch is asked with from and to swapped and always reads as started;
    // o138: mutFitWarnWrong = hardStretch says the opposite, the warning is one long
    // line and the fit readout is shown with the toggle off too.
    // mutFitRowTight = Stretch to fit is laid out 100 px to the left, over a readout
    // that is 82 px narrower.
    // mutResetMovedOnly = Reset markers follows moved markers only (an added one does
    // not enable it). mutTagTight = bar.beat labels halve down to half of kMinTagPx.
    // mutRulerAlwaysClip = the ruler stops short of the playhead readout even when it is hidden.
    // mutLoopBodyNoKeep = a loop bar body drag moves the start only (length not kept).
    // mutWarpLimitNever = a marker drag that hits its limit never sets the limit cue.
    // Card 5f6c3a3d round A: mutWarpRatioNever = a drag that leaves a segment outside the
    // stretch range 0.5..2.0 sets no cue; mutWarpAddNoCue = a refused marker add sets no cue.
    // R3 (takequant group): mutQuantNoStrength = quantize moves every selected marker all
    // the way (strength ignored); mutQuantDetectedGrid = Quantize uses the detected grid,
    // not the grid in effect; mutSelLoopNoBounds = Select in loop selects every marker;
    // mutLoopBodyNoSnap = a loop bar body drag ignores Snap to grid; mutLoopBodyStillWrites
    // = a still click on the loop bar writes the edit.
    // R4 (undo): mutUndoSkipsGrid = undo and redo do not restore the take grid;
    // mutDragStepPerMove = a drag pushes one undo step per move instead of one per gesture.
    enum Mutant { mutNone = 0, mutPixelOff, mutClampPass, mutCancelKeeps, mutNoThrottle, mutNoUpWrite, mutNoSelfClose,
                  mutLoopNoClamp, mutFlagAnywhere, mutExportLoose, mutSeamLoose, mutButtonsOverlap,
                  mutNoButtonCheck, mutOldAnchor,
                  mutSnapOff, mutSnapSendLoose, mutZeroNotSent, mutBeatsNoThin, mutSnapNoEnds,
                  mutStrictRight, mutClearMidDrag, mutOpenNoEndDrag, mutGridStale,
                  mutFitReadoutLoose, mutFitTempoLoose, mutFitNoHost, mutFitStretchLoose, mutFitSendAlways,
                  mutFitStretchWrong, mutFitRowTight, mutFitWarnWrong,
                  mutZoomWhole, mutZoomNoAnchor, mutZoomNoCap, mutZoomNoClamp, mutHandleEdgeClamp,
                  mutResetMovedOnly, mutTagTight, mutRulerAlwaysClip,
                  mutLoopSnapBeats, mutGridFloorBeat,
                  mutGridEditIgnored, mutGridNoWrap, mutGridBpmMovesDownbeat, mutGridNotStored, mutGridMarkersStale,
                  mutLoopBodyNoKeep, mutWarpLimitNever, mutWarpRatioNever, mutWarpAddNoCue,
                  mutQuantNoStrength, mutQuantDetectedGrid, mutSelLoopNoBounds, mutLoopBodyNoSnap, mutLoopBodyStillWrites,
                  mutUndoSkipsGrid, mutDragStepPerMove,
                  mutCueOnLane, mutLoopMovesOther, mutWarpResetsNoHost, mutGridDropsHand, mutFitIgnoresTakeBpm,
                  mutExportTextStatic, mutExportTextNarrow, mutSeamLongWords,
                  mutR2OffsetNoReset, mutR2CountAsOne, mutR2HintWrong, mutR2Narrow, mutBpmFieldNarrow,
                  mutZeroMoveHidden, mutExportLoopOnly, mutWarpNoFallback, mutWarpNoTip,
                  mutWarpNoNear100Skip, mutWarpNoFlagClear, mutNoBpmDrag, mutWarpLabelsUnderDim,
                  mutFitTypedFollowsHost, mutFitNoClipTip, mutRulerShift8,
                  mutDblClickResets, mutBarLabel20, mutWarpKeepNoteGone }; // mutDblClickResets = a double-click on a marker resets it (old behaviour); mutBarLabel20 = bar labels thin at 20 px, not kMinBarLabelPx // mutRulerShift8 = bar ticks drawn 8 px right of their frame // jobA: typed tempo ignored at open; fit readout clip tooltip dropped
    // F4e: mutWarpNoNear100Skip = a region within 0.5 % of 100 still gets a label; mutWarpNoFlagClear = a label may sit under the S / E flag.
    // F4d: mutWarpNoFallback = a speed label too wide with its percent sign is dropped (no bare number);
    // mutWarpNoTip = hovering a warped region gives the plain waveform hint, not its full percent.
    // exportse: mutExportLoopOnly = Export loop is enabled by the loop bar only (S/E framing ignored).
    // zeromove: mutZeroMoveHidden = the result line never says where the zero crossing moved the cuts.
    // readouts2: mutR2OffsetNoReset = Set 1 keeps the old offset zero; mutR2CountAsOne = several selected
    // markers read as '1 marker at'; mutR2HintWrong = the hint names gestures the code does not have;
    // mutR2Narrow = the grid offset readout is laid out 20 px wide.
    // mutBpmFieldNarrow = the grid bpm field is laid out 48 px wide (the old - + stepper layout).
    // readouts1: mutExportTextStatic = the Export loop button keeps its plain text when Repeats changes;
    // mutExportTextNarrow = the Export loop button is laid out 64 px wide, too narrow for 'Export loop x4'.
    // mutFitIgnoresTakeBpm = open() fills the Fit to bars tempo from the typed or host value, not the take's.
    // Gap round 1: mutCueOnLane = the Shift / limit cue is drawn back on the marker lane's right end.
    // B2: mutLoopMovesOther = a flag drag snaps the other flag too (before B1);
    // mutWarpResetsNoHost = the editor passes the manual tempo as the Warp to host tempo (B3 bug);
    // mutGridDropsHand = a grid edit rebuilds hand-placed warp markers on the new bar starts.
    // The selector exists in test builds only (HSLINK_TEST_HOOKS). Product code asks through
    // these two helpers; without the define they answer mutNone / false, so no mutant can run.
#if defined (HSLINK_TEST_HOOKS)
    extern std::atomic<int> testMutant;
    inline int teMutantId() { return testMutant.load(); }
#else
    inline int teMutantId() { return mutNone; }
#endif
    inline bool teMutant (int id) { return teMutantId() == id; }
}

// The take editor screen: an opaque panel over the Generate plate. Slice 1: waveform
// and the two crop handles. Slice 2: two loop flags in the loop lane, the Repeats box
// and Export loop. Slice 3: the Snap to grid and Zero crossing toggles with their note
// in the snap row, and beats on the ruler. Slice 4: the fit row (Fit to bars, tempo
// field, bars readout, Stretch to fit). It holds no processor: the editor wires the callbacks and drives
// tick() from its VBlank tick (no timer of its own).
// D1b: one stepper layout for every value box with +/- : [- 16][value][+ 16], 24 tall,
// the same shape as the Grid BPM numbox. JUCE puts both buttons on the right; this moves
// the left one (the decrement) in front of the value after every JUCE layout pass.
class StepperSlider : public juce::Slider
{
public:
    static constexpr int kButtonW = 16;
#if defined (HSLINK_TEST_HOOKS)
    static inline std::atomic<bool> testJuceLayout { false }; // teeth: keep JUCE's [value][-][+]
#endif
    void resized() override
    {
        juce::Slider::resized();
#if defined (HSLINK_TEST_HOOKS)
        const bool juceLayout = testJuceLayout.load();
#else
        const bool juceLayout = false;
#endif
        if (juceLayout || getSliderStyle() != juce::Slider::IncDecButtons)
            return;
        juce::Component* text = nullptr;
        juce::Button* bs[2] = { nullptr, nullptr };
        int n = 0;
        for (auto* c : getChildren())
        {
            if (auto* b = dynamic_cast<juce::Button*> (c))
            {
                if (n < 2)
                    bs[n++] = b;
            }
            else if (dynamic_cast<juce::Label*> (c) != nullptr)
                text = c;
        }
        if (n != 2 || text == nullptr || getWidth() < 3 * kButtonW)
            return;
        if (bs[0]->getX() > bs[1]->getX())
            std::swap (bs[0], bs[1]); // bs[0] = decrement (JUCE puts it left of the increment)
        const int h = getHeight();
        bs[0]->setBounds (0, 0, kButtonW, h);
        text->setBounds (kButtonW, 0, getWidth() - 2 * kButtonW, h);
        bs[1]->setBounds (getWidth() - kButtonW, 0, kButtonW, h);
    }
};

class TakeEditorPanel : public juce::Component,
                        public juce::TooltipClient,
                        private juce::ScrollBar::Listener
{
public:
    struct Take
    {
        juce::File temp;          // the take's temp file: the key of every call
        juce::String name;        // shown in the title only; a report is matched by its ticket, never by name
        juce::String tempoText;   // the cell's tempo tag text, may be empty
        TakeEdit::EditData edit;  // the points the take has now
        TakeEditorMath::Grid grid; // the take's measured tempo and downbeat; measured false = no grid
        TakeEdit::GridEdit gridEdit; // R1b: the hand-set grid of the take (HslinkTakeEntry::gridEdit)
        std::vector<WarpMarkers::Marker> warpMarkers; // C1: stored warp (HslinkTakeEntry), empty = auto
        bool warpMarkersEdited = false;
        double warpTagBpm = 0.0;
        std::string slicesText;   // slicing: the stored slice markers (SliceMarkers::encode), empty = none
        double takeBpm = 0.0;    // the take's measured or estimated tempo, 0 = none: Fit to bars opens on it
        double fileBpm = 0.0;    // the tempo the take is known by from outside (file name or the asked generator tempo), 0 = none
        TempoMeasure::Result tempo; // F1: the take's measurement (onsets, level), level none = not measured
    };

    TakeEditorPanel();
    ~TakeEditorPanel() override;

    // Starts the peak build of take.temp on the panel's own pool thread and shows the
    // take. The caller makes the panel visible. A drag still on for the take shown
    // before is ended first, with its write to that take.
    void open (const Take& take);
    // restore: the points the take had at open are stored again first. Ends with onClosed.
    void close (bool restore);
    bool isOpen() const { return opened; }
    const juce::File& getTemp() const { return take.temp; }
    // The warp in effect for Export WAV and drag to DAW, the same test as Play: Warp on
    // and at least one marker moved; empty = none. Held in the panel only (not saved).
    std::vector<WarpMarkers::Marker> effectiveWarp() const
    {
        if (! opened)
            return {};
        ensureWarp();
        return warpButton.getToggleState() && WarpMarkers::movedCount (warpMarkers) > 0 ? warpMarkers : std::vector<WarpMarkers::Marker> {};
    }
    // The tempo the warped result is tagged at (as Apply): the Warp to host target, else
    // the tempo the moved markers give.
    double warpResultBpm() const { ensureWarp(); return warpTagBpm > 0.0 ? warpTagBpm : WarpMarkers::resultTempo (warpMarkers, take.grid.bpm); }
    // Once per VBlank from the editor: picks up the peaks, flushes a throttled point
    // write, polls the edit report of the Apply ticket while an Apply is running and
    // gives up on it after kApplyTimeoutMs.
    void tick();
    // The take's tempo as it is now. The editor calls it from its refresh (its VBlank
    // tick) while the panel is open: a tempo measured or changed after open() reaches
    // the snap, the note, the ruler and the info line, so the panel draws the grid the
    // render uses. Nothing happens when nothing changed. The points are not moved, and
    // a drag that is on goes on: its next step snaps on the new grid.
    void setLiveGrid (const TakeEditorMath::Grid& grid, const juce::String& tempoText);
    // F1: the take's measurement for AUTO-WARP, kept current like the grid.
    void setLiveTempo (const TempoMeasure::Result& tempo) { take.tempo = tempo; refreshButtons(); maybeAutoWarpOnOpen(); }
    // Card 30374d77 step 2: the stored Raw / Auto-Warp mode. false = Raw (the default, nothing
    // changes); true = a take that opens with no warp of its own gets AUTO-WARP once, when its
    // length and a medium-or-better measurement are both known (whichever comes last). Set
    // before open(). Takes with stored markers, and takes the user edits first, are never touched.
    void setAutoWarpOnOpen (bool on) { autoWarpMode = on; }
    // F1: AUTO-WARP (test hook = the button's onClick). Returns the marker count placed
    // from tracked beats, 0 when the measurement gave none (grid markers then).
#if defined (HSLINK_TEST_HOOKS)
    // SPEC-7 slice 2 hooks. abMutantForTest (teeth): 1 = Ctrl+B ignored, 2 = no sync from the processor, 3 = old zoom-row slot.
    static inline std::atomic<int> abMutantForTest { 0 };
    juce::Rectangle<int> abBoundsForTest() const { return abButton.getBounds(); }
    juce::String abTextForTest() const { return abButton.getButtonText(); }
    bool abLitForTest() const { return abButton.getToggleState(); }
    void clickAbForTest() { abButton.setToggleState (! abButton.getToggleState(), juce::dontSendNotification); abButton.onClick(); }
    void refreshAuditionForTest() { refreshAudition(); }
    int autoWarpForTest() { return autoWarp(); }
    int autoWarpOpenCallsForTest() const { return autoWarpOpenCalls; }
    bool autoWarpPendingForTest() const { return autoWarpPending; }
    static std::atomic<bool> testAutoOpenIgnoresMode, testAutoOpenNoGate, testAutoOpenOverStored; // teeth AO_IGNORES_MODE, AO_NO_GATE, AO_OVER_STORED
    bool autoWarpEnabledForTest() const { return autoWarpButton.isEnabled(); }
#endif
    struct AutoWarpInfo { double bpm = 0.0, downbeatSec = 0.0, hostBpm = 0.0, confidence = 0.0; int level = 0, beats = 0, markers = 0;
                          double fileBpm = 0.0, measuredBpm = 0.0; bool anchored = false; }; // anchored: the file tempo, not the measurement, is the grid
#if defined (HSLINK_TEST_HOOKS)
    const AutoWarpInfo& lastAutoWarpForTest() const { return lastAutoWarp; }
#endif

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override; // R4: Ctrl+Z undo, Ctrl+Y and Ctrl+Shift+Z redo
    void mouseDoubleClick (const juce::MouseEvent&) override; // marker: reset; empty lane or wave (Warp on): add
    int addWarpMarkerAtX (double xInWave);
    bool removeWarpMarker (int index); // Alt + click; never the end anchors
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override; // wheel: zoom about the pointer; Shift or horizontal: pan
#if defined (HSLINK_TEST_HOOKS)
    double getZoomForTest() const { return zoom; }
    juce::int64 getViewStartForTest() const { return viewStart; }
    void zoomByForTest (double factor, double anchorX) { zoomBy (factor, anchorX); }
    void setViewStartForTest (juce::int64 s) { setViewStart (s); }
    TakeEditorMath::View viewForTest() const { return view(); }
    juce::Rectangle<int> waveAreaForTest() const { return waveArea; }
    juce::Rectangle<int> scrollAreaForTest() const { return scrollArea; }
#endif

#if defined (HSLINK_TEST_HOOKS)
    float waveGainForTest() const { return waveGain; }
    float wavePeakFillForTest() const { return waveGain * wavePeakAbs; }
    juce::Rectangle<int> overviewAreaForTest() const { return overviewArea; }
    bool zoomInEnabledForTest() const { return zoomInButton.isEnabled(); }
    void zoomToLoopForTest() { zoomToLoop(); }
#endif
    // Zooms so the window [startSec, startSec + spanSec) fills the waveform (clamped).
#if defined (HSLINK_TEST_HOOKS)
    void zoomToSecondsForTest (double startSec, double spanSec) { zoomToFrames ((juce::int64) std::llround (startSec * sampleRate), (juce::int64) std::llround ((startSec + spanSec) * sampleRate)); }
#endif
    // Ruler vs seconds axis (rulergrid test): the x the bar ticks and second ticks are painted at.
#if defined (HSLINK_TEST_HOOKS)
    std::vector<std::pair<int, int>> rulerBarTicksForTest();     // (bar number, panel x)
    std::vector<std::pair<double, int>> axisTicksForTest() const; // (seconds, panel x)
    double xOfSecondsForTest (double sec) const { return TakeEditorMath::xOfFrame (view(), (juce::int64) std::llround (sec * sampleRate)); }
    juce::Range<double> scrollRangeForTest() const { return scrollBar.getCurrentRange(); }
    double scrollTotalForTest() const { return scrollBar.getMaximumRangeLimit() - scrollBar.getMinimumRangeLimit(); }
    juce::Rectangle<int> loopLaneForTest() const { return loopLane; }
#endif
    // What paint draws: the S and E grips and the two loop flags (false = off view).
#if defined (HSLINK_TEST_HOOKS)
    bool cropGripDrawnForTest (bool endGrip) const { return gripShown (endGrip ? cropEnd : cropStart); }
    bool loopFlagDrawnForTest (bool endFlag) const { return hasLoop() && gripShown (endFlag ? loopEnd : loopStart); }
#endif
    juce::String getTooltip() override; // the loop lane says how it is used

    // setTakeEdit, requestTakeEdit and getTakeEditReport of the processor. onApply
    // returns the job's ticket (0 = not started, whyNot says why). onReport fills the
    // report of that ticket and returns true once the job has finished.
    std::function<bool (const juce::File&, const TakeEdit::EditData&)> onSetEdit;
    std::function<bool (const juce::File&, const TakeEdit::GridEdit&)> onSetGrid; // R1b: stores the hand grid on the take
    // C1: stores the warp on the take (markers, edited flag, tag tempo); empty markers = auto.
    std::function<bool (const juce::File&, const std::vector<WarpMarkers::Marker>&, bool, double)> onSetWarp;
    // Slicing: stores the take's slice markers as SliceMarkers::encode text (empty = none).
    std::function<bool (const juce::File&, const std::string&)> onSetSlices;
    // Slice export (slice 4c). onPlanSlices: how many files the export would write and whether
    // that is over the cap (HotStepLinkProcessor::planSliceExport). onExportSlices: queues the
    // export (requestSliceExport) and returns its ticket, 0 = not queued (whyNot says why).
    // The report comes back through onReport / onJobState like any edit.
    std::function<HotStepLinkProcessor::SlicePlan (const juce::File&)> onPlanSlices;
    std::function<juce::uint64 (const juce::File&, bool asTakes, juce::String& whyNot)> onExportSlices;
    std::function<juce::uint64 (const juce::File&, const TakeEdit::EditData&, const TakeEdit::EditOptions&, juce::String& whyNot)> onApply;
    std::function<bool (juce::uint64 ticket, HotStepLinkProcessor::TakeEditReport&)> onReport;
    // getTakeEditState of the processor. The 30 s of kApplyTimeoutMs start when the job
    // is first seen running, not at the click: while it is queued behind another take
    // job the result line reads queuedText() and nothing times out. unknown without a
    // report = the job is gone (dropped, or the plugin is closing): droppedText(), Apply
    // on again. Not set = every job counts as running from the click.
    std::function<HotStepLinkProcessor::TakeEditState (juce::uint64 ticket)> onJobState;
    std::function<void()> onClosed;
    // Slice 4. onHostBpm: the tempo the tempo field starts from (the host tempo; the
    // manual tempo in the standalone); asked at open() until a tempo was typed. Not set
    // or not a usable number (0 = the host gives no tempo) = the tempo is not set: the
    // field is empty and shows "no host tempo", the bars readout says the same, and
    // Apply crop with Fit to bars on is off until a valid tempo is typed. onStretch: requestTakeStretch of the processor for
    // the listed take with this name (the take an Apply just made); false = not started.
    std::function<double()> onHostBpm;
    // B4. onWarpHostBpm: the real host tempo for Warp to host, 0 when there is no host
    // (Standalone, or the host gives no tempo). Never the manual tempo. Not set = no host.
    std::function<double()> onWarpHostBpm;
    // The HOST pill beside Target BPM (card link-take-editor-host-bpm-1215-r2). On = Target BPM follows
    // onWarpHostBpm live; off = the typed tempo. onGetHostFollow reads the saved state at open() (not set =
    // on), onSetHostFollow saves a change into the plugin state.
    std::function<bool()> onGetHostFollow;
    std::function<void (bool)> onSetHostFollow;
    std::function<bool (const juce::String& takeName, double fromBpm, double toBpm)> onStretch;
    // Audition (Play, Stop, Loop in the zoom row): play, stop, setLoop and getState of
    // the processor's EditorAudition. Play sends the loop region in frames of the file
    // (0 and length while no loop is set). onAuditionState: 0 idle, 1 loading, 2 playing;
    // the panel reads it in tick(), so a clip that ends by itself puts Play back to idle.
    // The audition ends at Stop, at close() and when another take is opened.
    std::function<void (const juce::File&, juce::int64 start, juce::int64 end, juce::int64 length, bool loop)> onAuditionPlay;
    // Round 2b: called in Play before onAuditionPlay with the warp markers (frames of
    // the file) when any marker has moved, else with none (the plain take).
    std::function<void (const std::vector<WarpMarkers::Marker>&)> onAuditionWarp;
    std::function<void()> onAuditionStop;
    std::function<void (bool)> onAuditionLoop;
    // SPEC-7 A/B: on = audition the untouched take at the same spot (level-matched).
    std::function<void (bool)> onAuditionCompare;
    std::function<bool()> onAuditionComparing; // the processor's live A/B state
    void toggleCompare(); // A/B button and Ctrl+B
    // Metronome: the Click toggle, with the take's grid tempo and first beat (seconds).
    std::function<void (bool on, double bpm, double downbeatSec)> onAuditionClick;
#if defined (HSLINK_TEST_HOOKS)
    juce::Button& clickButtonForTest() { return clickButton; }
#endif
    // F1: the crop region (frames of the file) and the level shaping of the take for the audition.
    std::function<void (juce::int64 cropStart, juce::int64 cropEnd, juce::int64 length, const TakeEdit::EditData&)> onAuditionLevel;
    // The loop brace moved (start, end, length in frames of the file, as onAuditionPlay):
    // the playing audition follows at once. Sent from tick() when the region changes.
    std::function<void (juce::int64 start, juce::int64 end, juce::int64 length)> onAuditionRegion;
    std::function<int()> onAuditionState;
    // The playhead: getPlayFraction of the EditorAudition (0..1 of the take, -1 = none),
    // read in tick() while the audition plays. Not set = no playhead.
    std::function<double()> onAuditionPosition;

    static constexpr int kWriteEveryMs = 100; // point writes while a handle is dragged
    // An Apply with no report for its ticket after this long is given up: Apply is
    // enabled again and the result line says so. The ticket is dropped, so a report
    // that comes later is never shown.
    static constexpr int kApplyTimeoutMs = 30000;
    static const char* applyTimeoutText() { return "Edit did not finish. Try Apply again."; }
    static constexpr int kQueuedNoteAfterMs = 400; // queuedText() is shown after this long in the queue
    static const char* queuedText() { return "Waiting for another job to finish..."; }
    static const char* droppedText() { return "The edit was dropped before it finished. Try again."; }
    // Tests: the clock of the Apply timeout and of the drag write throttle
    // (milliseconds, wraps like juce::Time::getMillisecondCounter, which it is when
    // this is empty).
#if defined (HSLINK_TEST_HOOKS)
    std::function<juce::uint32()> clockForTest;
#endif
    // Test hooks (teeth), all false in the plugin. testMatchByName: a report is taken
    // only when its sourceName equals the take's name, as before the ticket.
    // testNoTimeout: an Apply waits for ever. testKeepExpiredTicket: the ticket is kept
    // after the timeout and a late report is shown.
    // testClockAtClick: the timeout counts from the click whatever onJobState says, as
    // before the job state.
#if defined (HSLINK_TEST_HOOKS)
    static std::atomic<bool> testMatchByName, testNoTimeout, testKeepExpiredTicket, testClockAtClick;
    static std::atomic<bool> testOpenWipesWarp; // teeth TS_OPEN_WIPES_WARP: open ignores the take's stored warp
    static std::atomic<bool> testUndoClearedOnOpen; // teeth UNDO_CLEARED_ON_OPEN: open starts every take with an empty history
    static std::atomic<bool> testNormOff, testLevelNotInUndo, testOldLevelLayout; // F1 teeth LV_NORM_OFF, LV_NOT_IN_UNDO; F2 LF_OLD_LAYOUT
    juce::Slider& levelBoxForTest (int i) { juce::Slider* b[] = { &fadeInBox, &fadeOutBox, &xfadeBox, &gainBox }; return *b[juce::jlimit (0, 3, i)]; }
    static std::atomic<bool> testNoFocusGrab; // teeth: a click inside the panel does not take keyboard focus
    static std::atomic<bool> testNoCtrlCharMap; // teeth: Ctrl+letter control codes (0x1A) are not mapped back to letters
#endif

    // Test access (no display): handle frames, a drag given in frames, the peak state.
#if defined (HSLINK_TEST_HOOKS)
    juce::int64 getCropStartForTest() const { return cropStart; }
    juce::int64 getCropEndForTest() const { return cropEnd; }
    juce::int64 getLengthForTest() const { return length; }
    bool headerReadyForTest() const { return length > 0; }
#endif
    // F1 level row test hooks
#if defined (HSLINK_TEST_HOOKS)
    void setLevelForTest (double fadeIn, double fadeOut, double xfade, double gain)
    {
        fadeInBox.setValue (fadeIn, juce::sendNotificationSync); fadeOutBox.setValue (fadeOut, juce::sendNotificationSync);
        xfadeBox.setValue (xfade, juce::sendNotificationSync); gainBox.setValue (gain, juce::sendNotificationSync);
    }
    void normalizeForTest() { normalizeGain(); }
    void clickReverseForTest() { if (reverseButton.onClick) reverseButton.onClick(); }
    bool reverseShownForTest() const { return reverseButton.getToggleState(); }
    juce::Rectangle<int> reverseBoundsForTest() const { return reverseButton.getBounds(); }
    TakeEdit::EditData levelEditForTest() const { return take.edit; }
    juce::String levelTextForTest (int i)
    {
        juce::Slider* b[] = { &fadeInBox, &fadeOutBox, &xfadeBox, &gainBox };
        return b[juce::jlimit (0, 3, i)]->getTextFromValue (b[juce::jlimit (0, 3, i)]->getValue());
    }
    double previewPeakDbForTest() const { return previewPeakDb(); }
        bool peaksReadyForTest() const { return peaks != nullptr && peaks->ok; }
    bool peaksFailedForTest() const { return peakError.isNotEmpty(); }
    juce::Thread::ThreadID peaksThreadForTest() const { return peaks != nullptr ? peaks->buildThread : juce::Thread::ThreadID(); }
#endif
    // The same path as the mouse: begin takes the handle, drag moves it to a frame
    // (clamped, throttled write), end is the mouse up (always writes).
#if defined (HSLINK_TEST_HOOKS)
    void beginDragForTest (TakeEditorMath::Handle h) { endGesture(); beginGesture(); dragging = h; dragLoop = false; grabOffset = 0.0; }
    void dragToFrameForTest (juce::int64 frame) { moveHandleTo (frame); }
    void endDragForTest() { endDrag(); }
    TakeEditorMath::Handle handleAtForTest (juce::Point<int> p) const { return handleAt (p); }
    void clickApplyForTest() { sendToTakes(); }
    void clickResetForTest() { resetCrop(); }
    bool applyEnabledForTest() const { return applyButton.isEnabled(); }
#endif
    // Slice 2, the loop. Flag frames (-1 = no loop); a flag drag by frame: begin takes
    // the start or end flag (no flag while no loop is set), dragToFrameForTest and
    // endDragForTest are the ones of the crop handles. createLoopForTest is the click
    // in the empty loop lane at a frame followed by the mouse up; clearLoopForTest the
    // right click in the lane. flagAtForTest is the pick of a pointer position.
#if defined (HSLINK_TEST_HOOKS)
    juce::int64 getLoopStartForTest() const { return loopStart; }
    juce::int64 getLoopEndForTest() const { return loopEnd; }
    bool hasLoopForTest() const { return hasLoop(); }
    void beginLoopDragForTest (TakeEditorMath::Handle h) { endGesture(); beginGesture(); dragging = hasLoop() ? h : TakeEditorMath::handleNone; dragLoop = true; loopJustMade = false; loopAnchor = -1; grabOffset = 0.0; }
    void createLoopForTest (juce::int64 frame) { endGesture(); beginGesture(); createLoopAt (frame); endDrag(); }
    void clearLoopForTest() { clearLoop(); }
    TakeEditorMath::Handle flagAtForTest (juce::Point<int> p) const { return flagAt (p); }
    void setRepeatsForTest (int n) { repeatsBox.setValue ((double) n, juce::sendNotificationSync); }
    juce::String exportTextForTest() const { return exportButton.getButtonText(); }
#endif
    // The Export loop text at the look's 12 pt bold fits the button less its 4 px side margins.
#if defined (HSLINK_TEST_HOOKS)
    bool exportTextFitsForTest (float* textW = nullptr, int* roomW = nullptr) const;
    bool f4WidthsForTest(); // F4: prints every width it checks; true when all fit
    int getRepeatsForTest() const { return repeats(); }
    void clickExportLoopForTest() { exportLoop(); }
    bool exportLoopEnabledForTest() const { return exportButton.isEnabled(); }
    bool resetEnabledForTest() const { return resetButton.isEnabled(); }
    int seamLevelShownForTest() const { return shownSeamLevel; } // of the result line now: 0, 1 or 2
    bool resultIsWarningForTest() const; // the result line is amber
    bool resultFitsForTest() const;      // the text of the result line is not wider than its row
    bool readoutFitsForTest() const;
#endif
    // Shows this report as the report of an edit asked with these options: the display
    // path of tick() without a job.
#if defined (HSLINK_TEST_HOOKS)
    void showReportForTest (const HotStepLinkProcessor::TakeEditReport& r, const TakeEdit::EditOptions& asked) { askedOptions = asked; showReport (r); }
    const TakeEdit::EditOptions& askedOptionsForTest() const { return askedOptions; }
    bool waitingForTest() const { return waiting; }
    juce::uint64 waitTicketForTest() const { return waitTicket; } // 0 = no Apply is waited for
    juce::String resultTextForTest() const { return resultLabel.getText(); }
    juce::String resultTipForTest() { return resultLabel.getTooltip(); }
    juce::String applyWarpTipForTest() { return applyWarpButton.getTooltip(); }
    float resultTextPxForTest() const;   // q3c: drawn width of the result text, px
    int resultRowPxForTest() const { return resultLabel.getWidth(); }
    bool resultIsErrorForTest() const; // the result line is in the error colour
    juce::String readoutTextForTest() const { return readoutLabel.getText(); }
#endif
    // The playhead (Mock-up B): frame -1 = hidden. set = what tick() does with a position.
#if defined (HSLINK_TEST_HOOKS)
    void setPlayheadForTest (juce::int64 frame) { setPlayhead (frame); }
    juce::int64 playheadFrameForTest() const { return playheadFrame; }
    juce::String playheadTextForTest() const { return playheadValue.getText(); }
#endif
    // The playhead readout is a right-aligned overlay inside the ruler strip, shown, and its
    // text fits unclipped. boundsOut = the overlay rect. The width override (0 = default) lets
    // a test show the check fails when the box is too small for the text.
#if defined (HSLINK_TEST_HOOKS)
    bool playheadFitsForTest (juce::Rectangle<int>* boundsOut = nullptr) const;
    juce::Rectangle<int> rulerAreaForTest() const { return rulerArea; }
    void setPlayheadOverlayWidthForTest (int w) { playheadOverlayW = w; resized(); }
#endif
    // Right-hand x limit for ruler ticks and labels: they stop short of the playhead overlay.
    // The x limit paintRuler uses now (panel coordinates).
    int rulerClipNow() const;
#if defined (HSLINK_TEST_HOOKS)
    bool playheadShownForTest() const { return playheadValue.isVisible(); }
#endif
    static int rulerClipRight (int rulerRight, int rulerWidth, int overlayW) noexcept
    {
        return rulerRight - juce::jmax (0, juce::jmin (rulerWidth, overlayW)) - 4; // 4 px gap before the overlay
    }
    // Every control and reserved row with its bounds in panel coordinates. hit = it
    // takes the mouse. button = a button or box (at least 48 x 24); the waveform and the
    // loop lane are drag areas with handles of their own.
    // Slice 3, snap. The toggles are per panel (not saved, both off in a new editor;
    // they stay as they are when another take is opened). set = the state without a
    // click; click = what a click does (Button::setToggleState with a notification, the
    // onClick path). The two button references are for real mouse events.
#if defined (HSLINK_TEST_HOOKS)
    void setSnapGridForTest (bool on) { snapGridButton.setToggleState (on, juce::dontSendNotification); snapChanged(); }
    bool getSnapGridForTest() const { return snapGridButton.getToggleState(); }
    void setZeroCrossingForTest (bool on) { zeroButton.setToggleState (on, juce::dontSendNotification); snapChanged(); }
    bool getZeroCrossingForTest() const { return zeroButton.getToggleState(); }
    void clickSnapGridForTest() { snapGridButton.setToggleState (! snapGridButton.getToggleState(), juce::sendNotificationSync); }
    void clickZeroCrossingForTest() { zeroButton.setToggleState (! zeroButton.getToggleState(), juce::sendNotificationSync); }
    juce::Button& snapGridButtonForTest() { return snapGridButton; }
    juce::Button& zeroCrossingButtonForTest() { return zeroButton; }
    bool gridUsableForTest() const { return gridIsUsable(); }
    bool snapActiveForTest() const { return snapActive(); } // the toggle is on and the grid usable: drags snap
    const TakeEditorMath::Grid& gridForTest() const { return take.grid; }
    double sampleRateForTest() const { return sampleRate; }
    juce::String noteTextForTest() const { return noteLabel.getText(); }
    int noteToneForTest() const { return noteTone; } // 0 plain, 1 amber
    bool noteIsAmberForTest() const;
    bool noteFitsForTest() const; // the note, wrapped to the width of its label, is not higher than the label
#endif
    // The beat lines the ruler paints now; x in panel coordinates. Empty = the ruler shows seconds.
#if defined (HSLINK_TEST_HOOKS)
    std::vector<TakeEditorMath::BeatLine> beatLinesForTest() const;
    int getResolutionForTest() const { return gridResolution; }
#endif
    double snapStepBeats() const;      // R1: the snap step in beats, = the finest ruler division now
    juce::int64 snapToStep (juce::int64 frame) const; // R1: nearest line snapStepBeats() apart (warp markers)
    void stepResolution (int delta);   // the grid resolution box steps (phase 2), per panel, not saved
    void scaleLoopLength (bool doubleIt); // /2 and x2 (phase 2), GUI and edit state only
#if defined (HSLINK_TEST_HOOKS)
    bool rulerShowsBeatsForTest() const { return gridIsUsable() && length > 0; }
#endif
    // Slice 4, fit to bars. The toggle and the tempo are per panel (not saved; the
    // toggle is off in a new editor, both stay when another take is opened).
    // setFitBpmForTest is the text typed into the tempo field and the return key.
#if defined (HSLINK_TEST_HOOKS)
    void setFitBarsForTest (bool on) { fitButton.setToggleState (on, juce::dontSendNotification); fitChanged(); }
    bool getFitBarsForTest() const { return fitButton.getToggleState(); }
    void setFitBpmForTest (const juce::String& typed) { tempoField.setText (typed, juce::dontSendNotification); tempoTyped(); }
    double getFitBpmForTest() const { return fitBpm; }
    bool hostPillOnForTest() const { return hostPill.getToggleState(); }
    bool hostPillEnabledForTest() const { return hostPill.isEnabled(); }
    void clickHostPillForTest() { hostPillClicked(); }
    double warpRatioForTest() const { return warpPreviewRatio(); }
    juce::String warpRatioTextForTest() const { return warpRatioLabel.getText(); }
    juce::Rectangle<int> hostPillBoundsForTest() const { return hostPill.getBounds(); }
#endif
    // The Fit to bars tempo only when the user typed it, else 0 (the host default is not one).
    double userFitBpm() const { return tempoByUser ? userBpm : 0.0; }
#if defined (HSLINK_TEST_HOOKS)
    juce::String tempoFieldTextForTest() const { return tempoField.getText(); }
    juce::String fitTextForTest() const { return barsLabel.getText(); }
    bool fitTextFitsForTest() const { return textFits (barsLabel); }
    juce::String fitTipForTest() { return barsLabel.getTooltip(); }
    int fitLabelHeightForTest() const { return barsLabel.getHeight(); }
    bool fitIsAmberForTest() const;   // the fit readout is in the warning colour
#endif
    // Every line of the fit readout fits between the borders of its label and the
    // lines are not higher than it. widest and lines are given back for the printout.
#if defined (HSLINK_TEST_HOOKS)
    bool fitInsideForTest (int& widest, int& lines, int& labelW) const;
    bool stretchEnabledForTest() const { return stretchButton.isEnabled(); }
    void clickStretchForTest() { stretchToFit(); }
    juce::Button& fitButtonForTest() { return fitButton; }
    juce::Button& stretchButtonForTest() { return stretchButton; }
#endif
    // Round 2a, warp markers (model and lane, no audio stretch yet). The markers are
    // auto-placed on the bar starts of the take's grid once the length is known.
#if defined (HSLINK_TEST_HOOKS)
    const std::vector<WarpMarkers::Marker>& warpMarkersForTest() const { ensureWarp(); return warpMarkers; }
    void dragWarpForTest (int index, juce::int64 dstFrame) { ensureWarp(); WarpMarkers::moveTo (warpMarkers, (std::size_t) index, dstFrame, length); repaint(); }
    void auditionPlayForTest() { auditionPlay(); }
    void auditionStopForTest() { auditionStop(); } // editor-shot: the hand-off check presses Play; the shot stops it again
    int addWarpMarkerAtXForTest (double xInWave) { return addWarpMarkerAtX (xInWave); }
    bool warpResetEnabledForTest() const { return warpResetButton.isEnabled(); }
    bool removeWarpMarkerForTest (int index) { return removeWarpMarker (index); }
    void resetWarpForTest (int index) { WarpMarkers::resetOne (warpMarkers, (std::size_t) index); repaint(); }
    int warpMarkerAtForTest (juce::Point<int> p) const { return warpMarkerAt (p); }
    juce::Rectangle<int> warpLaneForTest() const { return warpLane; }
#endif
    // Round 3: the warp buttons as a click does them.
#if defined (HSLINK_TEST_HOOKS)
    void clickWarpToHostForTest() { warpToHost(); }
    void clickResetMarkersForTest() { resetMarkers(); }
    void clickApplyWarpForTest() { applyWarp(); }
    void clickCutSpliceForTest() { cutSplice(); }
    bool cutSpliceEnabledForTest() const { return cutSpliceButton.isEnabled(); }
    bool warpToHostEnabledForTest() const { return warpHostButton.isEnabled(); }
    bool resetMarkersEnabledForTest() const { return warpResetButton.isEnabled(); }
    bool applyWarpEnabledForTest() const { return applyWarpButton.isEnabled(); }
#endif
    // Dev shot hooks (Standalone --shot-* flags): marker drag via the mouse path, zoom to a range.
    bool shotDragWarp (int marker, double dstSec, bool snap);
    void shotZoom (double startSec, double endSec);
    // F4c: the warp speed labels paintWarp draws (empty text = skipped), with the paint font width and column.
    struct WarpLabel { int seg; double pct; juce::String text; float width; int room; int x; juce::String tip; juce::Rectangle<int> rect; bool flagHit; };
    // F4e: the S / E crop flag rectangles as painted (panel coordinates).
    std::vector<juce::Rectangle<int>> cropFlagRects() const;
    // F4e: the label paintWarp draws for region pct between columns x0..x1 (empty = none) and its plate rect.
    juce::String warpLabelFor (double pct, int x0, int x1, juce::Rectangle<int>& rect) const;
#if defined (HSLINK_TEST_HOOKS)
    std::vector<WarpLabel> warpLabelsForTest() const;
#endif
    static juce::String warpLabelText (double pct, int room);
    // F4d: the full percent of the warped region under panel x (empty = none), the waveform tooltip there.
    juce::String warpTipAt (int x) const;
#if defined (HSLINK_TEST_HOOKS)
    static float warpTextWidthForTest (const juce::String& t) { return textWidthOf (t, juce::FontOptions (10.0f)); }
#endif
    // R2: the marker limit cue (marker index, -1 = none, and its lane text) and the grid row labels.
#if defined (HSLINK_TEST_HOOKS)
    int warpLimitMarkerForTest() const { return warpLimitMarker; }
    juce::String warpLimitTextForTest() const { return warpLimitText; }
    juce::String warpHostNoteForTest() const { return warpHostNote; }
    juce::StringArray gridRowTextsForTest() const { return { gridEarlierButton.getButtonText(), gridLaterButton.getButtonText(), gridHalfButton.getButtonText(), gridDoubleButton.getButtonText(), gridBpmUnit.getText() }; }
#endif
    // R3: marker selection and quantize, as the clicks do them.
#if defined (HSLINK_TEST_HOOKS)
    void selectWarpMarkerForTest (int i, bool shift) { ensureWarp(); selectWarpMarker (i, shift); }
    int selectWarpInFramesForTest (juce::int64 d0, juce::int64 d1, bool add) { ensureWarp(); return selectWarpInFrames (d0, d1, add); }
    int clickSelectInLoopForTest() { return selectWarpInLoop(); }
    bool warpSelectedForTest (int i) const { return warpSelectedAt (i); }
    int warpSelectedCountForTest() const { int n = 0; for (bool b : warpSelectionMask()) n += b ? 1 : 0; return n; }
    void setQuantizeForTest (int choice, double strengthPct) { quantizeBox.setSelectedItemIndex (choice, juce::dontSendNotification); quantizeStrengthBox.setValue (strengthPct, juce::dontSendNotification); }
    int clickQuantizeForTest() { return quantizeSelected(); }
    int clickPinForTest (bool pin) { return setPinSelected (pin); }
    bool pinAddEnabledForTest() const { return pinAddButton.isEnabled(); }
    bool pinRemoveEnabledForTest() const { return pinRemoveButton.isEnabled(); }
    bool quantizeEnabledForTest() const { return quantizeButton.isEnabled(); }
    bool selectInLoopEnabledForTest() const { return warpSelLoopButton.isEnabled(); }
    juce::String warpLaneHintForTest() const { return quantizeHint(); }
    void setWarpBoxForTest (int x0, int x1) { warpBoxX0 = x0; warpBoxX1 = x1; repaint(); } // shot: a box mid-drag
    void setWarpForTest (bool on) { warpButton.setToggleState (on, juce::dontSendNotification); refreshButtons(); }
#endif
    // The warp redraw (4eed68e): the source frame a wave column at warped frame d reads,
    // the dst a marker drag lands on (Shift = free), and a double-click on marker i.
#if defined (HSLINK_TEST_HOOKS)
    juce::int64 columnSourceForTest (juce::int64 d) const { return columnSource (d); }
    juce::int64 warpDragTargetForTest (juce::int64 dst, bool shift) const { return warpDragTarget (dst, shift); }
    void doubleClickWarpMarkerForTest (int i) { ensureWarp(); warpMarkerDoubleClicked (i); }
#endif
    // R1b beatgrid editing: the grid row, as a click does it.
#if defined (HSLINK_TEST_HOOKS)
    void gridSetDownbeatForTest (juce::int64 frame) { setGridDownbeat (frame); }
    void gridNudgeForTest (double deltaSec) { applyGridEdit (TakeEditorMath::gridShifted (take.grid, deltaSec)); }
    void gridBpmStepForTest (double delta) { gridBpmStep (delta); }
    void gridTypeBpmForTest (const juce::String& typed) { gridBpmField.setText (typed, juce::dontSendNotification); gridBpmTyped(); }
    void gridHalfForTest() { applyGridEdit (TakeEditorMath::gridScaled (take.grid, 0.5)); }
    void gridDoubleForTest() { applyGridEdit (TakeEditorMath::gridScaled (take.grid, 2.0)); }
    void gridResetForTest() { resetGrid(); }
    void gridRulerDragForTest (juce::int64 pressFrame, juce::int64 nowFrame);
    const TakeEditorMath::Grid& detectedGridForTest() const { return detectedGrid; }
    const TakeEdit::GridEdit& gridEditForTest() const { return take.gridEdit; }
    juce::String gridBpmTextForTest() const { return gridBpmField.getText(); }
    juce::String confTextForTest() const { return confBarText(); }
    juce::Label& gridBpmFieldForTest() { return gridBpmField; }
    void setClickFrameForTest (juce::int64 f) { lastClickFrame = f; refreshButtons(); }
    bool gridSetEnabledForTest() const { return gridSetButton.isEnabled(); }
    bool gridResetEnabledForTest() const { return gridResetButton.isEnabled(); }
    bool gridHalfEnabledForTest() const { return gridHalfButton.isEnabled(); }
    bool gridDoubleEnabledForTest() const { return gridDoubleButton.isEnabled(); }
#endif
    // readouts2: the grid offset readout and the warp marker line (count, time, gesture hint).
#if defined (HSLINK_TEST_HOOKS)
    juce::String gridOffsetTextForTest() const { return gridOffsetLabel.getText(); }
    juce::String warpInfoTextForTest() const { return warpInfoLabel.getText(); }
    static juce::String warpGestureHintForTest() { return warpGestureHint(); }
    static juce::String warpKeepNoteForTest() { return warpKeepNote(); } // the caption on the WARP & QUANTIZE card (mutWarpKeepNoteGone drops it)
    bool readouts2FitForTest() const;
#endif
    // R4 undo and redo. One snapshot (crop, loop, take grid, warp markers) is pushed per
    // committed gesture: a button click, or a drag on its mouse up. A gesture that changes
    // nothing pushes nothing. History capped at kUndoCap; a new step clears the redo list.
    struct UndoSnapshot
    {
        juce::int64 cropStart = 0, cropEnd = 0, loopStart = -1, loopEnd = -1;
        TakeEdit::GridEdit gridEdit;
        std::vector<WarpMarkers::Marker> markers;
        bool markersEdited = false;
        double warpTagBpm = 0.0;
        double fadeInMs = 0.0, fadeOutMs = 0.0, loopXfadeMs = 0.0, gainDb = 0.0; // F1 level shaping
        bool reverse = false;
        SliceMarkers::State slices; // slicing: sensitivity, markers (pinned or detected), suppressed frames
        bool sameEdit (const UndoSnapshot& o) const;
    };
    static constexpr int kUndoCap = 100;
    bool undo();
    bool redo();
#if defined (HSLINK_TEST_HOOKS)
    bool undoForTest() { return undo(); }
    bool redoForTest() { return redo(); }
    int undoDepthForTest() const { return (int) undoStack.size(); }
    SliceMarkers::State& slicesForTest() { return slices; }
    // teeth: 1 SL_SNAP_NO_SLICES (a snapshot leaves the slices out), 2 SL_NOT_STORED (no onSetSlices),
    // 3 SL_OPEN_WIPES_SLICES (open ignores the stored text), 4 SL_CANCEL_KEEPS (Cancel keeps the slices)
    static std::atomic<int> testSliceMutant;
    // Slice 4c teeth (same variable): 5 SLU_CAP_NO_CONFIRM (over the cap the first click exports),
    // 6 SLU_WAV_IGNORED (WAV only still makes takes), 7 SLU_SENS_NO_APPLY (the slider does not
    // filter the markers), 9 SLU_LANE_NO_ADD (a click in the lane adds nothing), 10 SLU_DETECT_EACH_SLIDE (every
    // slider step runs detection again: counted by detectRunsForTest)
    bool sliceModeForTest() const { return sliceButton.getToggleState(); }
    int warpFlagsDrawnForTest() const { return warpFlagsDrawn; }
    int warpLinesDrawnForTest() const { return warpLinesDrawn; }
    int laneCuesDrawnForTest() const { return laneCuesDrawn; }
    juce::Rectangle<int> lastCueBoxForTest() const { return lastCueBox; } // the footer-line cue box of the last paint (empty = no cue)
    juce::Rectangle<int> resultBoundsForTest() const { return resultLabel.getBounds(); }
    juce::Rectangle<int> readoutBoundsForTest() const { return readoutLabel.getBounds(); }
    int readoutWidthForTest() const { return readoutLabel.getWidth(); }
    void setWarpHostNoteForTest (const juce::String& t) { warpHostNote = t; syncFooterLine(); repaint(); }
    void setSliceModeForTest (bool on) { sliceButton.setToggleState (on, juce::dontSendNotification); sliceModeChanged(); }
    bool onsetsReadyForTest() const { return onsetsReady; }
    int onsetCountForTest() const { return (int) onsetList.size(); }
    int detectRunsForTest() const { return detectRuns; }
    void setSliceSensForTest (double sens) { sliceSensBox.setValue (sens * 100.0, juce::sendNotificationSync); }
    bool sliceLaneClickForTest (juce::int64 frame) { return addSliceAt (frame); }
    int sliceByGridForTest (double stepBeats) { return sliceByGrid (stepBeats); }
    juce::Button& sliceBeatButtonForTest() { return sliceBeatButton; }
    juce::Button& sliceBarButtonForTest() { return sliceBarButton; }
    bool sliceRemoveForTest (int i) { return removeSlice (i); }
    void sliceDragForTest (int i, juce::int64 frame) { beginGesture(); sliceDragMove (i, frame); endGesture(); }
    int sliceHitForTest (juce::Point<int> p) const { return sliceMarkerAt (p); }
    void sliceReleaseForTest (int i, bool moved) { sliceReleased (i, moved); }
    bool auditionSliceForTest (int i) { return auditionSlice (i); }
    juce::int64 frameAtLaneXForTest (int x) const { return TakeEditorMath::frameAtX (view(), (double) x - waveArea.getX()); }
    int xOfFrameForTest (juce::int64 f) const { return waveArea.getX() + (int) std::floor (TakeEditorMath::xOfFrame (view(), f)); }
    void exportSlicesForTest() { sliceExportButton.onClick(); }
    void setSliceWavOnlyForTest (bool on) { sliceWavButton.setToggleState (on, juce::dontSendNotification); }
    bool sliceExportEnabledForTest() const { return sliceExportButton.isEnabled(); }
    bool sliceSensEnabledForTest() const { return sliceSensBox.isEnabled(); }
    bool sliceCapArmedForTest() const { return sliceCapArmed; }
    juce::String sliceExportTextForTest() const { return sliceExportButton.getButtonText(); }
    juce::Rectangle<int> sliceExportBoundsForTest() const { return sliceExportButton.getBounds(); }
    int historyTakesForTest() const { return (int) histories.size(); }
#endif
    // C3: the undo history of a take is kept for the session across Close and reopen;
    // a deleted take forgets its history. Not saved in the state.
    void forgetHistory (const juce::File& takeFile);
    // D2: forget every history whose take temp path is not in keep (a loaded state replaced the list).
    void forgetHistoriesExcept (const juce::StringArray& keep)
    {
        for (auto it = histories.begin(); it != histories.end();)
            it = keep.contains (it->first) ? std::next (it) : histories.erase (it);
    }
    static constexpr int kHistoryTakes = 64;
#if defined (HSLINK_TEST_HOOKS)
    int redoDepthForTest() const { return (int) redoStack.size(); }
    UndoSnapshot snapshotForTest() const { return takeSnapshot(); }
    bool undoEnabledForTest() const { return undoButton.isEnabled(); }
    bool redoEnabledForTest() const { return redoButton.isEnabled(); }
    bool keyForTest (const juce::KeyPress& k) { return keyPressed (k); }
    juce::Button& undoButtonForTest() { return undoButton; }
    juce::Button& redoButtonForTest() { return redoButton; }
    void beginGestureForTest() { beginGesture(); } // a mouse down
    void endGestureForTest() { endGesture(); }     // a mouse up
    void loopBodyDragForTest (juce::int64 pressFrame, juce::int64 nowFrame); // body press, one move, release
#endif
    struct Area { juce::String name; juce::Rectangle<int> bounds; bool hit = false; bool button = false; };
#if defined (HSLINK_TEST_HOOKS)
    std::vector<Area> areasForTest() const;
#endif
    // v5b R1: the layout frame, row by row (stack, wavepad, zoom, cards1, cards2, waveform),
    // each item an Area plus a group id; set in resized(), the takelayout check reads it.
    struct LayoutItem { juce::String row; int group = 0; Area area; };
#if defined (HSLINK_TEST_HOOKS)
    std::vector<LayoutItem> layoutRowsForTest() const;
#endif

private:
    // What the pool job and the panel share. The job holds this block and nothing else.
    struct Shared
    {
        std::atomic<bool> cancel { false };
        std::atomic<int> percent { 0 };
        std::atomic<int> generation { 0 }; // 0 nothing, 1 header, 2 finished (ok or not)
        std::mutex lock;
        TakePeaks::Data header;                       // lock
        std::shared_ptr<const TakePeaks::Data> done;  // lock
        std::atomic<int> onsetGen { 0 };              // slice 4c: 0 not asked, 1 running, 2 done (list may be empty), 3 failed
        std::vector<SliceMarkers::Onset> onsets;      // lock
    };
    std::shared_ptr<Shared> shared;
    int seenGeneration = 0, seenPercent = -1;
    std::shared_ptr<const TakePeaks::Data> peaks;
    juce::String peakError;
    void cancelBuild();

    Take take;
    bool opened = false;
    TakeEdit::EditData openedEdit;
    juce::int64 length = 0, cropStart = 0, cropEnd = 0;
    juce::int64 loopStart = -1, loopEnd = -1; // -1 and -1 = no loop
    bool hasLoop() const { return loopStart >= 0 && loopEnd > loopStart; }
    double sampleRate = 0.0;
    int channels = 0;

    TakeEditorMath::View view() const;
    TakeEditorMath::View sliceView() const; // the lane view the slice gestures map through (teeth: 11 = whole take)
    TakeEditorMath::Handle handleAt (juce::Point<int> p) const;
    TakeEditorMath::Handle flagAt (juce::Point<int> p) const; // loop flags: the loop lane only
    TakeEditorMath::Handle dragging = TakeEditorMath::handleNone;
    bool dragLoop = false;      // dragging is a loop flag, not a crop handle
    juce::int64 loopAnchor = -1; // the click frame of the loop this mouse down made: its fixed end for the whole drag
    bool loopJustMade = false;  // the mouse down made the loop: the end follows only after 3 px of drag
    void createLoopAt (juce::int64 frame); // leaves the end flag in the drag
    void clearLoop();
    double grabOffset = 0.0; // pointer x minus the line x at mouse down
    bool writePending = false;
    juce::uint32 lastWriteMs = 0;
    void moveHandleTo (juce::int64 frame);
    void pointsMoved(); // texts, and the throttled write of a drag step
    void endDrag();
    void writeEdit();
    TakeEdit::EditData currentEdit() const;
    juce::Rectangle<int> handleStrip (juce::int64 frame) const;
    bool gripShown (juce::int64 frame) const; // in the view (or the old edge clamp mutant)

    bool waiting = false;
    juce::uint64 waitTicket = 0;   // the Apply whose report is waited for
    juce::uint32 waitStartMs = 0;  // the click, then the tick the job was first seen running
    bool runSeen = false;          // the job of waitTicket has been seen running: the timeout counts
    juce::String makingText;       // the result line while the job runs
    int shownSeamLevel = 0;
    int repeats() const;
    void startJob (const TakeEdit::EditData& edit, const TakeEdit::EditOptions& options, const juce::String& making);
    void showReport (const HotStepLinkProcessor::TakeEditReport& r);
    void exportLoop();
    bool textFits (const juce::Label&) const;
    static float textWidthOf (const juce::String&, const juce::Font&);
    void tipWhenClipped (juce::Label&, const juce::String& baseTip) const;
    juce::String resultTip; // q3c: long seam words for the result line tooltip, else empty
    void refreshClipTips();
    void updateExportText();
#if defined (HSLINK_TEST_HOOKS)
    juce::uint32 nowMs() const { return clockForTest ? clockForTest() : juce::Time::getMillisecondCounter(); }
#else
    juce::uint32 nowMs() const { return juce::Time::getMillisecondCounter(); }
#endif
    TakeEdit::EditOptions askedOptions;
    void applyCrop();
    void sendToTakes();            // the Send to takes button: bakes a pending warp, else applyCrop
    bool sendDirty() const;        // something Send to takes can bake
    juce::String sendHintText() const;
    void resetCrop();
    // Slice 3
    bool gridIsUsable() const { return TakeEditorMath::gridUsable (take.grid, sampleRate); }
    juce::String confBarText() const { return gridIsUsable() && take.grid.measured ? TakeEditorMath::confPercentText (take.tempo.confidence) : juce::String(); }
    bool snapActive() const { return snapGridButton.getToggleState() && gridIsUsable(); }
    void snapChanged(); // a toggle changed: the note
    void refreshNote();
    void gridOptions (TakeEdit::EditOptions&, bool onGrid) const;
    int noteTone = 0;
    // Slice 4
#if defined (HSLINK_TEETH_NO_TEMPO_GATE)
    double fitBpm = 120.0; // teeth: before round 15
#else
    double fitBpm = 0.0;        // 0 = not set (no host tempo and nothing typed), never 120
#endif
    bool tempoByUser = false;   // a tempo was typed: open() no longer asks the host tempo
    double userBpm = 0.0;       // the tempo typed last, kept apart from a take tempo shown in the field
    void fitChanged();          // the toggle
    void tempoTyped();          // the tempo field lost its editor
    void stretchToFit();
    juce::String stretchName;   // the take the last Apply made with a bar count; empty = nothing to stretch
    double stretchFrom = 0.0, stretchTo = 0.0;
    int stretchBars = 0;
    int gridResolution = 0; // manual grid resolution step, 0 = automatic
    mutable std::vector<TakeEditorMath::BeatLine> beatCache; // reused by paint: no growth after the first frame
    void setResult (const juce::String& text, int tone);
    bool resultHeld = false; // a result of this take is shown; the "move a handle" hint does not replace it
    void refreshTexts();
    juce::String fitHeaderMeta();
    void refreshButtons();
    // Audition
    void auditionPlay();
    // Live warp: a marker edit while the preview plays (state 2) sends the warp at once
    // (the audition renders again and swaps it in place); while loading it plays again.
    void sendAuditionWarp();
    void auditionStop();
    juce::int64 sentRegionStart = -2, sentRegionEnd = -2; // the region last given to the audition
    void refreshAudition(); // the Play and Stop buttons from onAuditionState
    int auditionShown = -1;
    int compareShown = -1;
    void showCompare (bool on);
    int playheadOverlayW = 0;       // test override of the overlay width, 0 = kPlayheadOverlayW
    juce::int64 playheadFrame = -1; // frame of the file the playhead is drawn at, -1 = hidden
    void setPlayhead (juce::int64 frame);
    // Warp markers (round 2a). mutable: built lazily from paint and the test reads.
    mutable std::vector<WarpMarkers::Marker> warpMarkers;
    mutable bool warpBuilt = false;
    mutable int laneCuesDrawn = 0;
    mutable juce::Rectangle<int> lastCueBox; // the last footer-line cue box painted (test audit)
    mutable int warpFlagsDrawn = 0, warpLinesDrawn = 0; // set by the last paint (test hook: warpDrawnForTest)
    bool markersEdited = false; // a marker added or removed by hand since the auto placement
    int warpDrag = -1;              // marker index in the drag, -1 = none
    // R2: a marker drag that hit its limit: that marker draws red and a short status
    // text shows in the warp lane, fading over kWarpLimitFadeMs after the last hit.
    int warpLimitMarker = -1;
    juce::String warpLimitText;
    juce::String warpHostNote; // B1: shown in the lane cue when Warp to host has no host tempo
    juce::uint32 warpLimitMs = 0;
    // R3: the selected warp markers, kept by source frame (a drag or quantize moves dst
    // only, so the key stays put while indices shift on add and remove).
    std::vector<juce::int64> warpSelSrc;
    int warpBoxX0 = -1, warpBoxX1 = -1; // a box being dragged in the marker lane (panel x), -1 = none
    bool warpBoxAdd = false;            // Shift held at the box press: add to the selection
    bool warpSelectedAt (int i) const;
    std::vector<bool> warpSelectionMask() const;
    void selectWarpMarker (int i, bool toggle); // click (only this one) or Shift-click (toggle)
    int selectWarpInFrames (juce::int64 d0, juce::int64 d1, bool add); // dst inside d0..d1
    int selectWarpInLoop();
    int quantizeSelected();
    int setPinSelected (bool pin); // F3: +PIN (true) / -PIN (false) on the selected markers
    juce::String quantizeHint() const;
    // R2: dragging the loop bar body moves the whole loop; pointer frame minus loopStart.
    bool loopBodyDrag = false;
    juce::int64 loopBodyOffset = 0, loopBodyFrom = 0; // loopStart at the press: a click that moves nothing writes nothing
    bool loopBodyAt (juce::Point<int> p) const;
    juce::int64 columnSource (juce::int64 warpedFrame) const; // renderWave's column map
    juce::int64 warpDragTarget (juce::int64 dst, bool shiftDown) const; // marker drag snap
    void releaseDrag(); // mouseUp body
    void warpDragMove (juce::int64 frame, bool shiftDown); // one drag step of marker warpDrag (mouse and shot hook)
    void setWarpLimitCue (int marker, const juce::String& text); // red marker + lane cue, fades (R2)
    bool noteWarpRatio (std::size_t i);                          // round A: a segment next to marker i is past the stretch range
    void noteWarpAddRefused (juce::int64 src);                   // round A: a marker add was refused by the gap rule
    void warpMarkerDoubleClicked (int i); // remove, or reset an end anchor
    void ensureWarp() const;
    void storeWarp(); // C1: hands the warp to onSetWarp
    void storeSlices(); // slicing: hands the slice markers (as text) to onSetSlices
    SliceMarkers::State slices; // slicing: the take's slice markers, saved and undone with the other edits
    std::string slicesTextOf (const SliceMarkers::State& st) const; // empty state = empty text
    // Slice 4c: the slice mode of the warp lane (SLICE toggle), the cached onset list, the lane
    // gestures and the export. Slice markers are source frames of the file.
    void sliceModeChanged();                         // SLICE toggled: lane gestures switch, detection starts once
    void startOnsets();                              // the onset detection of take.temp on the panel's pool thread
    void applyOnsets();                              // the first detection of a take with no markers: markers at the default sensitivity
    void setSliceSens (double sens);                 // the slider: re-filters the cached onsets, pinned markers stay
    static constexpr int kSliceClickPx = 3;          // a slice flag press that moves less than this is a click
    void sliceReleased (int i, bool moved);          // the press on flag i ended: a click plays the slice
    bool auditionSlice (int i);                      // play slice i once (marker to the next marker or the crop end)
    int sliceMarkerAt (juce::Point<int> p) const;    // the slice marker whose flag is under p in the lane, else -1
    bool addSliceAt (juce::int64 frame);             // a click in the lane: a pinned marker, one undo step
    int sliceByGrid (double stepBeats);              // By beat / By bar: the markers become pinned ones on every stepBeats-th grid line, one undo step; 0 and nothing changed when there is no usable grid
    bool removeSlice (int i);                        // Alt + click: removed, a detected one is remembered as suppressed
    void sliceDragMove (int i, juce::int64 frame);   // one drag step of marker i
    void exportSlices();                             // the Export slices button
    void showSliceReport (const HotStepLinkProcessor::TakeEditReport& r);
    void paintSlices (juce::Graphics& g) const;      // lines through the wave
    void paintSliceLane (juce::Graphics& g) const;   // flags in the lane
    bool sliceMode() const { return sliceButton.getToggleState(); }
    std::vector<SliceMarkers::Onset> onsetList;      // the full detected list, cached for the take
    bool onsetsReady = false, onsetsStarted = false;
    int seenOnsetGen = 0, detectRuns = 0, sliceDrag = -1, sliceDownX = 0;
    bool sliceMoved = false;
    bool sliceCapArmed = false, exportingSlices = false;
    int sliceArmedCount = 0, sliceArmedMarkers = 0; // the slice count the over-the-cap question was asked for, and the marker count then
    SliceMarkers::State sliceSensBefore;
    juce::TextButton sliceButton { "SLICE" }, sliceExportButton { "Export slices" }, sliceWavButton { "WAV only" };
    juce::TextButton sliceBeatButton { "By beat" }, sliceBarButton { "By bar" };
    juce::Slider sliceSensBox; // 0..100 %: how many of the detected onsets become markers
    int autoWarp(); // F1: grid + warp markers from the tracked beats, one undo step
    void maybeAutoWarpOnOpen(); // card 30374d77 step 2: the one automatic AUTO-WARP of a take that just opened
    bool autoWarpMode = false, autoWarpPending = false, autoWarpOpening = false;
    int autoWarpOpenCalls = 0;
    Take openedWarp; // C1: the take as opened; Cancel stores its warp again
    int warpMarkerAt (juce::Point<int> p) const;
    void paintWarp (juce::Graphics&) const;
    void paintWarpLabels (juce::Graphics&) const; // F4f: drawn after the out-of-crop dim
    // Round 3: the warp buttons. warpTagBpm: the tempo Warp to host warped to (the acid
    // tempo of Apply warp); 0 after a hand move or a reset (then the markers tell it).
    double warpTagBpm = 0.0;
    double warpTargetBpm() const;   // host tempo, else the Fit to bars tempo; 0 = none
    void warpToHost();
    void resetMarkers();
    // R1b beatgrid editing. detectedGrid: the grid from detection (open, setLiveGrid);
    // take.grid = effectiveGrid (detectedGrid, take.gridEdit).
    TakeEditorMath::Grid detectedGrid;
    AutoWarpInfo lastAutoWarp; // F1: what the last AUTO-WARP did (test print)
    juce::int64 lastClickFrame = -1;     // the last press on the ruler or the waveform, -1 = none
    juce::int64 gridDragFrame = -1;      // Ctrl/Cmd + drag on the ruler: the press frame, -1 = none
    TakeEditorMath::Grid gridDragFrom;   // the grid at that press
    void applyGridEdit (const TakeEdit::GridEdit& e);
    void storeGridEdit (const TakeEdit::GridEdit& e); // stores (onSetGrid) and draws; set false = detected
    void gridChanged (const TakeEditorMath::Grid& before); // markers, bpm field, texts, repaint
    void setGridDownbeat (juce::int64 frame);
    void gridBpmStep (double delta);
    void gridBpmTyped();
    void resetGrid();
    juce::int64 gridSetFrame() const;    // the playhead when shown, else lastClickFrame
    void applyWarp();
    void cutSplice();
    int playheadX() const;          // x in panel coordinates, -1 when hidden or out of view
    // Horizontal zoom and pan (not persisted). zoom 1 = whole take.
    double zoom = 1.0;
    juce::int64 viewStart = 0;
    void zoomBy (double factor, double anchorX);
    void setViewStart (juce::int64 start);
    void zoomChanged();
    void zoomToFrames (juce::int64 first, juce::int64 end); // that range fills the view
    void zoomToLoop();
    void overviewSeek (double xInOverview); // centres the view on that point of the take
    bool overviewDrag = false;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;

    // One source for bounds: set in resized(), used by paint and the mouse code.
    juce::Rectangle<int> rulerArea, warpLane, loopLane, waveArea, scrollArea, overviewArea, snapRow, fitRow, zoomRow;
    juce::Rectangle<int> axisArea; // D2: seconds axis under the waveform
    float wavePeakAbs = 0.0f;
    float waveGain = 1.0f;         // D2: display-only waveform gain (tallest peak at kWavePeakFill)
    static constexpr float kWavePeakFill = 0.88f;
    void paintSecondsAxis (juce::Graphics&) const;
    int rulerBarX (double beatX) const;                       // one source for the bar tick x (paint and test)
    int axisTickX (double t, double t0, double pxPerSec) const; // one source for the seconds tick x
    // v5b R1 frame: wave panel (ruler..scroll bar) beside the GRID EDIT pad, the zoom row and
    // the two card rows anchored to the plate bottom; the planned waveform takes the spare height.
    juce::Rectangle<int> wavePanelFrame, waveFrame, gridPadFrame, zoomFrame, sliceFrame, footerFrame;
    juce::Rectangle<int> footerTextFrame; // F4b: the footer slice between Reset and Cancel
    juce::Rectangle<int> cardFrames[4]; // TIMING & GRID, WARP & QUANTIZE, FADES & LEVEL, REGION & SPLICE
    void paintLayoutFrame (juce::Graphics&) const;
    // Round C1/C2: captions above every card value and the LCD wells behind the value text.
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> cardCaptions;
    std::vector<juce::Rectangle<int>> lcdRects;
    void styleLcdValues();
    juce::Image waveImage;
    bool waveDirty = true;
    std::uint64_t waveWarpSig = 0; // warp state the wave image was drawn with
    void renderWave();
    void paintRuler (juce::Graphics&) const;

    juce::Label titleLabel, infoLabel, readoutLabel, resultLabel;
    juce::String infoFull;           // r5: the whole header meta; resized() drops trailing parts to fit, never cuts
    juce::Rectangle<int> posCaption; // r5: the 'POS' caption left of the playhead readout (painted)
    juce::Rectangle<int> playheadBoxBounds; // r5
    int gridLcdY = 24;               // r5: BPM LCD top inside the GRID EDIT card (rows spread over the card)
    // The tempo field: a label that, while its text is empty, shows a placeholder (when
    // idle and in its text editor).
    struct TempoLabel : juce::Label
    {
        juce::String placeholder;
        void paint (juce::Graphics&) override;
        void editorShown (juce::TextEditor*) override;
    };
    juce::Label repeatsLabel, noteLabel, barsLabel, playheadValue;
    TempoLabel tempoField;
    // v5b R2b: lit buttons (TextButton, clicking toggles), no checkbox glyph.
    juce::TextButton snapGridButton { "Snap" }, zeroButton { "Zero-X" }, fitButton { "Fit to bars" },
                     loopButton { "Loop" };
    juce::TextButton playButton { "Play" }, stopButton { "Stop" }, loopHalfButton { "Loop /2" }, loopDoubleButton { "Loop x2" };
    juce::TextButton abButton { "A: Edit" }; // SPEC-7: lit = B, the untouched take
    StepperSlider repeatsBox;
    StepperSlider gridResBox; // manual grid resolution (phase 2): -6..6, 0 = automatic
    juce::TextButton closeButton { "Close" }, resetButton { "Reset" }, cancelButton { "Cancel" }, applyButton { "Send to takes" },
                     exportButton { "Export loop" }, stretchButton { "Stretch to fit" };
    juce::TextButton warpButton { "WARP" };
    juce::TextButton warpSelLoopButton { "Select in loop" }, quantizeButton { "Quantize" };
    juce::ComboBox quantizeBox;
    juce::Slider quantizeStrengthBox; // 0..100 %
    // F1: the level row: fade in, fade out, loop crossfade (ms), gain (dB), Normalize, peak.
    juce::Label fadeInLabel, fadeOutLabel, xfadeLabel, gainLabel, peakLabel;
    StepperSlider fadeInBox, fadeOutBox, xfadeBox, gainBox;
    juce::TextButton normalizeButton { "Normalize" };
    juce::TextButton reverseButton { "Rev" }; // Reverse: a toggle, EditData::reverse
    void setReverse (bool on);                // one undo step, writeEdit
    void setLevelField (double TakeEdit::EditData::* field, double value); // one undo step, writeEdit
    void syncLevelBoxes();
    void normalizeGain();
    double previewPeakDb() const; // peak of the cropped preview, -inf (<= -200) when unknown or silent
    void refreshPeakLabel();
    void sendAuditionLevel();
    juce::TextButton warpHostButton { "Warp to host" }, warpResetButton { "Reset markers" }, applyWarpButton { "Apply warp" };
    juce::TextButton zoomOutButton { "-" }, zoomInButton { "+" }, zoomFitButton { "Fit" }, zoomLoopButton { "Loop zoom" };
    // R1b: the grid row.
    // F4e: the grid bpm field also drags. Vertical drag past 4 px: up raises, 0.1 bpm per px
    // (Shift 0.01), clamped to kMinBpm..kMaxBpm, live, one undo step per gesture. A plain
    // click still opens the text editor.
    struct BpmDragLabel : juce::Label
    {
        TakeEditorPanel* owner = nullptr;
        bool dragActive = false;
        double startBpm = 0.0;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
    };
    juce::Label gridLabel, gridBpmUnit;
    BpmDragLabel gridBpmField;
    juce::Label gridOffsetLabel, warpInfoLabel; // readouts2
    juce::TextButton clickButton { "Click" }; // metronome on the audition, audition only
    void sendClick();
    double gridAnchorSec = 0.0;                 // readouts2: the downbeat the offset counts from
    juce::String gridOffsetText() const;
    juce::String warpInfoText() const;
    static juce::String warpGestureHint();
    static juce::String warpKeepNote(); // what Apply warp leaves out, drawn on the WARP & QUANTIZE card header
    void refreshReadouts2();
    juce::Label tempoUnit, gridResLabel; // gap round 1: "BPM" after the Fit to bars tempo, "Res" before the grid resolution box
    juce::Label quantizeToLabel, quantizeStrengthLabel; // the quantize row words, as gridLabel
    juce::TextButton gridSetButton { "Set 1" }, gridEarlierButton { "< 1ms" }, gridLaterButton { "1ms >" },
                     gridHalfButton { "/2" }, gridDoubleButton { "x2" },
                     gridResetButton { "Reset grid" };
    // v5b R2b: controls the inventory places that had no code yet.
    juce::Label hostBpmLabel;                                                        // #44 TIMING row A
    juce::Label regionStartLabel, regionEndLabel, regionLengthLabel, regionFramesLabel; // #67-70 REGION row A
    juce::TextButton autoWarpButton { "AUTO-WARP" }, pinAddButton { "+PIN" }, pinRemoveButton { "-PIN" }; // #34, #40, #41
    juce::TextButton cutSpliceButton { "Cut / Splice" };                             // #72
    double hostBpmShown = -2.0;
    void refreshHostBpm();
    // HOST pill beside Target BPM, and the live warp ratio (Target BPM / Grid BPM) next to it.
    juce::TextButton hostPill { "HOST" };
    juce::Label warpRatioLabel;
    bool hostFollow = true; // the saved choice; follows only while the host gives a tempo
    double hostTempoNow() const;          // the real host tempo inside 30..300, 0 = none
    bool hostFollowing() const { return hostFollow && hostTempoNow() > 0.0; }
    void setHostFollow (bool on);
    void followHostNow();                 // Target BPM := the host tempo while following
    void hostPillClicked();
    void refreshHostPill();
    void refreshWarpRatio();
    double warpPreviewRatio() const;
    void refreshRegionLabels();
    void syncFooterLine(); // resultLabel replaces readoutLabel while it shows
    void paintGridLcd (juce::Graphics& g) const;
    // R4 undo
    std::vector<UndoSnapshot> undoStack, redoStack;
    struct History { std::vector<UndoSnapshot> undo, redo; juce::uint64 used = 0; };
    std::map<juce::String, History> histories; // C3: key = the take's temp file full path
    History openedHistory; // the history as loaded at open (Cancel puts it back)
    juce::uint64 historyClock = 0;
    static juce::String historyKey (const juce::File& f) { return f.getFullPathName(); }
    void saveHistory (bool cancelled);
    void loadHistory();
    UndoSnapshot gestureBefore;
    bool gestureOpen = false;
    bool restoring = false;
    UndoSnapshot takeSnapshot() const;
    void restoreSnapshot (const UndoSnapshot& s);
    void beginGesture();
    void endGesture();
    void clearHistory();
    void loopBodyMoveTo (juce::int64 pointerFrame); // one loop bar body drag step (mouse and test hook)
    // One undo step around an edit, unless a gesture (a drag) is open already: then the
    // edit joins it and the step is pushed on the mouse up.
    struct Step
    {
        TakeEditorPanel& p;
        bool own;
        explicit Step (TakeEditorPanel& q) : p (q), own (! q.gestureOpen && ! q.restoring) { if (own) p.beginGesture(); }
        ~Step() { if (own) p.endGesture(); }
        Step (const Step&) = delete;
        Step& operator= (const Step&) = delete;
    };
    // v0.5.19: any click inside the panel (children included) gives the panel keyboard
    // focus so Ctrl+Z / Ctrl+Y reach keyPressed. A click in a TextEditor keeps its focus.
    struct FocusGrabber : juce::MouseListener
    {
        explicit FocusGrabber (TakeEditorPanel& p) : panel (p) {}
        void mouseDown (const juce::MouseEvent& e) override;
        TakeEditorPanel& panel;
    };
    FocusGrabber focusGrabber { *this };
    void grabFocusIfShowing();
    void visibilityChanged() override;
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" };
    juce::ScrollBar scrollBar { false };
    juce::ThreadPool pool { 1 }; // peak builds only; declared last, stopped first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TakeEditorPanel)
};
