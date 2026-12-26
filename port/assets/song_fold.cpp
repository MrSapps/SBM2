// Writes the voices from their steps: what repeats, and still sounds alike, is there once.
#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <utility>

#include "song_steps.hpp"

namespace assets {
namespace {

constexpr int kMostParts = 1000, kMostRepeats = 255, kHighestOctave = 7;

bool same(const Step &a, const Step &b) {
    return a.kind == b.kind && a.length == b.length && a.pitch == b.pitch && a.drum == b.drum && a.tied == b.tied && a.number == b.number &&
           a.op.code == b.op.code && a.op.args == b.op.args;
}

// Only what is heard, however it is written.
Steps heard(Steps::const_iterator from, Steps::const_iterator to) {
    Steps out;
    for (; from != to; ++from) {
        if (from->kind == Step::Octave || from->kind == Step::Written) continue;
        if (!out.empty() && out.back().kind == from->kind) {
            Step &last = out.back();
            if (from->kind == Step::Rest || (from->kind == Step::Note && last.tied && last.pitch == from->pitch && last.drum == from->drum)) {
                last.length += from->length;
                last.tied = from->tied;
                continue;
            }
        }
        out.push_back(*from);
    }
    return out;
}

class Writer {
public:
    explicit Writer(Song &song) : song_(song), known_(song.parts.size(), false) {}

    bool write(const Steps &steps, Code &out, std::string &why) {
        VoiceState state;
        if (span(steps, 0, steps.size(), state, out)) return true;
        why = why_;
        return false;
    }

    bool has_part(int n) const { return n < int(known_.size()) && known_[size_t(n)]; }
    int parts() const { return int(known_.size()); }

private:
    bool span(const Steps &steps, size_t from, size_t to, VoiceState &state, Code &out) {
        Pieces written;
        for (size_t i = from; i < to; i++) {
            const Step &s = steps[i];
            Pieces hint;
            std::swap(hint, written);
            switch (s.kind) {
            case Step::Note: case Step::Rest:
                if (!stretch(s, hint, state, out)) return false;
                break;
            case Step::Written: written = pieces_from(s.text); break;
            case Step::Octave:
                out.push_back(s.op);
                if (Do(s.op.code) == Do::Octave) state.octave = s.op.args[0];
                else state.octave += Do(s.op.code) == Do::OctaveUp ? 1 : -1;
                break;
            case Step::Command: command(s.op, state, out); break;
            case Step::LoopPoint: out.push_back({uint8_t(Do::LoopPoint), {}, -1}); break;
            case Step::LoopBack:
                if (i + 1 == steps.size()) out.push_back({uint8_t(Do::LoopBack), {}, -1});
                break;
            case Step::Repeat: {
                const std::vector<size_t> marks = repeat_marks(steps, i, to);
                if (marks.empty()) break;            // no end: played as it is
                if (!repeat(steps, marks, state, out)) return false;
                i = marks.back();
                break;
            }
            case Step::Part: {
                size_t end = i + 1;
                for (int depth = 1; end < to; end++) {
                    depth += steps[end].kind == Step::Part;
                    depth -= steps[end].kind == Step::PartEnd;
                    if (!depth) break;
                }
                if (end == to || s.number < 0 || s.number >= kMostParts) break;
                if (!part(steps, i + 1, end, s.number, state, out)) return false;
                i = end;
                break;
            }
            case Step::Again: case Step::RepeatEnd: case Step::PartEnd: break;
            }
        }
        return true;
    }

    // The steps between which each time through is: Repeat, Again..., RepeatEnd.
    static std::vector<size_t> repeat_marks(const Steps &steps, size_t at, size_t to) {
        std::vector<size_t> marks = {at};
        int depth = 1;
        for (size_t i = at + 1; i < to; i++) {
            if (steps[i].kind == Step::Repeat) depth++;
            if (steps[i].kind == Step::Again && depth == 1) marks.push_back(i);
            if (steps[i].kind == Step::RepeatEnd && !--depth) { marks.push_back(i); return marks; }
        }
        return {};
    }

    bool sounds_like(const Code &code, const Steps &steps, size_t from, size_t to, VoiceState &state) const {
        Steps played;
        if (!play(song_, code, state, played)) return false;
        const Steps a = heard(played.begin(), played.end()), b = heard(steps.begin() + ptrdiff_t(from), steps.begin() + ptrdiff_t(to));
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), same);
    }

    bool repeat(const Steps &steps, const std::vector<size_t> &marks, VoiceState &state, Code &out) {
        const size_t times = marks.size() - 1;
        VoiceState after = state;
        Code body;
        if (!span(steps, marks[0] + 1, marks[1], after, body)) return false;
        bool alike = times <= size_t(kMostRepeats);
        for (size_t n = 1; n < times && alike; n++) alike = sounds_like(body, steps, marks[n] + 1, marks[n + 1], after);
        if (alike) {
            out.push_back({uint8_t(Do::Repeat), {uint8_t(times)}, -1});
            out.insert(out.end(), body.begin(), body.end());
            out.push_back({uint8_t(Do::RepeatEnd), {}, -1});
            state = after;
            return true;
        }
        for (size_t n = 0; n < times; n++) if (!span(steps, marks[n] + 1, marks[n + 1], state, out)) return false;
        return true;
    }

