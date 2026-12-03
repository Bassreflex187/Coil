#pragma once
#include "../Common.h"

// Alle eingebauten Module sind normale AudioProcessor-Objekte. Dadurch laufen sie
// durch dieselbe Pipeline wie externe VST3-Plugins und bekommen automatisch eine
// Oberflaeche (GenericAudioProcessorEditor) sowie Speichern/Laden.

class BuiltInProcessor : public AudioProcessor
{
public:
    explicit BuiltInProcessor (const BusesProperties& b) : AudioProcessor (b) {}
    using AudioProcessor::processBlock;

    bool hasEditor() const override { return false; }
    AudioProcessorEditor* createEditor() override { return nullptr; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void releaseResources() override {}

    void getStateInformation (MemoryBlock& dest) override
    {
        XmlElement xml ("COILSTATE");
        for (auto* p : getParameters())
            if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
                xml.setAttribute (r->paramID, (double) r->convertFrom0to1 (r->getValue()));
        saveExtra (xml);
        copyXmlToBinary (xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
        {
            for (auto* p : getParameters())
                if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
                    if (xml->hasAttribute (r->paramID))
                        r->setValueNotifyingHost (r->convertTo0to1 ((float) xml->getDoubleAttribute (r->paramID)));
            loadExtra (*xml);
        }
    }

protected:
    virtual void saveExtra (XmlElement&) {}
    virtual void loadExtra (const XmlElement&) {}

    AudioParameterFloat* addFloat (const String& id, const String& name, float lo, float hi, float def, float skew = 1.0f)
    {
        auto* p = new AudioParameterFloat (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, 0.0f, skew), def);
        addParameter (p);
        return p;
    }

    AudioParameterChoice* addChoice (const String& id, const String& name, const StringArray& items, int def)
    {
        auto* p = new AudioParameterChoice (ParameterID { id, 1 }, name, items, def);
        addParameter (p);
        return p;
    }

    static BusesProperties instrumentBuses() { return BusesProperties().withOutput ("Out", AudioChannelSet::stereo(), true); }
    static BusesProperties effectBuses()
    {
        return BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                .withOutput ("Out", AudioChannelSet::stereo(), true);
    }

    static float* chan (AudioBuffer<float>& b, int c, int start)
    {
        return b.getWritePointer (jmin (c, b.getNumChannels() - 1), start);
    }
};

// Zero-Delay-State-Variable-Filter (TPT)
struct SVF
{
    float ic1 = 0.0f, ic2 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f;

    void set (float fc, float sampleRate, float res)   // res 0..0.98
    {
        fc = jlimit (20.0f, sampleRate * 0.45f, fc);
        const float g = std::tan (MathConstants<float>::pi * fc / sampleRate);
        k = 2.0f - 1.96f * jlimit (0.0f, 1.0f, res);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    // liefert Lowpass; Bandpass/Highpass ueber Ausgabeparameter
    float process (float v0, float& bp, float& hp)
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        bp = v1;
        hp = v0 - k * v1 - v2;
        return v2;
    }

    float lowpass (float v0) { float b, h; return process (v0, b, h); }
    void reset() { ic1 = ic2 = 0.0f; }
};

// ==================================================================== Kick
// Frenchcore/Gabber-Kick: Sinus mit exponentiellem Pitch-Sweep, Amp-Decay,
// anschliessende Verzerrung (Soft + Hard Clip). Die Verzerrung sitzt NACH der
// Huellkurve, dadurch wird der Ausklang aufgepumpt - der typische "Reverse-Bass".
// Note-Off wird ignoriert (One-Shot), die Tonhoehe folgt der MIDI-Note (C5 = Tune).
class CoilKick : public BuiltInProcessor
{
public:
    CoilKick() : BuiltInProcessor (instrumentBuses())
    {
        tune      = addFloat ("tune",      "Tune (Hz)",        30.0f, 120.0f, 52.0f);
        sweep     = addFloat ("sweep",     "Sweep (Hz)",        0.0f, 2000.0f, 420.0f, 0.5f);
        sweepTime = addFloat ("sweeptime", "Sweep-Zeit (ms)",   5.0f, 300.0f, 55.0f, 0.5f);
        decay     = addFloat ("decay",     "Decay (ms)",       40.0f, 1200.0f, 320.0f, 0.6f);
        drive     = addFloat ("drive",     "Drive (dB)",        0.0f, 48.0f, 24.0f);
        clip      = addFloat ("clip",      "Hard Clip",         0.0f, 1.0f, 0.6f);
        click     = addFloat ("click",     "Click",             0.0f, 1.0f, 0.3f);
        level     = addFloat ("level",     "Level (dB)",      -24.0f, 6.0f, -6.0f);
    }

