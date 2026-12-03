#include "Project.h"

// ------------------------------------------------------------------ PluginSlot
String PluginSlot::displayName() const
{
    if (proc == nullptr) return {};
    if (id.startsWith ("coil:")) return proc->getName();
    return desc.name.isNotEmpty() ? desc.name : proc->getName();
}

void PluginSlot::prepare (double sampleRate, AudioPlayHead* playHead)
{
    if (proc == nullptr) return;
    proc->setPlayHead (playHead);
    proc->setRateAndBufferSizeDetails (sampleRate, kMaxChunk);
    proc->prepareToPlay (sampleRate, kMaxChunk);
    scratch.setSize (jmax (2, proc->getTotalNumInputChannels(), proc->getTotalNumOutputChannels()),
                     kMaxChunk, false, true, true);
}

void PluginSlot::process (AudioBuffer<float>& stereo, MidiBuffer& midi, bool instrument)
{
    if (proc == nullptr) return;

    const int n = stereo.getNumSamples();
    if (bypass.load())
    {
        if (instrument) stereo.clear();
        return;
    }
    if (n > scratch.getNumSamples() || scratch.getNumChannels() < 2) return;

    scratch.clear (0, n);
    if (! instrument)
        for (int c = 0; c < 2; ++c)
            scratch.copyFrom (c, 0, stereo, c, 0, n);

    AudioBuffer<float> view (scratch.getArrayOfWritePointers(), scratch.getNumChannels(), n);
    proc->processBlock (view, midi);

    const int outCh = proc->getTotalNumOutputChannels();
    stereo.copyFrom (0, 0, view, 0, 0, n);
    stereo.copyFrom (1, 0, view, outCh > 1 ? 1 : 0, 0, n);
}

// ------------------------------------------------------------------ Project
Project::Project()
{
    clearAll();
}

void Project::clearAll()
{
    const ScopedLock sl (lock);

    channels.clear();
    patterns.clear();
    clips.clear();
    mixer.clear();

    for (int i = 0; i < kNumTracks; ++i)
    {
        auto t = std::make_unique<MixerTrack>();
        t->name = i == 0 ? String ("Master") : "Insert " + String (i);
        mixer.push_back (std::move (t));
    }

    auto p = std::make_unique<Pattern>();
    p->name = "Pattern 1";
    patterns.push_back (std::move (p));

    undoStack.clear();
    redoStack.clear();
    currentPattern = 0;
    selectedChannel = -1;
    selectedTrack = 1;
    nextChannelId = 1;
    bpm = 190.0;
    songMode = false;
    masterDriveDb = 0.0f;
    masterClip = true;
    name = "Unbenannt";
}

void Project::prepareAll (double sampleRate, AudioPlayHead* playHead)
{
    const ScopedLock sl (lock);
    sampleRateHint = sampleRate;

    for (auto& c : channels)
    {
        c->live.reset (sampleRate);
        c->instrument.prepare (sampleRate, playHead);
    }
    for (auto& t : mixer)
        for (auto& s : t->fx)
            s.prepare (sampleRate, playHead);
}

// ------------------------------------------------------------------ Kanaele
Channel* Project::addChannel (const String& n, Colour c, int track)
{
    const ScopedLock sl (lock);
    if ((int) channels.size() >= kMaxChannels) return nullptr;

    auto ch = std::make_unique<Channel>();
    ch->id = nextChannelId++;
    ch->name = n;
    ch->colour = c;
    ch->mixerTrack = jlimit (0, kNumTracks - 1, track);
    ch->live.reset (sampleRateHint.load());
    channels.push_back (std::move (ch));
    selectedChannel = channels.back()->id;
    return channels.back().get();
}

void Project::removeChannel (int channelId)
{
    const ScopedLock sl (lock);
    for (size_t i = 0; i < channels.size(); ++i)
    {
        if (channels[i]->id == channelId)
        {
            channels.erase (channels.begin() + (std::ptrdiff_t) i);
            break;
        }
    }
    for (auto& p : patterns) p->notes.erase (channelId);

    if (selectedChannel == channelId)
        selectedChannel = channels.empty() ? -1 : channels.back()->id;
}

Channel* Project::findChannel (int channelId) const
{
    for (auto& c : channels)
        if (c->id == channelId) return c.get();
    return nullptr;
}

// ------------------------------------------------------------------ Patterns
int Project::addPattern()
{
    const ScopedLock sl (lock);
    auto p = std::make_unique<Pattern>();
    p->name = "Pattern " + String ((int) patterns.size() + 1);
    patterns.push_back (std::move (p));
    return (int) patterns.size() - 1;
}

