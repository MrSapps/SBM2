#include "effects.hpp"

#include "csv.hpp"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace assets {
namespace {

using audio::EffectDo;
using audio::EffectOp;
using audio::kEffectVoices;

constexpr uint32_t kFirstEffect = kEffectMemory + 6;     // after where the effects, instruments and priorities are
constexpr uint8_t kFirstCommand = 0xD0;
constexpr uint32_t kInstrumentBytes = 4;
constexpr size_t kEffects = 51;                          // the game plays them by number

// From EffectDo::Stop on. A signed number is written with its sign.
struct Word { const char *name; bool argument, is_signed; };
constexpr Word kWords[] = {
    {"stop", false, false}, {"unit", true, false}, {"octave", true, false}, {"up", false, false}, {"down", false, false}, {"tie", false, false},
    {"volume", true, false}, {"louder", true, true}, {"pan", true, false}, {"turn", true, true}, {"detune", true, true}, {"bend", true, true},
    {"sweep", true, true}, {"instrument", true, false}, {"transpose", true, true}, {"noise", true, false}, {"repeat", true, false}, {"end", false, false},
    {"shift", true, true}, {"echo", false, false}, {"dry", false, false},
};
constexpr const char *kNotes[] = {"r", "c", "c#", "d", "d#", "e", "f", "f#", "g", "g#", "a", "a#", "b"};

// What the game plays them for (source/game/sound.hpp), by number.
struct Use { int effect; const char *what; };
constexpr Use kUses[] = {
    {0, "silence"}, {1, "bomb explodes"}, {2, "bomb thrown"}, {3, "bomb kicked"}, {4, "bomb lands"}, {6, "player knocked down"}, {7, "bomb placed or lifted"},
    {8, "players push"}, {9, "the final boss's head flashes"}, {10, "exit unlocked"}, {11, "item picked, switch pressed"}, {12, "extra life, pause"},
    {14, "boss's blast"}, {15, "boss hurt"}, {16, "menu: next"}, {17, "menu: chosen"}, {18, "countdown"}, {19, "spring"}, {20, "skull picked"},
    {21, "falls into a hole"}, {24, "2-8 boss throws a bomb"}, {25, "blast crackles"}, {26, "password wrong"}, {27, "password checked"}, {28, "password screen"},
    {29, "pipe"}, {30, "item lands"}, {32, "bonus picked"}, {35, "sun's hands strike"}, {37, "robot's step"}, {39, "player flies into a deadly cell"},
    {40, "lift arrives"}, {41, "note cell, fuse lit"}, {44, "jump pad"}, {46, "accepted"}, {47, "countdown over"}, {48, "exit opened, sun's flare"}, {49, "block falls"},
};

const char *use_of(int effect) {
    for (const Use &u : kUses) if (u.effect == effect) return u.what;
    return nullptr;
}

std::string number(int v) { return std::to_string(v); }

const Word &word_of(EffectDo what) { return kWords[size_t(what) - size_t(EffectDo::Stop)]; }

bool alike(const audio::Effect &a, const audio::Effect &b) {
    const auto same = [](const EffectOp &x, const EffectOp &y) { return x.what == y.what && x.pitch == y.pitch && x.value == y.value; };
    for (size_t v = 0; v < a.voices.size(); v++)
        if (!std::equal(a.voices[v].begin(), a.voices[v].end(), b.voices[v].begin(), b.voices[v].end(), same)) return false;
    return true;
}

std::string voice_to_text(const std::vector<EffectOp> &voice) {
    std::string out = "   ";
    for (const EffectOp &op : voice) {
        if (op.what == EffectDo::Note) { out += std::string(" ") + kNotes[op.pitch] + ":" + number(op.value); continue; }
        const Word &w = word_of(op.what);
        out += std::string(" ") + w.name;
        if (w.argument) out += " " + (w.is_signed ? (op.value < 128 ? "+" : "") + number(int8_t(op.value)) : number(op.value));
        if (op.what == EffectDo::Repeat || op.what == EffectDo::RepeatEnd) out += "\n   ";
    }
    return out + "\n";
}

class Reader {
public:
    explicit Reader(audio::Effects &out) : out_(out) {}

