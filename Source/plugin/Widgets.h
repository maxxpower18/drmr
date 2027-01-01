#pragma once
#include <BinaryData.h>
#include <juce_gui_extra/juce_gui_extra.h>

namespace ui
{
using juce::Colour; using juce::Graphics; using juce::Rectangle; using juce::String;

// Restrained dark instrument: graphite canvas, flat charcoal controls, warm white type.
// `purple` is the one desaturated teal accent (active selections, filled from the dark ink text);
// `amber` is reserved for percussion and the playhead. No gradients, no glows.
const Colour ink    { 0xff111315 }, panel { 0xff181b1e }, raised { 0xff212529 }, line { 0xff2f353a },
             purple { 0xff3aa8a4 }, lilac { 0xffa5d8d4 }, text { 0xfff4efe6 }, muted { 0xff9aa1a3 },
             dim    { 0xff5c6265 }, amber { 0xffedb54a }, deep { 0xff1e4744 };

struct Fonts
{
    juce::Typeface::Ptr black  = juce::Typeface::createSystemTypefaceFor (BinaryData::BigShouldersBlack_ttf, BinaryData::BigShouldersBlack_ttfSize);
    juce::Typeface::Ptr medium = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowMedium_ttf, BinaryData::BarlowMedium_ttfSize);
    juce::Typeface::Ptr bold   = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowBold_ttf, BinaryData::BarlowBold_ttfSize);
};
inline juce::Font face (const juce::Typeface::Ptr& t, float h) { return juce::Font (juce::FontOptions (t).withHeight (h)); }
inline Fonts& fonts() { static juce::SharedResourcePointer<Fonts> f; return *f; }
inline juce::Font poster (float h) { return face (fonts().black, h); }
inline juce::Font body (float h)   { return face (fonts().medium, h); }
inline juce::Font bold (float h)   { return face (fonts().bold, h); }

inline void write (Graphics& g, const String& s, Rectangle<float> r, const juce::Font& f, Colour c, juce::Justification j = juce::Justification::centredLeft)
{
    g.setColour (c); g.setFont (f);
    g.drawText (s, r, j, true);
}
inline void heading (Graphics& g, const String& s, Rectangle<float> r) { write (g, s, r, bold (15.0f), lilac); }   // Barlow: the condensed face is for the logo only

// ---------------------------------------------------------------- button
struct Button : juce::Component, private juce::Timer
{
    enum Style { Plain, Solid, Quiet };
    String label, hint; bool on = false; Style style = Plain; float size = 15.0f;
    std::function<void()> onTap, onLongTap;   // long-press (held ~0.6s) fires onLongTap AT the threshold, while still held, where wired
    explicit Button (String l = {}, Style s = Plain) : label (std::move (l)), style (s) { setTitle (label); }
    ~Button() override { stopTimer(); }
    void set (bool state, const String& l = {}) { if (state != on || (l.isNotEmpty() && l != label)) { on = state; if (l.isNotEmpty()) { label = l; setTitle (label); } repaint(); } }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.75f);
        const bool lit = on || style == Solid;
        const float a = isEnabled() ? 1.0f : 0.35f;
        g.setColour ((lit ? purple : raised).withMultipliedAlpha (a).brighter (down || longFired ? 0.25f : 0.0f));
        if (style != Quiet || lit || down || longFired) g.fillRoundedRectangle (r, 6.0f);
        if (! lit && style != Quiet) { g.setColour (line); g.drawRoundedRectangle (r, 6.0f, 1.0f); }
        if (hint.isNotEmpty())
        {
            auto t = r.reduced (12, 0);
            write (g, hint, t.removeFromRight (50), body (13.0f), muted, juce::Justification::centredRight);
            write (g, label, t, bold (size), text);
        }
        else write (g, label, r.reduced (4, 0), bold (size), (lit ? ink : text).withMultipliedAlpha (a), juce::Justification::centred);
    }
    void mouseDown (const juce::MouseEvent&) override
    {
        down = isEnabled(); longFired = false;
        if (down && onLongTap) { downTime = juce::Time::getCurrentTime(); startTimer (25); }
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        stopTimer();
        const bool wasLong = longFired;
        down = false; longFired = false; repaint();
        if (wasLong) return;   // the long-press already fired while held: this release is not a tap
        if (! isEnabled() || ! getLocalBounds().expanded (12).contains (e.getPosition())) return;
        if (onTap) onTap();
    }
    bool down = false, longFired = false; juce::Time downTime;
