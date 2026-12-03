#include "PluginHost.h"

// ------------------------------------------------------------------ Editor-Fenster
class EditorWindow : public DocumentWindow
{
public:
    EditorWindow (PluginHost& h, AudioProcessor* p, const String& title)
        : DocumentWindow (title, col::panel, DocumentWindow::closeButton), host (h), proc (p)
    {
        setUsingNativeTitleBar (true);
        AudioProcessorEditor* ed = p->hasEditor() ? p->createEditorIfNeeded()
                                                  : new GenericAudioProcessorEditor (*p);
        if (ed == nullptr) ed = new GenericAudioProcessorEditor (*p);
        setContentOwned (ed, true);
        setResizable (ed->isResizable(), false);
        setAlwaysOnTop (true);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    void closeButtonPressed() override
    {
        auto* p = proc;
        auto& h = host;
        MessageManager::callAsync ([&h, p] { h.closeEditorsFor (p); });
    }

    PluginHost& host;
    AudioProcessor* proc;
};

// ------------------------------------------------------------------ Host
PluginHost::PluginHost (Project& p, Engine& e, ApplicationProperties& props)
    : project (p), engine (e), properties (props)
{
    formats.addDefaultFormats();   // VST3 (und AU auf macOS)

    if (auto* s = properties.getUserSettings())
        if (auto xml = s->getXmlValue ("knownPlugins"))
            known.recreateFromXml (*xml);

    known.addChangeListener (this);
}

PluginHost::~PluginHost()
{
    known.removeChangeListener (this);
    closeAllEditors();
}

void PluginHost::changeListenerCallback (ChangeBroadcaster*)
{
    if (auto* s = properties.getUserSettings())
        if (auto xml = known.createXml())
        {
            s->setValue ("knownPlugins", xml.get());
            properties.saveIfNeeded();
        }
}

File PluginHost::appDir() const
{
    auto d = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Coil");
    d.createDirectory();
    return d;
}

void PluginHost::showError (const String& title, const String& message)
{
    AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, title, message);
}

// ------------------------------------------------------------------ Fenster
void PluginHost::showEditor (PluginSlot& slot, const String& title)
{
    if (slot.proc == nullptr) return;
    for (auto* w : windows)
        if (w->proc == slot.proc.get()) { w->toFront (true); return; }
    windows.add (new EditorWindow (*this, slot.proc.get(), title));
}

void PluginHost::closeEditorsFor (AudioProcessor* p)
{
    for (int i = windows.size(); --i >= 0;)
        if (windows[i]->proc == p)
            windows.remove (i);
}

void PluginHost::closeAllEditors()
{
    windows.clear();
}

