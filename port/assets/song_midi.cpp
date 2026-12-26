// A song's steps as a MIDI file: a track a voice. Notes are notes; the driver's commands are the controllers
// below (a music program keeps those); repeats, parts and the loop are markers.
#include <algorithm>
#include <cstdlib>
#include <sstream>

#include "midi.hpp"
#include "song_steps.hpp"

namespace assets {
namespace {

constexpr int kDivision = 480, kDrumChannel = 9, kStrength = 100, kMicrosecondsInMinute = 60000000;
constexpr int kFine = 32;                 // the controller with the lowest bit of a value is this much further on
constexpr int kEchoController = 91, kDrumController = 29, kOn = 127;
constexpr int kBendUnit = 16;             // 1/256 semitone, for a bend range of two semitones
constexpr int kPanLeft = 30;              // the driver's pan: 0 is right

enum class Scale { Byte, Signed, Pan };
struct Controller { Do what; int argument; int number; Scale scale; };
constexpr Controller kControllers[] = {
    {Do::Volume, 0, 7, Scale::Byte}, {Do::Pan, 0, 10, Scale::Pan}, {Do::EchoVolume, 0, 12, Scale::Byte}, {Do::EchoVolume, 1, 13, Scale::Byte},
    {Do::Vibrato, 0, 14, Scale::Byte}, {Do::Vibrato, 1, 15, Scale::Byte}, {Do::VibratoDelay, 0, 16, Scale::Byte}, {Do::Gate, 0, 17, Scale::Byte},
    {Do::Phase, 0, 18, Scale::Byte}, {Do::VolumeAdd, 0, 19, Scale::Signed}, {Do::Echo, 0, 20, Scale::Byte}, {Do::Echo, 1, 21, Scale::Byte},
    {Do::Echo, 2, 22, Scale::Byte}, {Do::Transpose, 0, 23, Scale::Signed}, {Do::TransposeAdd, 0, 24, Scale::Signed}, {Do::Slide, 0, 25, Scale::Byte},
    {Do::Slide, 1, 26, Scale::Byte}, {Do::Slide, 2, 27, Scale::Byte}, {Do::SlideOff, -1, 28, Scale::Byte},
};

const Controller *controller(int number) {
    for (const Controller &c : kControllers) if (c.number == number) return &c;
    return nullptr;
}

// ---- to MIDI ----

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

void order_from_text(std::istringstream &in, Song &song) {
    for (std::string word; in >> word;) {
        Song::Slot s{word[0], 0, {}};
        if (s.what == 'x') {
            for (size_t i = 1; i + 1 < word.size(); i += 2) s.spare.push_back(uint8_t(std::strtoul(word.substr(i, 2).c_str(), nullptr, 16)));
        } else {
            s.number = std::atoi(word.c_str() + 1) - (s.what == 'v');
            if ((s.what != 'v' && s.what != 'p') || s.number < 0 || (s.what == 'v' && s.number >= kVoices)) continue;
        }
        song.order.push_back(std::move(s));
    }
}

// ---- from MIDI ----

class TrackReader {
public:
    TrackReader(const MidiTrack &track, int division, int quarter) : track_(track), division_(division), quarter_(quarter) {}

    bool run(Steps &out, std::string &why) {
        out_ = &out;
        const std::vector<MidiEvent> &events = track_.events;
        for (size_t i = 0; i < events.size() && !over_; i++) {
            const MidiEvent &e = events[i];
            if (e.kind == MidiEvent::NoteOff) continue;
            advance(ticks(e.tick));
            if (e.kind == MidiEvent::NoteOn) {
                if (sounding_ && cursor_ == start_) {
                    why = "has two notes at once in quarter " + std::to_string(e.tick / uint32_t(division_) + 1) + " (a voice plays one)";
                    return false;
                }
                sounding_ = true, start_ = cursor_, key_ = e.a, drum_ = e.channel == kDrumChannel;
                const uint32_t raw_end = end_of(i);
                end_ = ticks(raw_end);
                goes_on_ = false;
                // One that lasts into the next is tied to it.
                for (size_t n = i + 1; n < events.size() && events[n].tick < raw_end; n++) {
                    if (events[n].kind != MidiEvent::NoteOn) continue;
                    goes_on_ = true;
                    end_ = ticks(events[n].tick);
                    break;
                }
                if (end_ == start_) sounding_ = false;
            } else {
                event(e);
            }
        }
        if (!over_) advance(ticks(track_.end));
        return true;
    }

private:
    uint32_t ticks(uint32_t raw) const {
        return uint32_t((uint64_t(raw) * uint32_t(quarter_) * 2 + uint32_t(division_)) / (uint32_t(division_) * 2));
    }

