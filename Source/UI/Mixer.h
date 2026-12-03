#pragma once
#include "Widgets.h"

// Ein FX-Slot im Mixer-Insert
class SlotButton : public Component
{
public:
    SlotButton (App& a, int t, int s) : app (a), track (t), slot (s) {}

    void paint (Graphics& g) override
    {
        auto& sl = app.project.mixer[(size_t) track]->fx[(size_t) slot];
        auto r = getLocalBounds().toFloat().reduced (1.0f, 0.5f);
        g.setColour (sl.isLoaded() ? col::panel3 : col::panel2.darker (0.2f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setFont (Font (FontOptions (10.5f)));
        if (sl.isLoaded())
        {
            g.setColour (sl.bypass.load() ? col::dim : col::accent);
            g.drawText (sl.displayName(), r.reduced (4.0f, 0.0f), Justification::centredLeft, true);
        }
        else
        {
            g.setColour (col::line);
            g.drawText ("-", r, Justification::centred);
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto& sl = app.project.mixer[(size_t) track]->fx[(size_t) slot];
        if (sl.isLoaded() && ! e.mods.isPopupMenu())
            app.host.showEditor (sl, sl.displayName());
        else
            showMenu();
    }

private:
    void showMenu()
    {
        auto& sl = app.project.mixer[(size_t) track]->fx[(size_t) slot];
        ActionMenu am;
        const int t = track, s = slot;
        if (sl.isLoaded())
        {
            am.add (DE ("Editor öffnen"), [this, t, s] { app.host.showEditor (app.project.mixer[(size_t) t]->fx[(size_t) s], "FX"); });
            am.add (sl.bypass.load() ? "Bypass aus" : "Bypass", [this, t, s]
            {
                auto& x = app.project.mixer[(size_t) t]->fx[(size_t) s];
                x.bypass = ! x.bypass.load();
                app.project.notifyContent();
            });
            am.add ("Entfernen", [this, t, s] { app.host.clearFx (t, s); });
            am.menu.addSeparator();
        }
        PopupMenu sub;
        menus::addChoices (am, sub, app.host, false,
                           [this, t, s] (const String& id) { app.host.setFxBuiltIn (t, s, id); },
                           [this, t, s] (const PluginDescription& d) { app.host.setFxExternal (t, s, d); });
        am.menu.addSubMenu (sl.isLoaded() ? "Ersetzen" : DE ("Effekt wählen"), sub);
        am.show (this);
    }

    App& app;
    int track, slot;
};

class MixerStrip : public Component
{
public:
    static constexpr int kW = 80;

    MixerStrip (App& a, int idx) : app (a), index (idx)
    {
        auto& t = tr();
        addAndMakeVisible (nameLabel);
        nameLabel.setText (t.name, dontSendNotification);
        nameLabel.setJustificationType (Justification::centred);
        nameLabel.setEditable (false, true, false);
        nameLabel.setFont (Font (FontOptions (12.0f, Font::bold)));
        nameLabel.onTextChange = [this] { tr().name = nameLabel.getText(); };
        nameLabel.addMouseListener (this, false);

        for (int s = 0; s < kFxSlots; ++s)
        {
            auto* b = new SlotButton (a, idx, s);
            slots.add (b);
            addAndMakeVisible (b);
        }

        addAndMakeVisible (pan);
        pan.setSliderStyle (Slider::RotaryVerticalDrag);
        pan.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        pan.setRange (-1.0, 1.0, 0.01);
        pan.setDoubleClickReturnValue (true, 0.0);
        pan.onValueChange = [this] { tr().pan = (float) pan.getValue(); };

        addAndMakeVisible (fader);
        fader.setSliderStyle (Slider::LinearVertical);
        fader.setTextBoxStyle (Slider::TextBoxBelow, false, 50, 16);
        fader.setRange (-60.0, 6.0, 0.1);
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.setTextValueSuffix (" dB");
        fader.onValueChange = [this] { tr().volumeDb = (float) fader.getValue(); };

        if (index > 0)
        {
            for (auto* b : { &muteBtn, &soloBtn })
            {
                addAndMakeVisible (*b);
                b->setClickingTogglesState (true);
            }
            muteBtn.setButtonText ("M");
            soloBtn.setButtonText ("S");
            muteBtn.setColour (TextButton::buttonOnColourId, col::hot);
            muteBtn.onClick = [this] { tr().mute = muteBtn.getToggleState(); };
            soloBtn.onClick = [this] { tr().solo = soloBtn.getToggleState(); };
        }
        else
        {
            addAndMakeVisible (driveKnob);
            driveKnob.setSliderStyle (Slider::RotaryVerticalDrag);
            driveKnob.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            driveKnob.setRange (0.0, 24.0, 0.1);
            driveKnob.setDoubleClickReturnValue (true, 0.0);
            driveKnob.onValueChange = [this] { app.project.masterDriveDb = (float) driveKnob.getValue(); };
            addAndMakeVisible (clipBtn);
            clipBtn.setButtonText ("CLIP");
            clipBtn.setClickingTogglesState (true);
            clipBtn.onClick = [this] { app.project.masterClip = clipBtn.getToggleState(); };
        }
        refresh();
    }

    void refresh()
    {
        auto& t = tr();
        nameLabel.setText (t.name, dontSendNotification);
        pan.setValue (t.pan.load(), dontSendNotification);
        fader.setValue (t.volumeDb.load(), dontSendNotification);
        if (index > 0)
        {
            muteBtn.setToggleState (t.mute.load(), dontSendNotification);
            soloBtn.setToggleState (t.solo.load(), dontSendNotification);
        }
        else
        {
            driveKnob.setValue (app.project.masterDriveDb.load(), dontSendNotification);
            clipBtn.setToggleState (app.project.masterClip.load(), dontSendNotification);
        }
        repaint();
    }

    void repaintMeter() { repaint (meterArea); }

    void paint (Graphics& g) override
    {
        const bool sel = index == app.project.selectedTrack;
        g.setColour (index == 0 ? col::panel3 : col::panel2);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f);
        if (sel)
        {
            g.setColour (col::accent);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, 1.5f);
        }

        if (index == 0)
        {
            g.setColour (col::dim);
            g.setFont (Font (FontOptions (9.5f)));
            g.drawText ("DRIVE", driveKnob.getBounds().translated (0, 30), Justification::centred);
        }

        auto& t = tr();
        const float lv[2] = { t.peakL.load(), t.peakR.load() };
        for (int c = 0; c < 2; ++c)
        {
            auto r = meterArea.toFloat();
            r = r.withWidth (7.0f).withX (r.getX() + c * 9.0f);
            g.setColour (col::bg);
            g.fillRect (r);
            const float db = Decibels::gainToDecibels (lv[c], -60.0f);
            const float h = jmap (jlimit (-60.0f, 6.0f, db), -60.0f, 6.0f, 0.0f, r.getHeight());
            g.setColour (db > 0.0f ? col::hot : (db > -6.0f ? Colour (0xffffd23f) : col::accent));
            g.fillRect (r.getX(), r.getBottom() - h, r.getWidth(), h);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (3);
        nameLabel.setBounds (r.removeFromTop (20));
        for (auto* s : slots) s->setBounds (r.removeFromTop (15));
        r.removeFromTop (2);
        auto knobRow = r.removeFromTop (index == 0 ? 52 : 32);
        if (index == 0)
        {
            pan.setBounds (knobRow.removeFromLeft (34).withHeight (34));
            driveKnob.setBounds (knobRow.removeFromLeft (34).withHeight (34));
            clipBtn.setBounds (r.removeFromTop (20).reduced (6, 0));
        }
        else
        {
            pan.setBounds (knobRow.withSizeKeepingCentre (34, 34));
            auto ms = r.removeFromTop (20);
            muteBtn.setBounds (ms.removeFromLeft (ms.getWidth() / 2).reduced (2, 0));
            soloBtn.setBounds (ms.reduced (2, 0));
        }
        r.removeFromTop (2);
        meterArea = r.removeFromRight (16).withTrimmedBottom (18).withTrimmedTop (4);
        fader.setBounds (r);
    }

    void mouseDown (const MouseEvent&) override
    {
        app.project.selectedTrack = index;
        app.project.notifyContent();
    }

private:
    MixerTrack& tr() const { return *app.project.mixer[(size_t) index]; }

    App& app;
    int index;
    Label nameLabel;
    OwnedArray<SlotButton> slots;
    Slider pan, fader, driveKnob;
    TextButton muteBtn, soloBtn, clipBtn;
    Rectangle<int> meterArea;
};

class MixerPanel : public Component, private ChangeListener, private Timer
{
public:
    explicit MixerPanel (App& a) : app (a)
    {
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, true);
        for (int i = 0; i < kNumTracks; ++i)
        {
            auto* s = new MixerStrip (a, i);
            strips.add (s);
            content.addAndMakeVisible (s);
        }
        app.project.addChangeListener (this);
        startTimerHz (30);
    }

    ~MixerPanel() override { app.project.removeChangeListener (this); }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        g.setColour (col::dim);
        g.setFont (Font (FontOptions (12.0f, Font::bold)));
        g.drawText ("MIXER  -  Master + 16 Inserts, je 10 FX-Slots (Eingebaut + VST3)", 10, 0, getWidth() - 20, headerH,
                    Justification::centredLeft);
        g.setColour (col::line);
        g.fillRect (0, headerH - 1, getWidth(), 1);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (headerH);
        viewport.setBounds (r);
        const int h = jmax (360, viewport.getMaximumVisibleHeight());
        content.setSize (kNumTracks * (MixerStrip::kW + 3) + 6, h);
        int x = 3;
        for (auto* s : strips)
        {
            s->setBounds (x, 3, MixerStrip::kW, h - 22);   // Platz fuer die horizontale Scrollleiste
            x += MixerStrip::kW + 3;
        }
    }

private:
    static constexpr int headerH = 28;

    void timerCallback() override { for (auto* s : strips) s->repaintMeter(); }
    void changeListenerCallback (ChangeBroadcaster*) override { for (auto* s : strips) s->refresh(); }

    App& app;
    Viewport viewport;
    Component content;
    OwnedArray<MixerStrip> strips;
};
