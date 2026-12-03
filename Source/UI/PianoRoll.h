#pragma once
#include "Widgets.h"

struct PRState
{
    double pxPerTick = 0.5;
    int snap = kStepTicks;
    int lastLen = kStepTicks;
    int selected = -1;
    static constexpr int noteH = 14;
};

// Notenfeld
class PRGrid : public Component
{
public:
    PRGrid (App& a, PRState& s) : app (a), st (s) { setWantsKeyboardFocus (true); }

    void paint (Graphics& g) override
    {
        const auto clip = g.getClipBounds();
        const int nh = PRState::noteH;
        const int lenTicks = patLen();

        const int kHi = jlimit (0, 127, 127 - clip.getY() / nh);
        const int kLo = jlimit (0, 127, 127 - clip.getBottom() / nh);
        for (int k = kLo; k <= kHi; ++k)
        {
            const int y = (127 - k) * nh;
            g.setColour (isBlackKey (k) ? col::panel : col::panel2.brighter (0.05f));
            g.fillRect (0, y, getWidth(), nh);
            g.setColour (col::line.withAlpha (k % 12 == 0 ? 0.9f : 0.3f));
            g.fillRect (0, y + nh - 1, getWidth(), 1);
        }

        const int sn = jmax (1, st.snap);
        for (int t = 0; t <= lenTicks; t += sn)
        {
            const float x = (float) (t * st.pxPerTick);
            if (x < clip.getX() - 1 || x > clip.getRight() + 1) continue;
            const bool bar = t % kBarTicks == 0, beat = t % kPPQ == 0;
            if (! bar && ! beat && sn * st.pxPerTick < 6.0) continue;
            g.setColour (bar ? col::line.brighter (0.5f) : (beat ? col::line : col::line.withAlpha (0.35f)));
            g.fillRect (x, (float) clip.getY(), 1.0f, (float) clip.getHeight());
        }
        // Ende des Patterns
        g.setColour (col::hot.withAlpha (0.5f));
        g.fillRect ((float) (lenTicks * st.pxPerTick) - 1.0f, (float) clip.getY(), 2.0f, (float) clip.getHeight());

        if (auto* v = notes())
        {
            auto* ch = app.project.selected();
            const Colour base = ch != nullptr ? ch->colour : col::accent;
            for (int i = 0; i < (int) v->size(); ++i)
            {
                const auto& n = (*v)[(size_t) i];
                auto r = noteRect (n);
                if (! r.intersects (clip)) continue;
                g.setColour (base.withMultipliedBrightness (0.5f + n.vel / 254.0f));
                g.fillRoundedRectangle (r.toFloat().reduced (0.0f, 1.0f), 2.0f);
                g.setColour (i == st.selected ? Colours::white : base.darker (0.4f));
                g.drawRoundedRectangle (r.toFloat().reduced (0.0f, 1.0f), 2.0f, i == st.selected ? 1.6f : 1.0f);
                if (r.getWidth() > 30)
                {
                    g.setColour (col::bg);
                    g.setFont (Font (FontOptions (10.0f)));
                    g.drawText (keyName (n.key), r.reduced (3, 0), Justification::centredLeft, false);
                }
            }
        }

        const double t = app.engine.getPatternLocalTick (curPat());
        if (t >= 0.0)
        {
            g.setColour (col::hot);
            g.fillRect ((float) (t * st.pxPerTick), (float) clip.getY(), 1.5f, (float) clip.getHeight());
        }
    }