    uint32_t end_of(size_t note) const {
        const std::vector<MidiEvent> &events = track_.events;
        for (size_t i = note + 1; i < events.size(); i++)
            if (events[i].kind == MidiEvent::NoteOff && events[i].a == events[note].a && events[i].channel == events[note].channel) return events[i].tick;
        return track_.end;
    }

    void advance(uint32_t to) {
        if (sounding_ && cursor_ < to) {
            const uint32_t until = std::min(to, end_);
            Step s{Step::Note};
            s.length = int(until - cursor_), s.pitch = key_, s.drum = drum_;
            s.tied = until < end_ || goes_on_;
            out_->push_back(s);
            cursor_ = until;
            if (until == end_) sounding_ = false;
        }
        if (cursor_ < to) {
            Step s{Step::Rest};
            s.length = int(to - cursor_);
            out_->push_back(s);
            cursor_ = to;
        }
    }

    void event(const MidiEvent &e) {
        switch (e.kind) {
        case MidiEvent::Meta:
            if (e.a == MidiEvent::Tempo) command(Do::Tempo, {uint8_t(std::clamp((kMicrosecondsInMinute + e.b / 2) / std::max(e.b, 1), 1, 255))});
            else text(e.text);
            break;
        case MidiEvent::Program: command(Do::Instrument, {uint8_t(e.a)}); break;
        case MidiEvent::Bend: command(Do::Detune, {uint8_t(int8_t(std::clamp(e.a / kBendUnit, -128, 127)))}); break;
        case MidiEvent::Control: control(e.a, e.b); break;
        default: break;
        }
    }

    void control(int number, int value) {
        if (number == kEchoController) {
            if (value) command(Do::EchoOn, {});
            else command(Do::More, {uint8_t(DoMore::EchoOff)});
        } else if (number == kDrumController) {
            command(Do::More, {uint8_t(value ? DoMore::DrumsOn : DoMore::DrumsOff)});
        } else if (controller(number - kFine)) {
            fine_[size_t(number - kFine)] = value >= 64;
        } else if (const Controller *c = controller(number)) {
            std::array<uint8_t, 3> &args = args_[size_t(c - kControllers) - size_t(std::max(c->argument, 0))];
            bool &fine = fine_[size_t(number)];
            switch (c->scale) {
            case Scale::Byte: value = value << 1 | fine; break;
            case Scale::Signed: value -= 64; break;
            case Scale::Pan: value = ((127 - value) * kPanLeft + 63) / 127; break;
            }
            fine = false;
            if (c->argument >= 0) args[size_t(c->argument)] = uint8_t(value);
            if (c->argument + 1 >= argument_count(uint8_t(c->what))) command(c->what, args);
        }
    }

    void command(Do what, std::array<uint8_t, 3> args) {
        Step s{Step::Command};
        s.op = {uint8_t(what), args, -1};
        out_->push_back(s);
    }

    void text(const std::string &t) {
        std::istringstream in(t);
        std::string word, second;
        in >> word >> second;
        Step s{Step::Again};
        s.number = std::atoi(second.c_str());
        if (word == "repeat") s.kind = second == "end" ? Step::RepeatEnd : Step::Repeat;
        else if (word == "part") s.kind = second == "end" ? Step::PartEnd : Step::Part;
        else if (word == "loopStart") s.kind = Step::LoopPoint;
        else if (word == "loopEnd") s.kind = Step::LoopBack, over_ = true;
        else if (word == "written") s.kind = Step::Written, s.text = t.substr(word.size());
        else if (word == "octave") {
            s.kind = Step::Octave;
            s.op.code = uint8_t(second == "up" ? Do::OctaveUp : second == "down" ? Do::OctaveDown : Do::Octave);
            if (s.op.code == uint8_t(Do::Octave)) s.op.args[0] = uint8_t(s.number);
        } else if (word != "again") return;
        if (s.kind != Step::Part && s.kind != Step::Repeat) s.number = 0;
        out_->push_back(s);
    }

