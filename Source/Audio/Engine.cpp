#include "Engine.h"

namespace
{
    // Gain + Balance mit Rampe (kein Zippern beim Fader-Ziehen)
    void rampGainPan (AudioBuffer<float>& b, int num, float& prevL, float& prevR, float gain, float pan)
    {
        const float gl = gain * (pan > 0.0f ? 1.0f - pan : 1.0f);
        const float gr = gain * (pan < 0.0f ? 1.0f + pan : 1.0f);
        b.applyGainRamp (0, 0, num, prevL, gl);
        b.applyGainRamp (1, 0, num, prevR, gr);
        prevL = gl;
        prevR = gr;
    }

    void updatePeak (std::atomic<float>& peak, float mag)
    {
        peak.store (jmax (mag, peak.load() * 0.88f));
    }
}

Engine::Engine (Project& p) : project (p), previewThread ("Coil Vorschau")
{
    formatManager.registerBasicFormats();
    previewThread.startThread();
}

Engine::~Engine()
{
    previewTransport.setSource (nullptr);
    previewThread.stopThread (1000);
}

void Engine::prepareToPlay (int, double sr)
{
    sampleRate = sr;
    for (auto& m : chMidi) m.ensureSize (2048);
    previewTransport.prepareToPlay (kMaxChunk, sr);
    project.prepareAll (sr, this);
}

void Engine::stop()
{
    playing = false;
    pendingSeek = 0.0;
    displayTicks = 0.0;
    pendingPanic = true;
}

void Engine::setPositionTicks (double t)
{
    pendingSeek = jmax (0.0, t);
    displayTicks = jmax (0.0, t);
    pendingPanic = true;
}

Optional<AudioPlayHead::PositionInfo> Engine::getPosition() const
{
    PositionInfo info;
    const double bpm = project.bpm.load();
    const double ppq = chunkPpq.load();
    info.setBpm (bpm);
    info.setTimeSignature (TimeSignature { 4, 4 });
    info.setIsPlaying (playing.load());
    info.setPpqPosition (ppq);
    info.setTimeInSamples ((int64) (ppq * 60.0 / bpm * sampleRate.load()));
    return info;
}

// ------------------------------------------------------------------ Live-MIDI
void Engine::sendLive (int channelId, const MidiMessage& m)
{
    const ScopedLock sl (project.lock);
    if (auto* c = project.findChannel (channelId))
        c->sendLive (m);
}

void Engine::previewNote (int channelId, int key, int vel, int lengthMs)
{
    sendLive (channelId, MidiMessage::noteOn (1, key, (uint8) jlimit (1, 127, vel)));
    Timer::callAfterDelay (lengthMs, [this, channelId, key]
    {
        sendLive (channelId, MidiMessage::noteOff (1, key));
    });
}

// ------------------------------------------------------------------ Vorschau
void Engine::playPreviewFile (const File& f)
{
    stopPreview();
    if (auto* reader = formatManager.createReaderFor (f))
    {
        const double fileRate = reader->sampleRate;
        auto src = std::make_unique<AudioFormatReaderSource> (reader, true);
        previewTransport.setSource (src.get(), 32768, &previewThread, fileRate);
        previewReader = std::move (src);
        previewTransport.setPosition (0.0);
        previewTransport.start();
    }
}

void Engine::stopPreview()
{
    previewTransport.stop();
    previewTransport.setSource (nullptr);
    previewReader.reset();
}

// ------------------------------------------------------------------ Position
double Engine::getPatternLocalTick (int patternIndex) const
{
    const double pos = displayTicks.load();
    if (! isPositiveAndBelow (patternIndex, (int) project.patterns.size())) return -1.0;
    const int len = project.patterns[(size_t) patternIndex]->lengthTicks();

    if (! project.songMode.load())
        return patternIndex == project.currentPattern.load() ? std::fmod (pos, (double) len) : -1.0;

    for (auto& c : project.clips)
    {
        if (c.pattern != patternIndex) continue;
        const double local = pos - (double) c.startBar * kBarTicks;
        if (local >= 0.0 && local < (double) len) return local;
    }
    return -1.0;
}