    void mouseMove (const MouseEvent& e) override
    {
        const int idx = noteAt (e.getPosition());
        bool edge = false;
        if (idx >= 0)
        {
            auto r = noteRect ((*notes())[(size_t) idx]);
            edge = r.getRight() - e.x <= 6 && r.getWidth() > 10;
        }
        setMouseCursor (edge ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
    }

    void mouseDown (const MouseEvent& e) override
    {
        grabKeyboardFocus();
        if (chId() < 0) return;
        const int idx = noteAt (e.getPosition());

        if (e.mods.isPopupMenu())
        {
            if (idx >= 0)
            {
                app.project.pushUndo();
                app.project.removeNote (curPat(), chId(), idx);
                st.selected = -1;
                changed();
            }
            return;
        }

        const double tick = e.position.x / st.pxPerTick;
        const int key = jlimit (0, 127, 127 - (int) (e.position.y / PRState::noteH));

        app.project.pushUndo();
        if (idx >= 0)
        {
            st.selected = idx;
            const Note n = (*notes())[(size_t) idx];
            const auto r = noteRect (n);
            mode = (r.getRight() - e.x <= 6 && r.getWidth() > 10) ? Resize : Move;
            grabOffset = tick - n.start;
            lastKey = n.key;
            if (mode == Move) app.engine.previewNote (chId(), n.key, n.vel, 160);
        }
        else
        {
            const int len = patLen();
            const int sn = jmax (1, st.snap);
            const int start = (int) std::floor (tick / sn) * sn;
            if (start >= len) return;
            Note n { start, jmin (st.lastLen, len - start), key, 100 };
            st.selected = app.project.addNote (curPat(), chId(), n);
            mode = Resize;
            grabOffset = 0.0;
            lastKey = key;
            app.engine.previewNote (chId(), key, 100, 160);
        }
        changed();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (st.selected < 0 || mode == None || chId() < 0) return;
        const double tick = e.position.x / st.pxPerTick;
        const int len = patLen();
        const int sn = jmax (1, st.snap);

        if (mode == Move)
        {
            const int ns = jlimit (0, len - 1, (int) std::lround ((tick - grabOffset) / sn) * sn);
            const int nk = jlimit (0, 127, 127 - (int) (e.position.y / PRState::noteH));
            app.project.editNote (curPat(), chId(), st.selected, [&] (Note& n)
            {
                n.start = ns;
                n.key = nk;
                n.length = jmax (1, jmin (n.length, len - ns));
            });
            if (nk != lastKey)
            {
                lastKey = nk;
                app.engine.previewNote (chId(), nk, 100, 120);
            }
        }
        else
        {
            app.project.editNote (curPat(), chId(), st.selected, [&] (Note& n)
            {
                int end = (int) std::lround (tick / sn) * sn;
                end = jlimit (n.start + sn, jmax (n.start + 1, len), end);
                n.length = jmax (1, end - n.start);
            });
        }
        changed();
    }

    void mouseUp (const MouseEvent&) override
    {
        if (st.selected >= 0 && notes() != nullptr && st.selected < (int) notes()->size())
            st.lastLen = (*notes())[(size_t) st.selected].length;
        mode = None;
    }

    bool keyPressed (const KeyPress& k) override
    {
        if ((k == KeyPress::deleteKey || k == KeyPress::backspaceKey) && st.selected >= 0 && chId() >= 0)
        {
            app.project.pushUndo();
            app.project.removeNote (curPat(), chId(), st.selected);
            st.selected = -1;
            changed();
            return true;
        }
        return false;
    }

    int patLen() const
    {
        const int p = curPat();
        if (! isPositiveAndBelow (p, (int) app.project.patterns.size())) return kBarTicks;
        return app.project.patterns[(size_t) p]->lengthTicks();
    }

private:
    enum Mode { None, Move, Resize };

    int curPat() const { return app.project.currentPattern.load(); }
    int chId() const { return app.project.selectedChannel; }
    const std::vector<Note>* notes() const { return app.project.notesFor (curPat(), chId()); }
    void changed() { repaint(); app.project.notifyContent(); }

    Rectangle<int> noteRect (const Note& n) const
    {
        return { (int) (n.start * st.pxPerTick), (127 - n.key) * PRState::noteH,
                 jmax (3, (int) (n.length * st.pxPerTick)), PRState::noteH };
    }

    int noteAt (Point<int> p) const
    {
        if (auto* v = notes())
            for (int i = (int) v->size() - 1; i >= 0; --i)
                if (noteRect ((*v)[(size_t) i]).contains (p)) return i;
        return -1;
    }

    App& app;
    PRState& st;
    Mode mode = None;
    double grabOffset = 0.0;
    int lastKey = 60;
};

// Klaviatur links
class PRKeys : public Component
{
public:
    PRKeys (App& a) : app (a) {}
    int yOff = 0;

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        const int nh = PRState::noteH;
        for (int k = 127; k >= 0; --k)
        {
            const int y = (127 - k) * nh - yOff;
            if (y > getHeight() || y + nh < 0) continue;
            const bool blk = isBlackKey (k);
            g.setColour (blk ? Colour (0xff15171a) : Colour (0xffd9dee3));
            g.fillRect (0, y, blk ? getWidth() - 12 : getWidth(), nh - 1);
            if (blk) { g.setColour (Colour (0xffd9dee3)); g.fillRect (getWidth() - 12, y, 12, nh - 1); }
            if (k % 12 == 0)
            {
                g.setColour (col::bg);
                g.setFont (Font (FontOptions (10.0f, Font::bold)));
                g.drawText (keyName (k), getWidth() - 30, y, 28, nh, Justification::centredRight);
            }
        }
    }

