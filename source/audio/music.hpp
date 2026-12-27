// Plays a tune: from its notes to what the mixer's voices do, tick by tick.
#pragma once
#include <cstdint>

#include "bank.hpp"
#include "mixer.hpp"
#include "pitch.hpp"

namespace audio {

class MusicPlayer {
public:
    explicit MusicPlayer(Mixer &mixer) : mixer_(mixer) {}

    // What the tunes play on; nothing plays any more.
    void set(const std::vector<Tune> *tunes, const Samples *samples, const std::vector<EchoFilter> *filters);
    // The tune begins with the next beat.
    void play(int tune) { next_ = tune; }
    // It gets quieter until it ends; 0x7F is the fastest.
    void fade_out(uint8_t speed);

    // What there is to do 250 times a second: the notes bend, and the beat goes on. `taken`: the voices a sound effect
    // uses, a bit each.
    void bend_notes(uint8_t taken);
    // True when it is time for a beat.
    bool count();
    // Notes end, and the next ones are made ready: true when there is something to send.
    bool beat(uint8_t taken);
    // They start.
    void send(uint8_t taken);
    // Every fourth time, between bending and the beat. `echoing`: the effects' voices that go to the echo.
    void slow_step(uint8_t taken, uint8_t echoing);
    // A sound effect has left this voice: it is silent until its next note.
    void give_back(int voice) { channels_[voice].after_effect = AfterEffect::LoadAgain; }
    // The echo is there.
    bool has_echo() const { return echo_.state == EchoState::On; }

private:
    // Where a voice is in its notes.
    struct Place { const Code *code = nullptr; size_t at = 0; };
    // A repeat or a part it is in.
    struct Level { Place back; int times = 0; };
    enum class Note : uint8_t { Over, Begins, Holds, Resting };
    enum class AfterEffect : uint8_t { None, LoadAgain, Waits };

    struct Vibrato { uint8_t rate, depth, delay, wait, rest; int8_t place; bool falls, on; };
    struct Slide { bool wanted, falls, on; uint8_t rate, depth, level, rest; };

    struct Channel {
        bool plays = false, drums = false, swing = false, fresh = false;   // fresh: its note has just been read
        bool flip_left = false, flip_right = false;
        Place place, loop;
        static constexpr int kDeepest = 8;
        Level levels[kDeepest];
        int depth = 0;
        Note state = Note::Over;
        AfterEffect after_effect = AfterEffect::None;
        uint8_t note = 0;
        bool tied = false, released = false;
        uint8_t length_left = 1, gate_left = 0, gate = 8;
        uint8_t octave = 2, transpose = 0, volume = 0, pan = 0;
        int8_t detune = 0;
        int instrument = 0;
        Instrument sound;
        bool new_instrument = false, new_volume = false;
        Vibrato vibrato{};
        Slide slide{};
        uint16_t pitch = 0;
        int bend = 0;                  // vibrato and slide
        Loudness loudness{};
    };

    // The echo's buffer has to run empty before its length can change, and to fill before it is heard.
    enum class EchoState : uint8_t { Off, Empties, Fills, On };
    struct EchoSettings { EchoState state = EchoState::Off; int length = 1, wait = 0; int8_t feedback = 0, left = 0, right = 0; uint8_t filter = 0, voices = 0; };

    void begin(const Tune &tune);
    void stop(uint8_t taken);
    void set_tempo(uint8_t beats);
    void read(Channel &c, int voice);
    void read_note(Channel &c, const Op &op);
    // False when the voice has ended.
    bool command(Channel &c, int voice, const Op &op);
    static void enter(Channel &c, int times);
    void tune_note(Channel &c);
    void follow_gate(Channel &c, int voice);
    static int vibrato(Vibrato &v);
    static int slide(Slide &s);
    void change_echo(int length, int8_t feedback, uint8_t filter);
    void step_echo(uint8_t taken, uint8_t echoing);
    const Sample *sample(const Channel &c) const;

    Mixer &mixer_;
    const std::vector<Tune> *tunes_ = nullptr;
    const Samples *samples_ = nullptr;
    const std::vector<EchoFilter> *filters_ = nullptr;
    const Tune *tune_ = nullptr;
    Channel channels_[kMusicVoices];
    int next_ = -1;
    uint8_t tempo_ = 0, rate_ = 0, volume_ = 0xFF, fade_speed_ = 0, fade_place_ = 0;
    int ticks_ = 0;                    // of the next beat, in 1/256
    uint8_t starts_ = 0, ends_ = 0;    // voices whose notes do so now
    bool waits_for_echo_ = false;
    EchoSettings echo_;
};

}  // namespace audio