    const String getName() const override { return "Coil Kick"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    void prepareToPlay (double sr, int) override
    {
        sampleRate = sr;
        for (auto& v : voices) v.active = false;
    }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer& midi) override
    {
        buf.clear();
        const int n = buf.getNumSamples();
        int pos = 0;
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            const int at = jlimit (pos, n, meta.samplePosition);
            render (buf, pos, at - pos);
            pos = at;
            if (m.isNoteOn())
                trigger (m.getNoteNumber(), m.getFloatVelocity());
            else if (m.isAllSoundOff() || m.isAllNotesOff())
                for (auto& v : voices) v.active = false;
        }
        render (buf, pos, n - pos);
    }

private:
    struct Voice
    {
        bool active = false;
        double phase = 0.25, endHz = 50.0;
        float ampEnv = 1.0f, sweepEnv = 1.0f, clickEnv = 1.0f, att = 0.0f, vel = 1.0f;
        double clickPhase = 0.0;
        uint64 age = 0;
    };

    void trigger (int note, float vel)
    {
        Voice* v = nullptr;
        for (auto& c : voices) if (! c.active) { v = &c; break; }
        if (v == nullptr)
        {
            v = &voices[0];
            for (auto& c : voices) if (c.age > v->age) v = &c;
        }
        v->active = true;
        v->phase = 0.25;                                   // Start im Maximum = knackiger Einsatz
        v->endHz = (double) tune->get() * std::pow (2.0, (note - 60) / 12.0);
        v->ampEnv = v->sweepEnv = v->clickEnv = 1.0f;
        v->att = 0.0f;
        v->vel = jmax (0.2f, vel);
        v->clickPhase = 0.0;
        v->age = 0;
    }

    void render (AudioBuffer<float>& buf, int start, int num)
    {
        if (num <= 0) return;
        const double sr = sampleRate;
        const float sweepHz = sweep->get();
        const float ampMul   = (float) std::exp (-4.6 / ((double) decay->get() * 0.001 * sr));
        const float sweepMul = (float) std::exp (-3.0 / ((double) sweepTime->get() * 0.001 * sr));
        const float clickMul = (float) std::exp (-1.0 / (0.0015 * sr));
        const float attInc = (float) (1.0 / (0.0005 * sr));
        const float gain = Decibels::decibelsToGain (drive->get());
        const float lvl = Decibels::decibelsToGain (level->get());
        const float cl = clip->get(), ck = click->get();
        const double twoPi = MathConstants<double>::twoPi;

        float* l = chan (buf, 0, start);
        float* r = chan (buf, 1, start);
        const bool stereo = buf.getNumChannels() > 1;

        for (auto& v : voices)
        {
            if (! v.active) continue;
            for (int i = 0; i < num; ++i)
            {
                const double f = v.endHz + (double) sweepHz * v.sweepEnv;
                v.phase += f / sr;
                v.phase -= std::floor (v.phase);
                v.att = jmin (1.0f, v.att + attInc);

                float x = (float) std::sin (twoPi * v.phase) * v.ampEnv * v.att;
                v.clickPhase += 3200.0 / sr;
                x += ck * 0.7f * (float) std::sin (twoPi * v.clickPhase) * v.clickEnv;
                x *= v.vel;

                const float xd = x * gain;
                const float soft = std::tanh (xd);
                const float hard = jlimit (-1.0f, 1.0f, xd);
                const float y = (soft * (1.0f - cl) + hard * cl) * lvl;

                l[i] += y;
                if (stereo) r[i] += y;

                v.ampEnv *= ampMul;
                v.sweepEnv *= sweepMul;
                v.clickEnv *= clickMul;
                ++v.age;
                if (v.ampEnv * gain < 0.002f) { v.active = false; break; }
            }
        }
    }

    AudioParameterFloat *tune, *sweep, *sweepTime, *decay, *drive, *clip, *click, *level;
    std::array<Voice, 8> voices;
    double sampleRate = 44100.0;
};

// ==================================================================== Synth
// Subtraktiver Synth fuer Stabs, Hoover/Mentasm (Detune + Dive), Rumble-Bass und Leads.
class CoilSynth : public BuiltInProcessor
{
public:
    CoilSynth() : BuiltInProcessor (instrumentBuses())
    {
        wave     = addChoice ("wave", "Wellenform", { "Saw", "Square", "Sine" }, 0);
        voicesP  = addFloat ("voices",   "Unison-Stimmen",      1.0f, 7.0f, 5.0f);
        detune   = addFloat ("detune",   "Detune (Cent)",       0.0f, 80.0f, 18.0f);
        dive     = addFloat ("dive",     "Dive (Halbtoene)",  -24.0f, 24.0f, 0.0f);
        diveTime = addFloat ("divetime", "Dive-Zeit (ms)",      5.0f, 600.0f, 60.0f, 0.5f);
        cutoff   = addFloat ("cutoff",   "Cutoff (Hz)",        40.0f, 18000.0f, 5000.0f, 0.3f);
        reso     = addFloat ("reso",     "Resonanz",            0.0f, 0.95f, 0.2f);
        envAmt   = addFloat ("envamt",   "Filter-Env (Oktaven)", -4.0f, 6.0f, 0.0f);
        envDecay = addFloat ("envdecay", "Filter-Decay (ms)",   20.0f, 1500.0f, 250.0f, 0.5f);
        attack   = addFloat ("attack",   "Attack (ms)",          0.0f, 500.0f, 1.0f, 0.4f);
        decayP   = addFloat ("decay",    "Decay (ms)",           1.0f, 2000.0f, 200.0f, 0.4f);
        sustain  = addFloat ("sustain",  "Sustain",              0.0f, 1.0f, 0.8f);
        release  = addFloat ("release",  "Release (ms)",         1.0f, 2000.0f, 80.0f, 0.4f);
        drive    = addFloat ("drive",    "Drive (dB)",           0.0f, 36.0f, 0.0f);
        level    = addFloat ("level",    "Level (dB)",         -30.0f, 6.0f, -9.0f);
    }