    void mouseDown (const MouseEvent& e) override { play (keyAt (e)); }
    void mouseDrag (const MouseEvent& e) override { const int k = keyAt (e); if (k != held) play (k); }
    void mouseUp (const MouseEvent&) override { release(); }

private:
    int keyAt (const MouseEvent& e) const { return jlimit (0, 127, 127 - (e.y + yOff) / PRState::noteH); }
    void play (int k)
    {
        release();
        held = k;
        if (app.project.selectedChannel >= 0)
            app.engine.sendLive (app.project.selectedChannel, MidiMessage::noteOn (1, k, (uint8) 100));
    }
    void release()
    {
        if (held >= 0 && app.project.selectedChannel >= 0)
            app.engine.sendLive (app.project.selectedChannel, MidiMessage::noteOff (1, held));
        held = -1;
    }
    App& app;
    int held = -1;
};

// Lineal oben
class PRRuler : public Component
{
public:
    PRRuler (App& a, PRState& s) : app (a), st (s) {}
    int xOff = 0;

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel2);
        const int p = app.project.currentPattern.load();
        const int len = isPositiveAndBelow (p, (int) app.project.patterns.size())
                            ? app.project.patterns[(size_t) p]->lengthTicks() : kBarTicks;
        g.setFont (Font (FontOptions (10.5f)));
        for (int t = 0; t <= len; t += kPPQ)
        {
            const float x = (float) (t * st.pxPerTick) - (float) xOff;
            if (x < -40 || x > getWidth()) continue;
            const bool bar = t % kBarTicks == 0;
            g.setColour (bar ? col::text : col::line);
            g.fillRect (x, bar ? 2.0f : (float) getHeight() - 6.0f, 1.0f, bar ? (float) getHeight() - 2.0f : 5.0f);
            if (bar)
            {
                g.setColour (col::text);
                g.drawText (String (t / kBarTicks + 1), (int) x + 3, 0, 40, getHeight(), Justification::centredLeft);
            }
        }
        const double t = app.engine.getPatternLocalTick (p);
        if (t >= 0.0)
        {
            g.setColour (col::hot);
            const float x = (float) (t * st.pxPerTick) - (float) xOff;
            g.fillRect (x - 4.0f, (float) getHeight() - 4.0f, 8.0f, 4.0f);
        }
    }

private:
    App& app;
    PRState& st;
};

// Velocity-Spur unten
class PRVelocity : public Component
{
public:
    PRVelocity (App& a, PRState& s) : app (a), st (s) {}
    int xOff = 0;

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        g.setColour (col::line);
        g.fillRect (0, 0, getWidth(), 1);
        auto* v = app.project.notesFor (app.project.currentPattern.load(), app.project.selectedChannel);
        auto* ch = app.project.selected();
        if (v == nullptr) return;
        const Colour base = ch != nullptr ? ch->colour : col::accent;
        for (int i = 0; i < (int) v->size(); ++i)
        {
            const auto& n = (*v)[(size_t) i];
            const int x = (int) (n.start * st.pxPerTick) - xOff;
            if (x < -6 || x > getWidth()) continue;
            const int h = (int) ((getHeight() - 6) * n.vel / 127.0f);
            g.setColour (i == st.selected ? Colours::white : base);
            g.fillRect (x, getHeight() - h, 4, h);
        }
    }

    void mouseDown (const MouseEvent& e) override { pick (e); }
    void mouseDrag (const MouseEvent& e) override { setVel (e); }

