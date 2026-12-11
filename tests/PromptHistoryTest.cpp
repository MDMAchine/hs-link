// HOT-STEP LINK -- PromptHistoryTest.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// SPEC-4 slice 1: the prompt history store. Pure model plus a file round trip under
// <cwd>/prompt_history_scratch (removed at the end).
// Teeth: -DHSLINK_TEETH=PH_NODEDUP builds addCaption without the duplicate move; P2
// and S5 must fail (verified 2026-11-24: 16 passed, 2 failed).
#include "PromptHistory.h"
#include <cstdio>

namespace
{
int failures = 0, passes = 0;
void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    (ok ? passes : failures)++;
}
}

int main()
{
    PromptHistory h;
    h.addCaption ("  dark synthwave  ");
    h.addCaption ("");
    h.addCaption ("   ");
    check (h.captions().size() == 1 && h.captions()[0] == "dark synthwave", "P1 trim, empty skipped");

    h.addCaption ("lofi piano");
    h.addCaption ("dark synthwave");
    std::printf ("      after dup add: %d captions\n", h.captions().size());
    check (h.captions().size() == 2, "P2 duplicate not stored twice");
    check (h.captions()[0] == "dark synthwave" && h.captions()[1] == "lofi piano", "P3 duplicate moved to front");

    for (int i = 0; i < 30; ++i) h.addCaption ("cap " + juce::String (i));
    std::printf ("      after 32 adds: %d captions, newest '%s', oldest '%s'\n", h.captions().size(),
                 h.captions()[0].toRawUTF8(), h.captions()[h.captions().size() - 1].toRawUTF8());
    check (h.captions().size() == PromptHistory::kMaxCaptions, "P4 capped at 20");
    check (h.captions()[0] == "cap 29" && h.captions()[19] == "cap 10", "P5 newest first, oldest dropped");

    h.addCaption (juce::String::repeatedString ("x", 5000));
    check (h.captions()[0].length() == PromptHistory::kMaxCaptionChars, "P6 long caption cut to 2000");

    const bool t1 = h.addTag ("808") && h.addTag (" vinyl ") && ! h.addTag ("808") && ! h.addTag ("");
    check (t1 && h.tags()[1] == "vinyl", "T1 tags unique, trimmed, no empty");
    for (int i = 0; i < 40; ++i) h.addTag ("t" + juce::String (i));
    check (h.tags().size() == PromptHistory::kMaxTags, "T2 tags capped at 24");
    check (h.removeTag ("vinyl") && ! h.removeTag ("vinyl"), "T3 remove once");

    check (PromptHistory::appendTag ("", "808") == "808", "A1 empty caption");
    check (PromptHistory::appendTag ("dark", "808") == "dark 808", "A2 space added");
    check (PromptHistory::appendTag ("dark ", "808") == "dark 808", "A3 no double space");
    check (PromptHistory::appendTag ("dark", "  ") == "dark", "A4 blank tag is a no-op");

    auto dir = juce::File::getCurrentWorkingDirectory().getChildFile ("prompt_history_scratch");
    dir.deleteRecursively();
    auto f = dir.getChildFile ("hist.json");
    check (h.save (f), "S1 save");
    auto back = PromptHistory::load (f);
    check (back.captions() == h.captions() && back.tags() == h.tags(), "S2 round trip identical, order kept");
    f.replaceWithText ("{not json");
    check (PromptHistory::load (f).captions().isEmpty(), "S3 corrupt file gives empty history");
    check (PromptHistory::load (dir.getChildFile ("missing.json")).captions().isEmpty(), "S4 missing file gives empty history");
    f.replaceWithText (R"({"version":1,"captions":["a",5,"b","a"],"tags":"oops"})");
    auto t = PromptHistory::load (f);
    std::printf ("      typed-junk load: %d captions, %d tags\n", t.captions().size(), t.tags().size());
    check (t.captions().size() == 2 && t.captions()[0] == "a" && t.tags().isEmpty(), "S5 wrong types skipped, dedupe on load");
    dir.deleteRecursively();

    std::printf ("\n%d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
