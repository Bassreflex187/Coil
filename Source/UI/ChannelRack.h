#pragma once
#include "Widgets.h"

// 16-Step-Raster eines Kanals (wie das Step-Sequencer-Raster im Channel Rack)
class StepGrid : public Component
{
public:
    static constexpr int kCell = 17, kGap = 2, kGroup = 5;
    static int totalWidth() { return 16 * kCell + 15 * kGap + 3 * kGroup; }

    StepGrid (App& a, int chId) : app (a), channelId (chId) {}

    void paint (Graphics& g) override
    {
        auto* ch = app.project.findChannel (channelId);
        const Colour on = ch != nullptr ? ch->colour : col::accent;
        const int pat = app.project.currentPattern.load();

        int playStep = -1;
        if (app.engine.isPlaying())
        {
            const double t = app.engine.getPatternLocalTick (pat);
            if (t >= 0.0) playStep = ((int) (t / kStepTicks)) % 16;
        }

        for (int s = 0; s < 16; ++s)
        {
            auto r = cell (s).toFloat();
            const bool has = app.project.hasNoteAtTick (pat, channelId, s * kStepTicks);
            g.setColour (has ? on : ((s / 4) % 2 == 0 ? col::panel3 : col::panel2.brighter (0.12f)));
            g.fillRoundedRectangle (r, 2.0f);
            if (s == playStep)
            {
                g.setColour (col::hot);
                g.drawRoundedRectangle (r, 2.0f, 1.6f);
            }
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        app.project.selectedChannel = channelId;
        const int s = stepAt (e.getPosition());
        if (s < 0) return;
        const int pat = app.project.currentPattern.load();
        app.project.pushUndo();
        adding = ! app.project.hasNoteAtTick (pat, channelId, s * kStepTicks);
        lastStep = -1;
        apply (s);
    }

    void mouseDrag (const MouseEvent& e) override
    {
        const int s = stepAt (e.getPosition());
        if (s >= 0 && s != lastStep) apply (s);
    }

private:
    Rectangle<int> cell (int s) const
    {
        return { s * (kCell + kGap) + (s / 4) * kGroup, 4, kCell, getHeight() - 8 };
    }

    int stepAt (Point<int> p) const
    {
        for (int s = 0; s < 16; ++s)
            if (cell (s).expanded (1, 0).contains (p)) return s;
        return -1;
    }

    void apply (int s)
    {
        lastStep = s;
        const int pat = app.project.currentPattern.load();
        const int tick = s * kStepTicks;
        const bool has = app.project.hasNoteAtTick (pat, channelId, tick);
        if (adding && ! has)
        {
            app.project.addNote (pat, channelId, { tick, kStepTicks, 60, 100 });
            app.engine.previewNote (channelId, 60, 100, 120);
        }
        else if (! adding && has)
        {
            app.project.removeNotesAtTick (pat, channelId, tick);
        }
        repaint();
        app.project.notifyContent();
    }

    App& app;
    int channelId;
    bool adding = true;
    int lastStep = -1;
};

// Eine Zeile im Channel Rack
class ChannelRow : public Component
{
public:
    static constexpr int kHeight = 32;
    static constexpr int kGridX = 206;

    std::function<void (int, Component*)> onMenu;

    ChannelRow (App& a, int id) : app (a), channelId (id), led (*this), nameBtn (*this), grid (a, id)
    {
        addAndMakeVisible (led);
        addAndMakeVisible (nameBtn);
        addAndMakeVisible (grid);
        addAndMakeVisible (route);
        route.minV = 0; route.maxV = kNumInserts;
        route.onChange = [this] (int v) { if (auto* c = ch()) c->mixerTrack = v; };

        for (auto* s : { &vol, &pan })
        {
            addAndMakeVisible (*s);
            s->setSliderStyle (Slider::RotaryVerticalDrag);
            s->setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        }
        vol.setRange (-30.0, 6.0, 0.1);   vol.setDoubleClickReturnValue (true, -3.0);
        pan.setRange (-1.0, 1.0, 0.01);   pan.setDoubleClickReturnValue (true, 0.0);
        vol.onValueChange = [this] { if (auto* c = ch()) c->volumeDb = (float) vol.getValue(); };
        pan.onValueChange = [this] { if (auto* c = ch()) c->pan = (float) pan.getValue(); };
        refresh();
    }