    const String getName() const override { return "Coil Synth"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    void prepareToPlay (double sr, int) override
    {
        sampleRate = sr;
        for (auto& v : voices) { v.active = false; v.adsr.setSampleRate (sr); }
    }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer& midi) override
    {
        buf.clear();
        const int n = buf.getNumSamples();
        int pos = 0;
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            const int at = jlimit (pos, n, meta.samplePosition);
            render (buf, pos, at - pos);
            pos = at;
            if (m.isNoteOn())            noteOn (m.getNoteNumber(), m.getFloatVelocity());
            else if (m.isNoteOff())      noteOff (m.getNoteNumber());
            else if (m.isAllSoundOff())  for (auto& v : voices) v.active = false;
            else if (m.isAllNotesOff())  for (auto& v : voices) if (v.active) releaseVoice (v);
        }
        render (buf, pos, n - pos);
    }

private:
    static constexpr int kUnison = 7;

    struct Voice
    {
        bool active = false, released = false;
        int note = 0;
        float vel = 1.0f, diveEnv = 1.0f, filtEnv = 1.0f;
        double hz = 440.0;
        double phase[kUnison] {};
        SVF fl, fr;
        ADSR adsr;
        uint64 age = 0;
    };

    ADSR::Parameters adsrParams() const
    {
        return { attack->get() * 0.001f, decayP->get() * 0.001f, sustain->get(), release->get() * 0.001f };
    }

    void releaseVoice (Voice& v)
    {
        v.released = true;
        auto p = adsrParams();
        v.adsr.setParameters (p);
        v.adsr.noteOff();
    }

    void noteOn (int note, float vel)
    {
        Voice* v = nullptr;
        for (auto& c : voices) if (! c.active) { v = &c; break; }
        if (v == nullptr)
        {
            v = &voices[0];
            for (auto& c : voices) if (c.age > v->age) v = &c;
        }
        v->active = true; v->released = false;
        v->note = note; v->vel = vel;
        v->hz = 440.0 * std::pow (2.0, (note - 69) / 12.0);
        v->diveEnv = 1.0f; v->filtEnv = 1.0f; v->age = 0;
        for (int u = 0; u < kUnison; ++u) v->phase[u] = (double) u * 0.137;
        v->fl.reset(); v->fr.reset();
        v->adsr.setSampleRate (sampleRate);
        v->adsr.setParameters (adsrParams());
        v->adsr.noteOn();
    }

    void noteOff (int note)
    {
        for (auto& v : voices)
            if (v.active && ! v.released && v.note == note)
                releaseVoice (v);
    }

    static float polyBlep (double t, double dt)
    {
        if (t < dt)       { t /= dt; return (float) (t + t - t * t - 1.0); }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); }
        return 0.0f;
    }

    void render (AudioBuffer<float>& buf, int start, int num)
    {
        if (num <= 0) return;
        const double sr = sampleRate;
        const int nv = jlimit (1, kUnison, (int) std::lround (voicesP->get()));
        const int waveIdx = wave->getIndex();
        const float detCents = detune->get();
        const float diveSt = dive->get();
        const float diveTau = jmax (1.0f, diveTime->get()) * 0.001f;
        const float envTau = jmax (1.0f, envDecay->get()) * 0.001f;
        const float cut = cutoff->get(), res = reso->get(), eAmt = envAmt->get();
        const float gain = Decibels::decibelsToGain (drive->get());
        const float lvl = Decibels::decibelsToGain (level->get());
        const float norm = 1.0f / std::sqrt ((float) nv);

        float gl[kUnison], gr[kUnison], ratio[kUnison];
        for (int u = 0; u < nv; ++u)
        {
            const float p = nv > 1 ? (float) u / (float) (nv - 1) * 2.0f - 1.0f : 0.0f;   // -1..1
            ratio[u] = std::pow (2.0f, p * detCents / 1200.0f);
            gl[u] = 0.5f * (1.0f - p * 0.8f) * norm * 1.4f;
            gr[u] = 0.5f * (1.0f + p * 0.8f) * norm * 1.4f;
        }

        float* l = chan (buf, 0, start);
        float* r = chan (buf, 1, start);
        const bool stereo = buf.getNumChannels() > 1;
        constexpr int kSub = 32;

        for (auto& v : voices)
        {
            if (! v.active) continue;

            for (int s0 = 0; s0 < num && v.active; s0 += kSub)
            {
                const int m = jmin (kSub, num - s0);
                const float dt = (float) m / (float) sr;
                v.diveEnv *= std::exp (-dt / diveTau);
                v.filtEnv *= std::exp (-dt / envTau);
                const double f0 = v.hz * std::pow (2.0, (double) (diveSt * v.diveEnv) / 12.0);
                const float fc = cut * std::pow (2.0f, eAmt * v.filtEnv);
                v.fl.set (fc, (float) sr, res);   // set() aendert nur Koeffizienten, nicht den Zustand
                v.fr.set (fc, (float) sr, res);

                for (int i = 0; i < m; ++i)
                {
                    float oL = 0.0f, oR = 0.0f;
                    if (waveIdx == 2)
                    {
                        v.phase[0] += f0 / sr; v.phase[0] -= std::floor (v.phase[0]);
                        const float s = (float) std::sin (MathConstants<double>::twoPi * v.phase[0]);
                        oL = oR = s * 0.7f;
                    }
                    else
                    {
                        for (int u = 0; u < nv; ++u)
                        {
                            const double inc = f0 * (double) ratio[u] / sr;
                            v.phase[u] += inc; v.phase[u] -= std::floor (v.phase[u]);
                            float s;
                            if (waveIdx == 0)
                                s = (float) (2.0 * v.phase[u] - 1.0) - polyBlep (v.phase[u], inc);
                            else
                            {
                                s = v.phase[u] < 0.5 ? 1.0f : -1.0f;
                                s += polyBlep (v.phase[u], inc);
                                s -= polyBlep (std::fmod (v.phase[u] + 0.5, 1.0), inc);
                            }
                            oL += s * gl[u];
                            oR += s * gr[u];
                        }
                    }

                    float bp, hp;
                    const float env = v.adsr.getNextSample() * v.vel;
                    float yl = v.fl.process (oL, bp, hp) * env;
                    float yr = v.fr.process (oR, bp, hp) * env;
                    if (gain > 1.001f) { yl = std::tanh (yl * gain); yr = std::tanh (yr * gain); }

                    l[s0 + i] += yl * lvl;
                    if (stereo) r[s0 + i] += yr * lvl;
                }
                if (! v.adsr.isActive()) v.active = false;
            }
            ++v.age;
        }
    }

    AudioParameterChoice* wave;
    AudioParameterFloat *voicesP, *detune, *dive, *diveTime, *cutoff, *reso, *envAmt, *envDecay,
                        *attack, *decayP, *sustain, *release, *drive, *level;
    std::array<Voice, 16> voices;
    double sampleRate = 44100.0;
};