private:
    void timerCallback() override
    {
        if (! down || ! isEnabled() || ! onLongTap) { stopTimer(); return; }
        if ((juce::Time::getCurrentTime() - downTime).inMilliseconds() < 600) return;
        stopTimer();
        longFired = true; repaint();   // brightens while held, so the threshold is felt, not guessed on release
        onLongTap();
    }
};

// ---------------------------------------------------------------- segmented choice
struct Choice : juce::Component
{
    String title; juce::StringArray items; int index = 0; std::function<void (int)> onPick; float titleHeight = 17.0f;
    Choice (String t, juce::StringArray i) : title (std::move (t)), items (std::move (i)) { setTitle (title); }
    void set (int i) { if (i != index) { index = i; repaint(); } }
    Rectangle<float> strip() const { auto r = getLocalBounds().toFloat(); if (title.isNotEmpty()) r.removeFromTop (titleHeight); return r.reduced (0.5f); }
    void paint (Graphics& g) override
    {
        const float a = isEnabled() ? 1.0f : 0.35f;
        if (title.isNotEmpty()) write (g, title, getLocalBounds().toFloat().removeFromTop (titleHeight), body (13.5f), muted.withMultipliedAlpha (a));
        auto r = strip();
        g.setColour (raised.withMultipliedAlpha (a)); g.fillRoundedRectangle (r, 6.0f);
        const float w = r.getWidth() / (float) items.size();
        const float letters = w < 46.0f ? 13.0f : 14.0f;
        for (int i = 0; i < items.size(); ++i)
        {
            auto c = r.withWidth (w).translated (w * (float) i, 0);
            if (i == index) { g.setColour (purple.withMultipliedAlpha (a)); g.fillRoundedRectangle (c.reduced (2.0f), 5.0f); }
            write (g, items[i], c, bold (letters), (i == index ? ink : text).withMultipliedAlpha (a), juce::Justification::centred);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! isEnabled()) return;
        auto r = strip();
        const int i = juce::jlimit (0, items.size() - 1, (int) ((e.position.x - r.getX()) / r.getWidth() * (float) items.size()));
        if (e.position.y >= r.getY() - 4 && i != index) { index = i; repaint(); if (onPick) onPick (i); }
    }
};

