// See effects.hpp.
#include "effects.hpp"

#include <algorithm>

namespace audio {
namespace {

constexpr int kPanLeft = 31;                           // (as far as `turn` goes)
constexpr uint8_t kOctaves = 7;

uint8_t bit(int voice) { return uint8_t(1 << voice); }

}  // namespace

void EffectPlayer::set(const Effects *effects, const Samples *samples) {
    effects_ = effects;
    samples_ = samples;
    for (Channel &c : channels_) c.ops = nullptr;
    next_ = -1;
    stops_ = false;
    taken_ = echoing_ = freed_ = 0;
}

const Sample *EffectPlayer::sample(const Channel &c) const {
    return samples_ && c.sound.sample < samples_->size() ? &(*samples_)[c.sound.sample] : nullptr;
}

void EffectPlayer::begin(const Effect &effect) {
    for (int v = 0; v < kEffectVoices; v++) {
        if (effect.voices[size_t(v)].empty()) continue;
        Channel &c = channels_[v];
        c.ops = &effect.voices[size_t(v)];
        c.at = 0;
        c.depth = 0;
        c.state = Note::Over;
        c.fresh = c.tied = c.stops = false;
        c.length_left = 1;
        c.transpose = c.noise = 0;
        c.detune = c.sweep = 0;
        c.instrument = 0;
        c.new_instrument = true;
        echoing_ &= uint8_t(~bit(v));
        mixer_.voices[v].stop();
    }
}

void EffectPlayer::end(int voice) {
    mixer_.voices[voice].stop();
    echoing_ &= uint8_t(~bit(voice));
    freed_ |= bit(voice);
    channels_[voice].ops = nullptr;
}

uint8_t EffectPlayer::step(bool echo) {
    freed_ = 0;
    if (next_ >= 0 && effects_ && size_t(next_) < effects_->list.size()) {
        const std::vector<Effect> &list = effects_->list;
        const int next = next_;
        next_ = -1;
        if (!taken_ || list[size_t(next)].priority >= list[size_t(current_)].priority) {
            current_ = next;
            begin(list[size_t(next)]);
            return 0;
        }
    }
    if (stops_) {
        stops_ = false;
        for (int v = 0; v < kEffectVoices; v++) if (channels_[v].ops) end(v);
    }
    uint8_t taken = 0;
    for (int v = kEffectVoices - 1; v >= 0; v--) {
        Channel &c = channels_[v];
        if (!c.ops) continue;
        const bool last = c.length_left == 2;
        if (--c.length_left == 0) read(c, v, echo);
        else if (last && !c.tied) c.state = Note::Over;
        if (c.stops) { end(v); continue; }
        if (c.new_instrument && size_t(c.instrument) < effects_->instruments.size()) {
            c.sound = effects_->instruments[size_t(c.instrument)];
            c.new_instrument = false;
        }
        Voice &out = mixer_.voices[v];
        tune_note(c, v);
        const Loudness loudness = loudness_of(c.volume, c.pan, 0xFF);
        out.sample = sample(c);
        out.left = loudness.left;
        out.right = loudness.right;
        const bool ends = c.length_left == 1 && !c.tied;
        if (c.state == Note::Begins && !ends) {
            out.start(c.sound.envelope);
            c.state = Note::Holds;
        } else if (c.state != Note::Holds) {
            out.stop();
        }
        taken |= bit(v);
    }
    taken_ = taken;
    return freed_;
}

void EffectPlayer::read(Channel &c, int voice, bool echo) {
    constexpr int kMostCommands = 1000;                // (a loop with no note in it)
    for (int n = 0; n < kMostCommands && c.at < c.ops->size(); n++) {
        const EffectOp op = (*c.ops)[c.at++];
        if (op.what != EffectDo::Note) {
            command(c, voice, op, echo);
            if (c.stops) return;
            continue;
        }
        c.length_left = c.unit ? uint8_t(op.value * c.unit) : op.value;
        if (c.at < c.ops->size() && (*c.ops)[c.at].what == EffectDo::Tie) c.tied = true;
        c.name = op.pitch;
        c.state = !c.name ? Note::Over : c.state == Note::Tied ? Note::Holds : Note::Begins;
        c.fresh = true;
        return;
    }
    c.stops = true;
}

void EffectPlayer::command(Channel &c, int voice, const EffectOp &op, bool echo) {
    const int by = int8_t(op.value);
    switch (op.what) {
    case EffectDo::Note: break;
    case EffectDo::Stop: c.stops = true; break;
    case EffectDo::Unit: c.unit = op.value; break;
    case EffectDo::Octave: c.octave = op.value; break;
    case EffectDo::Up: c.octave = (c.octave + 1) & kOctaves; break;
    case EffectDo::Down: c.octave = (c.octave - 1) & kOctaves; break;
    case EffectDo::Tie: c.tied = false; c.state = Note::Tied; break;
    case EffectDo::Volume: c.volume = op.value; break;
    case EffectDo::Louder: c.volume = uint8_t(std::clamp(c.volume + by, 0, 255)); break;
    case EffectDo::Pan: c.pan = op.value; break;
    case EffectDo::Turn: c.pan = std::clamp(c.pan + by, 0, kPanLeft); break;
    case EffectDo::Detune: c.detune = int8_t(op.value); break;
    case EffectDo::Bend: c.detune = int8_t(c.detune + by); break;
    case EffectDo::Sweep: c.sweep = int8_t(op.value); c.swept = 0; break;
    case EffectDo::Instrument: c.instrument = op.value; c.new_instrument = true; break;
    case EffectDo::Transpose: c.transpose = op.value; break;
    case EffectDo::Shift: c.transpose = uint8_t(c.transpose + op.value); break;
    case EffectDo::Noise: c.noise = op.value; break;
    case EffectDo::Repeat:
        if (c.depth < Channel::kDeepest) c.repeats[c.depth++] = {c.at, op.value};
        break;
    case EffectDo::RepeatEnd:
        if (!c.depth) break;
        if (--c.repeats[c.depth - 1].times == 0) c.depth--;
        else c.at = c.repeats[c.depth - 1].from;
        break;
    case EffectDo::Echo: if (echo) echoing_ |= bit(voice); break;
    case EffectDo::Dry: echoing_ &= uint8_t(~bit(voice)); break;
    }
}

void EffectPlayer::tune_note(Channel &c, int voice) {
    constexpr int kNoiseRates = 32;
    Voice &out = mixer_.voices[voice];
    out.noise = c.name && c.noise;
    if (out.noise) {
        if (c.fresh) mixer_.noise_rate = uint8_t((c.name + c.transpose) % kNoiseRates);
    } else if (c.name) {
        if (c.fresh)
            if (const Sample *s = sample(c))
                c.pitch = pitch_of(*s, uint8_t((c.octave & kOctaves) * kSemitones + c.name - 1 + c.transpose), 0) + c.detune;
        if (c.sweep) {
            if (c.state == Note::Begins) c.swept = 0;
            c.swept += c.sweep;
        }
        c.sent = uint16_t(c.pitch + (c.sweep ? c.swept : 0)) & 0x3FFF;
    }
    out.pitch = c.sent;                                // (noise lasts as long as the sample would at the last note's pitch)
    c.fresh = false;
}

}  // namespace audio