    // The first time a part comes up decides what is in it.
    bool part(const Steps &steps, size_t from, size_t to, int number, VoiceState &state, Code &out) {
        if (number >= int(known_.size())) known_.resize(size_t(number) + 1, false), song_.parts.resize(size_t(number) + 1);
        VoiceState after = state;
        if (!known_[size_t(number)]) {
            Code body;
            if (!span(steps, from, to, after, body)) return false;
            if (!known_[size_t(number)]) song_.parts[size_t(number)] = std::move(body), known_[size_t(number)] = true;
            after = state;
        }
        if (!sounds_like(song_.parts[size_t(number)], steps, from, to, after)) return span(steps, from, to, state, out);
        out.push_back({uint8_t(Do::Call), {}, number});
        state = after;
        return true;
    }

    static void command(const Op &op, VoiceState &state, Code &out) {
        out.push_back(op);
        if (Do(op.code) == Do::Transpose) state.transpose = int8_t(op.args[0]);
        if (Do(op.code) == Do::TransposeAdd) state.transpose = int8_t(state.transpose + int8_t(op.args[0]));
        if (Do(op.code) == Do::More && op.args[0] == uint8_t(DoMore::DrumsOn)) state.drums = true;
        if (Do(op.code) == Do::More && op.args[0] == uint8_t(DoMore::DrumsOff)) state.drums = false;
    }

    // "24 12n 6!": lengths; n is one spelled out though the set has it, ! one tied the other way round.
    static Pieces pieces_from(const std::string &text) {
        Pieces out;
        std::istringstream in(text);
        for (std::string word; in >> word;)
            out.push_back({std::atoi(word.c_str()), word.find('n') != std::string::npos, word.find('!') != std::string::npos});
        return out;
    }

    bool stretch(const Step &s, Pieces pieces, VoiceState &state, Code &out) {
        int name = 0;
        if (s.kind == Step::Note) {
            if (s.drum != state.drums)
                command({uint8_t(Do::More), {uint8_t(s.drum ? DoMore::DrumsOn : DoMore::DrumsOff)}, -1}, state, out);
            const int index = s.drum ? s.pitch - kFirstDrumKey : s.pitch - kLowestKey - state.transpose;
            if (index < 0 || index / kNotesInOctave > kHighestOctave) {
                why_ = "a note (key " + std::to_string(s.pitch) + ") is out of the driver's range";
                return false;
            }
            for (const Op &op : octave_steps(state.octave, index / kNotesInOctave)) out.push_back(op);
            state.octave = index / kNotesInOctave;
            name = index % kNotesInOctave + 1;
        }
        int sum = 0;
        bool possible = true;
        for (size_t i = 0; i < pieces.size(); i++) {
            sum += pieces[i].length;
            possible = possible && pieces[i].length > 0 && pieces[i].length < 256;
            pieces[i].tie ^= i + 1 < pieces.size() || s.tied;
        }
        if (!possible || sum != s.length) pieces = plain_pieces(song_.length_set, s.length, state.swing, s.tied);
        for (const Piece &p : pieces) {
            const int number = p.spelled ? 0 : length_number(song_.length_set, p.length, state.swing);
            out.push_back({uint8_t(name << 4 | (p.tie ? 8 : 0) | number), {uint8_t(number ? 0 : p.length)}, -1});
            if (number && p.length < 3) state.swing = !state.swing;
        }
        return true;
    }

    Song &song_;
    std::vector<bool> known_;
    std::string why_;
};

}  // namespace

bool write_voices(const std::array<Steps, kVoices> &steps, Song &song, std::string &why) {
    song.parts.clear();
    Writer writer(song);
    for (int v = 0; v < kVoices; v++) {
        song.voices[size_t(v)].clear();
        if (steps[size_t(v)].empty() || writer.write(steps[size_t(v)], song.voices[size_t(v)], why)) continue;
        why = "voice " + std::to_string(v + 1) + ": " + why;
        return false;
    }
    // As the file says; what it does not name comes last.
    std::vector<Song::Slot> order;
    std::array<bool, kVoices> placed{};
    std::vector<bool> part_placed(size_t(writer.parts()), false);
    for (Song::Slot &s : song.order) {
        if (s.what == 'v' && (steps[size_t(s.number)].empty() || std::exchange(placed[size_t(s.number)], true))) continue;
        if (s.what == 'p') {
            if (!writer.has_part(s.number) || part_placed[size_t(s.number)]) continue;
            part_placed[size_t(s.number)] = true;
        }
        order.push_back(std::move(s));
    }
    for (int v = 0; v < kVoices; v++) if (!placed[size_t(v)] && !steps[size_t(v)].empty()) order.push_back({'v', v, {}});
    for (int p = 0; p < writer.parts(); p++) if (writer.has_part(p) && !part_placed[size_t(p)]) order.push_back({'p', p, {}});
    song.order = std::move(order);
    return true;
}

}  // namespace assets