// ---------------------------------------------------------------- knob
struct Knob : juce::Component
{
    String name; float value = 0.5f, home = 0.5f; bool centred = false;
    std::function<void (float)> onChange; std::function<String (float)> show;
    Knob (String n, float h, bool c = false) : name (std::move (n)), home (h), centred (c) { setTitle (name); }
    void set (float v) { if (v != value) { value = v; repaint(); } }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        auto label = r.removeFromBottom (18.0f);
        const auto c = dial();   // the dial hugs its label, whatever the row height
        constexpr float a0 = -2.35f, a1 = 2.35f;
        const float a = a0 + (a1 - a0) * value;
        const float d = c.getWidth();
        const float alpha = isEnabled() ? 1.0f : 0.35f;
        if (! hasTrack) rebuildTrack();   // the track arc only depends on size: build it once, not every paint
        juce::Path arc;
        g.setColour (line.withMultipliedAlpha (alpha)); g.strokePath (trackPath, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float from = centred ? 0.0f : a0;
        if (std::abs (a - from) > 0.02f)
        {
            arc.addCentredArc (c.getCentreX(), c.getCentreY(), d * 0.5f - 3, d * 0.5f - 3, 0, juce::jmin (from, a), juce::jmax (from, a), true);
            g.setColour (purple.withMultipliedAlpha (alpha)); g.strokePath (arc, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (raised.brighter (held ? 0.2f : 0.05f).withMultipliedAlpha (alpha)); g.fillEllipse (c.reduced (9.0f));
        if (held) write (g, show ? show (value) : String (juce::roundToInt (value * 100)), c, bold (15.0f), text, juce::Justification::centred);
        else
        {
            const auto p = c.getCentre().getPointOnCircumference (d * 0.5f - 12.0f, a), q = c.getCentre().getPointOnCircumference (d * 0.5f - 21.0f, a);
            g.setColour (text.withMultipliedAlpha (alpha)); g.drawLine ({ q, p }, 3.0f);
        }
        write (g, name, label, body (14.0f), (held ? text : muted).withMultipliedAlpha (alpha), juce::Justification::centred);
    }
    void mouseDown (const juce::MouseEvent&) override { if (! isEnabled()) return; start = value; held = true; repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! isEnabled()) return;
        const float v = juce::jlimit (0.0f, 1.0f, start + (e.position.x - e.mouseDownPosition.x - (e.position.y - e.mouseDownPosition.y)) / 190.0f);
        const float snapped = centred && std::abs (v - 0.5f) < 0.02f ? 0.5f : v;
        if (snapped != value) { value = snapped; repaint(); if (onChange) onChange (value); }
    }
    void mouseUp (const juce::MouseEvent&) override { held = false; repaint(); }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (! isEnabled()) return; value = home; repaint(); if (onChange) onChange (value); }
    void resized() override { rebuildTrack(); }
    juce::Rectangle<float> dial() const   // anchored just above the label, so tall allocations never pull the pair apart
    {
        auto r = getLocalBounds().toFloat().withTrimmedBottom (18.0f);
        const float d = juce::jmax (0.0f, juce::jmin (r.getWidth(), r.getHeight()) - 6.0f);
        return { r.getCentreX() - d * 0.5f, r.getBottom() - d - 3.0f, d, d };
    }
    void rebuildTrack()
    {
        const auto c = dial();
        trackPath.clear();
        if (c.getWidth() > 8.0f) trackPath.addCentredArc (c.getCentreX(), c.getCentreY(), c.getWidth() * 0.5f - 3, c.getWidth() * 0.5f - 3, 0, -2.35f, 2.35f, true);
        hasTrack = getWidth() > 0 && getHeight() > 0;
    }
    bool held = false; float start = 0; juce::Path trackPath; bool hasTrack = false;
};

