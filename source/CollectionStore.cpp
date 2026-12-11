// HOT-STEP LINK -- CollectionStore.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// Open source plugin: must not include closed suite headers.
#include "CollectionStore.h"
#include "DeletedFolder.h"
#include "PluginProcessor.h" // sanitizePresetName, audio format reading
#include <algorithm>
#include <cmath>

#if defined (HSLINK_TEST_HOOKS)
std::atomic<bool> CollectionStore::testDisabled { false };
std::atomic<bool> CollectionStore::testNoRootGuard { false };
std::atomic<bool> CollectionStore::testFailSidecar { false };
std::atomic<bool> CollectionStore::testFailSidecarMove { false };
std::atomic<bool> CollectionStore::testFailRemoveRollback { false };
std::atomic<int> CollectionStore::testTagMutant { 0 };
std::atomic<int> TempoResolve::testRephaseMutant { 0 };
std::atomic<int> TempoResolve::testDragGridMutant { 0 };
#endif

// ---- TempoResolve: pure ----------------------------------------------------------

double TempoResolve::parseTempoFromFileName (const juce::String& name)
{
    const std::string s = name.toLowerCase().toStdString();
    const int n = (int) s.size();
    auto at = [&] (int i) { return i >= 0 && i < n ? s[(std::size_t) i] : '\0'; };
    auto digit = [&] (int i) { return at (i) >= '0' && at (i) <= '9'; };
    auto alnum = [&] (int i) { return digit (i) || (at (i) >= 'a' && at (i) <= 'z'); };
    auto sep = [&] (int i) { return at (i) == '_' || at (i) == '-' || at (i) == ' '; };
    auto bpmAt = [&] (int i) { return at (i) == 'b' && at (i + 1) == 'p' && at (i + 2) == 'm'; };
    // The number that starts at i: its end (one past), -1 when there is none.
    auto number = [&] (int i, double& value)
    {
        int e = i;
        while (digit (e))
            ++e;
        if (e == i)
            return -1;
        if (at (e) == '.' && digit (e + 1))
        {
            ++e;
            while (digit (e))
                ++e;
        }
        if (e - i > 16) // no tempo is that long; keeps the value exact and finite
            return -1;
        value = juce::String (s.substr ((std::size_t) i, (std::size_t) (e - i))).getDoubleValue();
        return e;
    };
    auto inRange = [] (double v) { return std::isfinite (v) && v >= kMinBpm && v <= kMaxBpm; };

    // A number written with a comma ("120,50") is not read as two numbers: neither
    // side of the comma is a tempo.
    auto commaBefore = [&] (int i) { return at (i - 1) == ',' && digit (i - 2); };
    auto commaAfter = [&] (int e) { return at (e) == ',' && digit (e + 1); };

    // The plugin's own stretched take, "..._st93.7bpm.wav": the tempo after the stretch
    // wins over any other token. "_st", the number, "bpm" with nothing between, then
    // the end of the name or not a letter or digit. The last one in range wins (a
    // stretch of a stretched take); one out of range or malformed is ignored.
    double stretched = 0.0;
    for (int i = 0; i < n; ++i)
    {
        double v = 0.0;
        if (at (i) == '_' && at (i + 1) == 's' && at (i + 2) == 't')
        {
            const int e = number (i + 3, v);
            if (e > 0 && bpmAt (e) && ! alnum (e + 3) && inRange (v))
                stretched = v;
        }
    }
    if (stretched > 0.0)
        return stretched;

    for (int i = 0; i < n; ++i)
    {
        double v = 0.0;
        // N bpm. The number starts here: no letter or digit before it, and it is not
        // the decimal part of a longer number.
        if (digit (i) && ! alnum (i - 1) && ! (at (i - 1) == '.' && digit (i - 2)) && ! commaBefore (i))
        {
            const int e = number (i, v);
            if (e > 0)
            {
                const int b = sep (e) ? e + 1 : e;
                if (bpmAt (b) && ! alnum (b + 3) && inRange (v))
                    return v;
            }
        }
        // bpm N.
        if (bpmAt (i) && ! alnum (i - 1))
        {
            const int d = sep (i + 3) ? i + 4 : i + 3;
            const int e = number (d, v);
            if (e > 0 && ! alnum (e) && ! commaAfter (e) && inRange (v))
                return v;
        }
    }
    return 0.0;
}

bool TempoResolve::hostBpmUsable (double hostBpm)
{
    return std::isfinite (hostBpm) && hostBpm >= kMinBpm && hostBpm <= kMaxBpm;
}

bool TempoResolve::measuredCertain (const TempoMeasure::Result& m)
{
    return m.valid && m.level >= TempoMeasure::Level::medium && TakeEdit::gridUsable (m.bpm, m.downbeatSec);
}

double TempoResolve::relationTo (double estimate, double known)
{
    if (! (estimate > 0.0) || ! (known > 0.0) || ! std::isfinite (estimate) || ! std::isfinite (known))
        return 0.0;
    // 1:1, 2:1, 1:2, 3:2 and 2:3: the estimate locked onto a related pulse of the known tempo.
    for (const double k : { 1.0, 2.0, 0.5, 1.5, 2.0 / 3.0 })
        if (std::abs (estimate / (known * k) - 1.0) <= kRelationTol)
            return k;
    return 0.0;
}

