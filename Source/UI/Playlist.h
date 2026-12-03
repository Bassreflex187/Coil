#pragma once
#include "Widgets.h"

struct PLState
{
    double barPx = 56.0;
    static constexpr int trackH = 36;
    static constexpr int headW = 84;
};

class PlaylistGrid : public Component
{
public:
    PlaylistGrid (App& a, PLState& s) : app (a), st (s) {}

    void paint (Graphics& g) override
    {
        const auto clip = g.getClipBounds();
        const int th = PLState::trackH;

        for (int t = 0; t < kPlaylistTracks; ++t)
        {
            g.setColour (t % 2 == 0 ? col::panel2 : col::panel2.darker (0.15f));
            g.fillRect (0, t * th, getWidth(), th);
        }
        for (int b = 0; b <= kPlaylistBars; ++b)
        {
            const float x = (float) (b * st.barPx);
            if (x < clip.getX() - 1 || x > clip.getRight() + 1) continue;
            g.setColour (b % 4 == 0 ? col::line.brighter (0.4f) : col::line.withAlpha (0.6f));
            g.fillRect (x, 0.0f, 1.0f, (float) getHeight());
        }

        for (auto& c : app.project.clips)
        {
            if (! isPositiveAndBelow (c.pattern, (int) app.project.patterns.size())) continue;
            auto& pat = *app.project.patterns[(size_t) c.pattern];
            auto r = clipRect (c).reduced (1, 2).toFloat();
            if (! r.toNearestInt().intersects (clip)) continue;
            const Colour pc = patternColour (c.pattern);
            g.setColour (pc.darker (0.5f));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (pc);
            g.drawRoundedRectangle (r, 4.0f, 1.2f);

            // Mini-Notenvorschau
            g.setColour (pc.withAlpha (0.9f));
            for (auto& kv : pat.notes)
                for (auto& n : kv.second)
                {
                    const float x = r.getX() + 2.0f + (r.getWidth() - 4.0f) * (float) n.start / (float) pat.lengthTicks();
                    const float w = jmax (1.5f, (r.getWidth() - 4.0f) * (float) n.length / (float) pat.lengthTicks());
                    const float y = r.getY() + 14.0f + (r.getHeight() - 18.0f) * (1.0f - jlimit (0.0f, 1.0f, (n.key - 24) / 72.0f));
                    g.fillRect (x, y, w, 2.0f);
                }
            g.setColour (col::text);
            g.setFont (Font (FontOptions (10.5f, Font::bold)));
            g.drawText (pat.name, r.reduced (4.0f, 0.0f).withHeight (13.0f), Justification::centredLeft, true);
        }

        if (app.project.songMode.load())
        {
            g.setColour (col::hot);
            g.fillRect ((float) (app.engine.getPositionTicks() / kBarTicks * st.barPx), (float) clip.getY(), 1.5f, (float) clip.getHeight());
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        const int track = (int) (e.position.y / PLState::trackH);
        const int bar = (int) (e.position.x / st.barPx);
        const int ci = clipAt (track, bar);

        if (e.mods.isPopupMenu())
        {
            if (ci >= 0) { app.project.pushUndo(); app.project.removeClip (ci); changed(); }
            return;
        }
        if (ci >= 0)
        {
            app.project.pushUndo();
            drag = ci;
            dragOff = bar - app.project.clips[(size_t) ci].startBar;
        }
        else
        {
            const int pat = app.project.currentPattern.load();
            const int len = app.project.patterns[(size_t) pat]->lengthBars;
            if (app.project.clipFits (track, bar, len, -1))
            {
                app.project.pushUndo();
                drag = app.project.addClip ({ track, bar, pat });
                dragOff = 0;
                changed();
            }
        }
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (drag < 0 || drag >= (int) app.project.clips.size()) return;
        const int track = jlimit (0, kPlaylistTracks - 1, (int) (e.position.y / PLState::trackH));
        const int bar = jmax (0, (int) (e.position.x / st.barPx) - dragOff);
        auto c = app.project.clips[(size_t) drag];
        if (c.track == track && c.startBar == bar) return;
        if (app.project.clipFits (track, bar, app.project.clipLengthBars (c), drag))
        {
            app.project.moveClip (drag, track, bar);
            changed();
        }
    }

    void mouseUp (const MouseEvent&) override { drag = -1; }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        const int ci = clipAt ((int) (e.position.y / PLState::trackH), (int) (e.position.x / st.barPx));
        if (ci >= 0)
        {
            app.project.currentPattern = app.project.clips[(size_t) ci].pattern;
            app.project.notifyStructure();
        }
    }

private:
    Rectangle<int> clipRect (const Clip& c) const
    {
        return { (int) (c.startBar * st.barPx), c.track * PLState::trackH,
                 (int) (app.project.clipLengthBars (c) * st.barPx), PLState::trackH };
    }

    int clipAt (int track, int bar) const
    {
        for (int i = (int) app.project.clips.size() - 1; i >= 0; --i)
        {
            auto& c = app.project.clips[(size_t) i];
            if (c.track == track && bar >= c.startBar && bar < c.startBar + app.project.clipLengthBars (c)) return i;
        }
        return -1;
    }

