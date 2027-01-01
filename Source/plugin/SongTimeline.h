#pragma once
#include "Processor.h"
#include "Widgets.h"

namespace ui
{
class SongTimeline : public juce::Component
{
public:
    explicit SongTimeline (DrmrProcessor& processor) : proc (processor)
    {
        setTitle ("Song timeline");
        for (auto* button : { &minus, &plus, &fit }) addAndMakeVisible (button);
        minus.setTitle ("Zoom out");
        plus.setTitle ("Zoom in");
        minus.onTap = [this] { zoom (0.5f, focus()); };
        plus.onTap = [this] { zoom (2.0f, focus()); };
        fit.onTap = [this] { showAll(); };
    }

    std::function<void (int)> select, seek;
    std::function<void (int, int)> reorder, resizeSection;
    void showAll()
    {
        if (lane.getWidth() > 0) scale = fitScale();
        scroll (0);
    }
    int snap() const
    {
        switch (proc.gridMeter())
        {
            case 3: return 8;
            case 6: return 4;
            case 12: return 2;
            default: return 6;
        }
    }
    int stepUnits() const { return proc.gridMeter() >= 6 ? snap() : snap() / 2; }
    String beatCount (int units) const
    {
        const int step = snap();
        const int decimals = units % step == 0 ? 0 : (2 * units) % step == 0 ? 1 : 2;
        return String ((float) units / (float) step, decimals);
    }
    String duration (int units) const
    {
        const int n = units / 24;
        String label = n == 0 ? String() : String (n) + (n == 1 ? " bar" : " bars");
        if (units % 24)
        {
            if (n) label += " + ";
            label += beatCount (units % 24);
            label += proc.gridMeter() >= 6 ? " eighth" : " beat";
            if (units % 24 != snap()) label += "s";
        }
        return label;
    }
    void refresh (int index, bool reveal)
    {
        selected = index;
        if (count() == 0) scale = 4;
        if (reveal && valid (index))
        {
            const float a = start (index), b = start (index + 1);
            if (a < offset || b > offset + span())
                offset = juce::jmax (a - 0.25f * span(), juce::jmin (a, b - span()));
        }
        scroll (offset);
    }
    void tick (double beat)
    {
        if (beat == position) return;
        const double previous = position;
        position = beat;
        if (beat >= 0 && mode == idle)
        {
            const float here = (float) beat * 6;
            if ((previous < 0 || std::abs (beat - previous) >= 1.0) && (here < offset || here >= offset + span()))
                scroll (here - span() * 0.1f);
            else if (here >= offset + span() && (float) previous * 6 <= offset + span())
                scroll (here - span() * 0.1f);
        }
        repaint();
    }

private:
    DrmrProcessor& proc;
    Button minus { "-" }, plus { "+" }, fit { "Fit" };
    Rectangle<float> lane, track;
    int selected = 0, source = -1, target = -1, original = 0, draft = 0;
    enum Mode { idle, pan, resizeEdge, reorderBody } mode = idle;
    bool dragging = false;
    float offset = 0, scale = 4, origin = 0, pointer = 0;
    double position = -1;