// ---------------------------------------------------------------- complexity / intensity pad
struct Pad : juce::Component
{
    float x = 0.5f, y = 0.62f; std::function<void (float, float)> onChange;
    static constexpr float homeX = 0.5f, homeY = 0.62f;        // the groove exactly as written
    Pad() { setTitle ("Complexity and intensity"); }
    void set (float a, float b) { if (a != x || b != y) { x = a; y = b; repaint(); } }
    void paint (Graphics& g) override
    {
        const float a = isEnabled() ? 1.0f : 0.35f;
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (raised.withMultipliedAlpha (a)); g.fillRoundedRectangle (r, 8.0f);          // flat charcoal: no gradient
        // the grid thickens to the right (busier) and brightens to the top (louder)
        for (int i = 1; i < 8; ++i)
            for (int j = 1; j < 6; ++j)
            {
                if (j == 3 && (i == 1 || i == 7)) continue;         // room for the labels
                const float u = (float) i / 8.0f, v = (float) j / 6.0f;
                const float near = juce::jmax (0.0f, 1.0f - std::hypot ((u - x) * 1.5f, v - y) * 2.2f);
                const float s = 2.0f + 2.5f * u + 4.0f * near;
                g.setColour (lilac.withAlpha (0.14f + 0.22f * v + 0.6f * near));
                g.fillEllipse (Rectangle<float> (s, s).withCentre ({ r.getX() + r.getWidth() * u, r.getBottom() - r.getHeight() * v }));
            }
        write (g, "Louder", r.reduced (10, 6), body (13.0f), muted.withMultipliedAlpha (a), juce::Justification::centredTop);
        write (g, "Softer", r.reduced (10, 6), body (13.0f), muted.withMultipliedAlpha (a), juce::Justification::centredBottom);
        write (g, "Simpler", r.reduced (10, 6), body (13.0f), muted.withMultipliedAlpha (a), juce::Justification::centredLeft);
        write (g, "Busier", r.reduced (10, 6), body (13.0f), muted.withMultipliedAlpha (a), juce::Justification::centredRight);
        const auto p = dot (r, x, y), home = dot (r, homeX, homeY);
        if (home.getDistanceFrom (p) > 18.0f)   // a quiet plus at home, stepping aside whenever the thumb draws near
        {
            g.setColour (lilac.withAlpha (0.45f * a));
            g.fillRect (home.x - 4.5f, home.y - 0.5f, 9.0f, 1.0f);
            g.fillRect (home.x - 0.5f, home.y - 4.5f, 1.0f, 9.0f);
        }
        if (held)
        {
            auto say = [] (float v, float mid, const char* less, const char* more) { const int d = juce::roundToInt ((v - mid) / (v < mid ? mid : 1.0f - mid) * 100.0f); return std::abs (d) < 7 ? String ("as written") : String (d < 0 ? less : more) + " " + String (std::abs (d)); };
            const auto s = say (x, homeX, "Simpler", "Busier") + "   /   " + say (y, homeY, "Softer", "Louder");
            auto tag = Rectangle<float> (r.getX() + 8, y < 0.5f ? r.getY() + 8 : r.getBottom() - 32, r.getWidth() - 16, 24);
            g.setColour (ink.withAlpha (0.8f)); g.fillRoundedRectangle (tag, 5);
            auto f = bold (14.0f);
            while (juce::GlyphArrangement::getStringWidth (f, s) > tag.getWidth() - 12.0f && f.getHeight() > 11.0f) f.setHeight (f.getHeight() - 0.5f);
            write (g, s, tag, f, text, juce::Justification::centred);
            g.setColour (lilac.withAlpha (0.25f)); g.fillRect (p.x - 0.5f, r.getY(), 1.0f, r.getHeight()); g.fillRect (r.getX(), p.y - 0.5f, r.getWidth(), 1.0f);
        }
        g.setColour (purple.withAlpha ((held ? 0.3f : 0.25f) * a)); g.fillEllipse (Rectangle<float> (held ? 58.0f : 44.0f, held ? 58.0f : 44.0f).withCentre (p));
        g.setColour (purple.withMultipliedAlpha (a)); g.fillEllipse (Rectangle<float> (26, 26).withCentre (p));
        g.setColour (ink.withAlpha (0.6f * a)); g.drawEllipse (Rectangle<float> (30, 30).withCentre (p), 1.0f);   // dark separation keeps the rim legible over the bright dots
        g.setColour (text.withMultipliedAlpha (a)); g.drawEllipse (Rectangle<float> (26, 26).withCentre (p), 2.0f);
    }
    juce::Point<float> dot (Rectangle<float> r, float x, float y) const { r = r.reduced (15); return { r.getX() + r.getWidth() * x, r.getBottom() - r.getHeight() * y }; }
    void mouseDown (const juce::MouseEvent& e) override { if (! isEnabled()) return; held = true; mouseDrag (e); repaint(); }
    void mouseUp (const juce::MouseEvent&) override { held = false; repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! isEnabled()) return;
        auto r = getLocalBounds().toFloat().reduced (15.5f);
        x = juce::jlimit (0.0f, 1.0f, (e.position.x - r.getX()) / r.getWidth());
        y = juce::jlimit (0.0f, 1.0f, (r.getBottom() - e.position.y) / r.getHeight());
        if (std::abs (x - homeX) < 0.025f) x = homeX;           // settles gently on "as written"
        if (std::abs (y - homeY) < 0.02f) y = homeY;
        repaint(); if (onChange) onChange (x, y);
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (! isEnabled()) return; x = homeX; y = homeY; repaint(); if (onChange) onChange (x, y); }
    bool held = false;
};