TempoResolve::Resolved TempoResolve::resolve (const TempoMeasure::Result& measured, const juce::String& fileName, double hostBpm)
{
    Resolved r;
    // A stated tempo (file name, then host) wins; the estimate is only a fallback. When
    // the estimate is the known tempo or a related pulse of it (1:1, 2:1, 1:2, 3:2, 2:3)
    // its downbeat is still a beat of the known grid and is kept; else the file start.
    const double named = parseTempoFromFileName (fileName);
    const double known = named > 0.0 ? named : hostBpmUsable (hostBpm) ? hostBpm : 0.0;
    if (known > 0.0)
    {
        r.bpm = known;
        r.source = named > 0.0 ? Source::fileName : Source::host;
        if (measuredCertain (measured) && relationTo (measured.bpm, known) > 0.0)
        {
            r.downbeatSec = measured.downbeatSec;
            r = rephase (r, measured, measured.topOnsets);
        }
    }
    else if (measuredCertain (measured))
    {
        r.bpm = measured.bpm;
        r.downbeatSec = measured.downbeatSec;
        r.source = Source::measured;
    }
    r.snapEnabled = r.source != Source::none;
    return r;
}

double TempoResolve::downbeatOffsetToApply (double measuredOffsetSec, double confidence, double threshold)
{
    if (! std::isfinite (measuredOffsetSec) || ! std::isfinite (confidence) || ! (confidence >= threshold))
        return 0.0;
    if (std::abs (measuredOffsetSec) < kNegligibleDownbeatSec || std::abs (measuredOffsetSec) > TakeEdit::kMaxGridDownbeatSec)
        return 0.0;
    return measuredOffsetSec;
}

juce::int64 TempoResolve::pickupPadFrames (double downbeatSec, double bpm, int beatsPerBar, double sampleRate)
{
    if (! std::isfinite (downbeatSec) || std::abs (downbeatSec) < kNegligibleDownbeatSec || ! std::isfinite (bpm)
        || ! (bpm > 0.0) || beatsPerBar < 1 || ! std::isfinite (sampleRate) || ! (sampleRate > 0.0))
        return 0;
    const double bar = sampleRate * 60.0 / bpm * (double) beatsPerBar;
    double into = std::fmod (downbeatSec * sampleRate, bar);
    if (into < 0.0)
        into += bar;
    const double pad = bar - into;
    // Within the measurement tolerance of a bar line (either side): already on the bar, no
    // lead-in. Without this a downbeat of 1.2 ms read as "almost a whole bar late".
    const double tol = kPadOnBarToleranceSec * sampleRate;
    if (into < tol || pad < tol)
        return 0;
    return (juce::int64) std::llround (pad);
}

TempoResolve::Resolved TempoResolve::applyFitBars (const Resolved& resolved, double userFitBpm, const TempoMeasure::Result* measured)
{
    if (resolved.source == Source::fileName || ! hostBpmUsable (userFitBpm))
        return resolved;
    Resolved r;
    r.bpm = userFitBpm;
    r.downbeatSec = relationTo (resolved.bpm, userFitBpm) > 0.0 ? resolved.downbeatSec : 0.0;
    r.source = Source::fitBars;
    r.snapEnabled = true;
    // Beat 1 of the new bar from the estimate's own beats, when they are a related pulse.
    if (measured != nullptr && measuredCertain (*measured) && relationTo (measured->bpm, userFitBpm) > 0.0)
    {
        r.downbeatSec = downbeatOffsetToApply (measured->downbeatSec, (double) measured->level, kDownbeatConfidence);
        r = rephase (r, *measured, measured->topOnsets);
    }
    return r;
}

TempoResolve::Resolved TempoResolve::rephase (const Resolved& r, const TempoMeasure::Result& measured, const std::vector<TempoMeasure::Onset>& onsets)
{
#if defined (HSLINK_TEST_HOOKS)
    const int mutant = testRephaseMutant.load();
#else
    const int mutant = 0;
#endif
    const double rel = relationTo (measured.bpm, r.bpm);
    if (mutant == 1 || onsets.empty() || rel == 0.0 || rel == 1.0 || ! (r.bpm > 0.0))
        return r;
    // The resolved beat is the estimate's beat divided by the relation (3:2: 132 gives 88),
    // so the grid follows the take's own tempo, not the rounded file name or host tempo.
    const double period = 60.0 * rel / measured.bpm, bar = 4.0 * period;
    // Closeness of t to the nearest point of the grid origin + n * step: 1 on it, 0 at
    // kRephaseTolSec and beyond (a triangle, so the best phase is the middle of the pile).
    auto closeness = [] (double t, double origin, double step)
    {
        double pos = std::fmod (t - origin, step);
        if (pos < 0.0)
            pos += step;
        return std::max (0.0, 1.0 - std::min (pos, step - pos) / kRephaseTolSec);
    };
    // 1. Where the resolved beats sit in the file. The estimate's own downbeat is on a beat
    //    of the estimate, which at 3:2 or 2:3 is mostly not on a resolved beat, so stepping
    //    from it can never reach beat 1: the phase comes from the onsets.
    double phase = measured.downbeatSec;
    if (mutant != 2) // 2 = teeth: the old way, the estimate's phase kept
    {
        const double stepSec = 0.001;
        const int steps = (int) std::ceil (period / stepSec);
        double bestPhase = 0.0, bestPhaseScore = -1.0;
        for (int s = 0; s < steps; ++s)
        {
            const double ph = stepSec * (double) s;
            double score = 0.0;
            for (const auto& on : onsets)
                score += on.strength * closeness (on.sec, ph, period);
            if (score > bestPhaseScore)
            {
                bestPhaseScore = score;
                bestPhase = ph;
            }
        }
        if (! (bestPhaseScore > 0.0))
            return r;
        phase = bestPhase;
    }
    // 2. Which of the 4 beats of the bar is beat 1: the one the most onset strength sits on.
    //    A pile that is not clearly the biggest (kRephaseMargin) leaves the downbeat as it was.
    int bestK = 0;
    double bestScore = -1.0, secondScore = 0.0;
    for (int k = 0; k < 4; ++k)
    {
        const double d = phase + period * (double) k;
        double score = 0.0;
        for (const auto& on : onsets)
            score += on.strength * closeness (on.sec, d, bar);
        if (score > bestScore)
        {
            secondScore = juce::jmax (secondScore, bestScore);
            bestScore = score;
            bestK = k;
        }
        else
            secondScore = juce::jmax (secondScore, score);
    }
    // 3. No clear winner (the detector's strengths barely tell beat 1 from the others on a
    //    drum take: a ratio of about 1.06): do not guess the beat, but still put the estimate's
    //    downbeat on the nearest beat of the grid, so it is on a beat of the take and moves
    //    by at most half a beat.
    double d = phase + period * (double) bestK;
    if (! (bestScore > 0.0) || bestScore < kRephaseMargin * secondScore)
        d = phase + period * std::round ((measured.downbeatSec - phase) / period);
    Resolved out = r;
    out.downbeatSec = d - bar * std::floor (d / bar); // the first bar start at or after 0, as the measured downbeat is
    return out;
}