private:
    void pick (const MouseEvent& e)
    {
        auto* v = app.project.notesFor (app.project.currentPattern.load(), app.project.selectedChannel);
        target = -1;
        if (v == nullptr) return;
        app.project.pushUndo();
        int best = 10;
        for (int i = 0; i < (int) v->size(); ++i)
        {
            const int x = (int) ((*v)[(size_t) i].start * st.pxPerTick) - xOff;
            const int d = std::abs (x + 2 - e.x);
            if (d < best) { best = d; target = i; }
        }
        setVel (e);
    }

    void setVel (const MouseEvent& e)
    {
        if (target < 0) return;
        const int vel = jlimit (1, 127, (int) std::lround (127.0f * (getHeight() - e.y) / (float) (getHeight() - 6)));
        app.project.editNote (app.project.currentPattern.load(), app.project.selectedChannel, target,
                              [vel] (Note& n) { n.vel = vel; });
        repaint();
        app.project.notifyContent();
    }

    App& app;
    PRState& st;
    int target = -1;
};

class PianoRoll : public Component, private ChangeListener, private Timer
{
public:
    explicit PianoRoll (App& a)
        : app (a), grid (a, st), keys (a), ruler (a, st), velocity (a, st),
          zoomOut ("zo", IconButton::Minus), zoomIn ("zi", IconButton::Plus)
    {
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&grid, false);
        viewport.setScrollBarsShown (true, true);
        viewport.onScroll = [this] (int x, int y)
        {
            ruler.xOff = x; velocity.xOff = x; keys.yOff = y;
            ruler.repaint(); velocity.repaint(); keys.repaint();
        };
        addAndMakeVisible (keys);
        addAndMakeVisible (ruler);
        addAndMakeVisible (velocity);

        addAndMakeVisible (title);
        title.setFont (Font (FontOptions (12.0f, Font::bold)));
        title.setColour (Label::textColourId, col::dim);

        addAndMakeVisible (snapBox);
        const char* snapNames[] = { "Takt", "1/2 Takt", "1/4", "1/8", "1/16", "1/32", "Frei" };
        const int snapVals[]    = { 384, 192, 96, 48, 24, 12, 1 };
        for (int i = 0; i < 7; ++i) snapBox.addItem (String ("Snap: ") + snapNames[i], i + 1);
        snapBox.setSelectedId (5, dontSendNotification);
        snapBox.onChange = [this, snapVals] { st.snap = snapVals[jlimit (0, 6, snapBox.getSelectedId() - 1)]; grid.repaint(); };

        addAndMakeVisible (lenBox);
        for (int i = 0; i < 6; ++i) lenBox.addItem (String (kLens[i]) + (kLens[i] == 1 ? " Takt" : " Takte"), i + 1);
        lenBox.onChange = [this]
        {
            if (updating) return;
            app.project.setPatternLength (app.project.currentPattern.load(), kLens[jlimit (0, 5, lenBox.getSelectedId() - 1)]);
            app.project.notifyStructure();
        };

        addAndMakeVisible (zoomOut);
        addAndMakeVisible (zoomIn);
        zoomOut.onClick = [this] { st.pxPerTick = jmax (0.15, st.pxPerTick / 1.25); resized(); };
        zoomIn.onClick  = [this] { st.pxPerTick = jmin (2.5, st.pxPerTick * 1.25); resized(); };

