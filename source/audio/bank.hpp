// What is played: samples, instruments, tunes and sound effects.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace audio {

struct Sample {
    std::vector<int16_t> pcm;          // 32 kHz
    int loop_from = -1;                // where it goes on from at its end; -1: it ends there
    // Its pitch: the notes of a scale are made for a wave of 16 samples a period at `rate` 256.
    uint16_t rate = 0;                 // in 1/256; 0: as it is
    uint8_t transpose = 0;             // semitones
    int8_t detune = 0;                 // 1/256 semitone
};

// How loud a note is over time. The numbers are steps on fixed scales, see mixer.cpp.
struct Envelope {
    uint8_t attack_decay = 0;          // bits 0-3 how fast it rises, 4-6 how fast it falls to the sustain level
    uint8_t sustain = 0;               // bits 5-7 the level (an eighth each, from 1), 0-4 how fast it dies away after that
};

struct Instrument {
    uint8_t sample = 0;
    Envelope envelope;
    uint8_t release = 0;               // how fast it fades out when it is let go (Voice::let_go)
};

constexpr int kMusicVoices = 8, kEffectVoices = 4;

// A tune: eight voices, each its own list of notes and commands with repeats and parts that several places call.
enum class Do : uint8_t {
    Tempo = 0xD1, Octave = 0xD2, OctaveUp = 0xD3, OctaveDown = 0xD4, Gate = 0xD5, Instrument = 0xD6, Volume = 0xD9, Pan = 0xDA,
    Phase = 0xDB, VolumeAdd = 0xDC, Repeat = 0xDD, RepeatEnd = 0xDE, Call = 0xDF, Detune = 0xE1, Vibrato = 0xE2, VibratoDelay = 0xE3,
    EchoVolume = 0xE4, Echo = 0xE5, EchoOn = 0xE6, Transpose = 0xE7, TransposeAdd = 0xE8, Slide = 0xE9, SlideOff = 0xEA,
    LoopPoint = 0xEB, LoopBack = 0xEC, More = 0xFE, End = 0xFF,
};
// What follows Do::More.
enum class DoMore : uint8_t { EchoOff = 1, DrumsOn = 3, DrumsOff = 4 };
constexpr uint8_t kFirstCommand = 0xD0;

struct Op {
    uint8_t code;                      // a Do, or a note: pitch << 4 (0 is a rest) | tie << 3 | length (0: in args[0])
    std::array<uint8_t, 3> args{};
    int part = -1;                     // Do::Call
};
using Code = std::vector<Op>;

struct Drum { uint8_t instrument = 0, note = 0, volume = 0, pan = 0; };

struct Tune {
    int length_set = 0;                // which row of the note lengths: a quarter is 48 >> it ticks
    std::vector<Instrument> instruments;
    std::vector<Drum> drums;
    std::array<Code, kMusicVoices> voices;
    std::vector<Code> parts;
};

// A sound effect: up to four voices.
enum class EffectDo : uint8_t {
    Note,                              // `pitch` 1-12, 0 a rest; `value` its length, in units if one is set
    Stop, Unit, Octave, Up, Down, Tie, Volume, Louder, Pan, Turn, Detune, Bend, Sweep, Instrument, Transpose, Noise,
    Repeat, RepeatEnd, Shift, Echo, Dry,
};
struct EffectOp {
    EffectDo what;
    uint8_t pitch = 0, value = 0;
};
struct Effect {
    uint8_t priority = 0;              // it does not cut off one with a higher one
    std::array<std::vector<EffectOp>, kEffectVoices> voices;
};
struct Effects {
    std::vector<Instrument> instruments;
    std::vector<Effect> list;
};

using Samples = std::vector<Sample>;
using EchoFilter = std::array<int8_t, 8>;

}  // namespace audio