TempoResolve::DragGrid TempoResolve::dragGridOf (const TempoMeasure::Result& measured, const Resolved& resolved)
{
    DragGrid g;
    g.bpm = measured.bpm;
    g.downbeatSec = measured.downbeatSec;
#if defined (HSLINK_TEST_HOOKS)
    if (testDragGridMutant.load() == 1)
        return g;
#endif
    if (resolved.isFallback() && resolved.bpm > 0.0 && measuredCertain (measured))
    {
        const double rel = relationTo (measured.bpm, resolved.bpm);
        if (rel > 0.0 && rel != 1.0)
        {
            g.bpm = resolved.bpm;
            g.downbeatSec = resolved.downbeatSec;
            g.related = true;
        }
    }
    return g;
}

const char* TempoResolve::sourceName (Source source)
{
    switch (source)
    {
        case Source::measured: return "measured";
        case Source::fileName: return "file_name";
        case Source::host:     return "host";
        case Source::fitBars:  return "fit_bars";
        case Source::none:     break;
    }
    return "none";
}

TempoResolve::Source TempoResolve::sourceFromName (const juce::String& name)
{
    return name == "measured" ? Source::measured : name == "file_name" ? Source::fileName : name == "host" ? Source::host : name == "fit_bars" ? Source::fitBars : Source::none;
}

juce::String TempoResolve::fallbackText (const Resolved& r)
{
    if (! r.isFallback() || ! (r.bpm > 0.0))
        return {};
    return juce::String (r.bpm, 2) + " bpm (" + (r.source == Source::fileName ? "file" : r.source == Source::fitBars ? "bars" : "host") + ")";
}

namespace
{
juce::String isoOf (juce::int64 ms)
{
    return ms > 0 ? juce::Time (ms).toISO8601 (true) : juce::String();
}

juce::int64 msOf (const juce::var& v)
{
    const auto s = v.toString();
    return s.isEmpty() ? 0 : juce::Time::fromISO8601 (s).toMilliseconds();
}

// Duration from the audio file header, 0 when it is not readable audio.
double durationOfFile (const juce::File& f)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
    if (rd == nullptr || rd->sampleRate <= 0.0)
        return 0.0;
    return (double) rd->lengthInSamples / rd->sampleRate;
}

void setError (juce::String* error, const juce::String& text)
{
    if (error != nullptr)
        *error = text;
}
}

juce::File CollectionStore::defaultRoot()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("MDMAchine").getChildFile ("HOT-STEP LINK").getChildFile ("collection");
}

void CollectionStore::setRoot (const juce::File& dir)
{
    std::lock_guard<std::mutex> g (ioLock);
    root = dir;
}

juce::File CollectionStore::getRoot() const
{
    std::lock_guard<std::mutex> g (ioLock);
    return root;
}

