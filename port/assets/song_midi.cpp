// A song's steps as a MIDI file: a track a voice. Notes are notes; the driver's commands are the controllers
// below (a music program keeps those); repeats, parts and the loop are markers.
#include <algorithm>
#include <cstdio>

#include "midi.hpp"
#include "song_controllers.hpp"
#include "song_steps.hpp"

namespace assets {
namespace {

constexpr int kDivision = 480, kStrength = 100;

class TrackMaker {
public:
    TrackMaker(MidiTrack &track, int voice, int quarter) : track_(track), channel_(uint8_t(voice)), scale_(kDivision / quarter) {
        meta(MidiEvent::TrackName, "voice " + std::to_string(voice + 1));
    }

    bool run(const Steps &steps) {
        for (const Step &s : steps) if (!step(s)) return false;
        silence(tick_);
        track_.end = tick_;
        std::stable_sort(track_.events.begin(), track_.events.end(), [](const MidiEvent &a, const MidiEvent &b) { return a.tick < b.tick; });
        return true;
    }

private:
    bool step(const Step &s) {
        const auto marker = [&](const std::string &text) { meta(MidiEvent::Marker, text); };
        switch (s.kind) {
        case Step::Note: note(s); break;
        case Step::Rest: silence(tick_); tick_ += uint32_t(s.length * scale_); break;
        case Step::Command: return command(s.op);
        case Step::Repeat: marker("repeat " + std::to_string(s.number)); break;
        case Step::Again: marker("again"); break;
        case Step::RepeatEnd: marker("repeat end"); break;
        case Step::Part: marker("part " + std::to_string(s.number)); break;
        case Step::PartEnd: marker("part end"); break;
        case Step::LoopPoint: marker("loopStart"); break;
        case Step::LoopBack: marker("loopEnd"); break;
        case Step::Written: meta(MidiEvent::Text, "written " + s.text); break;
        case Step::Octave:
            meta(MidiEvent::Text, Do(s.op.code) == Do::Octave ? "octave " + std::to_string(s.op.args[0])
                                  : Do(s.op.code) == Do::OctaveUp ? "octave up" : "octave down");
            break;
        }
        return true;
    }

    // A tied note sounds on: under the next one if that is another (they overlap by a tick).
    void note(const Step &s) {
        const uint8_t channel = s.drum ? uint8_t(kDrumChannel) : channel_;
        if (!(sounding_ && key_ == s.pitch && key_channel_ == channel)) {
            const bool slur = sounding_;
            const int old_key = key_;
            const uint8_t old_channel = key_channel_;
            event(tick_, MidiEvent::NoteOn, s.pitch, kStrength, channel);
            if (slur) event(tick_ + 1, MidiEvent::NoteOff, old_key, 0, old_channel);
            sounding_ = true, key_ = s.pitch, key_channel_ = channel;
        }
        tick_ += uint32_t(s.length * scale_);
        if (!s.tied) silence(tick_);
    }

    void silence(uint32_t tick) {
        if (sounding_) event(tick, MidiEvent::NoteOff, key_, 0, key_channel_);
        sounding_ = false;
    }

    bool command(const Op &op) {
        const Do what = Do(op.code);
        const int v = op.args[0];
        if (what == Do::Tempo) {
            if (!v) return false;
            MidiEvent e;
            e.tick = tick_, e.a = MidiEvent::Tempo, e.b = (kMicrosecondsInMinute + v / 2) / v;
            track_.events.push_back(e);
            return true;
        }
        if (what == Do::Instrument) { event(tick_, MidiEvent::Program, v, 0, channel_); return v < 128; }
        if (what == Do::Detune) { event(tick_, MidiEvent::Bend, int8_t(v) * kBendUnit, 0, channel_); return true; }
        if (what == Do::EchoOn) { control(kEchoController, kOn); return true; }
        if (what == Do::More) {
            if (v == int(DoMore::EchoOff)) control(kEchoController, 0);
            else if (v == int(DoMore::DrumsOn) || v == int(DoMore::DrumsOff)) control(kDrumController, v == int(DoMore::DrumsOn) ? kOn : 0);
            else return false;
            return true;
        }
        bool known = false;
        for (const Controller &c : kControllers) {
            if (c.what != what) continue;
            const int value = c.argument < 0 ? 0 : op.args[size_t(c.argument)];
            known = true;
            switch (c.scale) {
            case Scale::Byte:
                if (value & 1) control(c.number + kFine, 64);
                control(c.number, value >> 1);
                break;
            case Scale::Signed:
                if (int8_t(value) < -64 || int8_t(value) > 63) return false;
                control(c.number, int8_t(value) + 64);
                break;
            case Scale::Pan:
                if (value > kPanLeft) return false;
                control(c.number, 127 - (value * 127 + kPanLeft / 2) / kPanLeft);
                break;
            }
        }
        return known;
    }

    void control(int number, int value) { event(tick_, MidiEvent::Control, number, value, channel_); }
    void event(uint32_t tick, MidiEvent::Kind kind, int a, int b, uint8_t channel) {
        MidiEvent e;
        e.tick = tick, e.kind = kind, e.a = a, e.b = b, e.channel = channel;
        track_.events.push_back(e);
    }
    void meta(MidiEvent::MetaKind kind, const std::string &text) {
        MidiEvent e;
        e.tick = tick_, e.a = kind, e.text = text;
        track_.events.push_back(e);
    }

    MidiTrack &track_;
    const uint8_t channel_;
    const int scale_;
    uint32_t tick_ = 0;
    bool sounding_ = false;
    int key_ = 0;
    uint8_t key_channel_ = 0;
};

std::string order_to_text(const Song &song) {
    std::string out = "order";
    char hex[4];
    for (const Song::Slot &s : song.order) {
        out += std::string(" ") + s.what;
        if (s.what != 'x') out += std::to_string(s.what == 'v' ? s.number + 1 : s.number);
        for (uint8_t b : s.spare) { std::snprintf(hex, sizeof hex, "%02X", b); out += hex; }
    }
    return out;
}

}  // namespace

bool song_to_midi(const Song &song, Bytes &out) {
    MidiFile file;
    file.division = kDivision;
    file.tracks.emplace_back();
    MidiEvent e;
    e.a = MidiEvent::Text, e.text = order_to_text(song);
    file.tracks[0].events.push_back(e);
    for (const Song::Slot &s : song.order) {
        if (s.what != 'v') continue;
        file.tracks.emplace_back();
    }
    size_t track = 1;
    for (int v = 0; v < kVoices; v++) {
        if (std::none_of(song.order.begin(), song.order.end(), [&](const Song::Slot &s) { return s.what == 'v' && s.number == v; })) continue;
        Steps steps;
        if (!play_voice(song, v, steps) || !TrackMaker(file.tracks[track++], v, song.quarter()).run(steps)) return false;
    }
    for (const MidiTrack &t : file.tracks) file.tracks[0].end = std::max(file.tracks[0].end, t.end);
    out = to_midi(file);
    return true;
}

}  // namespace assets
