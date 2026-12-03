#pragma once
#include "Widgets.h"
#include "TopBar.h"
#include "Browser.h"
#include "ChannelRack.h"
#include "PianoRoll.h"
#include "Playlist.h"
#include "Mixer.h"
#include "Exporter.h"

// Hauptfenster. Aufbau wie bei FL Studio:
//   oben Transport, links Browser, Mitte Channel Rack + Playlist, unten Piano Roll / Mixer.
class MainComponent : public Component, private MidiInputCallback
{
public:
    explicit MainComponent (App& a)
        : app (a), top (a), browser (a), rack (a), playlist (a), pianoRoll (a), mixer (a),
          splitBrowser (true), splitRack (true), splitBottom (false)
    {
        LookAndFeel::setDefaultLookAndFeel (&look);

        for (auto* c : std::initializer_list<Component*> { &top, &browser, &rack, &playlist, &pianoRoll, &mixer,
                                                            &splitBrowser, &splitRack, &splitBottom })
            addAndMakeVisible (c);

        top.onFile = [this] (Component* t) { fileMenu (t); };
        top.onTemplates = [this] (Component* t) { templateMenu (t); };
        top.onOptions = [this] (Component* t) { optionsMenu (t); };
        top.onToggleView = [this] (int i) { toggleView (i); };

        splitBrowser.onDrag = [this] (int d) { browserW = jlimit (140, 500, browserW + d); resized(); };
        splitRack.onDrag    = [this] (int d) { rackW = jlimit (300, jmax (300, getWidth() - 400), rackW + d); resized(); };
        splitBottom.onDrag  = [this] (int d) { bottomH = jlimit (160, jmax (160, getHeight() - 200), bottomH - d); resized(); };

        tabPiano.setButtonText ("PIANO ROLL");
        tabMixer.setButtonText ("MIXER");
        for (auto* b : { &tabPiano, &tabMixer })
        {
            addAndMakeVisible (*b);
            b->setClickingTogglesState (true);
            b->setRadioGroupId (55);
        }
        tabPiano.setToggleState (true, dontSendNotification);
        tabPiano.onClick = [this] { showBottom (0); };
        tabMixer.onClick = [this] { showBottom (1); };

        setWantsKeyboardFocus (true);
        setSize (1440, 860);
        showBottom (0);

        for (auto& d : MidiInput::getAvailableDevices())
        {
            app.deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
            app.deviceManager.addMidiInputDeviceCallback (d.identifier, this);
        }
    }