juce::String CollectionStore::toJson (const CollectionItem& item)
{
    auto* o = new juce::DynamicObject();
    juce::var v (o);
    o->setProperty ("schema", kSchemaVersion);
    o->setProperty ("name", item.name);
    o->setProperty ("caption", item.caption);
    o->setProperty ("backend", item.backend);
    o->setProperty ("model", item.model);
    o->setProperty ("bpm", item.bpm);
    o->setProperty ("key", item.key);
    o->setProperty ("seed", item.seed); // -1 = random
    o->setProperty ("duration_s", item.durationS);
    o->setProperty ("mode", item.mode);
    o->setProperty ("created", isoOf (item.createdMs));
    o->setProperty ("added", isoOf (item.addedMs));
    o->setProperty ("starred", item.starred);
    juce::Array<juce::var> tags;
    for (const auto& t : item.tags)
        tags.add (t);
    o->setProperty ("tags", tags);
#if defined (HSLINK_TEST_HOOKS)
    const bool dropUserTags = testTagMutant.load() == 2; // teeth: the write leaves them out
#else
    const bool dropUserTags = false;
#endif
    if (! item.userTags.isEmpty() && ! dropUserTags)
    {
        juce::Array<juce::var> userTags;
        for (const auto& t : item.userTags)
            userTags.add (t);
        o->setProperty ("user_tags", userTags);
    }
    o->setProperty ("source", item.sourceName);
    // Written only for a measured take, so a sidecar without them reads as not measured.
    if (item.tempoMeasured)
    {
        o->setProperty ("tempo_measured", true);
        o->setProperty ("measured_bpm", item.tempo.bpm);
        o->setProperty ("tempo_confidence", item.tempo.confidence);
        o->setProperty ("tempo_level", juce::String (TempoMeasure::levelName (item.tempo.level)));
        o->setProperty ("downbeat_s", item.tempo.downbeatSec);
        o->setProperty ("first_beat_s", item.tempo.firstBeatSec);
        o->setProperty ("drift_ms", item.tempo.driftMs);
        o->setProperty ("drift_end_ms", item.tempo.driftEndMs);
        o->setProperty ("beats", item.tempo.beats);
        o->setProperty ("hint_octave", item.tempo.hintOctave);
        if (! item.tempo.topOnsets.empty())
        {
            juce::Array<juce::var> on;
            for (const auto& x : item.tempo.topOnsets)
            {
                on.add (x.sec);
                on.add (x.strength);
            }
            o->setProperty ("top_onsets", on);
        }
        // Where the tempo of the grid comes from. A file name or host tempo is kept
        // as its own number; measured_bpm stays the measurement.
        o->setProperty ("tempo_source", juce::String (TempoResolve::sourceName (item.resolvedTempo.source)));
        if (item.resolvedTempo.isFallback())
            o->setProperty ("tempo_fallback_bpm", item.resolvedTempo.bpm);
    }
    // Edit points: sample frames of the WAV. Only the set ones are written, so a
    // sidecar without them reads as not edited.
    const auto edit = item.edit.sanitized();
    if (edit.cropStart >= 0)
        o->setProperty ("crop_start", edit.cropStart);
    if (edit.cropEnd >= 0)
        o->setProperty ("crop_end", edit.cropEnd);
    if (edit.loopStart >= 0)
        o->setProperty ("loop_start", edit.loopStart);
    if (edit.loopEnd >= 0)
        o->setProperty ("loop_end", edit.loopEnd);
    if (edit.fadeInMs > 0.0)
        o->setProperty ("fade_in_ms", edit.fadeInMs);
    if (edit.fadeOutMs > 0.0)
        o->setProperty ("fade_out_ms", edit.fadeOutMs);
    if (edit.loopXfadeMs > 0.0)
        o->setProperty ("loop_xfade_ms", edit.loopXfadeMs);
    if (edit.gainDb != 0.0)
        o->setProperty ("gain_db", edit.gainDb);
    if (edit.reverse)
        o->setProperty ("reverse", true);
    return juce::JSON::toString (v);
}