void Project::setPatternLength (int pattern, int bars)
{
    pushUndo();
    const ScopedLock sl (lock);
    if (! isPositiveAndBelow (pattern, (int) patterns.size())) return;
    auto& p = *patterns[(size_t) pattern];
    p.lengthBars = jlimit (1, 16, bars);
    const int len = p.lengthTicks();
    for (auto& kv : p.notes)
    {
        auto& v = kv.second;
        v.erase (std::remove_if (v.begin(), v.end(), [len] (const Note& n) { return n.start >= len; }), v.end());
        for (auto& n : v) n.length = jmin (n.length, len - n.start);
    }
}

// ------------------------------------------------------------------ Noten
const std::vector<Note>* Project::notesFor (int pattern, int channelId) const
{
    if (! isPositiveAndBelow (pattern, (int) patterns.size())) return nullptr;
    auto& m = patterns[(size_t) pattern]->notes;
    auto it = m.find (channelId);
    return it == m.end() ? nullptr : &it->second;
}

int Project::addNote (int pattern, int channelId, const Note& n)
{
    const ScopedLock sl (lock);
    if (! isPositiveAndBelow (pattern, (int) patterns.size())) return -1;
    auto& v = patterns[(size_t) pattern]->notes[channelId];
    v.push_back (n);
    return (int) v.size() - 1;
}

void Project::removeNote (int pattern, int channelId, int index)
{
    int key = -1;
    {
        const ScopedLock sl (lock);
        if (! isPositiveAndBelow (pattern, (int) patterns.size())) return;
        auto& m = patterns[(size_t) pattern]->notes;
        auto it = m.find (channelId);
        if (it == m.end() || ! isPositiveAndBelow (index, (int) it->second.size())) return;
        key = it->second[(size_t) index].key;
        it->second.erase (it->second.begin() + index);
    }
    if (auto* c = findChannel (channelId))
        c->sendLive (MidiMessage::noteOff (1, key));   // haengende Note vermeiden
}

void Project::removeNotesAtTick (int pattern, int channelId, int tick)
{
    std::vector<int> keys;
    {
        const ScopedLock sl (lock);
        if (! isPositiveAndBelow (pattern, (int) patterns.size())) return;
        auto& m = patterns[(size_t) pattern]->notes;
        auto it = m.find (channelId);
        if (it == m.end()) return;
        auto& v = it->second;
        for (auto& n : v) if (n.start == tick) keys.push_back (n.key);
        v.erase (std::remove_if (v.begin(), v.end(), [tick] (const Note& n) { return n.start == tick; }), v.end());
    }
    if (auto* c = findChannel (channelId))
        for (int k : keys) c->sendLive (MidiMessage::noteOff (1, k));
}

void Project::editNote (int pattern, int channelId, int index, const std::function<void (Note&)>& fn)
{
    const ScopedLock sl (lock);
    if (! isPositiveAndBelow (pattern, (int) patterns.size())) return;
    auto& m = patterns[(size_t) pattern]->notes;
    auto it = m.find (channelId);
    if (it == m.end() || ! isPositiveAndBelow (index, (int) it->second.size())) return;
    fn (it->second[(size_t) index]);
}

bool Project::hasNoteAtTick (int pattern, int channelId, int tick) const
{
    if (auto* v = notesFor (pattern, channelId))
        for (auto& n : *v)
            if (n.start == tick) return true;
    return false;
}

// ------------------------------------------------------------------ Generatoren
void Project::generate (int pattern, int channelId, Gen g, int key, int vel)
{
    pushUndo();
    std::vector<int> removeKeys;
    {
        const ScopedLock sl (lock);
        if (! isPositiveAndBelow (pattern, (int) patterns.size())) return;
        auto& pat = *patterns[(size_t) pattern];
        auto& v = pat.notes[channelId];

        if (g == Gen::Clear)
        {
            for (auto& n : v) removeKeys.push_back (n.key);
            v.clear();
        }
        else
        {
            const int bars = pat.lengthBars;
            auto add = [&] (int bar, int step, int len = 1, int velocity = -1)
            {
                Note n;
                n.start  = bar * kBarTicks + step * kStepTicks;
                n.length = jmax (1, len) * kStepTicks - 2;
                n.key    = key;
                n.vel    = velocity < 0 ? vel : velocity;
                if (n.start + n.length <= pat.lengthTicks()) v.push_back (n);
            };
            auto clearAtKey = [&]
            {
                v.erase (std::remove_if (v.begin(), v.end(), [key] (const Note& n) { return n.key == key; }), v.end());
            };

            switch (g)
            {
                case Gen::Kicks4:   clearAtKey(); for (int b = 0; b < bars; ++b) for (int s = 0; s < 16; s += 4) add (b, s, 2); break;
                case Gen::Kicks8:   clearAtKey(); for (int b = 0; b < bars; ++b) for (int s = 0; s < 16; s += 2) add (b, s); break;
                case Gen::Kicks16:  clearAtKey(); for (int b = 0; b < bars; ++b) for (int s = 0; s < 16; ++s) add (b, s, 1, s % 4 == 0 ? vel : jmax (1, vel - 20)); break;
                case Gen::Offbeat:  clearAtKey(); for (int b = 0; b < bars; ++b) for (int s = 2; s < 16; s += 4) add (b, s, 1); break;
                case Gen::ReverseBass:
                    clearAtKey();
                    for (int b = 0; b < bars; ++b)
                        for (int s : { 1, 2, 3, 5, 6, 7, 9, 10, 11, 13, 14, 15 }) add (b, s);
                    break;
                case Gen::RollFill:
                    for (int s = 12; s < 16; ++s) add (bars - 1, s, 1, 100 + (s - 12) * 6);
                    break;
                case Gen::Euclid5: case Gen::Euclid7: case Gen::Euclid9:
                {
                    const int k = g == Gen::Euclid5 ? 5 : g == Gen::Euclid7 ? 7 : 9;
                    clearAtKey();
                    for (int b = 0; b < bars; ++b)
                        for (int s = 0; s < 16; ++s)
                            if ((s * k) % 16 < k) add (b, s);
                    break;
                }
                default: break;
            }
        }
    }
    if (auto* c = findChannel (channelId))
        for (int k : removeKeys) c->sendLive (MidiMessage::noteOff (1, k));
    notifyContent();
}