// ---------------------------------------------------------------- - value +
struct Stepper : juce::Component
{
    String title, shown; std::function<void (int)> onStep;
    explicit Stepper (String t) : title (std::move (t)) { setTitle (title); }
    void set (const String& s) { if (s != shown) { shown = s; repaint(); } }
    void paint (Graphics& g) override
    {
        const float a = isEnabled() ? 1.0f : 0.35f;
        auto r = getLocalBounds().toFloat();
        if (title.isNotEmpty()) write (g, title, r.removeFromTop (17.0f), body (13.5f), muted.withMultipliedAlpha (a));
        r = r.reduced (0.5f);
        g.setColour (raised.withMultipliedAlpha (a)); g.fillRoundedRectangle (r, 6.0f);
        write (g, "-", r.withWidth (40), bold (22.0f), lilac.withMultipliedAlpha (a), juce::Justification::centred);
        write (g, "+", r.withLeft (r.getRight() - 40), bold (22.0f), lilac.withMultipliedAlpha (a), juce::Justification::centred);
        write (g, shown, r.reduced (40, 0), bold (15.0f), text.withMultipliedAlpha (a), juce::Justification::centred);
    }
    void mouseDown (const juce::MouseEvent& e) override   // hit columns are the painted 40px columns, below the title
    {
        if (! onStep || ! isEnabled()) return;
        if (title.isNotEmpty() && e.y < 17) return;
        if (e.x < 40) onStep (-1);
        else if (e.x > getWidth() - 40) onStep (1);
    }
};

// ---------------------------------------------------------------- star, lit when the groove is a favorite
struct StarButton : Button
{
    StarButton() : Button ("Star") { setTitle ("Star groove as favourite"); }
    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.75f);
        g.setColour (raised.brighter (down ? 0.25f : 0.0f)); g.fillRoundedRectangle (r, 6); g.setColour (on ? amber : line); g.drawRoundedRectangle (r, 6, 1);
        juce::Path p; p.addStar (r.getCentre(), 5, 4.6f, 10.5f, 0.0f);
        g.setColour (on ? amber : muted); if (on) g.fillPath (p); else g.strokePath (p, juce::PathStrokeType (1.6f));
    }
};

// ---------------------------------------------------------------- loudness trim: a line with a centre
struct TrimBar : juce::Component
{
    int value = 0, range = 10; String label; std::function<void (int)> onChange;
    TrimBar() { setTitle ("Loudness"); }
    void set (int v, const String& l) { if (v != value || l != label) { value = v; label = l; repaint(); } }
    Rectangle<float> track() const { return getLocalBounds().toFloat().withTrimmedLeft (96).withTrimmedRight (46); }
    void paint (Graphics& g) override
    {
        const float a = isEnabled() ? 1.0f : 0.35f;
        auto r = getLocalBounds().toFloat(); g.setColour (raised.withMultipliedAlpha (a)); g.fillRoundedRectangle (r, 6);
        write (g, "Loudness", r.withWidth (88).withTrimmedLeft (12), body (14.5f), muted.withMultipliedAlpha (a));
        const auto t = track(); const float y = t.getCentreY(), mid = t.getCentreX(), x = mid + t.getWidth() * 0.5f * (float) value / (float) range;
        g.setColour (line.withMultipliedAlpha (a)); g.fillRoundedRectangle (t.withSizeKeepingCentre (t.getWidth(), 5), 2.5f); g.setColour (muted.withMultipliedAlpha (a)); g.fillRect (mid - 0.75f, y - 7, 1.5f, 14.0f);
        g.setColour (purple.withMultipliedAlpha (a)); g.fillRoundedRectangle (juce::jmin (x, mid), y - 2.5f, std::abs (x - mid), 5, 2.5f);
        g.setColour (text.withMultipliedAlpha (a)); g.fillEllipse (Rectangle<float> (18, 18).withCentre ({ x, y }));
        write (g, value > 0 ? "+" + String (value) : String (value), r.withLeft (r.getRight() - 40), bold (15.0f), text.withMultipliedAlpha (a), juce::Justification::centred);
    }
    void mouseDown (const juce::MouseEvent& e) override { if (isEnabled()) mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! isEnabled()) return;
        const auto t = track(); const int v = juce::jlimit (-range, range, juce::roundToInt ((e.position.x - t.getCentreX()) / (t.getWidth() * 0.5f) * (float) range));
        if (v != value) { value = v; repaint(); if (onChange) onChange (v); }
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (! isEnabled()) return; value = 0; repaint(); if (onChange) onChange (0); }
};