// Unknown fields are ignored and missing ones keep their defaults, so a sidecar
// written by a newer schema is read best-effort.
bool CollectionStore::fromJson (const juce::String& json, CollectionItem& item)
{
    juce::var v;
    if (juce::JSON::parse (json, v).failed() || v.getDynamicObject() == nullptr)
        return false;
    item.schema = (int) v.getProperty ("schema", 1);
    item.name = v.getProperty ("name", item.name).toString();
    item.caption = v.getProperty ("caption", {}).toString();
    item.backend = v.getProperty ("backend", {}).toString();
    item.model = v.getProperty ("model", {}).toString();
    item.bpm = (double) v.getProperty ("bpm", 0.0);
    item.key = v.getProperty ("key", {}).toString();
    item.seed = (juce::int64) v.getProperty ("seed", (juce::int64) -1);
    item.durationS = (double) v.getProperty ("duration_s", item.durationS);
    item.mode = v.getProperty ("mode", {}).toString();
    item.createdMs = msOf (v.getProperty ("created", {}));
    const auto added = msOf (v.getProperty ("added", {}));
    if (added > 0)
        item.addedMs = added;
    item.starred = (bool) v.getProperty ("starred", false);
    item.tags.clear();
    if (const auto* arr = v.getProperty ("tags", {}).getArray())
        for (const auto& t : *arr)
            item.tags.add (t.toString());
    item.userTags.clear();
    if (const auto* arr = v.getProperty ("user_tags", {}).getArray())
        for (const auto& t : *arr)
            if (t.toString().isNotEmpty())
                item.userTags.add (t.toString());
    item.sourceName = v.getProperty ("source", {}).toString();
    // Missing in every sidecar written before the measurement existed: not measured.
    item.tempoMeasured = (bool) v.getProperty ("tempo_measured", false);
    item.tempo = {};
    if (item.tempoMeasured)
    {
        const auto level = v.getProperty ("tempo_level", {}).toString();
        item.tempo.level = level == "high" ? TempoMeasure::Level::high
                           : level == "medium" ? TempoMeasure::Level::medium
                           : level == "low" ? TempoMeasure::Level::low : TempoMeasure::Level::none;
        // The number is shown only for medium and high, whatever the file says.
        item.tempo.valid = item.tempo.level >= TempoMeasure::Level::medium;
        item.tempo.bpm = (double) v.getProperty ("measured_bpm", 0.0);
        item.tempo.confidence = (double) v.getProperty ("tempo_confidence", 0.0);
        item.tempo.downbeatSec = (double) v.getProperty ("downbeat_s", 0.0);
        item.tempo.firstBeatSec = (double) v.getProperty ("first_beat_s", 0.0);
        item.tempo.driftMs = (double) v.getProperty ("drift_ms", 0.0);
        item.tempo.driftEndMs = (double) v.getProperty ("drift_end_ms", 0.0);
        item.tempo.beats = (int) v.getProperty ("beats", 0);
        item.tempo.hintOctave = (int) v.getProperty ("hint_octave", 0); // no key in older sidecars: 0
        // The strongest onsets as t0, w0, t1, w1 ... No key (older sidecars): empty.
        if (const auto* arr = v.getProperty ("top_onsets", {}).getArray())
            for (int i = 0; i + 1 < arr->size() && (std::size_t) (i / 2) < TempoMeasure::kTopOnsets; i += 2)
            {
                const double t = (double) (*arr)[i], w = (double) (*arr)[i + 1];
                if (std::isfinite (t) && std::isfinite (w) && t >= 0.0 && w > 0.0)
                    item.tempo.topOnsets.push_back ({ t, w });
            }
        // A tempo or a downbeat that no measurement writes (not finite, or a downbeat
        // further out than any take is long) is not a grid: no number, downbeat 0.
        if (! std::isfinite (item.tempo.bpm) || ! std::isfinite (item.tempo.downbeatSec)
            || std::abs (item.tempo.downbeatSec) > TakeEdit::kMaxGridDownbeatSec)
        {
            item.tempo.valid = false;
            item.tempo.bpm = 0.0;
            item.tempo.downbeatSec = 0.0;
        }
    }
    // The source of the grid tempo. No key (every sidecar before the cascade): measured
    // when the measurement is certain, else none, which is what such a take showed.
    // A file name or host source needs its own number in range, else it is none.
    item.resolvedTempo = {};
    if (item.tempoMeasured)
    {
        const bool certain = TempoResolve::measuredCertain (item.tempo);
        const auto stated = v.getProperty ("tempo_source", {});
        auto source = stated.isVoid() ? (certain ? TempoResolve::Source::measured : TempoResolve::Source::none)
                                      : TempoResolve::sourceFromName (stated.toString());
        const double fallback = (double) v.getProperty ("tempo_fallback_bpm", 0.0);
        if (source == TempoResolve::Source::measured && certain)
        {
            item.resolvedTempo.bpm = item.tempo.bpm;
            item.resolvedTempo.downbeatSec = item.tempo.downbeatSec;
        }
        else if ((source == TempoResolve::Source::fileName || source == TempoResolve::Source::host) && TempoResolve::hostBpmUsable (fallback))
            item.resolvedTempo.bpm = fallback;
        else
            source = TempoResolve::Source::none;
        item.resolvedTempo.source = source;
        item.resolvedTempo.snapEnabled = source != TempoResolve::Source::none;
        // A sidecar written before the file name won over the estimate: resolve again
        // (no host here; a host fallback stays as stored).
        if (source == TempoResolve::Source::measured && TempoResolve::parseTempoFromFileName (item.name) > 0.0)
            item.resolvedTempo = TempoResolve::resolve (item.tempo, item.name, 0.0);
    }
    // Missing, not a number, negative or absurdly large: not set. The pairs are then
    // checked as a whole (EditData::sanitized); the file length is checked at render.
    auto point = [&v] (const char* key)
    {
        const auto p = v.getProperty (key, -1);
        if (! (p.isInt() || p.isInt64() || p.isDouble()))
            return (juce::int64) -1;
        const double x = (double) p;
        return std::isfinite (x) && x >= 0.0 && x <= 1.0e12 ? (juce::int64) std::llround (x) : (juce::int64) -1;
    };
    TakeEdit::EditData edit;
    edit.cropStart = point ("crop_start");
    edit.cropEnd = point ("crop_end");
    edit.loopStart = point ("loop_start");
    edit.loopEnd = point ("loop_end");
    auto level = [&v] (const char* key)
    {
        const auto p = v.getProperty (key, 0.0);
        return (p.isInt() || p.isInt64() || p.isDouble()) ? (double) p : 0.0; // sanitized() clamps
    };
    edit.fadeInMs = level ("fade_in_ms");
    edit.fadeOutMs = level ("fade_out_ms");
    edit.loopXfadeMs = level ("loop_xfade_ms");
    edit.gainDb = level ("gain_db");
    edit.reverse = (bool) v.getProperty ("reverse", false);
    item.edit = edit.sanitized();
    return true;
}

// Atomic: the JSON goes to a temp file in the same folder, which then replaces
// the sidecar in one step, so a crash cannot leave a half-written sidecar.
bool CollectionStore::writeSidecar (const CollectionItem& item)
{
#if defined (HSLINK_TEST_HOOKS)
    if (testFailSidecar.load())
        return false;
#endif
    const auto dest = item.sidecar();
    const auto tmp = dest.getSiblingFile (dest.getFileName() + ".tmp");
    if (! tmp.replaceWithText (toJson (item), false, false, nullptr))
    {
        tmp.deleteFile();
        return false;
    }
    const bool ok = dest.existsAsFile() ? tmp.replaceFileIn (dest) : tmp.moveFileTo (dest);
    if (! ok)
        tmp.deleteFile(); // our own temp file, never an item
    return ok;
}