    int getChannelId() const { return channelId; }

    void refresh()
    {
        if (auto* c = ch())
        {
            vol.setValue (c->volumeDb.load(), dontSendNotification);
            pan.setValue (c->pan.load(), dontSendNotification);
            route.setValueQuiet (c->mixerTrack.load());
        }
        repaint();
    }

    void paint (Graphics& g) override
    {
        const bool sel = app.project.selectedChannel == channelId;
        g.setColour (sel ? col::panel3 : col::panel2);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f, 1.0f), 4.0f);
        if (sel)
        {
            g.setColour (col::accent);
            g.fillRect (0, 4, 3, getHeight() - 8);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 4);
        led.setBounds (r.removeFromLeft (16).withSizeKeepingCentre (14, 14));
        r.removeFromLeft (2);
        vol.setBounds (r.removeFromLeft (24));
        r.removeFromLeft (2);
        pan.setBounds (r.removeFromLeft (24));
        r.removeFromLeft (4);
        route.setBounds (r.removeFromLeft (26).withSizeKeepingCentre (26, 18));
        r.removeFromLeft (4);
        nameBtn.setBounds (r.removeFromLeft (96));
        grid.setBounds (kGridX, 0, StepGrid::totalWidth(), getHeight());
    }

private:
    Channel* ch() const { return app.project.findChannel (channelId); }

    struct Led : Component
    {
        explicit Led (ChannelRow& o) : owner (o) {}
        void paint (Graphics& g) override
        {
            auto* c = owner.ch();
            const bool on = c != nullptr && ! c->mute.load();
            g.setColour (on ? col::accent : col::panel);
            g.fillEllipse (getLocalBounds().toFloat().reduced (1.0f));
            g.setColour (col::line);
            g.drawEllipse (getLocalBounds().toFloat().reduced (1.0f), 1.0f);
        }
        void mouseDown (const MouseEvent&) override
        {
            if (auto* c = owner.ch()) { c->mute = ! c->mute.load(); repaint(); }
        }
        ChannelRow& owner;
    };

    struct NameBtn : Component
    {
        explicit NameBtn (ChannelRow& o) : owner (o) {}
        void paint (Graphics& g) override
        {
            auto* c = owner.ch();
            if (c == nullptr) return;
            auto r = getLocalBounds().toFloat();
            g.setColour (col::panel);
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (c->colour);
            g.fillRoundedRectangle (r.removeFromLeft (5.0f), 2.0f);
            g.setColour (col::text);
            g.setFont (Font (FontOptions (12.5f)));
            g.drawText (c->name, r.reduced (6.0f, 0.0f), Justification::centredLeft, true);
        }
        void mouseDown (const MouseEvent& e) override
        {
            owner.app.project.selectedChannel = owner.channelId;
            owner.app.project.notifyContent();
            if (e.mods.isPopupMenu() && owner.onMenu) owner.onMenu (owner.channelId, this);
        }
        void mouseDoubleClick (const MouseEvent&) override
        {
            if (auto* c = owner.ch())
                owner.app.host.showEditor (c->instrument, c->name);
        }
        ChannelRow& owner;
    };

    App& app;
    int channelId;
    Led led;
    NameBtn nameBtn;
    StepGrid grid;
    Slider vol, pan;
    MiniNumber route;
};

// Das Channel Rack: Liste aller Kanaele mit Step-Sequencer
class ChannelRack : public Component, private ChangeListener
{
public:
    explicit ChannelRack (App& a) : app (a), addBtn ("add", IconButton::Plus)
    {
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, true);
        addAndMakeVisible (addBtn);
        addBtn.onClick = [this] { showAddMenu(); };

