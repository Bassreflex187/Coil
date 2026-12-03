#pragma once
#include "Widgets.h"

// Browser links: Plugin-Datenbank (eingebaut + VST3) und Sample-Ordner mit Vorhoeren.
class BrowserPanel : public Component, private ChangeListener, private ListBoxModel, private FileBrowserListener
{
public:
    explicit BrowserPanel (App& a)
        : app (a), thread ("Coil Browser"), filter ("*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg", "*", "Audio"),
          list (&filter, thread), tree (list)
    {
        for (auto* b : { &tabPlugins, &tabSamples })
        {
            addAndMakeVisible (*b);
            b->setClickingTogglesState (true);
            b->setRadioGroupId (77);
        }
        tabPlugins.setButtonText ("PLUGINS");
        tabSamples.setButtonText ("SAMPLES");
        tabPlugins.setToggleState (true, dontSendNotification);
        tabPlugins.onClick = [this] { showTab (0); };
        tabSamples.onClick = [this] { showTab (1); };

        addAndMakeVisible (listBox);
        listBox.setModel (this);
        listBox.setRowHeight (22);

        addAndMakeVisible (scanBtn);
        scanBtn.setButtonText ("Plugins suchen...");
        scanBtn.onClick = [this] { app.host.showPluginManager(); };

        addChildComponent (tree);
        addChildComponent (folderBtn);
        folderBtn.setButtonText (DE ("Ordner wählen..."));
        folderBtn.onClick = [this] { chooseFolder(); };

        const File start (app.props.getUserSettings() != nullptr
                              ? app.props.getUserSettings()->getValue ("sampleDir", File::getSpecialLocation (File::userMusicDirectory).getFullPathName())
                              : File::getSpecialLocation (File::userMusicDirectory).getFullPathName());
        list.setDirectory (start.isDirectory() ? start : File::getSpecialLocation (File::userHomeDirectory), true, true);
        thread.startThread();
        tree.addListener (this);

        app.host.known.addChangeListener (this);
        rebuildRows();
    }

    ~BrowserPanel() override
    {
        app.host.known.removeChangeListener (this);
        tree.removeListener (this);
        app.engine.stopPreview();
        thread.stopThread (1000);
    }

    void paint (Graphics& g) override { g.fillAll (col::panel); }

    void resized() override
    {
        auto r = getLocalBounds();
        auto tabs = r.removeFromTop (28).reduced (3);
        tabPlugins.setBounds (tabs.removeFromLeft (tabs.getWidth() / 2).reduced (1, 0));
        tabSamples.setBounds (tabs.reduced (1, 0));
        auto bottom = r.removeFromBottom (28).reduced (4);
        scanBtn.setBounds (bottom);
        folderBtn.setBounds (bottom);
        listBox.setBounds (r);
        tree.setBounds (r);
    }

private:
    struct Row
    {
        enum Kind { Header, BuiltIn, External } kind = Header;
        String text, id;
        bool instrument = true;
        PluginDescription desc;
    };

    void showTab (int t)
    {
        const bool plugins = t == 0;
        listBox.setVisible (plugins);
        scanBtn.setVisible (plugins);
        tree.setVisible (! plugins);
        folderBtn.setVisible (! plugins);
    }

    void changeListenerCallback (ChangeBroadcaster*) override { rebuildRows(); }

