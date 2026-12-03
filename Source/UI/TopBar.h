#pragma once
#include "Widgets.h"

// Obere Leiste: Menues, Transport, Tempo, Pattern-Auswahl, Ansichten
class TopBar : public Component, private ChangeListener, private Timer
{
public:
    std::function<void (Component*)> onFile, onTemplates, onOptions;
    std::function<void (int)> onToggleView;   // 0 Browser, 1 Playlist, 2 Rack, 3 Piano Roll, 4 Mixer

    explicit TopBar (App& a)
        : app (a), playBtn ("play", IconButton::Play), stopBtn ("stop", IconButton::Stop), addPat ("addpat", IconButton::Plus)
    {
        auto setup = [this] (TextButton& b, const String& t, bool toggle)
        {
            addAndMakeVisible (b);
            b.setButtonText (t);
            b.setClickingTogglesState (toggle);
        };
        setup (fileBtn, "DATEI", false);
        setup (tplBtn, "VORLAGEN", false);
        setup (optBtn, "OPTIONEN", false);
        fileBtn.onClick = [this] { if (onFile) onFile (&fileBtn); };
        tplBtn.onClick  = [this] { if (onTemplates) onTemplates (&tplBtn); };
        optBtn.onClick  = [this] { if (onOptions) onOptions (&optBtn); };

        addAndMakeVisible (playBtn);
        addAndMakeVisible (stopBtn);
        playBtn.setClickingTogglesState (false);
        playBtn.onClick = [this] { app.engine.togglePlay(); };
        stopBtn.onClick = [this] { app.engine.stop(); };

        setup (patMode, "PAT", true);
        setup (songMode, "SONG", true);
        patMode.setRadioGroupId (91);
        songMode.setRadioGroupId (91);
        patMode.onClick  = [this] { app.project.songMode = false; app.engine.stop(); app.project.notifyContent(); };
        songMode.onClick = [this] { app.project.songMode = true;  app.engine.stop(); app.project.notifyContent(); };

        addAndMakeVisible (bpm);
        bpm.setSliderStyle (Slider::IncDecButtons);
        bpm.setIncDecButtonsMode (Slider::incDecButtonsDraggable_Vertical);
        bpm.setTextBoxStyle (Slider::TextBoxLeft, false, 52, 26);
        bpm.setRange (40.0, 300.0, 1.0);
        bpm.setTextValueSuffix (" BPM");
        bpm.onValueChange = [this] { app.project.bpm = bpm.getValue(); };

        addAndMakeVisible (timeLabel);
        timeLabel.setFont (Font (FontOptions (Font::getDefaultMonospacedFontName(), 20.0f, Font::bold)));
        timeLabel.setColour (Label::textColourId, col::accent);
        timeLabel.setJustificationType (Justification::centred);

        addAndMakeVisible (patBox);
        patBox.onChange = [this]
        {
            if (updating) return;
            app.project.currentPattern = jmax (0, patBox.getSelectedId() - 1);
            app.project.notifyContent();
        };
        addAndMakeVisible (addPat);
        addPat.onClick = [this]
        {
            app.project.pushUndo();
            app.project.currentPattern = app.project.addPattern();
            app.project.notifyStructure();
        };

        const char* names[] = { "BROWSER", "PLAYLIST", "RACK", "PIANO", "MIXER" };
        for (int i = 0; i < 5; ++i)
        {
            setup (viewBtn[i], names[i], true);
            viewBtn[i].setToggleState (true, dontSendNotification);
            viewBtn[i].onClick = [this, i] { if (onToggleView) onToggleView (i); };
        }

        addAndMakeVisible (cpuLabel);
        cpuLabel.setColour (Label::textColourId, col::dim);
        cpuLabel.setJustificationType (Justification::centredRight);

        app.project.addChangeListener (this);
        app.project.structure.addChangeListener (this);
        startTimerHz (20);
        sync();
    }

    ~TopBar() override
    {
        app.project.removeChangeListener (this);
        app.project.structure.removeChangeListener (this);
    }

    void setViewToggle (int i, bool on) { viewBtn[i].setToggleState (on, dontSendNotification); }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        g.setColour (col::line);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
        g.setColour (col::accent);
        g.setFont (Font (FontOptions (24.0f, Font::bold)));
        g.drawText ("COIL", 12, 0, 70, getHeight(), Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 7);
        r.removeFromLeft (70);
        fileBtn.setBounds (r.removeFromLeft (60));   r.removeFromLeft (3);
        tplBtn.setBounds (r.removeFromLeft (86));    r.removeFromLeft (3);
        optBtn.setBounds (r.removeFromLeft (80));    r.removeFromLeft (16);
        playBtn.setBounds (r.removeFromLeft (32));   r.removeFromLeft (3);
        stopBtn.setBounds (r.removeFromLeft (32));   r.removeFromLeft (10);
        patMode.setBounds (r.removeFromLeft (44));   r.removeFromLeft (2);
        songMode.setBounds (r.removeFromLeft (50));  r.removeFromLeft (12);
        bpm.setBounds (r.removeFromLeft (140));      r.removeFromLeft (8);
        timeLabel.setBounds (r.removeFromLeft (104)); r.removeFromLeft (8);
        patBox.setBounds (r.removeFromLeft (130));   r.removeFromLeft (3);
        addPat.setBounds (r.removeFromLeft (28));

        cpuLabel.setBounds (r.removeFromRight (70));
        for (int i = 4; i >= 0; --i)
        {
            viewBtn[i].setBounds (r.removeFromRight (84));
            r.removeFromRight (2);
        }
    }

private:
    void timerCallback() override
    {
        const double t = app.engine.getPositionTicks();
        const int bar = (int) (t / kBarTicks) + 1;
        const int beat = (int) std::fmod (t / kPPQ, 4.0) + 1;
        const int step = (int) std::fmod (t / kStepTicks, 4.0) + 1;
        timeLabel.setText (String (bar).paddedLeft ('0', 3) + ":" + String (beat) + ":" + String (step), dontSendNotification);
        playBtn.setToggleState (app.engine.isPlaying(), dontSendNotification);
        cpuLabel.setText ("CPU " + String (juce::roundToInt (app.deviceManager.getCpuUsage() * 100.0)) + "%", dontSendNotification);
    }

    void changeListenerCallback (ChangeBroadcaster*) override { sync(); }

    void sync()
    {
        updating = true;
        bpm.setValue (app.project.bpm.load(), dontSendNotification);
        patMode.setToggleState (! app.project.songMode.load(), dontSendNotification);
        songMode.setToggleState (app.project.songMode.load(), dontSendNotification);

        patBox.clear (dontSendNotification);
        for (int i = 0; i < (int) app.project.patterns.size(); ++i)
            patBox.addItem (app.project.patterns[(size_t) i]->name, i + 1);
        patBox.setSelectedId (app.project.currentPattern.load() + 1, dontSendNotification);
        updating = false;
    }

    App& app;
    TextButton fileBtn, tplBtn, optBtn, patMode, songMode, viewBtn[5];
    IconButton playBtn, stopBtn, addPat;
    Slider bpm;
    Label timeLabel, cpuLabel;
    ComboBox patBox;
    bool updating = false;
};