    void changed() { repaint(); app.project.notifyContent(); }

    App& app;
    PLState& st;
    int drag = -1, dragOff = 0;
};

class PlaylistRuler : public Component
{
public:
    PlaylistRuler (App& a, PLState& s) : app (a), st (s) {}
    int xOff = 0;

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel2);
        g.setFont (Font (FontOptions (10.5f)));
        for (int b = 0; b <= kPlaylistBars; ++b)
        {
            const float x = (float) (b * st.barPx) - (float) xOff;
            if (x < -30 || x > getWidth()) continue;
            g.setColour (b % 4 == 0 ? col::text : col::line);
            g.fillRect (x, b % 4 == 0 ? 2.0f : (float) getHeight() - 7.0f, 1.0f, b % 4 == 0 ? (float) getHeight() - 2.0f : 6.0f);
            if (b % 4 == 0)
            {
                g.setColour (col::text);
                g.drawText (String (b + 1), (int) x + 3, 0, 40, getHeight(), Justification::centredLeft);
            }
        }
        if (app.project.songMode.load())
        {
            g.setColour (col::hot);
            const float x = (float) (app.engine.getPositionTicks() / kBarTicks * st.barPx) - (float) xOff;
            g.fillRect (x - 4.0f, (float) getHeight() - 4.0f, 8.0f, 4.0f);
        }
    }

    void mouseDown (const MouseEvent& e) override { seek (e); }
    void mouseDrag (const MouseEvent& e) override { seek (e); }

private:
    void seek (const MouseEvent& e)
    {
        const double bars = (e.x + xOff) / st.barPx;
        const double ticks = std::floor (bars * kBarTicks / kPPQ) * kPPQ;   // auf Beats einrasten
        app.engine.setPositionTicks (jmax (0.0, ticks));
    }
    App& app;
    PLState& st;
};

class PlaylistHeads : public Component
{
public:
    explicit PlaylistHeads (App& a) : app (a) {}
    int yOff = 0;

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        g.setFont (Font (FontOptions (11.5f)));
        for (int t = 0; t < kPlaylistTracks; ++t)
        {
            const int y = t * PLState::trackH - yOff;
            if (y > getHeight() || y + PLState::trackH < 0) continue;
            g.setColour (t % 2 == 0 ? col::panel3 : col::panel2);
            g.fillRect (0, y, getWidth() - 1, PLState::trackH - 1);
            g.setColour (col::dim);
            g.drawText (String ("Spur ") + String (t + 1), 8, y, getWidth() - 10, PLState::trackH, Justification::centredLeft);
        }
    }
private:
    App& app;
};

class Playlist : public Component, private ChangeListener, private Timer
{
public:
    explicit Playlist (App& a)
        : app (a), grid (a, st), ruler (a, st), heads (a),
          zoomOut ("zo", IconButton::Minus), zoomIn ("zi", IconButton::Plus)
    {
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&grid, false);
        viewport.setScrollBarsShown (true, true);
        viewport.onScroll = [this] (int x, int y)
        {
            ruler.xOff = x; heads.yOff = y;
            ruler.repaint(); heads.repaint();
        };
        addAndMakeVisible (ruler);
        addAndMakeVisible (heads);
        addAndMakeVisible (zoomOut);
        addAndMakeVisible (zoomIn);
        zoomOut.onClick = [this] { st.barPx = jmax (14.0, st.barPx / 1.25); resized(); };
        zoomIn.onClick  = [this] { st.barPx = jmin (200.0, st.barPx * 1.25); resized(); };

        app.project.addChangeListener (this);
        startTimerHz (30);
    }

    ~Playlist() override { app.project.removeChangeListener (this); }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        g.setColour (col::dim);
        g.setFont (Font (FontOptions (12.0f, Font::bold)));
        const int p = app.project.currentPattern.load();
        const String pn = isPositiveAndBelow (p, (int) app.project.patterns.size()) ? app.project.patterns[(size_t) p]->name : String();
        g.drawText ("PLAYLIST  -  Pattern: " + pn + "   (Klick = platzieren, Rechtsklick = loeschen, Doppelklick = Pattern waehlen)",
                    10, 0, getWidth() - 90, headerH, Justification::centredLeft, true);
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

        auto rulerRow = r.removeFromTop (rulerH);
        rulerRow.removeFromLeft (PLState::headW);
        ruler.setBounds (rulerRow);
        heads.setBounds (r.removeFromLeft (PLState::headW));
        viewport.setBounds (r);
        grid.setSize (jmax (viewport.getMaximumVisibleWidth(), (int) (kPlaylistBars * st.barPx) + 1),
                      jmax (viewport.getMaximumVisibleHeight(), kPlaylistTracks * PLState::trackH));
    }

private:
    static constexpr int headerH = 28, rulerH = 18;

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
    void changeListenerCallback (ChangeBroadcaster*) override { repaint(); grid.repaint(); }

    App& app;
    PLState st;
    PlaylistGrid grid;
    PlaylistRuler ruler;
    PlaylistHeads heads;
    SyncViewport viewport;
    IconButton zoomOut, zoomIn;
    double lastPos = -1.0;
};