    ~MainComponent() override
    {
        app.deviceManager.removeMidiInputDeviceCallback ({}, this);
        for (auto& d : MidiInput::getAvailableDevices())
            app.deviceManager.removeMidiInputDeviceCallback (d.identifier, this);
        LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void paint (Graphics& g) override { g.fillAll (col::bg); }

    void resized() override
    {
        auto r = getLocalBounds();
        top.setBounds (r.removeFromTop (44));
        r.removeFromTop (1);

        browser.setVisible (showBrowser);
        splitBrowser.setVisible (showBrowser);
        if (showBrowser)
        {
            browser.setBounds (r.removeFromLeft (browserW));
            splitBrowser.setBounds (r.removeFromLeft (4));
        }

        const bool bottomOn = showPiano || showMixer;
        splitBottom.setVisible (bottomOn);
        tabPiano.setVisible (bottomOn);
        tabMixer.setVisible (bottomOn);
        if (bottomOn)
        {
            auto bottom = r.removeFromBottom (jmin (bottomH, r.getHeight() - 120));
            splitBottom.setBounds (r.removeFromBottom (4));
            auto tabs = bottom.removeFromTop (24);
            tabPiano.setBounds (tabs.removeFromLeft (110).reduced (2));
            tabMixer.setBounds (tabs.removeFromLeft (90).reduced (2));
            pianoRoll.setBounds (bottom);
            mixer.setBounds (bottom);
        }
        pianoRoll.setVisible (bottomOn && bottomTab == 0 && showPiano);
        mixer.setVisible (bottomOn && bottomTab == 1 && showMixer);

        rack.setVisible (showRack);
        playlist.setVisible (showPlaylist);
        splitRack.setVisible (showRack && showPlaylist);
        if (showRack && showPlaylist)
        {
            rack.setBounds (r.removeFromLeft (jmin (rackW, r.getWidth() - 200)));
            splitRack.setBounds (r.removeFromLeft (4));
            playlist.setBounds (r);
        }
        else if (showRack)     rack.setBounds (r);
        else if (showPlaylist) playlist.setBounds (r);
    }

    bool keyPressed (const KeyPress& k) override
    {
        if (k == KeyPress::spaceKey)  { app.engine.togglePlay(); return true; }
        if (k == KeyPress::F5Key)     { toggleView (1); return true; }
        if (k == KeyPress::F6Key)     { toggleView (2); return true; }
        if (k == KeyPress::F7Key)     { showBottomTab (0); return true; }
        if (k == KeyPress::F8Key)     { toggleView (0); return true; }
        if (k == KeyPress::F9Key)     { showBottomTab (1); return true; }
        if (k == KeyPress ('s', ModifierKeys::commandModifier, 0)) { saveProject (false); return true; }
        if (k == KeyPress ('z', ModifierKeys::commandModifier, 0)) { app.project.undo(); return true; }
        if (k == KeyPress ('y', ModifierKeys::commandModifier, 0)
            || k == KeyPress ('z', ModifierKeys::commandModifier | ModifierKeys::shiftModifier, 0)) { app.project.redo(); return true; }
        if (k == KeyPress ('e', ModifierKeys::commandModifier, 0)) { exportWav(); return true; }
        return false;
    }

private:
    // ---------------------------------------------------------------- Ansichten
    void toggleView (int i)
    {
        switch (i)
        {
            case 0: showBrowser = ! showBrowser; break;
            case 1: showPlaylist = ! showPlaylist; break;
            case 2: showRack = ! showRack; break;
            case 3: showPiano = ! showPiano; if (showPiano) bottomTab = 0; break;
            case 4: showMixer = ! showMixer; if (showMixer) bottomTab = 1; break;
        }
        syncToggles();
        resized();
    }

    void showBottomTab (int t)
    {
        if (t == 0) showPiano = true; else showMixer = true;
        bottomTab = t;
        showBottom (t);
        syncToggles();
        resized();
    }

    void showBottom (int t)
    {
        bottomTab = t;
        tabPiano.setToggleState (t == 0, dontSendNotification);
        tabMixer.setToggleState (t == 1, dontSendNotification);
        if (t == 0) showPiano = true; else showMixer = true;
        resized();
    }

    void syncToggles()
    {
        top.setViewToggle (0, showBrowser);
        top.setViewToggle (1, showPlaylist);
        top.setViewToggle (2, showRack);
        top.setViewToggle (3, showPiano);
        top.setViewToggle (4, showMixer);
    }

    // ---------------------------------------------------------------- Menues
    void fileMenu (Component* t)
    {
        ActionMenu am;
        am.add ("Neu", [this] { app.host.newProject(); app.currentFile = File(); });
        am.add (DE ("Öffnen..."), [this] { openProject(); });
        am.add ("Speichern", [this] { saveProject (false); });
        am.add ("Speichern unter...", [this] { saveProject (true); });
        am.menu.addSeparator();
        am.add (DE ("Rückgängig   (Strg+Z)"), [this] { app.project.undo(); });
        am.add ("Wiederholen   (Strg+Y)", [this] { app.project.redo(); });
        am.menu.addSeparator();
        am.add ("WAV exportieren...   (Strg+E)", [this] { exportWav(); });
        am.menu.addSeparator();
        am.add ("Pattern umbenennen...", [this]
        {
            const int p = app.project.currentPattern.load();
            if (isPositiveAndBelow (p, (int) app.project.patterns.size()))
                askText ("Pattern umbenennen", "Name:", app.project.patterns[(size_t) p]->name, [this, p] (String s)
                {
                    if (s.isNotEmpty() && isPositiveAndBelow (p, (int) app.project.patterns.size()))
                    {
                        app.project.patterns[(size_t) p]->name = s;
                        app.project.notifyStructure();
                    }
                });
        });
        am.menu.addSeparator();
        am.add ("Beenden", [] { JUCEApplication::getInstance()->systemRequestedQuit(); });
        am.show (t);
    }

    void templateMenu (Component* t)
    {
        ActionMenu am;
        auto names = PluginHost::templateNames();
        for (int i = 0; i < names.size(); ++i)
            am.add (names[i], [this, i] { app.host.applyTemplate (i); app.currentFile = File(); });
        am.show (t);
    }

    void optionsMenu (Component* t)
    {
        ActionMenu am;
        am.add ("Audio-Einstellungen...", [this] { showAudioSettings(); });
        am.add ("Plugin-Verwaltung (VST3)...", [this] { app.host.showPluginManager(); });
        am.menu.addSeparator();
        am.add ("Panic (alle Noten aus)", [this] { app.engine.panic(); });
        am.show (t);
    }

    void showAudioSettings()
    {
        auto* sel = new AudioDeviceSelectorComponent (app.deviceManager, 0, 0, 2, 2, true, true, true, false);
        sel->setSize (520, 440);
        DialogWindow::LaunchOptions o;
        o.content.setOwned (sel);
        o.dialogTitle = "Audio-Einstellungen";
        o.dialogBackgroundColour = col::panel;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.launchAsync();
    }

    // ---------------------------------------------------------------- Dateien
    void openProject()
    {
        chooser = std::make_unique<FileChooser> (DE ("Coil-Projekt öffnen"), File::getSpecialLocation (File::userDocumentsDirectory), "*.coil");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [this] (const FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f.existsAsFile() && app.host.loadProject (f)) app.currentFile = f;
        });
    }

    void exportWav()
    {
        const double secs = app.engine.getProjectLengthSeconds();
        chooser = std::make_unique<FileChooser> ("WAV exportieren",
                                                 File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (app.project.name + ".wav"),
                                                 "*.wav");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles
                                  | FileBrowserComponent::warnAboutOverwriting,
                              [this, secs] (const FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == File()) return;
            WavExportJob::start (app, f.withFileExtension ("wav"), secs, 3.0);
        });
    }

    void saveProject (bool forceDialog)
    {
        if (! forceDialog && app.currentFile != File())
        {
            app.host.saveProject (app.currentFile);
            return;
        }
        chooser = std::make_unique<FileChooser> ("Projekt speichern",
                                                 File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (app.project.name + ".coil"),
                                                 "*.coil");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles
                                  | FileBrowserComponent::warnAboutOverwriting,
                              [this] (const FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == File()) return;
            f = f.withFileExtension ("coil");
            if (app.host.saveProject (f)) app.currentFile = f;
        });
    }

    // ---------------------------------------------------------------- MIDI-Keyboard -> gewaehlter Kanal
    void handleIncomingMidiMessage (MidiInput*, const MidiMessage& m) override
    {
        if (m.isNoteOnOrOff() || m.isController() || m.isPitchWheel() || m.isAllNotesOff())
            if (app.project.selectedChannel >= 0)
                app.engine.sendLive (app.project.selectedChannel, m);
    }

    App& app;
    CoilLook look;
    TopBar top;
    BrowserPanel browser;
    ChannelRack rack;
    Playlist playlist;
    PianoRoll pianoRoll;
    MixerPanel mixer;
    Splitter splitBrowser, splitRack, splitBottom;
    TextButton tabPiano, tabMixer;
    std::unique_ptr<FileChooser> chooser;

    bool showBrowser = true, showPlaylist = true, showRack = true, showPiano = true, showMixer = true;
    int bottomTab = 0;
    int browserW = 230, rackW = 540, bottomH = 440;
};
