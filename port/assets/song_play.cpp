// Plays a voice out into steps.
#include "song_steps.hpp"

namespace assets {
namespace {

constexpr size_t kMostSteps = 200000;        // a voice that never ends
constexpr int kDeepest = 16;
constexpr int kLongestSpelled = 255;
// The driver's table ($1AD5); each length set starts one further on. The 1 is the swing.
constexpr uint8_t kLengths[] = {0xC0, 0x60, 0x30, 0x18, 0x0C, 0x06, 0x03, 0x01, 0x00};
constexpr int kLengthNumbers = 7;

bool same(const Code &a, const Code &b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) if (a[i].code != b[i].code || a[i].args != b[i].args) return false;
    return true;
}

class Player {
public:
    Player(const Song &song, VoiceState &state, Steps &out) : song_(song), state_(state), out_(out) {}

    bool run(const Code &code) { return run(code, 0, code.size(), 0) && (settle(), true); }

private:
    bool run(const Code &code, size_t from, size_t to, int depth) {
        if (depth > kDeepest) return false;
        for (size_t i = from; i < to; i++) {
            if (out_.size() > kMostSteps) return false;
            const Op &op = code[i];
            if (op.code < 0xD0) { if (!note(op)) return false; continue; }
            switch (Do(op.code)) {
            case Do::Octave: case Do::OctaveUp: case Do::OctaveDown: octave(op); break;
            case Do::Repeat: {
                const size_t end = repeat_end(code, i, to);
                const int times = op.args[0];
                if (end == to || !times) return false;
                mark(Step::Repeat, times);
                for (int n = 0; n < times; n++) {
                    if (n) mark(Step::Again);
                    if (!run(code, i + 1, end, depth + 1)) return false;
                }
                mark(Step::RepeatEnd);
                i = end;
                break;
            }
            case Do::RepeatEnd: return false;
            case Do::Call:
                mark(Step::Part, op.part);
                if (!run(song_.parts[size_t(op.part)], 0, song_.parts[size_t(op.part)].size(), depth + 1)) return false;
                mark(Step::PartEnd);
                break;
            case Do::LoopPoint: mark(Step::LoopPoint); break;
            case Do::LoopBack:
                mark(Step::LoopBack);
                if (depth || i + 1 != to) return false;
                break;
            default: command(op); break;
            }
        }
        return true;
    }

    static size_t repeat_end(const Code &code, size_t at, size_t to) {
        int depth = 0;
        for (size_t i = at; i < to; i++) {
            depth += code[i].code == uint8_t(Do::Repeat);
            depth -= code[i].code == uint8_t(Do::RepeatEnd);
            if (!depth) return i;
        }
        return to;
    }

    bool note(const Op &op) {
        const int number = op.code & 7, name = op.code >> 4;
        const int length = number ? length_of(song_.length_set, number, state_.swing) : op.args[0];
        if (!length) return false;
        Step s{name ? Step::Note : Step::Rest};
        if (name) {
            const int index = state_.octave * kNotesInOctave + name - 1;
            s.drum = state_.drums;
            s.pitch = s.drum ? kFirstDrumKey + index : kLowestKey + index + state_.transpose;
            if (s.pitch < 0 || s.pitch > 127) return false;
        }
        if (!octaves_.empty() && !(name && same(octaves_, octave_steps(octave_before_, state_.octave)))) show_octaves();
        octaves_.clear();
        const Piece piece{length, !number, bool(op.code & 8)};
        const bool goes_on = !pieces_.empty() && stretch_.kind == s.kind && stretch_.pitch == s.pitch && stretch_.drum == s.drum &&
                             (!name || pieces_.back().tie);
        if (!goes_on) {
            finish_stretch();
            stretch_ = s;
            swing_before_ = state_.swing;
        }
        pieces_.push_back(piece);
        stretch_.length += length;
        if (number && length_number(song_.length_set, length, state_.swing) == number && length < 3) state_.swing = !state_.swing;
        return true;
    }

    void octave(const Op &op) {
        finish_stretch();
        if (octaves_.empty()) octave_before_ = state_.octave;
        octaves_.push_back(op);
        if (Do(op.code) == Do::Octave) state_.octave = op.args[0];
        else state_.octave += Do(op.code) == Do::OctaveUp ? 1 : -1;
    }

