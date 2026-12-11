// HOT-STEP LINK -- PromptHistory.cpp
// Copyright (C) 2026 A&E Concepts. SPDX-License-Identifier: AGPL-3.0-or-later
#include "PromptHistory.h"

void PromptHistory::addCaption (const juce::String& caption)
{
    auto c = caption.trim().substring (0, kMaxCaptionChars);
    if (c.isEmpty())
        return;
#if ! HSLINK_TEETH_PH_NODEDUP   // teeth build only: skip the duplicate move
    captionList.removeString (c, false);
#endif
    captionList.insert (0, c);
    while (captionList.size() > kMaxCaptions)
        captionList.remove (captionList.size() - 1);
}

bool PromptHistory::addTag (const juce::String& tag)
{
    auto t = tag.trim().substring (0, kMaxTagChars);
    if (t.isEmpty() || tagList.contains (t, false) || tagList.size() >= kMaxTags)
        return false;
    tagList.add (t);
    return true;
}

bool PromptHistory::removeTag (const juce::String& tag)
{
    const int i = tagList.indexOf (tag.trim(), false);
    if (i < 0)
        return false;
    tagList.remove (i);
    return true;
}

juce::String PromptHistory::appendTag (const juce::String& caption, const juce::String& tag)
{
    const auto t = tag.trim();
    if (t.isEmpty())
        return caption;
    if (caption.isEmpty() || juce::CharacterFunctions::isWhitespace (caption.getLastCharacter()))
        return caption + t;
    return caption + " " + t;
}

juce::var PromptHistory::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("version", kFormatVersion);
    juce::Array<juce::var> c, t;
    for (auto& s : captionList) c.add (s);
    for (auto& s : tagList) t.add (s);
    o->setProperty ("captions", c);
    o->setProperty ("tags", t);
    return juce::var (o);
}

PromptHistory PromptHistory::fromVar (const juce::var& v)
{
    PromptHistory h;
    if (auto* c = v.getProperty ("captions", {}).getArray())
        for (int i = c->size(); --i >= 0;)   // oldest first, so the newest ends at the front
            if ((*c)[i].isString())
                h.addCaption ((*c)[i].toString());
    if (auto* t = v.getProperty ("tags", {}).getArray())
        for (auto& x : *t)
            if (x.isString())
                h.addTag (x.toString());
    return h;
}

PromptHistory PromptHistory::load (const juce::File& file)
{
    if (! file.existsAsFile())
        return {};
    return fromVar (juce::JSON::parse (file.loadFileAsString()));
}

bool PromptHistory::save (const juce::File& file) const
{
    if (! file.getParentDirectory().createDirectory())
        return false;
    juce::TemporaryFile tmp (file);
    if (! tmp.getFile().replaceWithText (juce::JSON::toString (toVar())))
        return false;
    return tmp.overwriteTargetFileWithTemporary();
}

juce::File PromptHistory::defaultFile()
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("HSLINK_PROMPT_HISTORY_FILE", {});
    if (env.isNotEmpty() && juce::File::isAbsolutePath (env))
        return juce::File (env);
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("HOT-Step").getChildFile ("LINK.prompt_history.json");
}
