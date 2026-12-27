// Standard MIDI files: tracks of events at absolute ticks.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "files.hpp"

namespace assets {

struct MidiEvent {
    enum Kind : uint8_t { NoteOff = 0x80, NoteOn = 0x90, Control = 0xB0, Program = 0xC0, Bend = 0xE0, Meta = 0xFF };
    enum MetaKind : uint8_t { Text = 0x01, TrackName = 0x03, Marker = 0x06, Tempo = 0x51 };

    uint32_t tick = 0;
    Kind kind = Meta;
    uint8_t channel = 0;
    int a = 0, b = 0;       // key and strength; controller and value; program; bend (0 is none); meta kind and tempo
    std::string text;
};

struct MidiTrack {
    std::vector<MidiEvent> events;   // in order
    uint32_t end = 0;
};

struct MidiFile {
    int division = 480;              // ticks in a quarter note
    std::vector<MidiTrack> tracks;
};

Bytes to_midi(const MidiFile &file);
// A file with all channels in one track (format 0) comes out with a track a channel. Events the kinds above do not name are left out. A note struck with strength 0 comes out as NoteOff.
bool from_midi(const Bytes &data, MidiFile &out, std::string &why);

}  // namespace assets
