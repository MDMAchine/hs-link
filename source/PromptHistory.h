// HOT-STEP LINK -- PromptHistory.h
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
// Open source plugin: must not include closed suite headers.
#pragma once

#include <juce_core/juce_core.h>

// SPEC-4 slice 1: prompt history and tag chips, data model and storage only (no UI).
// Stored per user, not per project: one JSON file in the user's HOT-Step folder,
// next to LINK.settings. Nothing here changes what is sent; the caption text is the
// only thing the UI will later fill from it.
//
// Captions: newest first, at most kMaxCaptions. Adding trims whitespace, skips empty
// text, and moves an exact duplicate to the front instead of adding a second copy.
// Text longer than kMaxCaptionChars is cut to that length.
// Tags: insertion order, at most kMaxTags, unique (exact, after trim), each at most
// kMaxTagChars. A tag chip appends its text to the caption (appendTag).
class PromptHistory
{
public:
    static constexpr int kMaxCaptions = 20;
    static constexpr int kMaxCaptionChars = 2000;
    static constexpr int kMaxTags = 24;
    static constexpr int kMaxTagChars = 40;
    static constexpr int kFormatVersion = 1;

    void addCaption (const juce::String& caption);
    const juce::StringArray& captions() const noexcept { return captionList; }

    bool addTag (const juce::String& tag);      // false: empty, duplicate or list full
    bool removeTag (const juce::String& tag);   // false: not present
    const juce::StringArray& tags() const noexcept { return tagList; }

    // The caption with the tag appended: one space between unless the caption is
    // empty or already ends in whitespace. A blank tag returns the caption unchanged. Pure.
    static juce::String appendTag (const juce::String& caption, const juce::String& tag);

    juce::var toVar() const;
    // Tolerant: unknown keys ignored, wrong types skipped, limits re-applied.
    static PromptHistory fromVar (const juce::var& v);

    // File IO. load: a missing or unreadable file gives an empty history.
    // save: writes a temp file then replaces the target; false on failure.
    static PromptHistory load (const juce::File& file);
    bool save (const juce::File& file) const;

    // Default location: <user app data>/HOT-Step/LINK.prompt_history.json.
    // Env HSLINK_PROMPT_HISTORY_FILE overrides it for tests, absolute paths only.
    static juce::File defaultFile();

private:
    juce::StringArray captionList, tagList;
};