int Engine::getLoopTicks (bool song) const
{
    if (! song)
    {
        const int cur = jlimit (0, (int) project.patterns.size() - 1, project.currentPattern.load());
        return project.patterns[(size_t) cur]->lengthTicks();
    }
    const int e = project.songLengthTicks();
    return e > 0 ? e : 4 * kBarTicks;
}

// ------------------------------------------------------------------ Audio
void Engine::getNextAudioBlock (const AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();

    const ScopedTryLock sl (project.lock);
    if (! sl.isLocked()) return;   // Projekt wird gerade umgebaut -> Stille fuer diesen Block

    for (int off = 0; off < info.numSamples; off += kMaxChunk)
        processChunk (*info.buffer, info.startSample + off, jmin (kMaxChunk, info.numSamples - off));
}

void Engine::processChunk (AudioBuffer<float>& out, int start, int num)
{
    auto& P = project;
    const int nCh = jmin ((int) P.channels.size(), kMaxChannels);

    for (int i = 0; i < nCh; ++i)
        chMidi[(size_t) i].clear();

    const double seek = pendingSeek.exchange (-1.0);
    if (seek >= 0.0) posTicks = seek;

    // Stop/Panic: laufende Toene bekommen einen Fade-out ueber diesen Block und werden an dessen
    // Ende beendet - so gibt es keinen Klick, auch nicht bei lauten, verzerrten Kicks.
    const bool fadeOut = pendingPanic.exchange (false);
    if (fadeOut)
        for (int i = 0; i < nCh; ++i)
        {
            chMidi[(size_t) i].addEvent (MidiMessage::allNotesOff (1), num - 1);
            chMidi[(size_t) i].addEvent (MidiMessage::allSoundOff (1), num - 1);
        }

    chunkPpq = posTicks / kPPQ;
    if (playing.load())
        scheduleEvents (num, nCh);
    displayTicks = posTicks;

    // Kanaele -> Mixer-Spuren
    for (auto& t : P.mixer)
        t->buffer.clear (0, num);

    for (int i = 0; i < nCh; ++i)
    {
        auto& c = *P.channels[(size_t) i];
        c.live.removeNextBlockOfMessages (chMidi[(size_t) i], num);

        AudioBuffer<float> cb (c.buffer.getArrayOfWritePointers(), 2, num);
        cb.clear();
        c.instrument.process (cb, chMidi[(size_t) i], true);
        if (fadeOut) cb.applyGainRamp (0, num, 1.0f, 0.0f);

        const float g = c.mute.load() ? 0.0f : dbToGain (c.volumeDb.load());
        rampGainPan (cb, num, c.prevGL, c.prevGR, g, c.pan.load());

        auto& dest = *P.mixer[(size_t) jlimit (0, kNumTracks - 1, c.mixerTrack.load())];
        for (int ch = 0; ch < 2; ++ch)
            dest.buffer.addFrom (ch, 0, cb, ch, 0, num);
    }

    bool anySolo = false;
    for (int t = 1; t < kNumTracks; ++t)
        if (P.mixer[(size_t) t]->solo.load()) anySolo = true;

    auto& master = *P.mixer[0];

    // Inserts -> Master
    for (int t = 1; t < kNumTracks; ++t)
    {
        auto& tr = *P.mixer[(size_t) t];
        AudioBuffer<float> v (tr.buffer.getArrayOfWritePointers(), 2, num);

        for (auto& slot : tr.fx)
            if (slot.isLoaded())
                slot.process (v, emptyMidi, false);

        const bool silent = tr.mute.load() || (anySolo && ! tr.solo.load());
        rampGainPan (v, num, tr.prevGL, tr.prevGR, silent ? 0.0f : dbToGain (tr.volumeDb.load()), tr.pan.load());
        updatePeak (tr.peakL, v.getMagnitude (0, 0, num));
        updatePeak (tr.peakR, v.getMagnitude (1, 0, num));

        for (int ch = 0; ch < 2; ++ch)
            master.buffer.addFrom (ch, 0, v, ch, 0, num);
    }

    // Master: FX, Drive + Clipper, Fader
    AudioBuffer<float> mv (master.buffer.getArrayOfWritePointers(), 2, num);
    for (auto& slot : master.fx)
        if (slot.isLoaded())
            slot.process (mv, emptyMidi, false);

    const float drive = dbToGain (P.masterDriveDb.load());
    if (drive != 1.0f)
        mv.applyGain (drive);
    if (P.masterClip.load())
        for (int ch = 0; ch < 2; ++ch)
        {
            float* d = mv.getWritePointer (ch);
            for (int i = 0; i < num; ++i)
                d[i] = jlimit (-1.0f, 1.0f, d[i]);
        }

    rampGainPan (mv, num, master.prevGL, master.prevGR,
                 master.mute.load() ? 0.0f : dbToGain (master.volumeDb.load()), master.pan.load());
    updatePeak (master.peakL, mv.getMagnitude (0, 0, num));
    updatePeak (master.peakR, mv.getMagnitude (1, 0, num));

    // Browser-Vorschau dazumischen
    if (previewTransport.isPlaying())
    {
        AudioBuffer<float> pb (previewBuf.getArrayOfWritePointers(), 2, num);
        pb.clear();
        AudioSourceChannelInfo ci (&pb, 0, num);
        previewTransport.getNextAudioBlock (ci);
        for (int ch = 0; ch < 2; ++ch)
            mv.addFrom (ch, 0, pb, ch, 0, num);
    }

    // Ausgabe
    const int outCh = out.getNumChannels();
    if (outCh >= 2)
    {
        out.copyFrom (0, start, mv, 0, 0, num);
        out.copyFrom (1, start, mv, 1, 0, num);
    }
    else if (outCh == 1)
    {
        out.copyFrom (0, start, mv, 0, 0, num);
        out.addFrom (0, start, mv, 1, 0, num);
        out.applyGain (0, start, num, 0.5f);
    }
}