    void show_octaves() {
        for (const Op &op : octaves_) {
            Step s{Step::Octave};
            s.op = op;
            out_.push_back(s);
        }
        octaves_.clear();
    }

    void command(const Op &op) {
        settle();
        if (Do(op.code) == Do::Transpose) state_.transpose = int8_t(op.args[0]);
        if (Do(op.code) == Do::TransposeAdd) state_.transpose = int8_t(state_.transpose + int8_t(op.args[0]));
        if (Do(op.code) == Do::More && op.args[0] == uint8_t(DoMore::DrumsOn)) state_.drums = true;
        if (Do(op.code) == Do::More && op.args[0] == uint8_t(DoMore::DrumsOff)) state_.drums = false;
        Step s{Step::Command};
        s.op = op;
        out_.push_back(s);
    }

    void mark(Step::Kind kind, int number = 0) {
        settle();
        Step s{kind};
        s.number = number;
        out_.push_back(s);
    }

    void settle() {
        finish_stretch();
        show_octaves();
    }

    void finish_stretch() {
        if (pieces_.empty()) return;
        stretch_.tied = stretch_.kind == Step::Note && pieces_.back().tie;
        const Pieces plain = plain_pieces(song_.length_set, stretch_.length, swing_before_, stretch_.tied);
        if (!(pieces_ == plain)) {
            Step s{Step::Written};
            for (size_t i = 0; i < pieces_.size(); i++) {
                const Piece &p = pieces_[i];
                s.text += (i ? " " : "") + std::to_string(p.length);
                if (p.spelled) s.text += "n";
                if (p.tie != (i + 1 < pieces_.size() || stretch_.tied)) s.text += "!";
            }
            out_.push_back(s);
        }
        out_.push_back(stretch_);
        pieces_.clear();
    }

    const Song &song_;
    VoiceState &state_;
    Steps &out_;
    Step stretch_{Step::Rest};
    Pieces pieces_;
    bool swing_before_ = false;
    Code octaves_;                   // since the last note
    int octave_before_ = 0;
};

}  // namespace

int length_of(int length_set, int number, bool swing) {
    const int length = kLengths[length_set + number - 1];
    return length == 1 ? (swing ? 1 : 2) : length;
}

int length_number(int length_set, int length, bool swing) {
    for (int n = 1; n <= kLengthNumbers && length_set + n <= int(sizeof kLengths); n++)
        if (length && length_of(length_set, n, swing) == length) return n;
    return 0;
}

Pieces plain_pieces(int length_set, int length, bool swing, bool tied) {
    const auto whole = [&](int v) { return v > 2 && length_number(length_set, v, swing); };
    if (length_number(length_set, length, swing)) return {{length, false, tied}};
    int largest = 0;
    for (int n = 1; n <= kLengthNumbers; n++) {
        const int first = length_of(length_set, n, swing);
        if (first < 3 || first >= length) continue;
        if (!largest) largest = first;
        if (whole(length - first)) return {{first, false, true}, {length - first, false, tied}};
    }
    if (length <= kLongestSpelled) return {{length, true, tied}};
    Pieces out = {{largest, false, true}};
    for (const Piece &p : plain_pieces(length_set, length - largest, swing, tied)) out.push_back(p);
    return out;
}

Code octave_steps(int from, int to) {
    constexpr int kMostSteps = 2;
    if (to - from > kMostSteps || from - to > kMostSteps) return {Op{uint8_t(Do::Octave), {uint8_t(to)}, -1}};
    Code out;
    for (int n = from; n != to; n += to > from ? 1 : -1) out.push_back(Op{uint8_t(to > from ? Do::OctaveUp : Do::OctaveDown), {}, -1});
    return out;
}

bool play(const Song &song, const Code &code, VoiceState &state, Steps &out) { return Player(song, state, out).run(code); }

bool play_voice(const Song &song, int voice, Steps &out) {
    VoiceState state;
    out.clear();
    return play(song, song.voices[size_t(voice)], state, out);
}

}  // namespace assets
