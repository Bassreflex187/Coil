#pragma once
#include "../Model/Project.h"

// Audio-Engine: Transport, Sequencer (Pattern-/Song-Modus), Kanaele -> Mixer -> Master.
// Implementiert AudioPlayHead, damit tempo-synchrone Plugins (Delays, LFOs, ...) funktionieren.
class Engine : public AudioSource, public AudioPlayHead
{
public:
    explicit Engine (Project& p);
    ~Engine() override;

    // AudioSource
    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override {}
    void getNextAudioBlock (const AudioSourceChannelInfo&) override;

    // AudioPlayHead
    Optional<PositionInfo> getPosition() const override;

    // Transport
    void play()                      { playing = true; }
    void stop();
    void togglePlay()                { if (playing.load()) stop(); else play(); }
    bool isPlaying() const           { return playing.load(); }
    void setPositionTicks (double t);
    double getPositionTicks() const  { return displayTicks.load(); }
    // Position innerhalb des Patterns (fuer Playhead), -1 wenn das Pattern gerade nicht laeuft
    double getPatternLocalTick (int patternIndex) const;
    double getSampleRate() const     { return sampleRate.load(); }
    void panic()                     { pendingPanic = true; }

    // Live-MIDI / Vorhoeren
    void sendLive (int channelId, const MidiMessage& m);
    void previewNote (int channelId, int key, int vel, int lengthMs);

    // WAV-Export (offline, schneller als Echtzeit). Muss laufen, waehrend der Audio-Callback
    // NICHT am Geraet haengt (sonst greifen zwei Threads auf die Plugins zu).
    double getProjectLengthSeconds() const;
    bool   renderToWav (const File& file, double seconds, double tailSeconds,
                        const std::function<bool (double)>& progress);

    // Sample-Vorschau im Browser
    void playPreviewFile (const File& f);
    void stopPreview();

private:
    void processChunk (AudioBuffer<float>& out, int start, int num);
    void scheduleEvents (int num, int numChannels);
    void emitPattern (const Pattern& pat, double clipStart, double ga, double gb, int sampleOffset,
                      double ticksPerSample, int num, int numChannels);
    int  getLoopTicks (bool song) const;

    Project& project;
    std::atomic<double> sampleRate { 44100.0 };
    std::atomic<bool> playing { false };
    std::atomic<bool> pendingPanic { false };
    std::atomic<double> pendingSeek { -1.0 };
    std::atomic<double> displayTicks { 0.0 };
    std::atomic<double> chunkPpq { 0.0 };
    double posTicks = 0.0;   // nur Audio-Thread

    std::array<MidiBuffer, kMaxChannels> chMidi;
    MidiBuffer emptyMidi;

    AudioFormatManager formatManager;
    TimeSliceThread previewThread;
    std::unique_ptr<AudioFormatReaderSource> previewReader;
    AudioTransportSource previewTransport;
    AudioBuffer<float> previewBuf { 2, kMaxChunk };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Engine)
};