// ------------------------------------------------------------------ Export
double Engine::getProjectLengthSeconds() const
{
    const double bpm = jmax (10.0, project.bpm.load());
    int ticks;
    if (project.songMode.load() && project.songLengthTicks() > 0)
        ticks = project.songLengthTicks();
    else
    {
        const int cur = jlimit (0, (int) project.patterns.size() - 1, project.currentPattern.load());
        const int len = project.patterns[(size_t) cur]->lengthTicks();
        ticks = len * jmax (1, (8 * kBarTicks) / len);   // Pattern-Modus: mindestens 8 Takte
    }
    return (double) ticks / kPPQ * 60.0 / bpm;
}

bool Engine::renderToWav (const File& file, double seconds, double tailSeconds,
                          const std::function<bool (double)>& progress)
{
    stopPreview();
    const double sr = sampleRate.load();

    file.deleteFile();
    std::unique_ptr<FileOutputStream> fos (file.createOutputStream());
    if (fos == nullptr) return false;

    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> writer (wav.createWriterFor (fos.get(), sr, 2, 24, {}, 0));
    if (writer == nullptr) return false;
    fos.release();   // gehoert jetzt dem Writer

    const auto body  = (int64) std::ceil (seconds * sr);
    const auto total = body + (int64) std::ceil (tailSeconds * sr);

    AudioBuffer<float> buf (2, kMaxChunk);
    auto renderBlock = [&] (int n)
    {
        const ScopedLock sl (project.lock);
        buf.clear();
        processChunk (buf, 0, n);
    };

    // Zustand zuruecksetzen (Panic) - die ersten Bloecke werden verworfen
    playing = false;
    pendingSeek = 0.0;
    pendingPanic = true;
    renderBlock (kMaxChunk);
    renderBlock (kMaxChunk);

    playing = true;
    bool ok = true;
    for (int64 done = 0; done < total; )
    {
        if (done >= body && playing.load())
        {
            playing = false;           // Ausklang: keine neuen Noten, Effekt-Tails laufen weiter
            pendingPanic = true;
        }
        const int n = (int) jmin ((int64) kMaxChunk, total - done);
        renderBlock (n);
        writer->writeFromAudioSampleBuffer (buf, 0, n);
        done += n;
        if (progress && ! progress ((double) done / (double) total)) { ok = false; break; }
    }

    writer.reset();
    playing = false;
    pendingSeek = 0.0;
    displayTicks = 0.0;
    pendingPanic = true;
    return ok;
}

