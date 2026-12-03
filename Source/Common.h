#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <vector>

using namespace juce;

// ---------------------------------------------------------------- Konstanten
inline constexpr int kPPQ          = 96;              // Ticks pro Viertelnote (wie FL Studio)
inline constexpr int kBarTicks     = kPPQ * 4;        // 4/4-Takt
inline constexpr int kStepTicks    = kPPQ / 4;        // 1/16
inline constexpr int kMaxChannels  = 64;
inline constexpr int kNumInserts   = 16;
inline constexpr int kNumTracks    = kNumInserts + 1; // 0 = Master
inline constexpr int kFxSlots      = 10;
inline constexpr int kMaxChunk     = 512;             // maximale Blockgroesse fuer Plugins
inline constexpr int kPlaylistTracks = 20;
inline constexpr int kPlaylistBars   = 96;

// Deutsche Umlaute in Textliteralen: String(const char*) erlaubt nur ASCII, daher DE("...")
inline String DE (const char* utf8) { return String::fromUTF8 (utf8); }

// ---------------------------------------------------------------- Farben (eigenes Design)
namespace col
{
    inline const Colour bg     { 0xff121417 };
    inline const Colour panel  { 0xff1b1e22 };
    inline const Colour panel2 { 0xff24282e };
    inline const Colour panel3 { 0xff2e333a };
    inline const Colour line   { 0xff3a4048 };
    inline const Colour text   { 0xffdfe5ea };
    inline const Colour dim    { 0xff8b949e };
    inline const Colour accent { 0xffb4ff39 };
    inline const Colour hot    { 0xffff3d6e };
    inline const Colour blue   { 0xff3db8ff };
}

inline Colour patternColour (int idx)
{
    return Colour::fromHSV (std::fmod (0.02f + (float) idx * 0.17f, 1.0f), 0.55f, 0.85f, 1.0f);
}

inline Colour channelColour (int idx)
{
    return Colour::fromHSV (std::fmod (0.55f + (float) idx * 0.11f, 1.0f), 0.5f, 0.9f, 1.0f);
}

inline String keyName (int key)
{
    static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return String (n[key % 12]) + String (key / 12);   // C5 = MIDI 60 (wie FL Studio)
}

inline bool isBlackKey (int key)
{
    const int k = key % 12;
    return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
}

inline float dbToGain (float db) { return db <= -59.9f ? 0.0f : Decibels::decibelsToGain (db); }