    bool run(const Bytes &file, std::string &why) {
        std::istringstream in(text_of(file));
        int line_number = 0;
        for (std::string line; std::getline(in, line);) {
            line_number++;
            // A # starts a comment, but not in c#.
            for (size_t i = 0; i < line.size(); i++)
                if (line[i] == '#' && (!i || std::isspace(uint8_t(line[i - 1])))) line.resize(i);
            std::istringstream words(line);
            for (std::string w; words >> w;)
                if (!word(w, words)) { why = "line " + number(line_number) + ": \"" + w + "\" is not right here"; return false; }
        }
        if (voice_) { why = "the last voice has no stop"; return false; }
        return complete(why);
    }

private:
    bool complete(std::string &why) const {
        if (out_.list.size() < kEffects) { why = "has " + number(int(out_.list.size())) + " effects, the game plays " + number(int(kEffects)); return false; }
        for (size_t n = 0; n < out_.list.size(); n++) {
            const auto &voices = out_.list[n].voices;
            if (std::any_of(voices.begin(), voices.end(), [](const auto &v) { return !v.empty(); })) continue;
            why = "effect " + number(int(n)) + " has no voice";
            return false;
        }
        if (most_instrument_ < int(out_.instruments.size())) return true;
        why = "plays instrument " + number(most_instrument_) + ", which is not there";
        return false;
    }

    static bool value(std::istringstream &in, int least, int most, int &v) { return bool(in >> v) && v >= least && v <= most; }

    bool word(const std::string &w, std::istringstream &in) {
        int v;
        if (voice_) return step(w, in);
        if (w == "instrument") return instrument(in);
        if (w == "effect") {
            if (!value(in, 0, 126, v) || size_t(v) != out_.list.size()) return false;
            out_.list.emplace_back();
            return true;
        }
        if (out_.list.empty()) return false;
        audio::Effect &effect = out_.list.back();
        if (w == "priority" && value(in, 0, 255, v)) { effect.priority = uint8_t(v); return true; }
        if (w == "like" && value(in, 0, int(out_.list.size()) - 2, v)) { effect.voices = out_.list[size_t(v)].voices; return true; }
        if (w != "voice" || !value(in, 1, kEffectVoices, v) || !effect.voices[size_t(v - 1)].empty()) return false;
        voice_ = &effect.voices[size_t(v - 1)];
        units_ = false;
        return true;
    }

    bool instrument(std::istringstream &in) {
        int n, sample, attack_decay, sustain, release;
        if (!value(in, 0, 63, n) || size_t(n) != out_.instruments.size()) return false;
        if (!value(in, 0, 255, sample) || !value(in, 0, 255, attack_decay) || !value(in, 0, 255, sustain) || !value(in, 0, 31, release)) return false;
        out_.instruments.push_back({uint8_t(sample), {uint8_t(attack_decay), uint8_t(sustain)}, uint8_t(release)});
        return true;
    }

    bool step(const std::string &w, std::istringstream &in) {
        const size_t colon = w.find(':');
        if (colon != std::string::npos) return note(w.substr(0, colon), std::atoi(w.c_str() + colon + 1));
        for (size_t n = 0; n < std::size(kWords); n++) {
            if (w != kWords[n].name) continue;
            int v = 0;
            if (kWords[n].argument && !value(in, kWords[n].is_signed ? -128 : 0, kWords[n].is_signed ? 127 : 255, v)) return false;
            const EffectDo what = EffectDo(size_t(EffectDo::Stop) + n);
            voice_->push_back({what, 0, uint8_t(v)});
            if (what == EffectDo::Unit) units_ = v;
            if (what == EffectDo::Instrument) most_instrument_ = std::max(most_instrument_, v);
            if (what == EffectDo::Stop) voice_ = nullptr;
            return true;
        }
        return false;
    }