// ==================================================================== Sampler
class CoilSampler : public BuiltInProcessor
{
public:
    struct Sample
    {
        AudioBuffer<float> data;
        double sampleRate = 44100.0;
        String path;
    };

    CoilSampler() : BuiltInProcessor (instrumentBuses())
    {
        gain  = addFloat ("gain",  "Gain (dB)",         -24.0f, 12.0f, 0.0f);
        pitch = addFloat ("pitch", "Pitch (Halbtoene)", -24.0f, 24.0f, 0.0f);
    }

    const String getName() const override { return "Coil Sampler"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    bool loadFile (const File& f)
    {
        AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr) return false;

        const int len = (int) jmin ((int64) (reader->sampleRate * 60.0), reader->lengthInSamples);
        if (len <= 0) return false;

        auto s = std::make_shared<Sample>();
        s->data.setSize (2, len);
        s->data.clear();
        reader->read (&s->data, 0, len, 0, true, true);
        if (reader->numChannels == 1)
            s->data.copyFrom (1, 0, s->data, 0, 0, len);
        s->sampleRate = reader->sampleRate;
        s->path = f.getFullPathName();
        {
            SpinLock::ScopedLockType sl (lock);
            sample = s;
        }
        return true;
    }

    String getSamplePath() const
    {
        SpinLock::ScopedLockType sl (lock);
        return sample != nullptr ? sample->path : String();
    }

    void prepareToPlay (double sr, int) override
    {
        sampleRate = sr;
        for (auto& v : voices) v.active = false;
    }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer& midi) override
    {
        buf.clear();
        std::shared_ptr<const Sample> cur;
        {
            SpinLock::ScopedLockType sl (lock);
            cur = sample;
        }
        const int n = buf.getNumSamples();
        int pos = 0;
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            const int at = jlimit (pos, n, meta.samplePosition);
            render (buf, pos, at - pos);
            pos = at;
            if (m.isNoteOn() && cur != nullptr)
                trigger (cur, m.getNoteNumber(), m.getFloatVelocity());
            else if (m.isAllSoundOff() || m.isAllNotesOff())
                for (auto& v : voices) v.sample = nullptr, v.active = false;
        }
        render (buf, pos, n - pos);
    }