    const MidiTrack &track_;
    const int division_, quarter_;
    Steps *out_ = nullptr;
    uint32_t cursor_ = 0, start_ = 0, end_ = 0;
    int key_ = 0;
    bool sounding_ = false, drum_ = false, goes_on_ = false, over_ = false;
    std::array<bool, 128> fine_{};
    std::array<std::array<uint8_t, 3>, std::size(kControllers)> args_{};
};

// By its name, or the channel it plays on; -1 if it plays nothing.
int voice_of(const MidiTrack &t) {
    int channel = -1;
    for (const MidiEvent &e : t.events) {
        int n;
        if (e.kind == MidiEvent::Meta && e.a == MidiEvent::TrackName && std::sscanf(e.text.c_str(), "voice %d", &n) == 1 && n >= 1 && n <= kVoices) return n - 1;
        if (e.kind != MidiEvent::Meta && channel < 0 && e.channel < kVoices) channel = e.channel;
    }
    return channel;
}

// A music program keeps the tempo in a track of its own: the first voice sets it.
void add_tempos(MidiTrack &to, const MidiTrack &from) {
    for (const MidiEvent &e : from.events) if (e.kind == MidiEvent::Meta && e.a == MidiEvent::Tempo) to.events.push_back(e);
    std::stable_sort(to.events.begin(), to.events.end(), [](const MidiEvent &a, const MidiEvent &b) { return a.tick < b.tick; });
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

bool song_from_midi(const Bytes &midi, Song &song, std::string &why) {
    MidiFile file;
    if (!from_midi(midi, file, why)) return false;
    song.order.clear();
    std::array<MidiTrack *, kVoices> voices{};
    MidiTrack tempos;
    for (MidiTrack &t : file.tracks) {
        const int v = voice_of(t);
        if (v < 0) {
            for (const MidiEvent &e : t.events) {
                std::istringstream in(e.text);
                std::string word;
                if (e.kind == MidiEvent::Meta && in >> word && word == "order") order_from_text(in, song);
            }
            add_tempos(tempos, t);
            continue;
        }
        if (voices[size_t(v)]) { why = "has two tracks for voice " + std::to_string(v + 1); return false; }
        voices[size_t(v)] = &t;
    }
    const auto first = std::find_if(voices.begin(), voices.end(), [](const MidiTrack *t) { return t; });
    if (first == voices.end()) { why = "has no notes"; return false; }
    add_tempos(**first, tempos);
    std::array<Steps, kVoices> steps;
    for (int v = 0; v < kVoices; v++) {
        if (!voices[size_t(v)] || TrackReader(*voices[size_t(v)], file.division, song.quarter()).run(steps[size_t(v)], why)) continue;
        why = "voice " + std::to_string(v + 1) + " " + why;
        return false;
    }
    return write_voices(steps, song, why);
}

// ---- the instruments ----

std::string instruments_to_csv(const Song &song) {
    std::string out = "# quarter: the driver's ticks in a quarter note (48, 24 or 12)\nquarter," + std::to_string(song.quarter()) + "\n";
    const auto table = [&](const char *name, const Bytes &b) {
        for (size_t i = 0; i + 3 < b.size(); i += 4) {
            out += name + std::string(",") + std::to_string(i / 4);
            for (size_t n = 0; n < 4; n++) out += "," + std::to_string(b[i + n]);
            out += "\n";
        }
    };
    out += "# instrument, its number (the MIDI program), sample, attack and decay, sustain, release\n";
    table("instrument", song.instruments);
    out += "# drum, its number (the MIDI key less 36), instrument, note, volume, pan\n";
    table("drum", song.drums);
    return out;
}

bool instruments_from_csv(const Bytes &file, Song &song, std::string &why) {
    std::istringstream in(std::string(file.begin(), file.end()));
    song.instruments.clear();
    song.drums.clear();
    song.length_set = -1;
    for (std::string line; std::getline(in, line);) {
        std::replace(line.begin(), line.end(), ',', ' ');
        std::istringstream words(line);
        std::string what;
        if (!(words >> what) || what[0] == '#') continue;
        std::vector<int> v;
        for (int n; words >> n;) v.push_back(n);
        if (what == "quarter" && v.size() == 1) {
            for (int set = 0; set < 3; set++) if (48 >> set == v[0]) song.length_set = set;
            continue;
        }
        Bytes &table = what == "drum" ? song.drums : song.instruments;
        if ((what != "drum" && what != "instrument") || v.size() != 5 || size_t(v[0]) != table.size() / 4 || table.size() >= 252 ||
            std::any_of(v.begin(), v.end(), [](int n) { return n < 0 || n > 255; })) {
            why = "has a line that is not right: " + line;
            return false;
        }
        table.insert(table.end(), v.begin() + 1, v.end());
    }
    if (song.length_set >= 0) return true;
    why = "has no quarter of 48, 24 or 12";
    return false;
}

}  // namespace assets