bool CollectionStore::isInsideRootLocked (const juce::File& f) const
{
    // Parent compare on normalised paths: "root/../x.wav" resolves to a file whose
    // parent is not the root, and a file in a sub-folder is not ours either.
    return root != juce::File() && f != juce::File() && f.getParentDirectory() == root;
}

// Caller holds ioLock. False = no such WAV. corrupt = a sidecar exists but cannot be parsed.
bool CollectionStore::readItemLocked (const juce::File& wav, CollectionItem& out, bool& corrupt) const
{
    corrupt = false;
    if (! wav.existsAsFile())
        return false;
    out = {};
    out.wav = wav;
    out.name = wav.getFileNameWithoutExtension();
    out.sourceName = wav.getFileName();
    out.addedMs = wav.getLastModificationTime().toMilliseconds();
    const auto side = out.sidecar();
    if (side.existsAsFile() && fromJson (side.loadFileAsString(), out))
        return true;
    corrupt = side.existsAsFile();
    out.sidecarMissing = true;
    out.createdMs = out.addedMs;
    out.durationS = durationOfFile (wav);
    return true;
}

juce::StringArray CollectionStore::buildTags (const juce::String& backend, double bpm,
                                              const juce::String& key, const juce::String& mode)
{
    juce::StringArray out;
    auto push = [&out] (const juce::String& s)
    {
        const auto t = s.trim().toLowerCase();
        if (t.isNotEmpty() && out.size() < kMaxTags)
            out.addIfNotAlreadyThere (t);
    };
    push (backend);
    if (bpm > 0.0)
        push (juce::String (juce::roundToInt (bpm)) + "bpm");
    push (key);
    push (mode);
    return out;
}

CollectionResult CollectionStore::add (const HslinkTakeEntry& take)
{
    CollectionResult r;
#if defined (HSLINK_TEST_HOOKS)
    if (testDisabled.load())
    {
        r.error = "collection disabled";
        return r;
    }
#endif
    if (take.stable == juce::File() || ! take.stable.existsAsFile())
    {
        r.error = "take has no lasting file";
        return r;
    }
    std::lock_guard<std::mutex> g (ioLock);
    if (! root.createDirectory().wasOk())
    {
        r.error = "cannot create the collection folder";
        return r;
    }
    auto stem = HotStepLinkProcessor::sanitizePresetName (take.stable.getFileNameWithoutExtension());
    if (stem.isEmpty())
        stem = "take";
    // First free base name: neither the WAV nor a sidecar (even an orphan one) may
    // exist, so nothing is ever overwritten. Adding the same take twice therefore
    // makes a second item, <name>_2.
    juce::File dest;
    for (int i = 1; i < 10000; ++i)
    {
        const auto f = root.getChildFile (stem + (i == 1 ? juce::String() : "_" + juce::String (i)) + ".wav");
        if (! f.exists() && ! f.withFileExtension ("json").exists())
        {
            dest = f;
            break;
        }
    }
    if (dest == juce::File())
    {
        r.error = "no free name in the collection folder";
        return r;
    }
    if (! take.stable.copyFileTo (dest))
    {
        r.error = "could not copy the take into the collection";
        return r;
    }
    CollectionItem it;
    it.wav = dest;
    it.name = take.stable.getFileNameWithoutExtension();
    it.caption = take.caption;
    it.tempoMeasured = take.tempoState == HslinkTakeEntry::tempoMeasured;
    if (it.tempoMeasured)
    {
        it.tempo = take.tempo;
        it.resolvedTempo = take.resolvedTempo;
    }
    it.edit = take.edit.sanitized();
    it.backend = take.backend;
    it.model = take.model;
    it.bpm = take.bpm;
    it.key = take.key;
    it.seed = take.seed;
    it.durationS = take.durationS > 0.0 ? take.durationS : durationOfFile (dest);
    it.mode = take.mode;
    it.createdMs = take.createdMs;
    it.addedMs = juce::jmax (juce::Time::currentTimeMillis(), lastAddedMs + 1);
    it.sourceName = take.stable.getFileName();
    it.tags = buildTags (it.backend, it.bpm, it.key, it.mode);
    if (! writeSidecar (it))
    {
        dest.deleteFile(); // the copy made a few lines up, in this call: no orphan WAV
        r.error = "could not write the collection sidecar";
        return r;
    }
    lastAddedMs = it.addedMs;
    r.ok = true;
    r.item = it;
    return r;
}

std::vector<CollectionItem> CollectionStore::list() const
{
    std::vector<CollectionItem> out;
#if defined (HSLINK_TEST_HOOKS)
    if (testDisabled.load())
        return out;
#endif
    std::lock_guard<std::mutex> g (ioLock);
    if (! root.isDirectory())
        return out;
    for (const auto& f : root.findChildFiles (juce::File::findFiles, false, "*.wav"))
    {
        CollectionItem it;
        bool corrupt = false;
        if (readItemLocked (f, it, corrupt))
            out.push_back (it);
    }
    std::sort (out.begin(), out.end(), [] (const CollectionItem& a, const CollectionItem& b)
    {
        if (a.addedMs != b.addedMs)
            return a.addedMs > b.addedMs;
        return a.wav.getFileName().compareNatural (b.wav.getFileName()) > 0;
    });
    return out;
}

