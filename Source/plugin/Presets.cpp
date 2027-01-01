#include "Presets.h"

PresetFolder::PresetFolder (const juce::String& folder, const juce::String& extension) : ext (extension)
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
    dir = base.getChildFile ("DRMR").getChildFile (folder);
    dir.createDirectory();
}

// The name is stored inside the file too, so any characters the user types survive.
juce::File PresetFolder::find (const juce::String& name) const
{
    for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*" + ext))
        if (auto x = juce::parseXML (f); x != nullptr && x->getStringAttribute ("name").equalsIgnoreCase (name)) return f;
    return {};
}

juce::StringArray PresetFolder::names() const
{
    juce::StringArray n;

    for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*" + ext))
        if (auto x = juce::parseXML (f))
        {
            const auto name = x->getStringAttribute ("name", f.getFileNameWithoutExtension());
            if (! n.contains (name, true)) n.add (name);
        }
    n.sortNatural();
    return n;
}

bool PresetFolder::save (const juce::String& name, const juce::ValueTree& tree) const
{
    dir.createDirectory();
    juce::XmlElement x ("PRESET");
    x.setAttribute ("name", name);
    if (auto body = tree.createXml()) x.addChildElement (body.release());
    auto f = find (name);
    if (! f.existsAsFile())
    {
        auto legal = juce::File::createLegalFileName (name).trim();
        f = dir.getNonexistentChildFile (legal.isEmpty() ? "Preset" : legal, ext, false);
    }
    // Written to a temp file in the same folder, then swapped over the old one (a plain rename on
    // iOS/macOS), so a crash mid-save can never leave half a preset: the old file survives untouched.
    auto temp = dir.getNonexistentChildFile (f.getFileNameWithoutExtension() + ".tmp", f.getFileExtension(), false);
    if (! x.writeTo (temp)) { temp.deleteFile(); return false; }
    if (! temp.replaceFileIn (f)) { temp.deleteFile(); return false; }
    return true;
}

juce::ValueTree PresetFolder::load (const juce::String& name) const
{
    if (auto x = juce::parseXML (find (name)))
        if (auto* body = x->getFirstChildElement()) return juce::ValueTree::fromXml (*body);
    return {};
}

bool PresetFolder::remove (const juce::String& name) const { const auto f = find (name); return f.existsAsFile() && f.deleteFile(); }
bool PresetFolder::rename (const juce::String& from, const juce::String& to) const
{
    const auto t = load (from);
    if (! t.isValid()) return false;
    if (from.equalsIgnoreCase (to))
    {
        // Same file, new name inside it: save first (atomically swapped in). If that fails the
        // preset is still there under its old name — never delete-then-save.
        return save (to, t);
    }
    if (exists (to) || ! save (to, t)) return false;
    if (remove (from)) return true;
    remove (to);   // roll back: the old preset is still the only copy, so drop the new one
    return false;
}