        app.project.addChangeListener (this);
        app.project.structure.addChangeListener (this);
        startTimerHz (30);
        rebuild();
    }

    ~ChannelRack() override
    {
        app.project.removeChangeListener (this);
        app.project.structure.removeChangeListener (this);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        g.setColour (col::dim);
        g.setFont (Font (FontOptions (12.0f, Font::bold)));
        g.drawText ("CHANNEL RACK", 10, 0, 200, headerH, Justification::centredLeft);
        g.setColour (col::line);
        g.fillRect (0, headerH - 1, getWidth(), 1);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto h = r.removeFromTop (headerH);
        addBtn.setBounds (h.removeFromRight (30).reduced (3));
        viewport.setBounds (r);
        layoutRows();
    }

private:
    static constexpr int headerH = 28;

    struct Ticker : Timer
    {
        std::function<void()> fn;
        void timerCallback() override { if (fn) fn(); }
    };

    void startTimerHz (int hz)
    {
        ticker.fn = [this]
        {
            if (app.engine.isPlaying() || lastPos != app.engine.getPositionTicks())
            {
                lastPos = app.engine.getPositionTicks();
                for (auto* r : rows) r->repaint (ChannelRow::kGridX, 0, StepGrid::totalWidth(), ChannelRow::kHeight);
            }
        };
        ticker.startTimerHz (hz);
    }

    void changeListenerCallback (ChangeBroadcaster* src) override
    {
        if (src == &app.project.structure) rebuild();
        else for (auto* r : rows) r->refresh();
    }

    void rebuild()
    {
        rows.clear();
        for (auto& c : app.project.channels)
        {
            auto* r = new ChannelRow (app, c->id);
            r->onMenu = [this] (int id, Component* t) { showChannelMenu (id, t); };
            rows.add (r);
            content.addAndMakeVisible (r);
        }
        layoutRows();
    }

    void layoutRows()
    {
        const int w = jmax (viewport.getMaximumVisibleWidth(), ChannelRow::kGridX + StepGrid::totalWidth() + 8);
        content.setSize (w, jmax (viewport.getMaximumVisibleHeight(), rows.size() * (ChannelRow::kHeight + 2)));
        int y = 0;
        for (auto* r : rows)
        {
            r->setBounds (0, y, w, ChannelRow::kHeight);
            y += ChannelRow::kHeight + 2;
        }
    }

    void openEditor (int channelId)
    {
        if (auto* c = app.project.findChannel (channelId))
            app.host.showEditor (c->instrument, c->name);
    }

    void loadSample (int channelId)
    {
        chooser = std::make_unique<FileChooser> (DE ("Sample wählen"),
                                                 File::getSpecialLocation (File::userMusicDirectory),
                                                 "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [this, channelId] (const FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            if (auto* c = app.project.findChannel (channelId))
                if (auto* sampler = dynamic_cast<CoilSampler*> (c->instrument.proc.get()))
                    if (sampler->loadFile (f))
                    {
                        c->name = f.getFileNameWithoutExtension();
                        app.project.notifyStructure();
                    }
        });
    }

    void showChannelMenu (int channelId, Component* target)
    {
        auto* c = app.project.findChannel (channelId);
        if (c == nullptr) return;

        ActionMenu am;
        am.add (DE ("Einstellungen / Editor öffnen"), [this, channelId] { openEditor (channelId); });
        am.add ("Umbenennen...", [this, channelId]
        {
            if (auto* ch = app.project.findChannel (channelId))
                askText ("Kanal umbenennen", "Name:", ch->name, [this, channelId] (String s)
                {
                    if (auto* c2 = app.project.findChannel (channelId))
                        if (s.isNotEmpty()) { c2->name = s; app.project.notifyStructure(); }
                });
        });
        if (dynamic_cast<CoilSampler*> (c->instrument.proc.get()) != nullptr)
            am.add ("Sample laden...", [this, channelId] { loadSample (channelId); });

        PopupMenu sub;
        menus::addChoices (am, sub, app.host, true,
                           [this, channelId] (const String& id) { app.host.setChannelBuiltIn (channelId, id); },
                           [this, channelId] (const PluginDescription& d) { app.host.setChannelExternal (channelId, d); });
        am.menu.addSubMenu (DE ("Instrument ändern"), sub);
        // Genre-Presets fuer eingebaute Instrumente
        const auto& presetList = presets::forId (c->instrument.id);
        if (! presetList.empty())
        {
            PopupMenu pm;
            for (auto& pr : presetList)
            {
                const String pname (pr.name);
                am.add (pm, pname, [this, channelId, pname]
                {
                    if (auto* ch = app.project.findChannel (channelId))
                        if (ch->instrument.proc != nullptr)
                        {
                            presets::applyByName (ch->instrument.proc.get(), ch->instrument.id, pname);
                            app.engine.previewNote (channelId, ch->instrument.id == "coil:kick" ? 60 : 41, 110, 300);
                        }
                });
            }
            am.menu.addSubMenu ("Preset (Frenchcore / Gabber / Tribe)", pm);
        }

        // Pattern-Generatoren
        {
            using G = Project::Gen;
            const bool isKick = c->instrument.id == "coil:kick";
            int key = isKick ? 60 : 41;
            if (! isKick)
                if (auto* nv = app.project.notesFor (app.project.currentPattern.load(), channelId))
                    if (! nv->empty()) key = nv->front().key;

            PopupMenu gm;
            auto gen = [&] (const String& label, G g)
            {
                am.add (gm, label, [this, channelId, g, key]
                {
                    app.project.generate (app.project.currentPattern.load(), channelId, g, key);
                });
            };
            gen ("Kick: Four-on-the-floor (1/4)", G::Kicks4);
            gen ("Kick: Achtel (Frenchcore-Rolling)", G::Kicks8);
            gen ("Kick: Sechzehntel (Roll / Uptempo)", G::Kicks16);
            gen ("Offbeat (Hi-Hat / Stab)", G::Offbeat);
            gen ("Reverse-Bass (zwischen den Kicks)", G::ReverseBass);
            gen ("Roll-Fill (letzte 4 Steps)", G::RollFill);
            gm.addSeparator();
            gen ("Euklid 5/16 (Tribe)", G::Euclid5);
            gen ("Euklid 7/16 (Tribe)", G::Euclid7);
            gen ("Euklid 9/16 (Tribe)", G::Euclid9);
            gm.addSeparator();
            gen ("Pattern dieses Kanals leeren", G::Clear);
            am.menu.addSubMenu ("Pattern-Generator", gm);
        }

        am.menu.addSeparator();
        am.add (DE ("Kanal löschen"), [this, channelId] { app.host.deleteChannel (channelId); });
        am.show (target);
    }

    void showAddMenu()
    {
        ActionMenu am;
        menus::addChoices (am, am.menu, app.host, true,
            [this] (const String& id)
            {
                app.host.addChannelBuiltIn (id, menus::nameOf (id), channelColour ((int) app.project.channels.size()), 0);
            },
            [this] (const PluginDescription& d) { app.host.addChannelExternal (d); });
        am.menu.addSeparator();
        am.add (DE ("Sampler mit Sample..."), [this]
        {
            const int cid = app.host.addChannelBuiltIn ("coil:sampler", "Sampler", channelColour ((int) app.project.channels.size()), 0);
            if (cid >= 0) loadSample (cid);
        });
        am.show (&addBtn);
    }

    App& app;
    Viewport viewport;
    Component content;
    OwnedArray<ChannelRow> rows;
    IconButton addBtn;
    std::unique_ptr<FileChooser> chooser;
    Ticker ticker;
    double lastPos = -1.0;
};