// ------------------------------------------------------------------ Sequencer
void Engine::scheduleEvents (int num, int nCh)
{
    const double bpm = jmax (10.0, project.bpm.load());
    const double sr = sampleRate.load();
    const double tps = bpm * kPPQ / 60.0 / sr;   // Ticks pro Sample
    const bool song = project.songMode.load();
    const double loopLen = (double) getLoopTicks (song);

    double pos = posTicks;
    if (pos >= loopLen) pos = std::fmod (pos, loopLen);
    int offset = 0;

    while (offset < num)
    {
        const double toEnd = loopLen - pos;
        const int seg = jlimit (1, num - offset, (int) std::ceil (toEnd / tps));
        const double segEnd = jmin (pos + seg * tps, loopLen);

        if (! song)
        {
            const int cur = jlimit (0, (int) project.patterns.size() - 1, project.currentPattern.load());
            emitPattern (*project.patterns[(size_t) cur], 0.0, pos, segEnd, offset, tps, num, nCh);
        }
        else
        {
            for (auto& c : project.clips)
                if (isPositiveAndBelow (c.pattern, (int) project.patterns.size()))
                    emitPattern (*project.patterns[(size_t) c.pattern], (double) c.startBar * kBarTicks,
                                 pos, segEnd, offset, tps, num, nCh);
        }

        pos += seg * tps;
        offset += seg;
        if (pos >= loopLen - 1.0e-9) pos = std::fmod (pos, loopLen);
    }
    posTicks = pos;
}

// Note-Ons im Bereich [ga, gb), Note-Offs im Bereich (ga, gb]  (globale Ticks).
void Engine::emitPattern (const Pattern& pat, double clipStart, double ga, double gb, int sampleOffset,
                          double tps, int num, int nCh)
{
    const double la = ga - clipStart, lb = gb - clipStart;
    const int len = pat.lengthTicks();
    if (lb <= 0.0 || la > (double) len) return;

    auto toSample = [&] (double localTick)
    {
        return jlimit (0, num - 1, sampleOffset + (int) ((localTick - la) / tps));
    };

    for (int ci = 0; ci < nCh; ++ci)
    {
        auto it = pat.notes.find (project.channels[(size_t) ci]->id);
        if (it == pat.notes.end()) continue;
        auto& midi = chMidi[(size_t) ci];

        for (auto& n : it->second)   // zuerst alle Offs ...
        {
            if (n.start >= len) continue;
            const int e = jmin (n.start + n.length, len);
            if ((double) e > la && (double) e <= lb)
                midi.addEvent (MidiMessage::noteOff (1, n.key), toSample ((double) e));
        }
        for (auto& n : it->second)   // ... dann alle Ons (gleicher Ton ohne Luecke bleibt sauber)
        {
            if (n.start >= len) continue;
            if ((double) n.start >= la && (double) n.start < lb)
                midi.addEvent (MidiMessage::noteOn (1, n.key, (uint8) jlimit (1, 127, n.vel)), toSample ((double) n.start));
        }
    }
}