    const drm::Song& song() const { return proc.song(); }
    int count() const { return (int) song().sections.size(); }
    bool valid (int i) const { return juce::isPositiveAndBelow (i, count()); }
    const drm::Section& part (int i) const { return song().sections[(size_t) i]; }
    float start (int i) const { return (float) song().startBeat (i) * 6; }
    float total() const { return (float) song().units(); }
    float span() const { return lane.getWidth() / scale; }
    float fitScale() const { return lane.getWidth() / juce::jmax (24.0f, total()); }
    float x (float units) const { return lane.getX() + (units - offset) * scale; }
    float unitAt (float px) const { return offset + (px - lane.getX()) / scale; }
    float focus() const
    {
        const float mid = valid (selected) ? x ((start (selected) + start (selected + 1)) * 0.5f) : -1;
        return lane.contains (mid, lane.getCentreY()) ? mid : lane.getCentreX();
    }
    void scroll (float first)
    {
        const float extra = mode == resizeEdge ? (float) juce::jmax (0, draft - original) : 0;
        offset = juce::jlimit (0.0f, juce::jmax (0.0f, total() + extra - span()), first);
        minus.setEnabled (scale > fitScale());
        plus.setEnabled (scale < 48);
        repaint();
    }
    void zoom (float factor, float anchor)
    {
        const float fixed = unitAt (anchor);
        scale = juce::jlimit (juce::jmin (48.0f, fitScale()), 48.0f, scale * factor);
        scroll (fixed - (anchor - lane.getX()) / scale);
    }
    void resized() override
    {
        const bool fitted = scale == fitScale();
        auto r = getLocalBounds().reduced (2, 0);
        auto row = r.removeFromBottom (36);
        plus.setBounds (row.removeFromRight (44));
        fit.setBounds (row.removeFromRight (56));
        minus.setBounds (row.removeFromRight (44));
        track = row.reduced (10, 0).toFloat();
        lane = r.reduced (15, 0).withTrimmedTop (30).withTrimmedBottom (4).toFloat();
        if (fitted && lane.getWidth() > 0) scale = fitScale();
        scroll (offset);
    }
    Rectangle<float> thumb() const
    {
        const float width = track.getWidth() * juce::jmin (1.0f, span() / juce::jmax (1.0f, total()));
        const float w = juce::jmin (track.getWidth(), juce::jmax (40.0f, width));
        const float fraction = offset / juce::jmax (1.0f, total() - span());
        return track.withWidth (w).translated (fraction * (track.getWidth() - w), 0).reduced (0, 12);
    }
    void ruler (Graphics& g)
    {
        const int step = snap();
        const int every = juce::jmax (1, (int) std::ceil (40 / (24 * scale)));
        const int first = (int) (offset / 24);
        const int last = (int) ((offset + span()) / 24);
        for (int bar = first; bar <= last; ++bar)
        {
            const float left = x ((float) bar * 24);
            if (bar % every == 0)
                write (g, String (song().startBar + bar), { left, 0, 42, 18 }, bold (14), muted);
            for (int u = 0; u < 24; u += step)
            {
                const float px = left + (float) u * scale;
                const bool major = u == 0;
                if (px < lane.getX() || px > lane.getRight() || (! major && scale * (float) step < 5)) continue;
                g.setColour (major ? muted : dim);
                g.fillRect (px, major ? 18.0f : 23.0f, 1.0f, major ? 10.0f : 5.0f);
                g.setColour (text.withAlpha (major ? 0.14f : 0.05f));
                g.fillRect (px, lane.getY(), 1.0f, lane.getHeight());
                if (! major && scale * (float) step >= 36)
                    write (g, String (1 + u / step), { px, 1, 24, 18 }, body (12), dim);
            }
        }
    }
    void drawPart (Graphics& g, int index, float left, float right, int units)
    {
        using drm::Region;
        const auto& section = part (index);
        const bool fill = section.region == Region::FillOnly;
        const bool quiet = section.region == Region::Silence;
        auto block = lane.withX (left).withWidth (right - left);
        if (! block.intersects (lane)) return;
        Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (block.getIntersection (lane).toNearestInt());
        const bool active = index == selected;
        const auto accent = fill ? lilac : (quiet ? muted : purple);
        g.setColour (quiet || fill ? raised : active ? deep : deep.withAlpha (0.56f));
        g.fillRect (block);
        const float hit = fill ? right - scale * (float) juce::jmin (units, section.fillUnits) : right;
        if (quiet || fill)
        {
            g.setColour (dim.withAlpha (0.34f));
            const float top = block.getY(), bottom = block.getBottom();
            const float h = juce::jmin (32.0f, block.getHeight() * 0.35f);
            for (float px = juce::jmax (left, lane.getX()) - h; px < juce::jmin (hit, lane.getRight()); px += 9)
                g.drawLine (px, bottom, juce::jmin (px + h, hit), bottom - juce::jmin (h, hit - px));
            if (fill)
            {
                g.setColour (purple);
                g.fillRect (block.withLeft (hit));
                g.setColour (ink.withAlpha (0.5f));
                for (float px = hit + 4; px < right; px += 6)
                    g.fillRect (px, bottom - h, 2.0f, h);
                if (right - hit >= 28)
                {
                    if (hit - left > 62)
                        write (g, "Silence", { left + 7, top, hit - left - 12, 24 }, body (14), muted);
                    write (g, "Fill", { hit, top, right - hit, 24 }, bold (14), ink, juce::Justification::centred);
                }
                else if (right - left >= 28)
                {
                    auto tag = block.withHeight (24);
                    g.setColour (deep);
                    g.fillRect (tag);
                    write (g, "Fill", tag, bold (14), lilac, juce::Justification::centred);
                }
            }
        }
        if (! fill && block.getWidth() >= 30)
        {
            const auto& slot = proc.slot (section.slot);
            const bool narrow = block.getWidth() < 74;
            auto label = block.reduced (narrow ? 3.0f : 9.0f, 5).getIntersection (lane);
            const auto name = quiet ? String ("Silence") : String::fromUTF8 (slot.name.c_str());
            g.setColour (text);
            g.setFont (bold (narrow ? 14.0f : 17.0f));
            g.drawFittedText (name, label.removeFromTop (narrow ? 40 : 22).toNearestInt(), juce::Justification::topLeft, narrow ? 2 : 1, 0.73f);
            if (label.getHeight() > 26 && label.getWidth() >= 36)
                write (g, duration (units), label.removeFromTop (20), body (14), lilac);
            if (! quiet)
            {
                const float energy = juce::jlimit (0.08f, 1.0f, slot.intensity + (float) section.energy * 0.01f);
                const float h = juce::jmin (70.0f, label.getHeight()) * energy;
                g.setColour (purple.withAlpha (0.65f));
                g.fillRect (block.withTop (block.getBottom() - h));
            }
        }
        g.setColour (active ? lilac : accent);
        g.fillRect (block.withHeight (active ? 4.0f : 2.0f));
        g.setColour (ink);
        g.fillRect (block.withWidth (1.5f));
        if (active) { g.setColour (lilac); g.drawRect (block, 2.0f); }
    }
    void paint (Graphics& g) override
    {
        g.setColour (ink);
        g.fillRoundedRectangle (lane.expanded (14, 0), 5);
        g.fillRoundedRectangle (track.reduced (0, 14), 4);
        g.setColour (span() >= total() ? line : muted);
        g.fillRoundedRectangle (thumb(), 6);
        if (! count())
        {
            write (g, "Tap a slot above or choose Suggest to start a song.", lane, body (17), muted, juce::Justification::centred);
            return;
        }
        const bool trimming = mode == resizeEdge && valid (source);
        float cursor = 0;
        for (int i = 0; i < count(); ++i)
        {
            const int units = trimming && i == source ? draft : part (i).units();
            drawPart (g, i, x (cursor), x (cursor + (float) units), units);
            cursor += (float) units;
        }
        if (song().ending != drm::Ending::None && x (cursor) < lane.getRight())
            write (g, "End", lane.withX (x (cursor)).withWidth (24 * scale), bold (13), muted, juce::Justification::centred);
        ruler (g);
        for (int i = 0; i < count(); ++i)
        {
            const float px = x (start (i + 1) + (trimming && i >= source ? (float) (draft - original) : 0.0f));
            if (px < lane.getX() || px > lane.getRight()) continue;
            const bool hot = trimming && i == source;
            g.setColour (hot ? amber : i == selected ? lilac : muted);
            g.fillRect (px - 1, lane.getY(), 2.0f, lane.getHeight());
            auto grip = Rectangle<float> (14, 30).withCentre ({ px, lane.getCentreY() });
            g.fillRoundedRectangle (grip, 4);
            g.setColour (ink);
            for (float d : { -2.0f, 2.0f }) g.fillRect (px + d - 0.7f, grip.getY() + 7, 1.4f, 16.0f);
        }
        if (position >= 0)
        {
            const float px = x ((float) position * 6);
            if (px >= lane.getX() && px <= lane.getRight())
            {
                g.setColour (amber);
                g.fillRect (px - 1, 19.0f, 2.0f, lane.getBottom() - 19);
                g.fillRoundedRectangle (px - 5, 18, 10, 8, 2);
            }
        }
        if (dragging && (trimming || (mode == reorderBody && target >= 0 && target <= count())) && valid (source))
        {
            g.setColour (amber);
            if (! trimming) g.fillRect (x (start (target)) - 2, lane.getY(), 4.0f, lane.getHeight());
            const auto tag = Rectangle<float> (154, 26).withCentre ({ juce::jlimit (82.0f, (float) getWidth() - 82, pointer), 14 });
            g.fillRoundedRectangle (tag, 5);
            write (g, trimming ? duration (draft) : "Move to position " + String (target > source ? target : target + 1), tag, bold (14), ink, juce::Justification::centred);
        }
    }
    int edge (juce::Point<float> point) const
    {
        float distance = 15;
        int found = -1;
        if (std::abs (point.y - lane.getCentreY()) > 21) return found;
        for (int i = 0; i < count(); ++i)
        {
            const float diff = std::abs (point.x - x (start (i + 1)));
            if (diff < distance) { found = i; distance = diff; }
        }
        return found;
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (edge (e.position) >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        mode = idle;
        target = -1;
        dragging = false;
        origin = offset;
        if (track.contains (e.position))
        {
            mode = pan;
            if (! thumb().expanded (0, 12).contains (e.position))
                scroll ((e.position.x - track.getX()) / track.getWidth() * total() - span() / 2);
            origin = offset;
            return;
        }
        source = edge (e.position);
        if (source >= 0)
        {
            mode = resizeEdge;
            original = draft = part (source).units();
            return;
        }
        const float unit = unitAt (e.position.x);
        if (unit < 0) return;
        for (int i = 0; i < count(); ++i)
            if (unit < start (i + 1))
            {
                if (e.position.y < lane.getY()) { select (i); seek (i); return; }
                mode = reorderBody;
                source = i;
                return;
            }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (mode == idle || (! dragging && e.getDistanceFromDragStart() < 5)) return;
        dragging = true;
        const float dx = (float) e.getDistanceFromDragStartX();
        if (mode == pan)
        {
            scroll (origin + dx * (total() - span()) / juce::jmax (1.0f, track.getWidth() - thumb().getWidth()));
            return;
        }
        if (! valid (source)) return;
        pointer = e.position.x;
        if (pointer < lane.getX() + 8) scroll (offset - 12 / scale);
        if (pointer > lane.getRight() - 8) scroll (offset + 12 / scale);
        if (mode == resizeEdge)
        {
            const float desired = (float) original + dx / scale + offset - origin;
            draft = juce::jlimit (snap(), 24 * drm::Song::kMaxBars, juce::roundToInt (desired / (float) snap()) * snap());
        }
        else
        {
            target = 0;
            while (target < count() && pointer > x ((start (target) + start (target + 1)) / 2)) ++target;
        }
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        const auto action = mode;
        const bool moved = dragging;
        dragging = false;
        mode = idle;
        if (action != idle && action != pan && valid (source))
        {
            if (moved && action == reorderBody && target >= 0 && target <= count()) reorder (source, target);
            else
            {
                select (source);
                if (moved && action == resizeEdge && draft != original) resizeSection (source, draft);
                if (! moved) seek (source);
            }
        }
        source = target = -1;
        scroll (offset);
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.mods.isCommandDown() || e.mods.isCtrlDown()) zoom (std::pow (2.0f, wheel.deltaY), e.position.x);
        else scroll (offset - (wheel.deltaX != 0 ? wheel.deltaX : wheel.deltaY) * span());
    }
};
}
