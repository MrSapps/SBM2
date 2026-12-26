// A MIDI file as a song's steps: a track is a voice, if it has notes or is named after one ("voice 3"). What a voice
// can't play is refused, so that nothing goes missing without a word.
#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <utility>

#include "midi.hpp"
#include "song_controllers.hpp"
#include "song_steps.hpp"

namespace assets {
namespace {

// (Words nobody knows are left out.)
void order_from_text(const std::string &text, Song &song) {
    std::istringstream in(text);
    std::string word;
    if (!(in >> word) || word != "order") return;
    while (in >> word) {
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

bool is_loop(const MidiEvent &e) { return e.kind == MidiEvent::Meta && (e.text == "loopStart" || e.text == "loopEnd"); }
bool is_tempo(const MidiEvent &e) { return e.kind == MidiEvent::Meta && e.a == MidiEvent::Tempo; }

// The step a marker or a text stands for; false if it is just a text.
bool step_of(const std::string &text, Step &s) {
    std::istringstream in(text);
    std::string word, second;
    in >> word >> second;
    const int number = std::atoi(second.c_str());
    if (word == "repeat") s.kind = second == "end" ? Step::RepeatEnd : Step::Repeat;
    else if (word == "again") s.kind = Step::Again;
    else if (word == "part") s.kind = second == "end" ? Step::PartEnd : Step::Part;
    else if (word == "loopStart") s.kind = Step::LoopPoint;
    else if (word == "loopEnd") s.kind = Step::LoopBack;
    else if (word == "written") s.kind = Step::Written, s.text = text.substr(word.size());
    else if (word == "octave") {
        s.kind = Step::Octave;
        const Do what = second == "up" ? Do::OctaveUp : second == "down" ? Do::OctaveDown : Do::Octave;
        s.op.code = uint8_t(what);
        if (what == Do::Octave) s.op.args[0] = uint8_t(number);
    } else return false;
    if (s.kind == Step::Part || s.kind == Step::Repeat) s.number = number;
    return true;
}

class TrackReader {
public:
    TrackReader(const MidiTrack &track, int division, const Song &song) : track_(track), division_(division), song_(song) {}

    bool run(Steps &out, std::string &why) {
        out_ = &out;
        if (ticks(track_.end) > uint64_t(kLongestNote)) { why = "goes on for too long"; return false; }
        const std::vector<MidiEvent> &events = track_.events;
        for (size_t i = 0; i < events.size() && !over_; i++) {
            const MidiEvent &e = events[i];
            if (e.kind == MidiEvent::NoteOff) continue;
            if (pending_ && !(e.kind == MidiEvent::Control && ticks(e.tick) == cursor_ && belongs_to(e.a, *pending_))) flush();
            advance(ticks(e.tick));
            if (e.kind == MidiEvent::NoteOn) note(i);
            else event(e);
            if (!why_.empty()) { why = why_; return false; }
        }
        if (over_) return true;
        flush();
        advance(ticks(track_.end));
        return true;
    }

private:
    // The driver's ticks.
    uint64_t ticks(uint32_t raw) const {
        const uint32_t quarter = uint32_t(song_.quarter()), division = uint32_t(division_);
        return (uint64_t(raw) * quarter * 2 + division) / (uint64_t(division) * 2);
    }
    std::string place(uint32_t raw) const { return " in quarter " + std::to_string(raw / uint32_t(division_) + 1); }

    uint32_t end_of(size_t note) const {
        const std::vector<MidiEvent> &events = track_.events;
        for (size_t i = note + 1; i < events.size(); i++)
            if (events[i].kind == MidiEvent::NoteOff && events[i].a == events[note].a && events[i].channel == events[note].channel) return events[i].tick;
        return track_.end;
    }

    // One that lasts into the next is tied to it. One that lasts as long as the next is a chord.
    void note(size_t at) {
        const std::vector<MidiEvent> &events = track_.events;
        const MidiEvent &e = events[at];
        const uint32_t raw_end = end_of(at);
        start_ = cursor_, end_ = ticks(raw_end), key_ = e.a, drum_ = e.channel == kDrumChannel, goes_on_ = false;
        if (drum_ && size_t(std::max(key_ - kFirstDrumKey, 0)) >= song_.drums.size() / 4)
            why_ = "plays drum " + std::to_string(key_ - kFirstDrumKey) + place(e.tick) + ", which its table does not have";
        for (size_t n = at + 1; n < events.size() && events[n].tick < raw_end; n++) {
            if (events[n].kind != MidiEvent::NoteOn) continue;
            if (ticks(events[n].tick) == start_ || (end_of(n) <= raw_end && events[n].a != e.a))
                why_ = "has two notes at once" + place(events[n].tick) + " (a voice plays one)";
            goes_on_ = true;
            end_ = ticks(events[n].tick);
            break;
        }
        sounding_ = end_ != start_;
    }

    void advance(uint64_t to) {
        if (sounding_ && cursor_ < to) {
            const uint64_t until = std::min(to, end_);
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
        Step s{Step::Again};
        switch (e.kind) {
        case MidiEvent::Meta:
            if (e.a == MidiEvent::Tempo) command(Do::Tempo, {uint8_t(std::clamp((kMicrosecondsInMinute + e.b / 2) / std::max(e.b, 1), 1, 255))});
            else if (step_of(e.text, s)) out_->push_back(s), over_ = s.kind == Step::LoopBack;
            break;
        case MidiEvent::Program:
            command(Do::Instrument, {uint8_t(e.a)});
            if (size_t(e.a) >= song_.instruments.size() / 4) why_ = "plays instrument " + std::to_string(e.a) + place(e.tick) + ", which its table does not have";
            break;
        case MidiEvent::Bend: command(Do::Detune, {uint8_t(int8_t(std::clamp(e.a / kBendUnit, -128, 127)))}); break;
        case MidiEvent::Control: control(e.a, e.b); break;
        default: break;
        }
    }

    static bool belongs_to(int number, const Controller &c) {
        const Controller *other = controller(number) ? controller(number) : controller(number - kFine);
        return other && other->what == c.what;
    }

    // A command with several numbers has a controller for each: it is given with the last, or when something else comes.
    void control(int number, int value) {
        if (number == kEchoController) {
            if (value) command(Do::EchoOn, {});
            else command(Do::More, {uint8_t(DoMore::EchoOff)});
        } else if (number == kDrumController) {
            command(Do::More, {uint8_t(value ? DoMore::DrumsOn : DoMore::DrumsOff)});
        } else if (controller(number - kFine)) {
            fine_[size_t(number - kFine)] = value >= 64;
        } else if (const Controller *c = controller(number)) {
            bool &fine = fine_[size_t(number)];
            switch (c->scale) {
            case Scale::Byte: value = value << 1 | fine; break;
            case Scale::Signed: value -= 64; break;
            case Scale::Pan: value = ((127 - value) * kPanLeft + 63) / 127; break;
            }
            fine = false;
            if (c->argument >= 0) args_of(*c)[size_t(c->argument)] = uint8_t(value);
            pending_ = c;
            if (c->argument + 1 >= argument_count(uint8_t(c->what))) flush();
        }
    }

    std::array<uint8_t, 3> &args_of(const Controller &c) { return args_[size_t(&c - kControllers) - size_t(std::max(c.argument, 0))]; }

    void flush() {
        if (pending_) command(pending_->what, args_of(*pending_));
        pending_ = nullptr;
    }

    void command(Do what, std::array<uint8_t, 3> args) {
        Step s{Step::Command};
        s.op = {uint8_t(what), args, -1};
        out_->push_back(s);
    }

    const MidiTrack &track_;
    const int division_;
    const Song &song_;
    Steps *out_ = nullptr;
    std::string why_;
    uint64_t cursor_ = 0, start_ = 0, end_ = 0;
    int key_ = 0;
    bool sounding_ = false, drum_ = false, goes_on_ = false, over_ = false;
    const Controller *pending_ = nullptr;
    std::array<bool, 128> fine_{};
    std::array<std::array<uint8_t, 3>, std::size(kControllers)> args_{};     // by the first controller of the command
};

// ---- which track is which voice ----

using Voices = std::array<MidiTrack *, kVoices>;

// Its name says which voice it is; -1 if not.
int named_voice(const MidiTrack &t) {
    for (const MidiEvent &e : t.events) {
        int n;
        if (e.kind == MidiEvent::Meta && e.a == MidiEvent::TrackName && std::sscanf(e.text.c_str(), "voice %d", &n) == 1 && n >= 1 && n <= kVoices) return n - 1;
    }
    return -1;
}

const MidiEvent *first_note(const MidiTrack &t) {
    for (const MidiEvent &e : t.events) if (e.kind == MidiEvent::NoteOn) return &e;
    return nullptr;
}

// Those with a name first; one without is the voice of its channel, or the first that is free.
bool find_voices(std::vector<MidiTrack> &tracks, Voices &voices, std::vector<const MidiTrack *> &others, std::string &why) {
    std::vector<MidiTrack *> unnamed;
    for (MidiTrack &t : tracks) {
        const int v = named_voice(t);
        if (v < 0) { (first_note(t) ? unnamed.push_back(&t) : others.push_back(&t)); continue; }
        if (voices[size_t(v)]) { why = "has two tracks for voice " + std::to_string(v + 1); return false; }
        voices[size_t(v)] = &t;
    }
    for (const bool by_channel : {true, false}) {
        for (MidiTrack *&t : unnamed) {
            if (!t) continue;
            const size_t channel = first_note(*t)->channel;
            MidiTrack **const place = by_channel ? (channel < voices.size() ? &voices[channel] : nullptr) : std::find(voices.begin(), voices.end(), nullptr);
            if (!by_channel && place == voices.end()) { why = "has more than " + std::to_string(kVoices) + " tracks with notes"; return false; }
            if (place && !*place) *place = std::exchange(t, nullptr);
        }
    }
    if (std::any_of(voices.begin(), voices.end(), [](const MidiTrack *t) { return t; })) return true;
    why = "has no notes";
    return false;
}

void add_events(MidiTrack &to, const std::vector<MidiEvent> &events) {
    if (events.empty()) return;
    to.events.insert(to.events.begin(), events.begin(), events.end());
    std::stable_sort(to.events.begin(), to.events.end(), [](const MidiEvent &a, const MidiEvent &b) { return a.tick < b.tick; });
    to.end = std::max(to.end, to.events.back().tick);
}

// The loop of a track that is no voice: its first start and its last end (a program may have put those of all voices there).
std::vector<MidiEvent> loop_in(const std::vector<const MidiTrack *> &tracks) {
    const MidiEvent *start = nullptr, *end = nullptr;
    for (const MidiTrack *t : tracks) {
        for (const MidiEvent &e : t->events) {
            if (!is_loop(e)) continue;
            if (e.text == "loopStart" && (!start || e.tick < start->tick)) start = &e;
            if (e.text == "loopEnd" && (!end || e.tick > end->tick)) end = &e;
        }
    }
    if (!start || !end || start->tick >= end->tick) return {};
    return {*start, *end};
}

// Music programs keep the tempo, and some the markers, in a track of their own. The first voice sets the tempo; every
// voice has to be told where it loops.
void share(Voices &voices, const std::vector<const MidiTrack *> &others) {
    std::vector<MidiEvent> tempos;
    for (const MidiTrack *t : others) std::copy_if(t->events.begin(), t->events.end(), std::back_inserter(tempos), is_tempo);
    add_events(**std::find_if(voices.begin(), voices.end(), [](const MidiTrack *t) { return t; }), tempos);
    const std::vector<MidiEvent> loop = loop_in(others);
    for (MidiTrack *t : voices) if (t && std::none_of(t->events.begin(), t->events.end(), is_loop)) add_events(*t, loop);
}

}  // namespace

bool song_from_midi(const Bytes &midi, Song &song, std::string &why) {
    MidiFile file;
    if (!from_midi(midi, file, why)) return false;
    Voices voices{};
    std::vector<const MidiTrack *> others;
    if (!find_voices(file.tracks, voices, others, why)) return false;
    song.order.clear();
    for (const MidiTrack *t : others) for (const MidiEvent &e : t->events) if (e.kind == MidiEvent::Meta) order_from_text(e.text, song);
    share(voices, others);
    std::array<Steps, kVoices> steps;
    for (size_t v = 0; v < voices.size(); v++) {
        if (!voices[v] || TrackReader(*voices[v], file.division, song).run(steps[v], why)) continue;
        why = "voice " + std::to_string(v + 1) + " " + why;
        return false;
    }
    return write_voices(steps, song, why);
}

}  // namespace assets