// ---------------------------------------------------------------- scrolling list of saved things
struct PresetList : juce::Component
{
    juce::StringArray items; int index = -1, fixed = 0; String active, empty; float scroll = 0, startScroll = 0; bool dragged = false;
    std::function<void()> onSelect, onOpen;
    static constexpr float rowH = 34.0f;
    void set (const juce::StringArray& all, const String& loaded)
    {
        const auto was = chosen(); items = all; active = loaded;
        index = items.indexOf (was.isNotEmpty() ? was : loaded, true); if (index < 0) index = items.indexOf (loaded, true);
        clamp(); repaint();
    }
    String chosen() const { return juce::isPositiveAndBelow (index, items.size()) ? items[index] : String(); }
    void clamp() { scroll = juce::jlimit (0.0f, juce::jmax (0.0f, rowH * (float) items.size() - (float) getHeight() + 6.0f), scroll); }
    void resized() override { clamp(); }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); g.setColour (ink); g.fillRoundedRectangle (r, 7);
        if (items.isEmpty()) { g.setColour (muted); g.setFont (body (15.0f)); g.drawFittedText (empty, r.reduced (18).toNearestInt(), juce::Justification::centred, 4); return; }
        juce::Path clip; clip.addRoundedRectangle (r.reduced (1), 6); g.reduceClipRegion (clip);
        for (int i = 0; i < items.size(); ++i)
        {
            auto c = Rectangle<float> (3, 3 + rowH * (float) i - scroll, r.getWidth() - 6, rowH - 3); if (c.getBottom() < 0 || c.getY() > r.getBottom()) continue;
            const bool on = i == index;
            g.setColour (on ? deep : raised); g.fillRoundedRectangle (c, 5); if (on) { g.setColour (purple); g.drawRoundedRectangle (c.reduced (0.75f), 5, 1.5f); }
            auto t = c.reduced (10, 0);
            if (items[i].equalsIgnoreCase (active)) { g.setColour (purple); g.fillEllipse (Rectangle<float> (7, 7).withCentre ({ t.getRight() - 4, t.getCentreY() })); t.removeFromRight (14); }
            write (g, items[i], t, bold (15.0f), i < fixed ? lilac : text);
        }
        const float all = rowH * (float) items.size();
        if (all > r.getHeight()) { const float h = r.getHeight() * r.getHeight() / all; g.setColour (muted.withAlpha (0.5f)); g.fillRoundedRectangle (r.getRight() - 5, r.getHeight() * scroll / all, 3, h, 1.5f); }
    }
    void mouseDown (const juce::MouseEvent&) override { startScroll = scroll; dragged = false; }
    void mouseDrag (const juce::MouseEvent& e) override { if (std::abs (e.getDistanceFromDragStartY()) > 7) dragged = true; if (dragged) { scroll = startScroll - (float) e.getDistanceFromDragStartY(); clamp(); repaint(); } }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { scroll -= w.deltaY * 120.0f; clamp(); repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { if (dragged) return; const int i = (int) ((e.position.y - 3 + scroll) / rowH); if (juce::isPositiveAndBelow (i, items.size())) { index = i; repaint(); if (onSelect) onSelect(); } }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (index >= 0 && onOpen) onOpen(); }
};
} // namespace ui