protected:
    void saveExtra (XmlElement& xml) override { xml.setAttribute ("file", getSamplePath()); }
    void loadExtra (const XmlElement& xml) override
    {
        const File f (xml.getStringAttribute ("file"));
        if (f.existsAsFile()) loadFile (f);
    }

private:
    struct Voice
    {
        bool active = false;
        double pos = 0.0, inc = 1.0;
        float vel = 1.0f;
        uint64 age = 0;
        std::shared_ptr<const Sample> sample;
    };

    void trigger (const std::shared_ptr<const Sample>& s, int note, float vel)
    {
        Voice* v = nullptr;
        for (auto& c : voices) if (! c.active) { v = &c; break; }
        if (v == nullptr)
        {
            v = &voices[0];
            for (auto& c : voices) if (c.age > v->age) v = &c;
        }
        v->sample = s;
        v->active = true;
        v->pos = 0.0;
        v->vel = vel;
        v->age = 0;
        v->inc = std::pow (2.0, ((note - 60) + (double) pitch->get()) / 12.0) * s->sampleRate / sampleRate;
    }

    void render (AudioBuffer<float>& buf, int start, int num)
    {
        if (num <= 0) return;
        const float g = Decibels::decibelsToGain (gain->get());
        float* l = chan (buf, 0, start);
        float* r = chan (buf, 1, start);
        const bool stereo = buf.getNumChannels() > 1;

        for (auto& v : voices)
        {
            if (! v.active || v.sample == nullptr) continue;
            const auto& d = v.sample->data;
            const int len = d.getNumSamples();
            const float* sl = d.getReadPointer (0);
            const float* sr2 = d.getReadPointer (1);
            for (int i = 0; i < num; ++i)
            {
                const int idx = (int) v.pos;
                if (idx + 1 >= len) { v.active = false; v.sample = nullptr; break; }
                const float fr = (float) (v.pos - idx);
                const float a = sl[idx] + (sl[idx + 1] - sl[idx]) * fr;
                const float b = sr2[idx] + (sr2[idx + 1] - sr2[idx]) * fr;
                l[i] += a * g * v.vel;
                if (stereo) r[i] += b * g * v.vel;
                v.pos += v.inc;
            }
            ++v.age;
        }
    }

    AudioParameterFloat *gain, *pitch;
    mutable SpinLock lock;
    std::shared_ptr<const Sample> sample;
    std::array<Voice, 16> voices;
    double sampleRate = 44100.0;
};

// ==================================================================== Effekte
// Distortion: das wichtigste Werkzeug fuer Gabber/Frenchcore (Kick- und Bass-Bus).
class CoilDistortion : public BuiltInProcessor
{
public:
    CoilDistortion() : BuiltInProcessor (effectBuses())
    {
        drive = addFloat ("drive", "Drive (dB)", 0.0f, 60.0f, 18.0f);
        mode  = addChoice ("mode", "Modus", { "Soft", "Hard", "Fold" }, 1);
        tone  = addFloat ("tone", "Tone (Hz)", 500.0f, 20000.0f, 12000.0f, 0.3f);
        mix   = addFloat ("mix", "Mix", 0.0f, 1.0f, 1.0f);
        level = addFloat ("level", "Level (dB)", -24.0f, 6.0f, -6.0f);
    }

    const String getName() const override { return "Coil Distortion"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    void prepareToPlay (double sr, int) override
    {
        sampleRate = sr;
        for (auto& f : lp) f.reset();
    }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer&) override
    {
        const int n = buf.getNumSamples();
        const float g = Decibels::decibelsToGain (drive->get());
        const float lvl = Decibels::decibelsToGain (level->get());
        const float mx = mix->get();
        const int md = mode->getIndex();
        for (int c = 0; c < jmin (2, buf.getNumChannels()); ++c)
        {
            lp[c].set (tone->get(), (float) sampleRate, 0.1f);
            float* d = buf.getWritePointer (c);
            for (int i = 0; i < n; ++i)
            {
                const float x = d[i], xd = x * g;
                float y;
                if (md == 0)      y = std::tanh (xd);
                else if (md == 1) y = jlimit (-1.0f, 1.0f, xd);
                else              y = std::sin (xd * MathConstants<float>::halfPi);
                y = lp[c].lowpass (y);
                d[i] = (x * (1.0f - mx) + y * mx) * lvl;
            }
        }
    }

private:
    AudioParameterFloat *drive, *tone, *mix, *level;
    AudioParameterChoice* mode;
    SVF lp[2];
    double sampleRate = 44100.0;
};

class CoilFilter : public BuiltInProcessor
{
public:
    CoilFilter() : BuiltInProcessor (effectBuses())
    {
        mode   = addChoice ("mode", "Modus", { "Lowpass", "Highpass", "Bandpass" }, 0);
        cutoff = addFloat ("cutoff", "Cutoff (Hz)", 20.0f, 20000.0f, 800.0f, 0.3f);
        reso   = addFloat ("reso", "Resonanz", 0.0f, 0.95f, 0.3f);
        mix    = addFloat ("mix", "Mix", 0.0f, 1.0f, 1.0f);
    }