        app.project.addChangeListener (this);
        app.project.structure.addChangeListener (this);
        startTimerHz (30);
        syncHeader();
    }

    ~PianoRoll() override
    {
        app.project.removeChangeListener (this);
        app.project.structure.removeChangeListener (this);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        g.setColour (col::line);
        g.fillRect (0, headerH - 1, getWidth(), 1);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto h = r.removeFromTop (headerH).reduced (4, 3);
        zoomIn.setBounds (h.removeFromRight (26));
        h.removeFromRight (2);
        zoomOut.setBounds (h.removeFromRight (26));
        h.removeFromRight (8);
        lenBox.setBounds (h.removeFromRight (100));
        h.removeFromRight (4);
        snapBox.setBounds (h.removeFromRight (110));
        title.setBounds (h);

        auto rulerRow = r.removeFromTop (rulerH);
        rulerRow.removeFromLeft (keysW);
        ruler.setBounds (rulerRow);

        auto velRow = r.removeFromBottom (velH);
        velRow.removeFromLeft (keysW);
        velocity.setBounds (velRow);

        keys.setBounds (r.removeFromLeft (keysW));
        viewport.setBounds (r);
        updateGridSize();

        if (! scrolled && viewport.getHeight() > 0)
        {
            scrolled = true;
            scrollToNotes();
        }
    }

private:
    static constexpr int headerH = 28, rulerH = 18, keysW = 56, velH = 56;
    static constexpr int kLens[6] = { 1, 2, 3, 4, 8, 16 };

    void timerCallback() override
    {
        const double p = app.engine.getPositionTicks();
        if (app.engine.isPlaying() || p != lastPos)
        {
            lastPos = p;
            grid.repaint();
            ruler.repaint();
        }
    }

    // Zeigt beim Kanal-/Pattern-Wechsel automatisch den Tonhoehenbereich der Noten
    void scrollToNotes()
    {
        int lo = 127, hi = 0;
        if (auto* v = app.project.notesFor (app.project.currentPattern.load(), app.project.selectedChannel))
            for (auto& n : *v) { lo = jmin (lo, n.key); hi = jmax (hi, n.key); }
        const int centre = lo > hi ? 60 : (lo + hi) / 2;
        const int y = (127 - centre) * PRState::noteH - viewport.getMaximumVisibleHeight() / 2;
        viewport.setViewPosition (viewport.getViewPositionX(), jmax (0, y));
    }

    void changeListenerCallback (ChangeBroadcaster*) override
    {
        if (scrolled && (app.project.selectedChannel != lastChan || app.project.currentPattern.load() != lastPat))
        {
            lastChan = app.project.selectedChannel;
            lastPat = app.project.currentPattern.load();
            scrollToNotes();
        }
        syncHeader();
        updateGridSize();
        grid.repaint(); keys.repaint(); ruler.repaint(); velocity.repaint();
    }

    void updateGridSize()
    {
        const int w = jmax (viewport.getMaximumVisibleWidth(), (int) (grid.patLen() * st.pxPerTick) + 40);
        grid.setSize (w, 128 * PRState::noteH);
    }

    void syncHeader()
    {
        const int p = app.project.currentPattern.load();
        String pn = isPositiveAndBelow (p, (int) app.project.patterns.size()) ? app.project.patterns[(size_t) p]->name : String();
        auto* ch = app.project.selected();
        title.setText ("PIANO ROLL  -  " + (ch != nullptr ? ch->name : String ("(kein Kanal)")) + "  -  " + pn,
                       dontSendNotification);
        if (isPositiveAndBelow (p, (int) app.project.patterns.size()))
        {
            const int bars = app.project.patterns[(size_t) p]->lengthBars;
            updating = true;
            for (int i = 0; i < 6; ++i)
                if (kLens[i] == bars) lenBox.setSelectedId (i + 1, dontSendNotification);
            updating = false;
        }
    }

    App& app;
    PRState st;
    PRGrid grid;
    PRKeys keys;
    PRRuler ruler;
    PRVelocity velocity;
    SyncViewport viewport;
    Label title;
    ComboBox snapBox, lenBox;
    IconButton zoomOut, zoomIn;
    bool scrolled = false, updating = false;
    int lastChan = -2, lastPat = -2;
    double lastPos = -1.0;
};