bool CollectionStore::setStarred (const CollectionItem& item, bool starred, juce::String* error)
{
#if defined (HSLINK_TEST_HOOKS)
    if (testDisabled.load())
        return false;
#endif
    std::lock_guard<std::mutex> g (ioLock);
    CollectionItem cur;
    bool corrupt = false;
    if (! isInsideRootLocked (item.wav) || ! readItemLocked (item.wav, cur, corrupt))
    {
        setError (error, "not a collection item");
        return false;
    }
    if (corrupt)
    {
        setError (error, "the sidecar is unreadable and was left alone");
        return false;
    }
    cur.sidecarMissing = false;
    cur.starred = starred;
    if (! writeSidecar (cur))
    {
        setError (error, "could not write the collection sidecar");
        return false;
    }
    return true;
}

bool CollectionStore::rename (const CollectionItem& item, const juce::String& newDisplayName, juce::String* error)
{
#if defined (HSLINK_TEST_HOOKS)
    if (testDisabled.load())
        return false;
#endif
    const auto name = newDisplayName.trim().substring (0, 120);
    if (name.isEmpty())
    {
        setError (error, "empty name");
        return false;
    }
    std::lock_guard<std::mutex> g (ioLock);
    CollectionItem cur;
    bool corrupt = false;
    if (! isInsideRootLocked (item.wav) || ! readItemLocked (item.wav, cur, corrupt))
    {
        setError (error, "not a collection item");
        return false;
    }
    if (corrupt)
    {
        setError (error, "the sidecar is unreadable and was left alone");
        return false;
    }
    cur.sidecarMissing = false;
    cur.name = name; // display name only: the file on disk keeps its name
    if (! writeSidecar (cur))
    {
        setError (error, "could not write the collection sidecar");
        return false;
    }
    return true;
}

juce::StringArray CollectionStore::parseUserTags (const juce::String& text)
{
#if defined (HSLINK_TEST_HOOKS)
    const bool plain = testTagMutant.load() == 3; // teeth: keeps case and duplicates
#else
    const bool plain = false;
#endif
    juce::StringArray out;
    juce::StringArray parts;
    parts.addTokens (text.replaceCharacters (";\r\n", ",,,"), ",", "");
    for (auto part : parts)
    {
        part = part.trim();
        while (part.startsWithChar ('#'))
            part = part.substring (1).trim();
        // fold runs of white space (tab, double space) to one space
        juce::String folded;
        bool lastSpace = false;
        for (auto c : part)
        {
            const bool sp = juce::CharacterFunctions::isWhitespace (c);
            if (sp && lastSpace)
                continue;
            folded += sp ? juce::juce_wchar (' ') : c;
            lastSpace = sp;
        }
        auto tag = plain ? folded : folded.toLowerCase();
        tag = tag.substring (0, kMaxTagLen).trim();
        if (tag.isEmpty() || (! plain && out.contains (tag)))
            continue;
        out.add (tag);
        if (out.size() >= kMaxUserTags)
            break;
    }
    return out;
}

juce::String CollectionStore::userTagsText (const juce::StringArray& tags)
{
    return tags.joinIntoString (", ");
}

bool CollectionStore::setUserTags (const CollectionItem& item, const juce::StringArray& tags, juce::String* error)
{
#if defined (HSLINK_TEST_HOOKS)
    if (testDisabled.load())
        return false;
#endif
    std::lock_guard<std::mutex> g (ioLock);
    CollectionItem cur;
    bool corrupt = false;
    if (! isInsideRootLocked (item.wav) || ! readItemLocked (item.wav, cur, corrupt))
    {
        setError (error, "not a collection item");
        return false;
    }
    if (corrupt)
    {
        setError (error, "the sidecar is unreadable and was left alone");
        return false;
    }
    cur.sidecarMissing = false;
    cur.userTags = tags;
    if (! writeSidecar (cur))
    {
        setError (error, "could not write the collection sidecar");
        return false;
    }
    return true;
}

bool CollectionStore::remove (const CollectionItem& item, juce::String* error)
{
#if defined (HSLINK_TEST_HOOKS)
    if (testDisabled.load())
        return false;
#endif
    std::lock_guard<std::mutex> g (ioLock);
#if defined (HSLINK_TEST_HOOKS)
    const bool rootGuard = ! testNoRootGuard.load(); // teeth: remove skips the inside-the-root check
#else
    const bool rootGuard = true;
#endif
    if (rootGuard
        && (! isInsideRootLocked (item.wav) || ! item.wav.hasFileExtension ("wav")))
    {
        setError (error, "refused: not a file directly inside the collection folder");
        return false;
    }
    if (! item.wav.existsAsFile())
    {
        setError (error, "no such item");
        return false;
    }
    // Plain renames into <collection folder>/Deleted, never a delete (DeletedFolder.h).
    // The WAV goes first: it is the file a host or the audition can hold open, so the
    // likely failure changes nothing. End states:
    //   1. WAV and sidecar in Deleted (or no sidecar to move)   -> true.
    //   2. WAV kept                                             -> false, nothing moved.
    //   3. WAV moved, sidecar kept: the WAV is renamed back to its own path (same
    //      no-replace rename). Both in place again              -> false.
    //   4. as 3 but the rename back failed too: the WAV stays in Deleted, the sidecar
    //      stays in the root. list() goes by WAV, so no item is shown for it, and
    //      nothing is deleted to tidy up                        -> true, with a note.
    // alreadyGone for the WAV: the item is off the list either way, so the sidecar is
    // still moved and that counts as removed.
    juce::File wavInDeleted;
    const auto wavResult = moveToDeletedFolder (item.wav, &wavInDeleted);
    if (wavResult == MoveToDeleted::kept)
    {
        setError (error, removeNoteText (RemoveNote::audioKept));
        return false;
    }
    const auto side = item.wav.withFileExtension ("json");
#if defined (HSLINK_TEST_HOOKS)
    const auto sideResult = testFailSidecarMove.load() ? MoveToDeleted::kept : moveToDeletedFolder (side);
#else
    const auto sideResult = moveToDeletedFolder (side);
#endif
    if (sideResult != MoveToDeleted::kept)
        return true;
    bool rollback = true;
#if defined (HSLINK_TEST_HOOKS)
    if (testFailRemoveRollback.load())
        rollback = false; // teeth: the WAV is not put back
#endif
    if (wavResult == MoveToDeleted::moved && rollback
        && DeletedFolder::renameBack (wavInDeleted, item.wav))
    {
        setError (error, removeNoteText (RemoveNote::infoKept));
        return false;
    }
    // The WAV is in Deleted only when it was moved; alreadyGone means it was not at
    // its path any more and nothing of it went to Deleted.
    setError (error, removeNoteText (wavResult == MoveToDeleted::moved ? RemoveNote::infoLeftAudioInDeleted
                                                                       : RemoveNote::infoLeftAudioGone));
    return true;
}