void PluginHost::showPluginManager()
{
    auto* comp = new PluginListComponent (formats, known, appDir().getChildFile ("scan_dead_mans_pedal.txt"),
                                          properties.getUserSettings());
    comp->setSize (720, 480);

    DialogWindow::LaunchOptions o;
    o.content.setOwned (comp);
    o.dialogTitle = DE ("Plugin-Verwaltung (VST3)");
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

// ------------------------------------------------------------------ Plugins laden
void PluginHost::configureBuses (AudioProcessor& p, bool instrument)
{
    auto layout = p.getBusesLayout();
    if (! layout.inputBuses.isEmpty())
        layout.inputBuses.getReference (0) = instrument ? AudioChannelSet::disabled() : AudioChannelSet::stereo();
    if (! layout.outputBuses.isEmpty())
        layout.outputBuses.getReference (0) = AudioChannelSet::stereo();

    if (! p.setBusesLayout (layout))
    {
        auto l2 = p.getBusesLayout();
        if (! l2.outputBuses.isEmpty())
            l2.outputBuses.getReference (0) = AudioChannelSet::stereo();
        p.setBusesLayout (l2);
    }
}

void PluginHost::installIntoSlot (PluginSlot& slot, std::unique_ptr<AudioProcessor> proc, const String& id,
                                  const PluginDescription* desc, const MemoryBlock* state)
{
    if (state != nullptr && state->getSize() > 0)
        proc->setStateInformation (state->getData(), (int) state->getSize());

    const double sr = engine.getSampleRate();
    proc->setPlayHead (&engine);
    proc->setRateAndBufferSizeDetails (sr, kMaxChunk);
    proc->prepareToPlay (sr, kMaxChunk);

    AudioBuffer<float> newScratch (jmax (2, proc->getTotalNumInputChannels(), proc->getTotalNumOutputChannels()), kMaxChunk);
    newScratch.clear();

    std::unique_ptr<AudioProcessor> old;
    {
        const ScopedLock sl (project.lock);
        old = std::move (slot.proc);
        slot.proc = std::move (proc);
        slot.id = id;
        slot.desc = desc != nullptr ? *desc : PluginDescription();
        slot.bypass = false;
        slot.scratch.makeCopyOf (newScratch);
    }
    if (old != nullptr)
    {
        closeEditorsFor (old.get());
        old.reset();
    }
    project.notifyStructure();
}

PluginSlot* PluginHost::slotForChannel (int channelId)
{
    if (auto* c = project.findChannel (channelId)) return &c->instrument;
    return nullptr;
}

int PluginHost::addChannelBuiltIn (const String& id, const String& name, Colour c, int track)
{
    auto* ch = project.addChannel (name, c, track);
    if (ch == nullptr) return -1;
    const int cid = ch->id;
    installIntoSlot (ch->instrument, builtin::create (id), id, nullptr, nullptr);
    return cid;
}

void PluginHost::setChannelBuiltIn (int channelId, const String& id)
{
    if (auto* s = slotForChannel (channelId))
        installIntoSlot (*s, builtin::create (id), id, nullptr, nullptr);
}

int PluginHost::addChannelExternal (const PluginDescription& d)
{
    auto* ch = project.addChannel (d.name, channelColour ((int) project.channels.size()), 0);
    if (ch == nullptr) return -1;
    const int cid = ch->id;
    project.notifyStructure();
    setChannelExternal (cid, d);
    return cid;
}

void PluginHost::setChannelExternal (int channelId, const PluginDescription& d, const MemoryBlock* state)
{
    auto st = state != nullptr ? std::make_shared<MemoryBlock> (*state) : std::shared_ptr<MemoryBlock>();
    formats.createPluginInstanceAsync (d, engine.getSampleRate(), kMaxChunk,
        [this, channelId, d, st] (std::unique_ptr<AudioPluginInstance> inst, const String& err)
        {
            if (inst == nullptr)
            {
                showError (DE ("Plugin konnte nicht geladen werden"), d.name + ": " + err);
                return;
            }
            auto* slot = slotForChannel (channelId);
            if (slot == nullptr) return;
            configureBuses (*inst, true);
            installIntoSlot (*slot, std::move (inst), "ext", &d, st.get());
        });
}

void PluginHost::deleteChannel (int channelId)
{
    if (auto* c = project.findChannel (channelId))
        closeEditorsFor (c->instrument.proc.get());
    project.removeChannel (channelId);
    project.notifyStructure();
}

// ------------------------------------------------------------------ Effekte
void PluginHost::setFxBuiltIn (int track, int slot, const String& id)
{
    if (! isPositiveAndBelow (track, kNumTracks) || ! isPositiveAndBelow (slot, kFxSlots)) return;
    installIntoSlot (project.mixer[(size_t) track]->fx[(size_t) slot], builtin::create (id), id, nullptr, nullptr);
}

void PluginHost::setFxExternal (int track, int slot, const PluginDescription& d, const MemoryBlock* state)
{
    if (! isPositiveAndBelow (track, kNumTracks) || ! isPositiveAndBelow (slot, kFxSlots)) return;
    auto st = state != nullptr ? std::make_shared<MemoryBlock> (*state) : std::shared_ptr<MemoryBlock>();
    formats.createPluginInstanceAsync (d, engine.getSampleRate(), kMaxChunk,
        [this, track, slot, d, st] (std::unique_ptr<AudioPluginInstance> inst, const String& err)
        {
            if (inst == nullptr)
            {
                showError (DE ("Plugin konnte nicht geladen werden"), d.name + ": " + err);
                return;
            }
            configureBuses (*inst, false);
            installIntoSlot (project.mixer[(size_t) track]->fx[(size_t) slot], std::move (inst), "ext", &d, st.get());
        });
}

void PluginHost::clearFx (int track, int slot)
{
    if (! isPositiveAndBelow (track, kNumTracks) || ! isPositiveAndBelow (slot, kFxSlots)) return;
    auto& s = project.mixer[(size_t) track]->fx[(size_t) slot];
    std::unique_ptr<AudioProcessor> old;
    {
        const ScopedLock sl (project.lock);
        old = std::move (s.proc);
        s.id = {};
    }
    if (old != nullptr)
    {
        closeEditorsFor (old.get());
        old.reset();
    }
    project.notifyStructure();
}

bool PluginHost::addFxToTrack (int track, const String& builtInId, const PluginDescription* ext)
{
    if (! isPositiveAndBelow (track, kNumTracks)) return false;
    for (int s = 0; s < kFxSlots; ++s)
    {
        if (! project.mixer[(size_t) track]->fx[(size_t) s].isLoaded())
        {
            if (ext != nullptr) setFxExternal (track, s, *ext);
            else                setFxBuiltIn (track, s, builtInId);
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------------ Projekt speichern/laden
static std::unique_ptr<XmlElement> slotToXml (const PluginSlot& s, const char* tag)
{
    if (! s.isLoaded()) return nullptr;
    auto e = std::make_unique<XmlElement> (tag);
    e->setAttribute ("pid", s.id);
    e->setAttribute ("bypass", s.bypass.load());
    if (s.id == "ext")
        if (auto d = s.desc.createXml()) e->addChildElement (d.release());
    MemoryBlock mb;
    s.proc->getStateInformation (mb);
    e->createNewChildElement ("STATE")->addTextElement (mb.toBase64Encoding());
    return e;
}

bool PluginHost::saveProject (const File& f)
{
    XmlElement root ("COILPROJECT");
    root.setAttribute ("version", 1);
    root.setAttribute ("bpm", project.bpm.load());
    root.setAttribute ("songMode", project.songMode.load());
    root.setAttribute ("currentPattern", project.currentPattern.load());
    root.setAttribute ("masterDrive", (double) project.masterDriveDb.load());
    root.setAttribute ("masterClip", project.masterClip.load());

    auto* chs = root.createNewChildElement ("CHANNELS");
    for (auto& c : project.channels)
    {
        auto* e = chs->createNewChildElement ("CHANNEL");
        e->setAttribute ("id", c->id);
        e->setAttribute ("name", c->name);
        e->setAttribute ("colour", c->colour.toString());
        e->setAttribute ("track", c->mixerTrack.load());
        e->setAttribute ("vol", (double) c->volumeDb.load());
        e->setAttribute ("pan", (double) c->pan.load());
        e->setAttribute ("mute", c->mute.load());
        if (auto inst = slotToXml (c->instrument, "INSTRUMENT")) e->addChildElement (inst.release());
    }

    auto* pats = root.createNewChildElement ("PATTERNS");
    for (auto& p : project.patterns)
    {
        auto* e = pats->createNewChildElement ("PATTERN");
        e->setAttribute ("name", p->name);
        e->setAttribute ("bars", p->lengthBars);
        for (auto& kv : p->notes)
        {
            auto* ne = e->createNewChildElement ("NOTES");
            ne->setAttribute ("channel", kv.first);
            String s;
            for (auto& n : kv.second)
                s << n.start << "," << n.length << "," << n.key << "," << n.vel << ";";
            ne->setAttribute ("data", s);
        }
    }

    auto* cl = root.createNewChildElement ("CLIPS");
    for (auto& c : project.clips)
    {
        auto* e = cl->createNewChildElement ("CLIP");
        e->setAttribute ("track", c.track);
        e->setAttribute ("bar", c.startBar);
        e->setAttribute ("pattern", c.pattern);
    }

    auto* mx = root.createNewChildElement ("MIXER");
    for (int t = 0; t < kNumTracks; ++t)
    {
        auto& tr = *project.mixer[(size_t) t];
        auto* e = mx->createNewChildElement ("TRACK");
        e->setAttribute ("index", t);
        e->setAttribute ("name", tr.name);
        e->setAttribute ("vol", (double) tr.volumeDb.load());
        e->setAttribute ("pan", (double) tr.pan.load());
        e->setAttribute ("mute", tr.mute.load());
        e->setAttribute ("solo", tr.solo.load());
        for (int s = 0; s < kFxSlots; ++s)
            if (auto fx = slotToXml (tr.fx[(size_t) s], "FX"))
            {
                fx->setAttribute ("slot", s);
                e->addChildElement (fx.release());
            }
    }

    if (! root.writeTo (f)) return false;
    project.name = f.getFileNameWithoutExtension();
    return true;
}

static MemoryBlock stateFromXml (const XmlElement& e)
{
    MemoryBlock mb;
    if (auto* st = e.getChildByName ("STATE"))
        mb.fromBase64Encoding (st->getAllSubText());
    return mb;
}

bool PluginHost::loadProject (const File& f)
{
    auto xml = XmlDocument::parse (f);
    if (xml == nullptr || ! xml->hasTagName ("COILPROJECT"))
    {
        showError (DE ("Projekt laden"), DE ("Die Datei ist kein gültiges Coil-Projekt."));
        return false;
    }

    resetProject();

    project.bpm = xml->getDoubleAttribute ("bpm", 190.0);
    project.songMode = xml->getBoolAttribute ("songMode", false);
    project.masterDriveDb = (float) xml->getDoubleAttribute ("masterDrive", 0.0);
    project.masterClip = xml->getBoolAttribute ("masterClip", true);

    struct PendingExt { int channelId; PluginDescription desc; MemoryBlock state; int track = -1, slot = -1; };
    std::vector<PendingExt> pending;

    // Patterns
    project.patterns.clear();
    if (auto* pats = xml->getChildByName ("PATTERNS"))
        for (auto* pe : pats->getChildIterator())
        {
            auto p = std::make_unique<Pattern>();
            p->name = pe->getStringAttribute ("name");
            p->lengthBars = jlimit (1, 16, pe->getIntAttribute ("bars", 1));
            for (auto* ne : pe->getChildWithTagNameIterator ("NOTES"))
            {
                auto& v = p->notes[ne->getIntAttribute ("channel")];
                for (auto& tok : StringArray::fromTokens (ne->getStringAttribute ("data"), ";", ""))
                {
                    auto f4 = StringArray::fromTokens (tok, ",", "");
                    if (f4.size() == 4)
                        v.push_back ({ f4[0].getIntValue(), f4[1].getIntValue(), f4[2].getIntValue(), f4[3].getIntValue() });
                }
            }
            project.patterns.push_back (std::move (p));
        }
    if (project.patterns.empty())
    {
        auto p = std::make_unique<Pattern>();
        p->name = "Pattern 1";
        project.patterns.push_back (std::move (p));
    }
    project.currentPattern = jlimit (0, (int) project.patterns.size() - 1, xml->getIntAttribute ("currentPattern", 0));

    if (auto* cl = xml->getChildByName ("CLIPS"))
        for (auto* e : cl->getChildIterator())
            project.clips.push_back ({ e->getIntAttribute ("track"), e->getIntAttribute ("bar"), e->getIntAttribute ("pattern") });

    // Channels: IDs bleiben erhalten (Noten verweisen darauf)
    std::map<int, int> idMap;   // alte ID -> neue ID
    if (auto* chs = xml->getChildByName ("CHANNELS"))
        for (auto* e : chs->getChildIterator())
        {
            auto* ch = project.addChannel (e->getStringAttribute ("name"), Colour::fromString (e->getStringAttribute ("colour")),
                                           e->getIntAttribute ("track"));
            if (ch == nullptr) continue;
            ch->volumeDb = (float) e->getDoubleAttribute ("vol", -3.0);
            ch->pan = (float) e->getDoubleAttribute ("pan", 0.0);
            ch->mute = e->getBoolAttribute ("mute", false);
            idMap[e->getIntAttribute ("id")] = ch->id;

            if (auto* inst = e->getChildByName ("INSTRUMENT"))
            {
                const String pid = inst->getStringAttribute ("pid");
                auto state = stateFromXml (*inst);
                if (pid.startsWith ("coil:"))
                {
                    if (auto proc = builtin::create (pid))
                        installIntoSlot (ch->instrument, std::move (proc), pid, nullptr, &state);
                }
                else if (auto* dx = inst->getChildByName ("PLUGIN"))
                {
                    PendingExt pe;
                    if (pe.desc.loadFromXml (*dx)) { pe.channelId = ch->id; pe.state = state; pending.push_back (std::move (pe)); }
                }
            }
        }

    // Noten auf neue Channel-IDs umschreiben
    for (auto& p : project.patterns)
    {
        std::map<int, std::vector<Note>> remapped;
        for (auto& kv : p->notes)
        {
            auto it = idMap.find (kv.first);
            if (it != idMap.end()) remapped[it->second] = std::move (kv.second);
        }
        p->notes = std::move (remapped);
    }

    if (auto* mx = xml->getChildByName ("MIXER"))
        for (auto* e : mx->getChildWithTagNameIterator ("TRACK"))
        {
            const int t = e->getIntAttribute ("index", -1);
            if (! isPositiveAndBelow (t, kNumTracks)) continue;
            auto& tr = *project.mixer[(size_t) t];
            tr.name = e->getStringAttribute ("name", tr.name);
            tr.volumeDb = (float) e->getDoubleAttribute ("vol", 0.0);
            tr.pan = (float) e->getDoubleAttribute ("pan", 0.0);
            tr.mute = e->getBoolAttribute ("mute", false);
            tr.solo = e->getBoolAttribute ("solo", false);
            for (auto* fx : e->getChildWithTagNameIterator ("FX"))
            {
                const int s = fx->getIntAttribute ("slot", -1);
                if (! isPositiveAndBelow (s, kFxSlots)) continue;
                const String pid = fx->getStringAttribute ("pid");
                auto state = stateFromXml (*fx);
                if (pid.startsWith ("coil:"))
                {
                    if (auto proc = builtin::create (pid))
                        installIntoSlot (tr.fx[(size_t) s], std::move (proc), pid, nullptr, &state);
                }
                else if (auto* dx = fx->getChildByName ("PLUGIN"))
                {
                    PendingExt pe;
                    if (pe.desc.loadFromXml (*dx)) { pe.track = t; pe.slot = s; pe.state = state; pending.push_back (std::move (pe)); }
                }
            }
        }

    project.selectedChannel = project.channels.empty() ? -1 : project.channels.front()->id;
    project.name = f.getFileNameWithoutExtension();
    project.notifyStructure();

    for (auto& pe : pending)   // externe Plugins laden asynchron nach
    {
        if (pe.track >= 0) setFxExternal (pe.track, pe.slot, pe.desc, &pe.state);
        else               setChannelExternal (pe.channelId, pe.desc, &pe.state);
    }
    return true;
}

void PluginHost::resetProject()
{
    engine.stop();
    closeAllEditors();
    project.clearAll();
}

void PluginHost::newProject()
{
    resetProject();
    const int kick = addChannelBuiltIn ("coil:kick", "Kick", channelColour (0), 1);
    project.mixer[1]->name = "Kick";
    setFxBuiltIn (1, 0, "coil:dist");
    for (int s : { 0, 4, 8, 12 })
        project.addNote (0, kick, { s * kStepTicks, kStepTicks, 60, 110 });
    project.selectedChannel = kick;
    project.notifyStructure();
}

// ------------------------------------------------------------------ Genre-Vorlagen
StringArray PluginHost::templateNames()
{
    return { "Frenchcore (190 BPM)", "Gabber (180 BPM)", "Tribe (160 BPM)", "Techno (140 BPM)" };
}

void PluginHost::applyTemplate (int index)
{
    resetProject();

    auto setP = [] (PluginSlot& s, const char* id, float v)
    {
        if (s.proc != nullptr) builtin::setParam (*s.proc, id, v);
    };
    auto inst = [this] (int cid) -> PluginSlot& { return project.findChannel (cid)->instrument; };
    auto steps = [this] (int pat, int cid, std::initializer_list<int> st, int key, int vel = 100, int lenSteps = 1)
    {
        for (int s : st) project.addNote (pat, cid, { s * kStepTicks, lenSteps * kStepTicks, key, vel });
    };
    auto track = [this] (int t, const char* name) { project.mixer[(size_t) t]->name = name; };
    auto fx = [this] (int t, int slot, const char* id) -> PluginSlot&
    {
        setFxBuiltIn (t, slot, id);
        return project.mixer[(size_t) t]->fx[(size_t) slot];
    };

    project.masterClip = true;

    auto preset = [this] (int cid, const char* name)
    {
        auto& slot = project.findChannel (cid)->instrument;
        presets::applyByName (slot.proc.get(), slot.id, name);
    };
    using G = Project::Gen;

    if (index == 0)   // ------------------------------------------------ Frenchcore
    {
        // 190 BPM: Kick auf jedem Beat, Reverse-Bass in den Luecken, Hoover-Stabs auf dem Offbeat,
        // Rumble (Hall -> Verzerrung -> Tiefpass) am Kick, Pump (Sidechain) auf Bass und Stabs.
        project.bpm = 190.0;
        const int kick = addChannelBuiltIn ("coil:kick", "Kick", channelColour (0), 1);
        const int bass = addChannelBuiltIn ("coil:synth", "Reverse Bass", channelColour (1), 2);
        const int stab = addChannelBuiltIn ("coil:synth", "Hoover Stab", channelColour (2), 3);
        addChannelBuiltIn ("coil:sampler", "Clap (Sample laden)", channelColour (3), 4);
        addChannelBuiltIn ("coil:sampler", "Hat (Sample laden)", channelColour (4), 5);
        track (1, "Kick"); track (2, "Reverse Bass"); track (3, "Stab"); track (4, "Clap"); track (5, "Hat");

        preset (kick, "Frenchcore Hard");
        preset (bass, "Reverse Bass (Frenchcore)");
        preset (stab, "Hoover / Mentasm");

        setP (fx (1, 0, "coil:dist"), "drive", 14.f);
        fx (1, 1, "coil:rumble");
        setP (fx (2, 0, "coil:dist"), "drive", 8.f);
        fx (2, 1, "coil:pump");
        setP (fx (3, 0, "coil:reverb"), "wet", 0.18f);
        fx (3, 1, "coil:pump");

        project.patterns[0]->name = "Kick Intro";
        project.generate (0, kick, G::Kicks4, 60, 115);

        const int groove = project.addPattern();
        project.patterns[(size_t) groove]->name = "Groove";
        project.generate (groove, kick, G::Kicks4, 60, 115);
        project.generate (groove, bass, G::ReverseBass, 41, 105);
        project.generate (groove, stab, G::Offbeat, 65, 95);
        project.generate (groove, stab, G::Offbeat, 68, 95);

        const int fill = project.addPattern();
        project.patterns[(size_t) fill]->name = "Roll-Fill";
        steps (fill, kick, { 0, 4, 8 }, 60, 115);
        project.generate (fill, kick, G::RollFill, 60, 110);
        steps (fill, bass, { 1, 2, 3, 5, 6, 7, 9, 10, 11 }, 41, 105, 1);
        project.generate (fill, stab, G::Offbeat, 65, 95);
        project.generate (fill, stab, G::Offbeat, 68, 95);

        for (int b = 0; b < 4; ++b) project.addClip ({ 0, b, 0 });
        for (int b = 4; b < 12; ++b) project.addClip ({ 0, b, (b % 4 == 3) ? fill : groove });
    }
    else if (index == 1)   // ------------------------------------------------ Gabber
    {
        // 180 BPM: Rotterdam-Kick (stark verzerrt), Hoover-Lead, Gabber-Stabs auf dem Offbeat.
        project.bpm = 180.0;
        const int kick = addChannelBuiltIn ("coil:kick", "Gabber Kick", channelColour (0), 1);
        const int stab = addChannelBuiltIn ("coil:synth", "Gabber Stab", channelColour (1), 2);
        const int lead = addChannelBuiltIn ("coil:synth", "Hoover Lead", channelColour (2), 3);
        track (1, "Kick"); track (2, "Stab"); track (3, "Lead");

        preset (kick, "Gabber Rotterdam");
        preset (stab, "Gabber Stab");
        preset (lead, "Hoover / Mentasm");

        setP (fx (1, 0, "coil:dist"), "drive", 18.f);
        setP (fx (2, 0, "coil:dist"), "drive", 6.f);
        fx (2, 1, "coil:pump");
        setP (fx (3, 0, "coil:reverb"), "wet", 0.15f);
        fx (3, 1, "coil:pump");
        project.masterDriveDb = 3.0f;

        project.patterns[0]->name = "Kicks";
        project.generate (0, kick, G::Kicks4, 60, 118);

        const int roll = project.addPattern();
        project.patterns[(size_t) roll]->name = "Kick Roll";
        steps (roll, kick, { 0, 4, 8 }, 60, 118);
        project.generate (roll, kick, G::RollFill, 60, 112);

        const int hoover = project.addPattern();
        project.patterns[(size_t) hoover]->name = "Hoover";
        project.generate (hoover, kick, G::Kicks4, 60, 118);
        project.generate (hoover, stab, G::Offbeat, 50, 100);
        steps (hoover, lead, { 0, 6, 12 }, 62, 100, 3);

        for (int b = 0; b < 3; ++b) project.addClip ({ 0, b, 0 });
        project.addClip ({ 0, 3, roll });
        for (int b = 4; b < 12; ++b) project.addClip ({ 0, b, (b % 4 == 3) ? roll : hoover });
    }
    else if (index == 2)   // ------------------------------------------------ Tribe
    {
        // 160 BPM: Kick, zwei Toms mit euklidischen Rhythmen (7/16 und 5/16), Acid-Bass auf dem Offbeat.
        project.bpm = 160.0;
        const int kick = addChannelBuiltIn ("coil:kick", "Kick", channelColour (0), 1);
        const int tom1 = addChannelBuiltIn ("coil:kick", "Tom hoch", channelColour (1), 2);
        const int tom2 = addChannelBuiltIn ("coil:kick", "Tom tief", channelColour (2), 2);
        const int bass = addChannelBuiltIn ("coil:synth", "Bass", channelColour (3), 3);
        addChannelBuiltIn ("coil:sampler", "Perc (Sample laden)", channelColour (4), 4);
        track (1, "Kick"); track (2, "Toms"); track (3, "Bass"); track (4, "Perc");

        preset (kick, "Industrial Punch");
        preset (tom1, "Tribe Tom hoch");
        preset (tom2, "Tribe Tom tief");
        preset (bass, "Acid-Bass");

        setP (fx (1, 0, "coil:dist"), "drive", 8.f);
        setP (fx (2, 0, "coil:reverb"), "wet", 0.22f);
        fx (3, 0, "coil:pump");

        project.patterns[0]->name = "Tribe Groove";
        project.generate (0, kick, G::Kicks4, 60, 112);
        project.generate (0, tom1, G::Euclid7, 60, 100);
        project.generate (0, tom2, G::Euclid5, 60, 100);
        project.generate (0, bass, G::Offbeat, 43, 100);

        const int fill = project.addPattern();
        project.patterns[(size_t) fill]->name = "Tom-Fill";
        project.generate (fill, kick, G::Kicks4, 60, 112);
        project.generate (fill, tom1, G::Euclid7, 60, 100);
        project.generate (fill, tom2, G::RollFill, 60, 100);
        project.generate (fill, bass, G::Offbeat, 43, 100);

        for (int b = 0; b < 8; ++b) project.addClip ({ 0, b, (b % 4 == 3) ? fill : 0 });
    }
    else   // ---------------------------------------------------------------- Techno
    {
        project.bpm = 140.0;
        const int kick = addChannelBuiltIn ("coil:kick", "Kick", channelColour (0), 1);
        const int bass = addChannelBuiltIn ("coil:synth", "Bass", channelColour (1), 2);
        track (1, "Kick"); track (2, "Bass");
        setP (inst (kick), "drive", 12.f); setP (inst (kick), "decay", 240.f); setP (inst (kick), "clip", 0.2f);
        setP (inst (bass), "voices", 1.f);  setP (inst (bass), "cutoff", 650.f);
        setP (fx (1, 0, "coil:dist"), "drive", 6.f);
        project.patterns[0]->name = "Techno 4/4";
        steps (0, kick, { 0, 4, 8, 12 }, 60, 110);
        steps (0, bass, { 2, 6, 10, 14 }, 36, 100, 1);
        for (int b = 0; b < 8; ++b) project.addClip ({ 0, b, 0 });
    }

    project.clearUndo();
    project.currentPattern = 0;
    project.selectedChannel = project.channels.empty() ? -1 : project.channels.front()->id;
    project.name = templateNames()[index];
    project.notifyStructure();
}