    const String getName() const override { return "Coil Filter"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    void prepareToPlay (double sr, int) override { sampleRate = sr; for (auto& f : flt) f.reset(); }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer&) override
    {
        const int n = buf.getNumSamples();
        const int md = mode->getIndex();
        const float mx = mix->get();
        for (int c = 0; c < jmin (2, buf.getNumChannels()); ++c)
        {
            flt[c].set (cutoff->get(), (float) sampleRate, reso->get());
            float* d = buf.getWritePointer (c);
            for (int i = 0; i < n; ++i)
            {
                float bp, hp;
                const float lo = flt[c].process (d[i], bp, hp);
                const float y = md == 0 ? lo : (md == 1 ? hp : bp);
                d[i] = d[i] * (1.0f - mx) + y * mx;
            }
        }
    }

private:
    AudioParameterChoice* mode;
    AudioParameterFloat *cutoff, *reso, *mix;
    SVF flt[2];
    double sampleRate = 44100.0;
};

class CoilReverb : public BuiltInProcessor
{
public:
    CoilReverb() : BuiltInProcessor (effectBuses())
    {
        room  = addFloat ("room", "Raum", 0.0f, 1.0f, 0.7f);
        damp  = addFloat ("damp", "Daempfung", 0.0f, 1.0f, 0.5f);
        width = addFloat ("width", "Breite", 0.0f, 1.0f, 1.0f);
        wet   = addFloat ("wet", "Wet", 0.0f, 1.0f, 0.3f);
    }

    const String getName() const override { return "Coil Reverb"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    void prepareToPlay (double sr, int) override { reverb.setSampleRate (sr); reverb.reset(); }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer&) override
    {
        Reverb::Parameters p;
        p.roomSize = room->get();
        p.damping = damp->get();
        p.width = width->get();
        p.wetLevel = wet->get();
        p.dryLevel = 1.0f - wet->get() * 0.5f;
        p.freezeMode = 0.0f;
        reverb.setParameters (p);
        if (buf.getNumChannels() >= 2)
            reverb.processStereo (buf.getWritePointer (0), buf.getWritePointer (1), buf.getNumSamples());
        else
            reverb.processMono (buf.getWritePointer (0), buf.getNumSamples());
    }

private:
    AudioParameterFloat *room, *damp, *width, *wet;
    Reverb reverb;
};


// Transport-synchrones Ducking (Sidechain-Ersatz): bei jedem Beat sackt der Pegel ab und kommt zurueck.
// Das ist der "Pump" zwischen Kick und Bass bzw. Rumble im Frenchcore/Gabber.
struct BeatDuck
{
    std::vector<float> gain = std::vector<float> ((size_t) kMaxChunk, 1.0f);
    float smooth = 1.0f;

    void compute (AudioPlayHead* ph, double sr, int n, double rateBeats, float depth, float releaseMs)
    {
        double ppq = 0.0, bpm = 120.0;
        bool playing = false;
        if (ph != nullptr)
            if (auto pos = ph->getPosition())
                if (pos->getIsPlaying())
                    if (auto p = pos->getPpqPosition())
                    {
                        playing = true;
                        ppq = *p;
                        if (auto b = pos->getBpm()) bpm = jmax (10.0, *b);
                    }

        n = jmin (n, (int) gain.size());
        const double ppqPerSample = bpm / 60.0 / sr;
        const float tau = jmax (0.005f, releaseMs * 0.001f / 3.0f);
        const float att = 0.0015f;
        const float coef = 1.0f - std::exp (-1.0f / (0.0006f * (float) sr));
        for (int i = 0; i < n; ++i)
        {
            float target = 1.0f;
            if (playing)
            {
                const double phase = std::fmod (ppq + (double) i * ppqPerSample, rateBeats);
                const float sec = (float) (phase * 60.0 / bpm);
                const float env = sec < att ? sec / att : std::exp (-(sec - att) / tau);
                target = 1.0f - depth * env;
            }
            smooth += (target - smooth) * coef;
            gain[(size_t) i] = smooth;
        }
    }
};

class CoilPump : public BuiltInProcessor
{
public:
    CoilPump() : BuiltInProcessor (effectBuses())
    {
        depth   = addFloat ("depth", "Tiefe", 0.0f, 1.0f, 0.85f);
        release = addFloat ("release", "Release (ms)", 30.0f, 800.0f, 190.0f, 0.5f);
        rate    = addChoice ("rate", "Raster", { "1/4 (jeder Beat)", "1/8", "1/16" }, 0);
    }

