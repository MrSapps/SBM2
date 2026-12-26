// A tune of the sound driver, and what is said about it on the way to a MIDI file.
//
// The driver plays eight voices, each its own list of notes and commands (Code) with repeats and parts that
// several places call. Played out, a voice is a line of Steps: what a MIDI track holds. The repeats and
// parts are steps too (the markers), so that a track whose repetitions are still alike folds up again.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "files.hpp"

namespace assets {

constexpr int kVoices = 8;

// The driver's commands ($D0-$FF; below are notes).
enum class Do : uint8_t {
    Tempo = 0xD1, Octave = 0xD2, OctaveUp = 0xD3, OctaveDown = 0xD4, Gate = 0xD5, Instrument = 0xD6, Volume = 0xD9, Pan = 0xDA,
    Phase = 0xDB, VolumeAdd = 0xDC, Repeat = 0xDD, RepeatEnd = 0xDE, Call = 0xDF, Detune = 0xE1, Vibrato = 0xE2, VibratoDelay = 0xE3,
    EchoVolume = 0xE4, Echo = 0xE5, EchoOn = 0xE6, Transpose = 0xE7, TransposeAdd = 0xE8, Slide = 0xE9, SlideOff = 0xEA,
    LoopPoint = 0xEB, LoopBack = 0xEC, More = 0xFE, End = 0xFF,
};
// What follows Do::More.
enum class DoMore : uint8_t { EchoOff = 1, DrumsOn = 3, DrumsOff = 4 };

// The bytes after a command; -1 for what no tune has.
int argument_count(uint8_t command);

struct Op {
    uint8_t code;                     // a note: pitch << 4 (0 is a rest) | tie << 3 | length (0: in args[0])
    std::array<uint8_t, 3> args{};
    int part = -1;                    // Do::Call
};
using Code = std::vector<Op>;

struct Song {
    // Where the pieces are in the original's order: voices, parts, and bytes nothing plays.
    struct Slot { char what; int number; Bytes spare; };

    int length_set = 0;               // which row of the driver's note lengths: a quarter is 48 >> it ticks
    Bytes instruments, drums;         // four bytes each
    std::array<Code, kVoices> voices;
    std::vector<Code> parts;
    std::vector<Slot> order;

    int quarter() const { return 48 >> length_set; }
    // A voice starts again from its loop point.
    bool loops() const;
};

struct Step {
    enum Kind {
        Note, Rest,                   // `length` ticks
        Command,
        Repeat, Again, RepeatEnd, Part, PartEnd, LoopPoint, LoopBack,
        Octave, Written,              // how the original wrote it, where there is a plainer way (`text`)
    };
    Kind kind;
    int length = 0;
    int pitch = 0;                    // a MIDI key
    bool drum = false;
    bool tied = false;                // the next note goes on from this one
    int number = 0;                   // Repeat: times; Part
    Op op{};
    std::string text{};
};
using Steps = std::vector<Step>;

// A song at `at` in the driver's memory, `size` bytes, where memory[0] is the byte at `base`.
bool read_song(const Bytes &memory, uint32_t base, uint32_t at, uint32_t size, Song &out);
Bytes write_song(const Song &song, uint32_t at);

// What the voice plays; false if it does something this has no steps for.
bool play_voice(const Song &song, int voice, Steps &out);
// The voices from their steps; also finds the parts. An error names the voice.
bool write_voices(const std::array<Steps, kVoices> &steps, Song &song, std::string &why);

// The song's notes; what the MIDI file does not have (instruments, length set) is in a table next to it.
bool song_to_midi(const Song &song, Bytes &out);
bool song_from_midi(const Bytes &midi, Song &song, std::string &why);
std::string instruments_to_csv(const Song &song);
bool instruments_from_csv(const Bytes &file, Song &song, std::string &why);

// The tunes of a music pack: what the game sends to the driver at once.
constexpr uint32_t kSongMemory = 0x2E00, kSongMemorySize = 0x5800 - kSongMemory;
bool read_song_pack(const Bytes &block, std::vector<Song> &out);
Bytes write_song_pack(const std::vector<Song> &songs);

}  // namespace assets
