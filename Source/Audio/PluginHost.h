#pragma once
#include "../Model/Project.h"
#include "Engine.h"
#include "BuiltIns.h"

class EditorWindow;

// Verwaltet VST3-Plugins (Scannen, Laden, Editor-Fenster), eingebaute Module,
// sowie Speichern/Laden von Projekten und die Genre-Vorlagen.
class PluginHost : private ChangeListener
{
public:
    PluginHost (Project& p, Engine& e, ApplicationProperties& props);
    ~PluginHost() override;

    Project& project;
    Engine& engine;
    ApplicationProperties& properties;
    AudioPluginFormatManager formats;
    KnownPluginList known;

    // Instrumente (Channel Rack)
    int  addChannelBuiltIn (const String& id, const String& name, Colour c, int track = 0);
    int  addChannelExternal (const PluginDescription& d);
    void setChannelBuiltIn (int channelId, const String& id);
    void setChannelExternal (int channelId, const PluginDescription& d, const MemoryBlock* state = nullptr);
    void deleteChannel (int channelId);

    // Effekte (Mixer)
    void setFxBuiltIn (int track, int slot, const String& id);
    void setFxExternal (int track, int slot, const PluginDescription& d, const MemoryBlock* state = nullptr);
    void clearFx (int track, int slot);
    bool addFxToTrack (int track, const String& builtInId, const PluginDescription* ext);   // erster freier Slot

    // Fenster
    void showEditor (PluginSlot& slot, const String& title);
    void closeEditorsFor (AudioProcessor* p);
    void closeAllEditors();
    void showPluginManager();

    // Projekt
    bool saveProject (const File& f);
    bool loadProject (const File& f);
    void newProject();
    void applyTemplate (int index);   // 0 Frenchcore, 1 Gabber, 2 Tribe, 3 Techno
    static StringArray templateNames();

private:
    void changeListenerCallback (ChangeBroadcaster*) override;
    void installIntoSlot (PluginSlot& slot, std::unique_ptr<AudioProcessor> proc, const String& id,
                          const PluginDescription* desc, const MemoryBlock* state);
    static void configureBuses (AudioProcessor& p, bool instrument);
    PluginSlot* slotForChannel (int channelId);
    void resetProject();
    void showError (const String& title, const String& message);
    File appDir() const;

    OwnedArray<EditorWindow> windows;
    std::unique_ptr<XmlElement> pendingLoadStates;   // ungenutzt, reserviert

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginHost)
};