    void rebuildRows()
    {
        rows.clear();
        auto header = [this] (const String& t) { Row r; r.kind = Row::Header; r.text = t; rows.push_back (r); };

        header (DE ("GENERATOREN (eingebaut)"));
        for (auto& b : builtin::all())
            if (b.instrument) { Row r; r.kind = Row::BuiltIn; r.text = b.name; r.id = b.id; r.instrument = true; rows.push_back (r); }
        header (DE ("EFFEKTE (eingebaut)"));
        for (auto& b : builtin::all())
            if (! b.instrument) { Row r; r.kind = Row::BuiltIn; r.text = b.name; r.id = b.id; r.instrument = false; rows.push_back (r); }

        auto types = app.host.known.getTypes();
        std::vector<PluginDescription> inst, fx;
        for (auto& d : types) (d.isInstrument ? inst : fx).push_back (d);
        auto byName = [] (const PluginDescription& a, const PluginDescription& b) { return a.name.compareIgnoreCase (b.name) < 0; };
        std::sort (inst.begin(), inst.end(), byName);
        std::sort (fx.begin(), fx.end(), byName);

        header ("VST3-INSTRUMENTE (" + String ((int) inst.size()) + ")");
        for (auto& d : inst) { Row r; r.kind = Row::External; r.text = d.name; r.desc = d; r.instrument = true; rows.push_back (r); }
        header ("VST3-EFFEKTE (" + String ((int) fx.size()) + ")");
        for (auto& d : fx) { Row r; r.kind = Row::External; r.text = d.name; r.desc = d; r.instrument = false; rows.push_back (r); }

        listBox.updateContent();
        listBox.repaint();
    }

    // ListBoxModel
    int getNumRows() override { return (int) rows.size(); }

    void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
    {
        if (! isPositiveAndBelow (row, (int) rows.size())) return;
        auto& r = rows[(size_t) row];
        if (r.kind == Row::Header)
        {
            g.setColour (col::panel2);
            g.fillRect (0, 0, w, h);
            g.setColour (col::dim);
            g.setFont (Font (FontOptions (10.5f, Font::bold)));
            g.drawText (r.text, 8, 0, w - 8, h, Justification::centredLeft, true);
            return;
        }
        if (selected) { g.setColour (col::panel3); g.fillRect (0, 0, w, h); }
        g.setColour (r.kind == Row::BuiltIn ? col::accent : col::text);
        g.setFont (Font (FontOptions (12.5f)));
        g.drawText (r.text, 14, 0, w - 16, h, Justification::centredLeft, true);
    }

    void listBoxItemDoubleClicked (int row, const MouseEvent&) override
    {
        if (! isPositiveAndBelow (row, (int) rows.size())) return;
        auto& r = rows[(size_t) row];
        if (r.kind == Row::Header) return;

        if (r.instrument)
        {
            if (r.kind == Row::BuiltIn)
                app.host.addChannelBuiltIn (r.id, r.text, channelColour ((int) app.project.channels.size()), 0);
            else
                app.host.addChannelExternal (r.desc);
        }
        else
        {
            const bool ok = r.kind == Row::BuiltIn ? app.host.addFxToTrack (app.project.selectedTrack, r.id, nullptr)
                                                   : app.host.addFxToTrack (app.project.selectedTrack, {}, &r.desc);
            if (! ok)
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Mixer", "Alle FX-Slots dieses Inserts sind belegt.");
        }
    }

    // FileBrowserListener
    void selectionChanged() override {}
    void fileClicked (const File& f, const MouseEvent&) override
    {
        if (f.existsAsFile()) app.engine.playPreviewFile (f);
    }
    void fileDoubleClicked (const File& f) override
    {
        if (! f.existsAsFile()) return;
        const int cid = app.host.addChannelBuiltIn ("coil:sampler", f.getFileNameWithoutExtension(),
                                                    channelColour ((int) app.project.channels.size()), 0);
        if (auto* c = app.project.findChannel (cid))
            if (auto* s = dynamic_cast<CoilSampler*> (c->instrument.proc.get()))
                s->loadFile (f);
    }
    void browserRootChanged (const File&) override {}

    void chooseFolder()
    {
        chooser = std::make_unique<FileChooser> (DE ("Sample-Ordner wählen"), list.getDirectory());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                              [this] (const FileChooser& fc)
        {
            const auto d = fc.getResult();
            if (d.isDirectory())
            {
                list.setDirectory (d, true, true);
                if (auto* s = app.props.getUserSettings()) s->setValue ("sampleDir", d.getFullPathName());
            }
        });
    }

    App& app;
    TimeSliceThread thread;
    WildcardFileFilter filter;
    DirectoryContentsList list;
    FileTreeComponent tree;
    ListBox listBox;
    TextButton tabPlugins, tabSamples, scanBtn, folderBtn;
    std::vector<Row> rows;
    std::unique_ptr<FileChooser> chooser;
};
