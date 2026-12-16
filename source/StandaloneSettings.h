// HOT-STEP LINK -- StandaloneSettings.h
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <juce_data_structures/juce_data_structures.h>

// Where the Standalone app keeps its own settings file (the audio device choice and the
// plugin state it saves on quit). The stock JUCE standalone app always uses the user's
// settings folder, so a test launch overwrote the real file. The custom app in
// StandaloneApp.cpp asks this header instead: when HSLINK_STANDALONE_SETTINGS_DIR holds an
// absolute folder, the file goes there; otherwise the options are exactly the stock ones.
// This covers the app's own file only. The plugin's settings, takes, history and temp
// files have their own HSLINK_* folders (see tests/TestSettingsRedirect.h).
namespace StandaloneSettings
{
    inline const char* envName() { return "HSLINK_STANDALONE_SETTINGS_DIR"; }

   #if defined (HSLINK_TEST_HOOKS)
    // Teeth: true = the variable is ignored, as if this header did not exist.
    inline bool& ignoreEnvForTest() { static bool b = false; return b; }
   #endif

    // The folder named by the variable, or an empty File for "use the stock location".
    // A relative path is refused: it would land wherever the app happened to start.
    inline juce::File scratchFolder (const juce::String& envValue)
    {
       #if defined (HSLINK_TEST_HOOKS)
        if (ignoreEnvForTest())
            return {};
       #endif
        const auto v = envValue.trim();
        if (v.isEmpty() || ! juce::File::isAbsolutePath (v))
            return {};
        return juce::File (v);
    }

    // The same fields the stock standalone app sets, with folderName replaced by the
    // scratch folder when one is given. An absolute folderName wins over the user's
    // Library or AppData folder on Windows and Mac (PropertiesFile::Options::getDefaultFile
    // joins it with getChildFile).
    inline juce::PropertiesFile::Options options (const juce::String& applicationName,
                                                  const juce::String& envValue)
    {
        juce::PropertiesFile::Options o;
        o.applicationName     = applicationName;
        o.filenameSuffix      = ".settings";
        o.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        o.folderName          = "~/.config";
       #else
        o.folderName          = "";
       #endif
        const auto scratch = scratchFolder (envValue);
        if (scratch != juce::File())
            o.folderName = scratch.getFullPathName();
        return o;
    }
}