    const String getName() const override { return "Coil Pump"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    void prepareToPlay (double sr, int) override { sampleRate = sr; duck.smooth = 1.0f; }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer&) override
    {
        static const double beats[] = { 1.0, 0.5, 0.25 };
        const int n = buf.getNumSamples();
        duck.compute (getPlayHead(), sampleRate, n, beats[rate->getIndex()], depth->get(), release->get());
        for (int c = 0; c < jmin (2, buf.getNumChannels()); ++c)
        {
            float* d = buf.getWritePointer (c);
            for (int i = 0; i < jmin (n, (int) duck.gain.size()); ++i) d[i] *= duck.gain[(size_t) i];
        }
    }

private:
    AudioParameterFloat *depth, *release;
    AudioParameterChoice* rate;
    BeatDuck duck;
    double sampleRate = 44100.0;
};

// Rumble: Kick -> Hall -> Verzerrung -> Tiefpass, rhythmisch gepumpt. Wird parallel zum Originalsignal
// addiert. Auf den Kick-Insert gelegt entsteht der typische Frenchcore-Rumble / Reverse-Bass-Teppich.
class CoilRumble : public BuiltInProcessor
{
public:
    CoilRumble() : BuiltInProcessor (effectBuses())
    {
        size    = addFloat ("size", "Hall-Groesse", 0.0f, 1.0f, 0.9f);
        lowpass = addFloat ("lowpass", "Tiefpass (Hz)", 40.0f, 1000.0f, 220.0f, 0.5f);
        drive   = addFloat ("drive", "Drive (dB)", 0.0f, 36.0f, 12.0f);
        depth   = addFloat ("depth", "Pump-Tiefe", 0.0f, 1.0f, 0.85f);
        release = addFloat ("release", "Pump-Release (ms)", 30.0f, 800.0f, 200.0f, 0.5f);
        level   = addFloat ("level", "Rumble-Pegel (dB)", -30.0f, 12.0f, -6.0f);
    }

    const String getName() const override { return "Coil Rumble"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    void prepareToPlay (double sr, int) override
    {
        sampleRate = sr;
        reverb.setSampleRate (sr);
        reverb.reset();
        wet.setSize (2, kMaxChunk);
        for (auto& ch : lp) for (auto& f : ch) f.reset();
        duck.smooth = 1.0f;
    }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer&) override
    {
        const int n = jmin (buf.getNumSamples(), kMaxChunk);
        if (buf.getNumChannels() < 2 || n <= 0) return;

        for (int c = 0; c < 2; ++c) wet.copyFrom (c, 0, buf, c, 0, n);

        Reverb::Parameters p;
        p.roomSize = size->get();
        p.damping = 0.6f;
        p.width = 0.5f;
        p.wetLevel = 1.0f;
        p.dryLevel = 0.0f;
        p.freezeMode = 0.0f;
        reverb.setParameters (p);
        reverb.processStereo (wet.getWritePointer (0), wet.getWritePointer (1), n);

        duck.compute (getPlayHead(), sampleRate, n, 1.0, depth->get(), release->get());
        const float g = Decibels::decibelsToGain (drive->get());
        const float lvl = Decibels::decibelsToGain (level->get());
        for (int c = 0; c < 2; ++c)
        {
            lp[c][0].set (lowpass->get(), (float) sampleRate, 0.15f);
            lp[c][1].set (lowpass->get(), (float) sampleRate, 0.15f);
            float* w = wet.getWritePointer (c);
            float* d = buf.getWritePointer (c);
            for (int i = 0; i < n; ++i)
            {
                float x = std::tanh (w[i] * g * 0.25f);
                x = lp[c][1].lowpass (lp[c][0].lowpass (x));
                d[i] += x * duck.gain[(size_t) i] * lvl;
            }
        }
    }

private:
    AudioParameterFloat *size, *lowpass, *drive, *depth, *release, *level;
    Reverb reverb;
    AudioBuffer<float> wet;
    SVF lp[2][2];
    BeatDuck duck;
    double sampleRate = 44100.0;
};

// ==================================================================== Fabrik
namespace builtin
{
    struct Info { const char* id; const char* name; bool instrument; };

    inline const std::vector<Info>& all()
    {
        static const std::vector<Info> v = {
            { "coil:kick",    "Coil Kick",       true  },
            { "coil:synth",   "Coil Synth",      true  },
            { "coil:sampler", "Coil Sampler",    true  },
            { "coil:dist",    "Coil Distortion", false },
            { "coil:filter",  "Coil Filter",     false },
            { "coil:reverb",  "Coil Reverb",     false },
            { "coil:pump",    "Coil Pump (Sidechain)",        false },
            { "coil:rumble",  "Coil Rumble (Reverse-Bass)",   false },
        };
        return v;
    }

    inline std::unique_ptr<AudioProcessor> create (const String& id)
    {
        if (id == "coil:kick")    return std::make_unique<CoilKick>();
        if (id == "coil:synth")   return std::make_unique<CoilSynth>();
        if (id == "coil:sampler") return std::make_unique<CoilSampler>();
        if (id == "coil:dist")    return std::make_unique<CoilDistortion>();
        if (id == "coil:filter")  return std::make_unique<CoilFilter>();
        if (id == "coil:reverb")  return std::make_unique<CoilReverb>();
        if (id == "coil:pump")    return std::make_unique<CoilPump>();
        if (id == "coil:rumble")  return std::make_unique<CoilRumble>();
        return nullptr;
    }