    bool note(const std::string &name, int length) {
        if (length < 1 || length > (units_ ? 16 : 255)) return false;
        for (size_t n = 0; n < std::size(kNotes); n++)
            if (name == kNotes[n]) { voice_->push_back({EffectDo::Note, uint8_t(n), uint8_t(length)}); return true; }
        return false;
    }

    audio::Effects &out_;
    std::vector<EffectOp> *voice_ = nullptr;     // the one that is read
    int most_instrument_ = -1;
    bool units_ = false;
};

}  // namespace

std::string effects_to_text(const audio::Effects &effects, bool named) {
    std::string out = "# instrument, its number: sample, attack and decay, sustain, release\n";
    int n = 0;
    for (const audio::Instrument &i : effects.instruments)
        out += "instrument " + number(n++) + " " + number(i.sample) + " " + number(i.envelope.attack_decay) + " " + number(i.envelope.sustain) + " " + number(i.release) + "\n";
    out += "\n# A note is its name and its length (r is a rest). With `unit` the length counts in units, 1 to 16; before it, in ticks.\n";
    n = 0;
    for (const audio::Effect &e : effects.list) {
        out += "\neffect " + number(n) + " priority " + number(e.priority);
        const int like = int(std::find_if(effects.list.begin(), effects.list.end(), [&](const audio::Effect &o) { return alike(o, e); }) - effects.list.begin());
        if (like != n) out += " like " + number(like);
        const char *const use = named ? use_of(n) : nullptr;
        out += (use ? std::string("    # ") + use : "") + "\n";
        for (size_t v = 0; v < e.voices.size() && like == n; v++)
            if (!e.voices[v].empty()) out += "  voice " + number(int(v) + 1) + "\n" + voice_to_text(e.voices[v]);
        n++;
    }
    return out;
}

bool effects_from_text(const Bytes &file, audio::Effects &out, std::string &why) { return Reader(out).run(file, why); }

void read_effects(const Bytes &memory, audio::Effects &out) {
    const auto word = [&](uint32_t at) { return uint32_t(word_at(memory, at)); };
    const uint32_t instruments = word(kEffectMemory + 2), priorities = word(kEffectMemory + 4), end = word(kFirstEffect);
    for (uint32_t at = instruments; at < priorities; at += kInstrumentBytes)
        out.instruments.push_back({memory[at], {memory[at + 1], memory[at + 2]}, uint8_t(memory[at + 3] & 0x1F)});
    for (uint32_t n = 0; kFirstEffect + 2 * n < end; n++) {
        audio::Effect effect;
        effect.priority = memory[priorities + n];
        uint32_t at = word(kFirstEffect + 2 * n);
        const uint8_t voices = memory[at++];
        for (size_t v = 0; v < effect.voices.size(); v++) {
            if (!(voices >> v & 1)) continue;
            uint32_t p = word(at);
            at += 2;
            bool units = false;
            for (EffectDo what = EffectDo::Note; what != EffectDo::Stop && p < memory.size();) {
                const uint8_t c = memory[p++];
                if (c < kFirstCommand) {
                    effect.voices[v].push_back({EffectDo::Note, uint8_t(c >> 4), units ? uint8_t((c & 15) + 1) : memory[p++]});
                    continue;
                }
                if (size_t(c - kFirstCommand) >= std::size(kWords)) break;
                what = EffectDo(c - kFirstCommand + int(EffectDo::Stop));
                const uint8_t value = kWords[c - kFirstCommand].argument ? memory[p++] : uint8_t(0);
                if (what == EffectDo::Unit) units = value;
                effect.voices[v].push_back({what, 0, value});
            }
        }
        out.list.push_back(std::move(effect));
    }
}

}  // namespace assets