// ------------------------------------------------------------------ Undo / Redo
Project::Snapshot Project::takeSnapshot() const
{
    Snapshot s;
    for (auto& p : patterns) s.patterns.push_back (*p);
    s.clips = clips;
    s.currentPattern = currentPattern.load();
    return s;
}

void Project::restoreSnapshot (const Snapshot& s)
{
    const ScopedLock sl (lock);
    patterns.clear();
    for (auto& p : s.patterns) patterns.push_back (std::make_unique<Pattern> (p));
    if (patterns.empty()) patterns.push_back (std::make_unique<Pattern>());
    clips = s.clips;
    currentPattern = jlimit (0, (int) patterns.size() - 1, s.currentPattern);
}

void Project::pushUndo()
{
    const ScopedLock sl (lock);
    undoStack.push_back (takeSnapshot());
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

bool Project::undo()
{
    {
        const ScopedLock sl (lock);
        if (undoStack.empty()) return false;
        redoStack.push_back (takeSnapshot());
        auto s = std::move (undoStack.back());
        undoStack.pop_back();
        restoreSnapshot (s);
    }
    notifyStructure();
    return true;
}

bool Project::redo()
{
    {
        const ScopedLock sl (lock);
        if (redoStack.empty()) return false;
        undoStack.push_back (takeSnapshot());
        auto s = std::move (redoStack.back());
        redoStack.pop_back();
        restoreSnapshot (s);
    }
    notifyStructure();
    return true;
}

void Project::clearUndo()
{
    const ScopedLock sl (lock);
    undoStack.clear();
    redoStack.clear();
}

// ------------------------------------------------------------------ Playlist
int Project::clipLengthBars (const Clip& c) const
{
    if (! isPositiveAndBelow (c.pattern, (int) patterns.size())) return 1;
    return patterns[(size_t) c.pattern]->lengthBars;
}

bool Project::clipFits (int track, int startBar, int lengthBars, int ignoreIndex) const
{
    if (startBar < 0 || startBar + lengthBars > kPlaylistBars) return false;
    if (! isPositiveAndBelow (track, kPlaylistTracks)) return false;
    for (int i = 0; i < (int) clips.size(); ++i)
    {
        if (i == ignoreIndex) continue;
        auto& c = clips[(size_t) i];
        if (c.track != track) continue;
        const int cl = clipLengthBars (c);
        if (! (startBar + lengthBars <= c.startBar || c.startBar + cl <= startBar))
            return false;
    }
    return true;
}

int Project::addClip (const Clip& c)
{
    const ScopedLock sl (lock);
    clips.push_back (c);
    return (int) clips.size() - 1;
}

void Project::removeClip (int index)
{
    const ScopedLock sl (lock);
    if (isPositiveAndBelow (index, (int) clips.size()))
        clips.erase (clips.begin() + index);
}

void Project::moveClip (int index, int track, int startBar)
{
    const ScopedLock sl (lock);
    if (! isPositiveAndBelow (index, (int) clips.size())) return;
    clips[(size_t) index].track = track;
    clips[(size_t) index].startBar = startBar;
}

int Project::songLengthTicks() const
{
    int end = 0;
    for (auto& c : clips)
        end = jmax (end, (c.startBar + clipLengthBars (c)) * kBarTicks);
    return end;
}