juce::String CollectionStore::removeNoteText (RemoveNote note)
{
    switch (note)
    {
        case RemoveNote::audioKept:              return "audio file in use or could not be moved, both files kept";
        case RemoveNote::infoKept:               return "info file could not be moved, both files kept";
        case RemoveNote::infoLeftAudioInDeleted: return "audio is in the Deleted folder, info file still in the Collection folder";
        case RemoveNote::infoLeftAudioGone:      return "audio file was already gone, info file still in the Collection folder";
    }
    return {};
}

juce::String CollectionStore::removeResultText (const juce::String& name, bool removed, const juce::String& note)
{
    if (removed)
        return note.isEmpty() ? "Moved to the Deleted folder: " + name : "Removed " + name + ": " + note;
    return note.isEmpty() ? "Could not remove " + name : "Could not remove " + name + ": " + note;
}

std::vector<CollectionItem> CollectionStore::filter (const std::vector<CollectionItem>& items, const CollectionQuery& query)
{
#if defined (HSLINK_TEST_HOOKS)
    if (testDisabled.load())
        return items;
#endif
    const auto text = query.text.trim();
    std::vector<CollectionItem> out;
    for (const auto& it : items)
    {
        if (query.starredOnly && ! it.starred)
            continue;
        if (query.backend.isNotEmpty() && ! it.backend.equalsIgnoreCase (query.backend))
            continue;
#if defined (HSLINK_TEST_HOOKS)
        const bool searchUserTags = testTagMutant.load() != 1; // teeth: the filter ignores the user tags
#else
        const bool searchUserTags = true;
#endif
        if (text.isNotEmpty() && ! it.name.containsIgnoreCase (text) && ! it.caption.containsIgnoreCase (text)
            && ! it.tags.joinIntoString (" ").containsIgnoreCase (text)
            && ! (searchUserTags && it.userTags.joinIntoString (" ").containsIgnoreCase (text)))
            continue;
        out.push_back (it);
    }
    return out;
}

//==============================================================================
#if defined (HSLINK_TEST_HOOKS)
std::atomic<bool> CollectionView::testDisabled { false };
#endif

CollectionQuery CollectionView::queryFor (const CollectionChips& chips)
{
    CollectionQuery q;
#if defined (HSLINK_TEST_HOOKS)
    if (testDisabled.load())
        return q;
#endif
    q.text = chips.search.trim();
    q.backend = chips.backend == CollectionChips::sa3 ? "sa3"
              : chips.backend == CollectionChips::yue2 ? "yue2"
              : chips.backend == CollectionChips::ace ? "ace"
              : chips.backend == CollectionChips::minimax ? "minimax-m3"
              : chips.backend == CollectionChips::heartmula ? "heartmula" : "";
    q.starredOnly = chips.starredOnly;
    return q;
}

bool CollectionView::isFiltering (const CollectionChips& chips)
{
    return chips.backend != CollectionChips::all || chips.starredOnly || chips.search.trim().isNotEmpty();
}

juce::String CollectionView::subtitle (double bpm, const juce::String& key, double durationS)
{
#if defined (HSLINK_TEST_HOOKS)
    if (testDisabled.load())
        return {};
#endif
    juce::StringArray parts;
    if (bpm > 0.0)
    {
        const double r = std::round (bpm * 10.0) / 10.0;
        const bool whole = std::abs (r - std::round (r)) < 1.0e-6;
        parts.add ((whole ? juce::String ((int) std::round (r)) : juce::String (r, 1)) + " BPM");
    }
    if (key.trim().isNotEmpty())
        parts.add (key.trim());
    if (durationS > 0.0)
    {
        const int total = juce::jmax (1, (int) std::round (durationS));
        parts.add (juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2));
    }
    return parts.joinIntoString (" - ");
}

juce::String CollectionView::badge (const juce::String& backend)
{
    const auto b = backend.trim().toLowerCase();
    if (b == "sa3")  return "SA3";
    if (b == "yue2") return "YuE2";
    if (b == "ace")  return "ACE";
    return b.toUpperCase();
}

juce::String CollectionView::countText (int shown, int total, bool filtering)
{
    return filtering ? juce::String (shown) + " / " + juce::String (total) : juce::String (total);
}
