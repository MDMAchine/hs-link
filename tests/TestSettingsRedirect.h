// Test exes only: no test may read or write the real user files. The plugin reads four
// environment variables that move its user paths:
//   HSLINK_SETTINGS_FILE        settings file (real one: AppData/Roaming/HOT-Step/LINK.settings)
//   HSLINK_PROMPT_HISTORY_FILE  prompt history (real one: AppData/Roaming/HOT-Step/LINK.prompt_history.json)
//   HSLINK_COLLECTION_ROOT      Collection folder (real one: Documents/MDMAchine/HOT-STEP LINK/collection)
//   HSLINK_TAKES_ROOT           lasting take folder (real one: Documents/MDMAchine/HOT-STEP LINK/takes)
// Declare one HslinkTestSettingsRedirect as the first line of main, before any processor or
// editor exists. For each of the four that the caller has not set to an absolute path (the
// plugin ignores a relative one and falls back to the real location) it makes up a path in a
// per-process temp folder, removed again when main ends. It prints every path in use (never
// any content) and ends the process with exit code 3 when one still points into the real user
// folders. A caller that really wants that (a live-server run reading the real key) sets
// HSLINK_ALLOW_REAL_USER_PATHS=1; the run then says so.
#pragma once

#include "PluginProcessor.h"
#include "PromptHistory.h"

#include <cstdio>
#include <cstdlib>
#include <process.h>

// Sets every unset or relative variable of the four to a path under scratch.
inline void hslinkRedirectUserPaths (const juce::File& scratch)
{
    struct Item { const char* var; const char* rel; };
    static const Item items[] = {
        { "HSLINK_SETTINGS_FILE",       "settings/LINK.settings" },
        { "HSLINK_PROMPT_HISTORY_FILE", "prompt_history/LINK.prompt_history.json" },
        { "HSLINK_COLLECTION_ROOT",     "collection" },
        { "HSLINK_TAKES_ROOT",          "takes" },
    };
    for (const auto& it : items)
    {
        const auto v = juce::SystemStats::getEnvironmentVariable (it.var, {});
        if (v.isEmpty() || ! juce::File::isAbsolutePath (v))
            _putenv_s (it.var, scratch.getChildFile (it.rel).getFullPathName().toRawUTF8());
    }
}

// The effective paths that sit inside the real user folders (empty when the run is isolated).
inline juce::StringArray hslinkRealUserPathHits()
{
    const auto realRoaming = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
    const auto realDocs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                              .getChildFile ("MDMAchine");
    juce::StringArray hits;
    const auto inside = [] (const juce::File& f, const juce::File& root)
    {
        return f == root || f.isAChildOf (root);
    };
    const auto settings = HotStepLinkProcessor::keyStoreFile();
    if (inside (settings, realRoaming))
        hits.add ("settings file " + settings.getFullPathName());
    const auto history = PromptHistory::defaultFile();
    if (inside (history, realRoaming))
        hits.add ("prompt history " + history.getFullPathName());
    for (const char* var : { "HSLINK_COLLECTION_ROOT", "HSLINK_TAKES_ROOT" })
    {
        const auto v = juce::SystemStats::getEnvironmentVariable (var, {});
        // An unset or relative value means the plugin uses the real Documents folder.
        if (v.isEmpty() || ! juce::File::isAbsolutePath (v) || inside (juce::File (v), realDocs))
            hits.add (juce::String (var) + " " + (v.isEmpty() ? juce::String ("(unset)") : v));
    }
    return hits;
}

// Prints the paths in use; ends the process with exit code 3 when one is a real user path.
inline void hslinkPrintAndGuardUserPaths()
{
    std::printf ("settings file in use: %s%c", HotStepLinkProcessor::keyStoreFile().getFullPathName().toRawUTF8(), 10);
    std::printf ("prompt history file in use: %s%c", PromptHistory::defaultFile().getFullPathName().toRawUTF8(), 10);
    std::printf ("collection root in use: %s%c", juce::SystemStats::getEnvironmentVariable ("HSLINK_COLLECTION_ROOT", "(default)").toRawUTF8(), 10);
    std::printf ("takes root in use: %s%c", juce::SystemStats::getEnvironmentVariable ("HSLINK_TAKES_ROOT", "(default)").toRawUTF8(), 10);
    const auto hits = hslinkRealUserPathHits();
    if (hits.isEmpty())
        return;
    const bool allowed = juce::SystemStats::getEnvironmentVariable ("HSLINK_ALLOW_REAL_USER_PATHS", {}) == "1";
    for (const auto& h : hits)
        std::printf ("REAL USER PATH: %s%c", h.toRawUTF8(), 10);
    if (allowed)
    {
        std::printf ("REAL USER PATHS ALLOWED by HSLINK_ALLOW_REAL_USER_PATHS=1%c", 10);
        return;
    }
    std::printf ("refusing to run: this test exe must not touch real user files (set HSLINK_ALLOW_REAL_USER_PATHS=1 to override)%c", 10);
    std::fflush (stdout);
    std::exit (3);
}

struct HslinkTestSettingsRedirect
{
    explicit HslinkTestSettingsRedirect (const char* tag)
    {
        dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                  .getChildFile (juce::String ("hslink_") + tag + "_user_" + juce::String ((int) _getpid()));
        hslinkRedirectUserPaths (dir);
        hslinkPrintAndGuardUserPaths();
    }

    ~HslinkTestSettingsRedirect()
    {
        dir.deleteRecursively(); // only the folder this object made up
    }

    juce::File dir;
};
