#pragma once
#include "../Common.h"

// ------------------------------------------------------------------ Daten
struct Note
{
    int start  = 0;            // Ticks (96 PPQ)
    int length = kStepTicks;
    int key    = 60;           // MIDI, C5 = 60 (FL-Namensgebung)
    int vel    = 100;
};

struct Pattern
{
    String name;
    int lengthBars = 1;
    std::map<int, std::vector<Note>> notes;   // Schluessel: Channel-ID
    int lengthTicks() const { return lengthBars * kBarTicks; }
};

struct Clip
{
    int track    = 0;
    int startBar = 0;
    int pattern  = 0;
};

// Ein Slot haelt entweder ein eingebautes Coil-Modul oder ein externes VST3-Plugin.
struct PluginSlot
{
    std::unique_ptr<AudioProcessor> proc;
    String id;                     // "coil:kick" ... oder "ext"
    PluginDescription desc;        // nur bei externen Plugins
    std::atomic<bool> bypass { false };
    AudioBuffer<float> scratch;

    bool isLoaded() const { return proc != nullptr; }
    String displayName() const;
    void prepare (double sampleRate, AudioPlayHead* playHead);
    // stereo: 2 Kanaele. Instrument: wird ersetzt, Effekt: wird bearbeitet.
    void process (AudioBuffer<float>& stereo, MidiBuffer& midi, bool instrument);
};

struct Channel
{
    int id = 0;
    String name;
    Colour colour { Colours::grey };
    std::atomic<int>   mixerTrack { 0 };
    std::atomic<float> volumeDb { -3.0f };
    std::atomic<float> pan { 0.0f };
    std::atomic<bool>  mute { false };
    PluginSlot instrument;
    MidiMessageCollector live;                 // Vorhoeren / MIDI-Keyboard
    AudioBuffer<float> buffer { 2, kMaxChunk };
    float prevGL = 1.0f, prevGR = 1.0f;        // nur Audio-Thread

    void sendLive (MidiMessage m)
    {
        m.setTimeStamp (Time::getMillisecondCounterHiRes() * 0.001);
        live.addMessageToQueue (m);
    }
};

struct MixerTrack
{
    String name;
    std::atomic<float> volumeDb { 0.0f };
    std::atomic<float> pan { 0.0f };
    std::atomic<bool>  mute { false };
    std::atomic<bool>  solo { false };
    std::array<PluginSlot, kFxSlots> fx;
    AudioBuffer<float> buffer { 2, kMaxChunk };
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };
    float prevGL = 1.0f, prevGR = 1.0f;
};

// ------------------------------------------------------------------ Projekt
class Project : public ChangeBroadcaster
{
public:
    Project();

    CriticalSection lock;   // schuetzt alle strukturellen Aenderungen gegen den Audio-Thread

    String name { "Unbenannt" };
    std::atomic<double> bpm { 190.0 };
    std::atomic<bool>   songMode { false };
    std::atomic<int>    currentPattern { 0 };
    std::atomic<float>  masterDriveDb { 0.0f };
    std::atomic<bool>   masterClip { true };
    std::atomic<double> sampleRateHint { 44100.0 };

    int selectedChannel = -1;   // Channel-ID
    int selectedTrack   = 1;

    std::vector<std::unique_ptr<Pattern>>    patterns;
    std::vector<std::unique_ptr<Channel>>    channels;
    std::vector<Clip>                        clips;
    std::vector<std::unique_ptr<MixerTrack>> mixer;   // [0] = Master

    ChangeBroadcaster structure;   // Kanaele/Patterns/Clips hinzugefuegt oder entfernt
    void notifyContent()   { sendChangeMessage(); }
    void notifyStructure() { structure.sendChangeMessage(); sendChangeMessage(); }

    void clearAll();
    void prepareAll (double sampleRate, AudioPlayHead* playHead);

    // Kanaele
    Channel* addChannel (const String& name, Colour colour, int track = 0);
    void     removeChannel (int channelId);
    Channel* findChannel (int channelId) const;
    Channel* selected() const { return findChannel (selectedChannel); }

    // Patterns
    int  addPattern();
    void setPatternLength (int pattern, int bars);

    // Noten
    const std::vector<Note>* notesFor (int pattern, int channelId) const;
    int  addNote (int pattern, int channelId, const Note& n);
    void removeNote (int pattern, int channelId, int index);
    void removeNotesAtTick (int pattern, int channelId, int tick);
    void editNote (int pattern, int channelId, int index, const std::function<void (Note&)>& fn);
    bool hasNoteAtTick (int pattern, int channelId, int tick) const;

    // Pattern-Generatoren (Genre-Helfer)
    enum class Gen { Kicks4, Kicks8, Kicks16, Offbeat, ReverseBass, RollFill, Euclid5, Euclid7, Euclid9, Clear };
    void generate (int pattern, int channelId, Gen g, int key, int vel = 110);

    // Undo / Redo (Patterns + Playlist)
    void pushUndo();
    bool undo();
    bool redo();
    void clearUndo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

    // Playlist
    bool clipFits (int track, int startBar, int lengthBars, int ignoreIndex) const;
    int  addClip (const Clip& c);
    void removeClip (int index);
    void moveClip (int index, int track, int startBar);
    int  clipLengthBars (const Clip& c) const;
    int  songLengthTicks() const;

private:
    struct Snapshot
    {
        std::vector<Pattern> patterns;
        std::vector<Clip> clips;
        int currentPattern = 0;
    };
    Snapshot takeSnapshot() const;
    void restoreSnapshot (const Snapshot& s);
    std::vector<Snapshot> undoStack, redoStack;

    int nextChannelId = 1;
};
