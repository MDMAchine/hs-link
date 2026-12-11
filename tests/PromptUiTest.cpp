// HOT-STEP LINK -- PromptUiTest.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// SPEC-4 slice 2: the editor side of prompt history. A seeded history file (env
// HSLINK_PROMPT_HISTORY_FILE, scratch only) must show as tag chips in the caption row;
// a chip appends its text to the caption; recording a caption writes it to the file.
// Writes a 1400x900 snapshot to <cwd>/promptui_scratch/editor.png (kept for viewing;
// the caller removes the folder). Never touches the real user files.
#include "PluginProcessor.h"
#include "TestSettingsRedirect.h"
#include "PluginEditor.h"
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
}

int main()
{
    HslinkTestSettingsRedirect settingsRedirect ("promptui");
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile ("promptui_scratch");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto hist = dir.getChildFile ("hist.json");
    _putenv_s ("HSLINK_PROMPT_HISTORY_FILE", hist.getFullPathName().toRawUTF8());
    {
        PromptHistory seed;
        seed.addCaption ("lofi piano, rainy night");
        seed.addCaption ("dark synthwave, 808 drums");
        seed.addTag ("808");
        seed.addTag ("vinyl crackle");
        seed.addTag ("female vocals");
        check (seed.save (hist), "U0 seed file written");
    }

    juce::ScopedJuceInitialiser_GUI juceInit;
    int rc = 0;
    {
        auto p = std::make_unique<HotStepLinkProcessor>();
        auto ed = std::make_unique<HotStepLinkEditor> (*p);
        ed->setSize (1400, 900);
        std::printf ("      chips: %d made, %d visible; History button at %d,%d %dx%d\n", ed->tagChipCountForTest(),
                     ed->visibleTagChipCountForTest(), ed->promptHistoryButtonBoundsForTest().getX(),
                     ed->promptHistoryButtonBoundsForTest().getY(), ed->promptHistoryButtonBoundsForTest().getWidth(),
                     ed->promptHistoryButtonBoundsForTest().getHeight());
        check (ed->tagChipCountForTest() == 3 && ed->visibleTagChipCountForTest() == 3, "U1 three tag chips shown from the file");
        check (! ed->promptHistoryButtonBoundsForTest().isEmpty(), "U2 History button laid out");

        ed->setCaptionTextForTest ("dark synthwave");
        ed->clickTagChipForTest (1);
        std::printf ("      caption after chip: '%s'\n", ed->captionTextForTest().toRawUTF8());
        check (ed->captionTextForTest() == "dark synthwave vinyl crackle", "U3 chip appends with one space");

        ed->setCaptionTextForTest ("acid house test");
        ed->recordCaptionForTest();
        const auto back = PromptHistory::load (hist);
        std::printf ("      file after record: %d captions, newest '%s'\n", back.captions().size(), back.captions()[0].toRawUTF8());
        check (back.captions().size() == 3 && back.captions()[0] == "acid house test", "U4 recorded caption saved newest first");

        ed->setCaptionTextForTest ("dark synthwave, 808 drums");
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        const auto png = dir.getChildFile ("editor.png");
        juce::FileOutputStream os (png);
        const bool ok = img.isValid() && os.openedOk() && juce::PNGImageFormat().writeImageToStream (img, os);
        check (ok, "U5 snapshot written");
        std::printf ("      snapshot: %s\n", png.getFullPathName().toRawUTF8());
        ed.reset();
    }
    std::printf ("\n%d passed, %d failed\n", passes, failures);
    rc = failures == 0 ? 0 : 1;
    return rc;
}