    inline bool isInstrument (const String& id)
    {
        for (auto& i : all()) if (id == i.id) return i.instrument;
        return false;
    }

    inline void setParam (AudioProcessor& p, const String& paramId, float realValue)
    {
        for (auto* prm : p.getParameters())
            if (auto* r = dynamic_cast<RangedAudioParameter*> (prm))
                if (r->paramID == paramId)
                {
                    r->setValueNotifyingHost (r->convertTo0to1 (realValue));
                    return;
                }
    }
}


// ==================================================================== Presets
namespace presets
{
    struct Preset { const char* name; std::vector<std::pair<const char*, float>> v; };

    inline Preset K (const char* n, float tune, float sweep, float sweepTime, float decay, float drive, float clip, float click, float level)
    {
        return { n, { { "tune", tune }, { "sweep", sweep }, { "sweeptime", sweepTime }, { "decay", decay },
                      { "drive", drive }, { "clip", clip }, { "click", click }, { "level", level } } };
    }

    inline Preset S (const char* n, float wave, float voices, float detune, float dive, float diveTime, float cutoff, float reso,
                     float envAmt, float envDecay, float attack, float decay, float sustain, float release, float drive, float level)
    {
        return { n, { { "wave", wave }, { "voices", voices }, { "detune", detune }, { "dive", dive }, { "divetime", diveTime },
                      { "cutoff", cutoff }, { "reso", reso }, { "envamt", envAmt }, { "envdecay", envDecay }, { "attack", attack },
                      { "decay", decay }, { "sustain", sustain }, { "release", release }, { "drive", drive }, { "level", level } } };
    }

    inline const std::vector<Preset>& kick()
    {
        static const std::vector<Preset> v = {
            K ("Frenchcore Hard",            52.f, 480.f, 50.f, 380.f, 32.f, 0.70f, 0.35f, -6.f),
            K ("Frenchcore Rolling (kurz)",  55.f, 380.f, 40.f, 230.f, 28.f, 0.60f, 0.30f, -6.f),
            K ("Gabber Rotterdam",           46.f, 650.f, 70.f, 520.f, 42.f, 0.90f, 0.25f, -7.f),
            K ("Gabber Early 90s (weich)",   58.f, 300.f, 60.f, 420.f, 20.f, 0.30f, 0.20f, -6.f),
            K ("Uptempo / Terror",           44.f, 900.f, 90.f, 650.f, 46.f, 1.00f, 0.40f, -8.f),
            K ("Industrial Punch",           60.f, 700.f, 25.f, 200.f, 36.f, 0.80f, 0.60f, -7.f),
            K ("Rumble-Layer (Hall-Futter)", 48.f, 200.f, 60.f, 520.f, 6.f,  0.10f, 0.00f, -10.f),
            K ("Tribe Tom hoch",            118.f, 120.f, 40.f, 170.f, 6.f,  0.10f, 0.50f, -9.f),
            K ("Tribe Tom tief",             84.f, 120.f, 40.f, 190.f, 6.f,  0.10f, 0.50f, -9.f),
        };
        return v;
    }

    inline const std::vector<Preset>& synth()
    {
        static const std::vector<Preset> v = {
            //  Wave 0=Saw 1=Square 2=Sine
            S ("Hoover / Mentasm",           0, 7, 45, -12, 110, 4200, 0.25f, 0.0f, 250, 3, 400, 0.8f, 150, 14, -9),
            S ("Reverse Bass (Frenchcore)",  0, 1,  0,   0,  60,  600, 0.30f, 1.0f, 120, 0, 120, 0.7f,  40, 18, -6),
            S ("Gabber Stab",                1, 3, 20,  -7,  70, 3000, 0.30f, 0.0f, 250, 1, 140, 0.2f,  70, 18, -9),
            S ("Screech Lead",               0, 5, 30,   5,  40, 7000, 0.50f, 0.0f, 250, 1, 200, 1.0f, 120, 22, -10),
            S ("Sub-Sinus",                  2, 1,  0,   0,  60,18000, 0.00f, 0.0f, 250, 0, 200, 1.0f,  60,  0, -8),
            S ("Acid-Bass",                  0, 1,  0,   0,  60,  500, 0.80f, 3.0f, 160, 0, 160, 0.5f,  50, 10, -8),
        };
        return v;
    }

    inline const std::vector<Preset>& forId (const String& id)
    {
        static const std::vector<Preset> none;
        if (id == "coil:kick")  return kick();
        if (id == "coil:synth") return synth();
        return none;
    }

    inline void apply (AudioProcessor& p, const Preset& pr)
    {
        for (auto& kv : pr.v) builtin::setParam (p, kv.first, kv.second);
    }

    inline bool applyByName (AudioProcessor* p, const String& id, const String& name)
    {
        if (p == nullptr) return false;
        for (auto& pr : forId (id))
            if (name == pr.name) { apply (*p, pr); return true; }
        return false;
    }
}
