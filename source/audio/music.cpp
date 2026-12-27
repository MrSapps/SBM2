// See music.hpp.
#include "music.hpp"

#include <algorithm>

namespace audio {
namespace {

constexpr uint8_t kRest = 0x7F, kTie = 0x08;
constexpr int kTopLevel = 0x7F;                        // of vibrato and slide

uint8_t bit(int voice) { return uint8_t(1 << voice); }

// Added to a volume, which stays in its range.
uint8_t louder(uint8_t volume, uint8_t by) { return uint8_t(std::clamp(volume + int8_t(by), 0, 255)); }

// How far something gets in a step whose speed is one in `rate`: what is left over counts the next time.
int share(uint8_t &rest, uint8_t rate) {
    if (!rate) return 0;
    const int all = rest + kTopLevel;
    rest = uint8_t(all % rate);
    return all / rate;
}

}  // namespace

void MusicPlayer::set(const std::vector<Tune> *tunes, const Samples *samples, const std::vector<EchoFilter> *filters) {
    tunes_ = tunes;
    samples_ = samples;
    filters_ = filters;
    tune_ = nullptr;
    next_ = -1;
    ticks_ = 0;
    fade_speed_ = 0;
    starts_ = ends_ = 0;
    waits_for_echo_ = false;
    for (Channel &c : channels_) c = {};
    for (Voice &v : mixer_.voices) v.stop();
    echo_ = {};
    mixer_.echo = {};
    mixer_.echo.set_length(echo_.length);
    set_tempo(150);
}

void MusicPlayer::fade_out(uint8_t speed) {
    fade_speed_ = speed;
    fade_place_ = 0;
}

const Sample *MusicPlayer::sample(const Channel &c) const {
    return samples_ && c.sound.sample < samples_->size() ? &(*samples_)[c.sound.sample] : nullptr;
}

void MusicPlayer::begin(const Tune &tune) {
    constexpr uint8_t kUsualTempo = 120, kUsualVolume = 0x78, kMiddle = 15;
    tune_ = &tune;
    for (int v = 0; v < kMusicVoices; v++) {
        Channel &c = channels_[v];
        const Slide slide = c.slide;
        c = {};
        c.slide = slide;
        c.slide.wanted = c.slide.on = false;
        if (tune.voices[size_t(v)].empty()) continue;
        c.plays = true;
        c.place = c.loop = {&tune.voices[size_t(v)], 0};
        c.volume = kUsualVolume;
        c.pan = kMiddle;
        c.vibrato.rate = kMiddle;
        c.vibrato.depth = kUsualVolume;
        c.new_instrument = c.new_volume = true;
    }
    volume_ = 0xFF;
    fade_speed_ = 0;
    echo_.voices = 0;
    set_tempo(kUsualTempo);
}

void MusicPlayer::set_tempo(uint8_t beats) {
    constexpr int kSlowest = 10, kUsualSet = 2;
    tempo_ = std::max<uint8_t>(beats, kSlowest);
    // 250 steps a second, 48 ticks a quarter note: 0.8192 times the tempo makes a tick 256
    const int tens = tempo_ / 10, off = (tens * 1807 + 500) / 1000 + (tempo_ % 10 >= 5);
    rate_ = uint8_t((tempo_ - off) >> (tune_ ? tune_->length_set : kUsualSet));
}

void MusicPlayer::stop(uint8_t taken) {
    for (int v = 0; v < kMusicVoices; v++) {
        channels_[v].plays = false;
        if (!(taken & bit(v))) mixer_.voices[v].stop();
    }
    echo_.voices = 0;
}

void MusicPlayer::bend_notes(uint8_t taken) {
    const auto bends = [](const Channel &c) { return c.vibrato.on || c.slide.on; };
    if (std::none_of(std::begin(channels_), std::end(channels_), bends)) return;
    constexpr int kHighest = 5;
    for (int v = 0; v < kMusicVoices; v++) {
        Channel &c = channels_[v];
        if (taken & bit(v) || !c.plays) continue;
        c.bend = 0;
        if (c.vibrato.on) c.bend += vibrato(c.vibrato);
        if (c.slide.on) c.bend += slide(c.slide);
        c.bend *= 1 << std::min<int>(c.octave, kHighest);
        mixer_.voices[v].pitch = uint16_t(c.pitch + c.bend) & 0x3FFF;
    }
}

int MusicPlayer::vibrato(Vibrato &v) {
    const int by = share(v.rest, v.rate);
    v.place = int8_t(v.falls ? v.place - by : v.place + by);
    if (v.place == (v.falls ? -kTopLevel : kTopLevel)) v.falls = !v.falls;
    return v.place * v.depth / 256;
}

int MusicPlayer::slide(Slide &s) {
    s.level = uint8_t(s.level - share(s.rest, s.rate));
    if (!s.level) {
        s.on = false;
        return 0;
    }
    const int by = s.level * s.depth / 256;
    return s.falls ? -by : by;
}

bool MusicPlayer::count() {
    ticks_ += rate_;
    if (ticks_ < 256) return false;
    ticks_ -= 256;
    return true;
}

bool MusicPlayer::beat(uint8_t taken) {
    for (int v = 0; v < kMusicVoices; v++)
        if (ends_ & ~taken & bit(v)) mixer_.voices[v].let_go(kCutOff);
    ends_ = 0;
    if (next_ >= 0) {
        if (tunes_ && size_t(next_) < tunes_->size()) begin((*tunes_)[size_t(next_)]);
        next_ = -1;
        ends_ = 0xFF;
        return false;
    }
    if (waits_for_echo_) {
        waits_for_echo_ = !has_echo();
        return !waits_for_echo_;
    }
    starts_ = 0;
    for (int v = kMusicVoices - 1; v >= 0; v--) {
        Channel &c = channels_[v];
        if (!c.plays) continue;
        if (--c.length_left == 0) read(c, v);
        else if (c.length_left == 1 && !c.tied) c.state = Note::Over;
        if (c.new_instrument && tune_ && size_t(c.instrument) < tune_->instruments.size()) {
            c.sound = tune_->instruments[size_t(c.instrument)];
            c.new_instrument = false;
        }
        if (c.new_volume) {
            c.loudness = loudness_of(c.volume, c.pan, volume_);
            if (c.flip_left) c.loudness.left = int8_t(-c.loudness.left);
            if (c.flip_right) c.loudness.right = int8_t(-c.loudness.right);
            c.new_volume = false;
        }
        tune_note(c);
        follow_gate(c, v);
    }
    return !waits_for_echo_;
}

// The voice's next note, and the commands before it.
void MusicPlayer::read(Channel &c, int voice) {
    constexpr int kMostCommands = 1000;                // (a loop with no note in it)
    for (int n = 0; n < kMostCommands; n++) {
        const Op end{uint8_t(Do::End)};
        const Op &op = c.place.at < c.place.code->size() ? (*c.place.code)[c.place.at++] : end;
        if (op.code < kFirstCommand) return read_note(c, op);
        if (!command(c, voice, op)) break;
    }
    c.plays = false;
}

void MusicPlayer::read_note(Channel &c, const Op &op) {
    static constexpr uint8_t kLengths[] = {0xC0, 0x60, 0x30, 0x18, 0x0C, 0x06, 0x03, 0x01, 0x00, 0x01};
    const int number = op.code & 7, name = op.code >> 4;
    const bool ties = op.code & kTie;
    int length = op.args[0];
    if (number) {
        length = kLengths[tune_->length_set + number - 1];
        if (length == 1) {                             // (the shortest are 2 and 1 in turn)
            c.swing = !c.swing;
            length = c.swing ? 2 : 1;
        }
    }
    c.length_left = uint8_t(length);

    // The gate: eighths of the length, a time (from 0x80), or how long before the end (from 9).
    constexpr uint8_t kTime = 0x80, kEighths = 8;
    if (ties) c.gate_left = uint8_t(length);
    else if (c.gate & kTime) c.gate_left = c.gate & 0x7F;
    else if (c.gate <= kEighths) c.gate_left = uint8_t((c.gate * length + kEighths - 1) / kEighths);
    else c.gate_left = uint8_t(std::max(length - (c.gate - kEighths), 1));

    const bool goes_on = c.tied;
    c.tied = ties;
    c.note = name ? uint8_t(name - 1 + c.octave * kSemitones) : kRest;
    if (c.drums && name && size_t(c.note) < tune_->drums.size()) {
        const Drum &d = tune_->drums[c.note];
        if (c.new_instrument || c.instrument != d.instrument) c.instrument = d.instrument, c.new_instrument = true;
        c.note = d.note;
        c.volume = d.volume;
        c.pan = d.pan;
        c.new_volume = true;
    }
    if (!goes_on) {
        c.state = name ? Note::Begins : Note::Resting;
        if (!name) c.note = 0;
    }
    c.fresh = true;
}

void MusicPlayer::enter(Channel &c, int times) {
    if (c.depth < Channel::kDeepest) c.levels[c.depth++] = {c.place, times};
}

bool MusicPlayer::command(Channel &c, int voice, const Op &op) {
    const uint8_t value = op.args[0], second = op.args[1];
    switch (Do(op.code)) {
    case Do::Tempo: set_tempo(value); break;
    case Do::Octave: c.octave = std::min<uint8_t>(value, 5); break;
    case Do::OctaveUp: c.octave++; break;
    case Do::OctaveDown: c.octave--; break;
    case Do::Gate: c.gate = value; break;
    case Do::Instrument: c.instrument = value; c.new_instrument = true; break;
    case Do::Volume: c.volume = value; c.new_volume = true; break;
    case Do::VolumeAdd: c.volume = louder(c.volume, value); c.new_volume = true; break;
    case Do::Pan: c.pan = value; c.new_volume = true; break;
    case Do::Phase: c.flip_right = value & 1; c.flip_left = value & 2; break;
    case Do::Repeat: enter(c, value); break;
    case Do::RepeatEnd:
        if (!c.depth) break;
        if (--c.levels[c.depth - 1].times == 0) c.depth--;
        else c.place = c.levels[c.depth - 1].back;
        break;
    case Do::Call:
        if (op.part < 0 || size_t(op.part) >= tune_->parts.size()) break;
        enter(c, 0);
        c.place = {&tune_->parts[size_t(op.part)], 0};
        break;
    case Do::End:
        if (!c.depth) return false;
        c.place = c.levels[--c.depth].back;
        break;
    case Do::Detune: c.detune = int8_t(value); break;
    case Do::Vibrato:
        if (value & 0x7F) c.vibrato.rate = value & 0x7F, c.vibrato.depth = second;
        else c.vibrato.depth = 0;
        break;
    case Do::VibratoDelay:
        c.vibrato.delay = value;
        if (!value) c.vibrato.on = false;
        break;
    case Do::EchoVolume: echo_.left = int8_t(value); echo_.right = int8_t(second); break;
    case Do::Echo: change_echo(value, int8_t(second), op.args[2]); break;
    case Do::EchoOn: echo_.voices |= bit(voice); break;
    case Do::Transpose: c.transpose = value; break;
    case Do::TransposeAdd: c.transpose = uint8_t(c.transpose + value); break;
    case Do::Slide:
        if (!(value & 0x7F) || !second) break;
        c.slide.rate = value & 0x7F;
        c.slide.depth = second;
        c.slide.falls = op.args[2];
        c.slide.wanted = true;
        break;
    case Do::SlideOff: c.slide.wanted = false; break;
    case Do::LoopPoint: c.loop = c.place; break;
    case Do::LoopBack: c.place = c.loop; break;
    case Do::More:
        switch (DoMore(value)) {
        case DoMore::EchoOff: echo_.voices &= uint8_t(~bit(voice)); break;
        case DoMore::DrumsOn: c.drums = true; break;
        case DoMore::DrumsOff: c.drums = false; break;
        default: break;
        }
        break;
    }
    return true;
}

void MusicPlayer::tune_note(Channel &c) {
    const bool begins = c.state == Note::Begins;
    if (c.fresh && !(c.slide.wanted && !begins)) {
        if (c.slide.wanted) c.slide.level = kTopLevel, c.slide.rest = 0, c.slide.on = true;
        if (const Sample *s = sample(c)) c.pitch = pitch_of(*s, uint8_t(c.note + c.transpose), c.detune);
        c.bend = 0;
    }
    c.fresh = false;
    Vibrato &v = c.vibrato;
    if (!v.delay) return;
    if (begins) {
        v.place = 0;
        v.rest = 0;
        v.wait = v.delay;
        v.falls = v.on = false;
    }
    if (v.wait && --v.wait == 0) v.on = true;
}

void MusicPlayer::follow_gate(Channel &c, int voice) {
    const bool last = c.length_left == 1 && !c.tied;
    switch (c.state) {
    case Note::Over: ends_ |= bit(voice); break;
    case Note::Begins:
        if (last) ends_ |= bit(voice);
        starts_ |= bit(voice);
        c.released = false;
        c.state = Note::Holds;
        break;
    case Note::Holds:
        if (last) ends_ |= bit(voice);
        if (c.gate_left) { c.gate_left--; break; }
        c.released = true;
        c.state = Note::Resting;
        break;
    case Note::Resting: break;
    }
}

// The mixer's voices do what the notes say.
void MusicPlayer::send(uint8_t taken) {
    for (int v = kMusicVoices - 1; v >= 0; v--) {
        if (taken & bit(v)) continue;
        Channel &c = channels_[v];
        if (c.plays && c.after_effect == AfterEffect::LoadAgain) {
            c.new_instrument = true;
            c.after_effect = AfterEffect::Waits;
        } else if (c.after_effect == AfterEffect::Waits && starts_ & bit(v)) {
            c.after_effect = AfterEffect::None;
        }
        if (!c.plays || c.after_effect != AfterEffect::None) {
            ends_ |= bit(v);
            continue;
        }
        Voice &out = mixer_.voices[v];
        out.sample = sample(c);
        out.noise = false;
        out.pitch = uint16_t(c.pitch + c.bend) & 0x3FFF;
        if (starts_ & bit(v)) out.start_when_quiet(c.sound.envelope);
        else if (c.released) out.let_go(c.sound.release & 0x1F);
        out.left = c.loudness.left;
        out.right = c.loudness.right;
    }
}

void MusicPlayer::slow_step(uint8_t taken, uint8_t echoing) {
    step_echo(taken, echoing);
    if (!fade_speed_) return;
    fade_place_ = uint8_t(fade_place_ + fade_speed_);
    if (!(fade_place_ & 0x80)) return;
    fade_place_ &= 0x7F;
    constexpr uint8_t kStep = 2, kSilent = 5;
    volume_ = uint8_t(volume_ - kStep);
    if (volume_ < kSilent) {
        stop(taken);
        fade_speed_ = 0;
        return;
    }
    for (Channel &c : channels_) c.new_volume = true;
}

void MusicPlayer::change_echo(int length, int8_t feedback, uint8_t filter) {
    constexpr int kLongest = 15;
    length &= kLongest;
    echo_.feedback = feedback;
    echo_.filter = filter;
    waits_for_echo_ = true;
    if (filters_ && filter < filters_->size()) mixer_.echo.filter = (*filters_)[filter];
    if (length == echo_.length && has_echo()) return;
    mixer_.echo.records = false;
    mixer_.echo.left = mixer_.echo.right = mixer_.echo.feedback = 0;
    if (length == echo_.length) {
        mixer_.echo.records = true;
        echo_.state = EchoState::On;
        return;
    }
    echo_.wait = echo_.length + 1;
    echo_.length = length;
    echo_.state = EchoState::Empties;
}

void MusicPlayer::step_echo(uint8_t taken, uint8_t echoing) {
    Echo &echo = mixer_.echo;
    const bool time = echo_.wait > 0 && --echo_.wait == 0;
    if (echo_.state == EchoState::Empties && time) {
        echo.set_length(echo_.length);
        echo.records = true;
        echo_.wait = echo_.length + 1;
        echo_.state = EchoState::Fills;
    } else if (echo_.state == EchoState::Fills && time) {
        echo_.state = EchoState::On;
    }
    if (!has_echo()) return;
    echo.left = echo_.left;
    echo.right = echo_.right;
    echo.feedback = echo_.feedback;
    for (int v = 0; v < kMusicVoices; v++) mixer_.voices[v].echoes = ((echo_.voices & ~taken) | echoing) & bit(v);
}

}  // namespace audio
