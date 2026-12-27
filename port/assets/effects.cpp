#include "effects.hpp"

#include "csv.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include <vector>

namespace assets {
namespace {

constexpr int kEffectVoices = 4;
constexpr uint32_t kFirstEffect = kEffectMemory + 6;     // after where the effects, instruments and priorities are
constexpr uint8_t kFirstCommand = 0xD0, kStop = 0xD0, kLengthUnit = 0xD1, kInstrument = 0xDD, kRepeat = 0xE0, kRepeatEnd = 0xE1;
constexpr size_t kInstrumentBytes = 4;

// From $D0 on. A signed number is written with its sign.
struct Word { const char *name; bool argument, is_signed; };
constexpr Word kWords[] = {
    {"stop", false, false}, {"unit", true, false}, {"octave", true, false}, {"up", false, false}, {"down", false, false}, {"tie", false, false},
    {"volume", true, false}, {"louder", true, true}, {"pan", true, false}, {"turn", true, true}, {"detune", true, true}, {"bend", true, true},
    {"sweep", true, true}, {"instrument", true, false}, {"transpose", true, true}, {"noise", true, false}, {"repeat", true, false}, {"end", false, false},
    {"shift", true, true}, {"echo", false, false}, {"dry", false, false},
};
constexpr const char *kNotes[] = {"r", "c", "c#", "d", "d#", "e", "f", "f#", "g", "g#", "a", "a#", "b"};

// What the game plays them for (port/game/sound.hpp), by number.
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

class Writer {
public:
    // `named`: the effects are the ones the game plays by number.
    Writer(const Bytes &b, bool named) : b_(b), named_(named) {}

    bool run(std::string &out) {
        const uint32_t end = kEffectMemory + uint32_t(b_.size());
        const uint32_t instruments = u16(kEffectMemory + 2), priorities = u16(kEffectMemory + 4);
        if (u16(kEffectMemory) != kFirstEffect || instruments >= priorities || priorities >= end) return false;
        std::vector<uint32_t> effects;
        for (uint32_t p = kFirstEffect; effects.empty() || p < effects[0]; p += 2) effects.push_back(u16(p));
        if (priorities + effects.size() != end || (priorities - instruments) % kInstrumentBytes) return false;

        text_ = "# instrument, its number: sample, attack and decay, sustain, release\n";
        for (uint32_t at = instruments, n = 0; at < priorities; at += kInstrumentBytes, n++) {
            text_ += "instrument " + number(int(n));
            for (uint32_t i = 0; i < kInstrumentBytes; i++) text_ += " " + number(u8(at + i));
            text_ += "\n";
        }
        text_ += "\n# A note is its name and its length (r is a rest). With `unit` the length counts in units, 1 to 16; before it, in ticks.\n";
        uint32_t at = effects[0];
        for (size_t n = 0; n < effects.size(); n++) {
            const std::string head = "\neffect " + number(int(n)) + " priority " + number(u8(priorities + uint32_t(n)));
            const char *use = named_ ? use_of(int(n)) : nullptr;
            const auto first = std::find(effects.begin(), effects.end(), effects[n]);
            const size_t like = size_t(first - effects.begin());
            if (like != n) { text_ += head + " like " + number(int(like)) + (use ? std::string("    # ") + use : "") + "\n"; continue; }
            if (effects[n] < at) return false;
            spare(at, effects[n]);
            text_ += head + (use ? std::string("    # ") + use : "") + "\n";
            if (!effect(effects[n], instruments, at)) return false;
        }
        spare(at, instruments);
        out = text_;
        return true;
    }

private:
    uint8_t u8(uint32_t at) const { return at - kEffectMemory < b_.size() ? b_[at - kEffectMemory] : uint8_t(0); }
    uint16_t u16(uint32_t at) const { return uint16_t(u8(at) | u8(at + 1) << 8); }

    void spare(uint32_t from, uint32_t to) {
        if (from == to) return;
        text_ += "\n# (nothing plays these bytes)\nspare";
        for (; from < to; from++) text_ += " " + number(u8(from));
        text_ += "\n";
    }

    bool effect(uint32_t at, uint32_t limit, uint32_t &end) {
        const uint8_t mask = u8(at++);
        if (!mask || mask >> kEffectVoices) return false;
        std::vector<std::pair<int, uint32_t>> voices;
        for (int v = 0; v < kEffectVoices; v++) if (mask >> v & 1) { voices.emplace_back(v, u16(at)); at += 2; }
        for (const auto &[v, from] : voices) {
            if (from != at) return false;
            text_ += "  voice " + number(v + 1) + "\n   ";
            if (!script(at, limit)) return false;
        }
        end = at;
        return true;
    }

    bool script(uint32_t &at, uint32_t limit) {
        bool units = false;
        while (at < limit) {
            const uint8_t c = u8(at++);
            if (c < kFirstCommand) {
                if (!units && c & 15) return false;
                text_ += std::string(" ") + kNotes[c >> 4] + ":" + number(units ? (c & 15) + 1 : u8(at++));
                continue;
            }
            if (size_t(c - kFirstCommand) >= std::size(kWords)) return false;
            const Word &w = kWords[c - kFirstCommand];
            text_ += std::string(" ") + w.name;
            if (w.argument) {
                const uint8_t v = u8(at++);
                text_ += " " + (w.is_signed ? (v < 128 ? "+" : "") + number(int8_t(v)) : number(v));
                if (c == kLengthUnit) units = v;
            }
            if (c == kStop) { text_ += "\n"; return true; }
            if (c == kRepeat || c == kRepeatEnd) text_ += "\n   ";
        }
        return false;
    }

    const Bytes &b_;
    const bool named_;
    std::string text_;
};

class Reader {
public:
    bool run(const Bytes &file, size_t count, Bytes &out, std::string &why) {
        std::istringstream in(text_of(file));
        int line_number = 0;
        for (std::string line; std::getline(in, line);) {
            line_number++;
            // A # starts a comment, but not in c#.
            for (size_t i = 0; i < line.size(); i++)
                if (line[i] == '#' && (!i || std::isspace(uint8_t(line[i - 1])))) line.resize(i);
            std::istringstream words(line);
            for (std::string w; words >> w;)
                if (!word(w, words)) { why = "line " + std::to_string(line_number) + ": \"" + w + "\" is not right here"; return false; }
        }
        if (in_voice_) { why = "the last voice has no stop"; return false; }
        if (!complete(count, why)) return false;
        out = assemble();
        if (out.size() <= kEffectMemorySize) return true;
        why = "is " + std::to_string(out.size()) + " bytes for the driver, which has room for " + std::to_string(kEffectMemorySize);
        return false;
    }

private:
    struct Effect {
        int priority = 0, like = -1;
        std::vector<std::pair<int, Bytes>> voices;
        Bytes spare;                 // before it
    };

    bool complete(size_t count, std::string &why) const {
        if (effects_.size() < count) { why = "has " + number(int(effects_.size())) + " effects, the game plays " + number(int(count)); return false; }
        for (size_t n = 0; n < effects_.size(); n++) {
            if (!effects_[n].voices.empty() || effects_[n].like >= 0) continue;
            why = "effect " + number(int(n)) + " has no voice";
            return false;
        }
        if (most_instrument_ < int(instruments_.size() / kInstrumentBytes)) return true;
        why = "plays instrument " + number(most_instrument_) + ", which is not there";
        return false;
    }

    static bool value(std::istringstream &in, int least, int most, int &v) { return bool(in >> v) && v >= least && v <= most; }

    bool word(const std::string &w, std::istringstream &in) {
        int v;
        if (in_voice_) return script(w, in);
        if (w == "spare") {
            while (in >> v) spare_.push_back(uint8_t(v));
            in.clear();
            in.ignore(1 << 20);
            return true;
        }
        if (w == "instrument") {
            if (!value(in, 0, 63, v) || size_t(v) != instruments_.size() / kInstrumentBytes) return false;
            for (size_t i = 0; i < kInstrumentBytes; i++) { if (!value(in, 0, 255, v)) return false; instruments_.push_back(uint8_t(v)); }
            return true;
        }
        if (w == "effect") {
            if (!value(in, 0, 126, v) || size_t(v) != effects_.size()) return false;
            effects_.emplace_back();
            effects_.back().spare.swap(spare_);
            return true;
        }
        if (effects_.empty()) return false;
        if (w == "priority") return value(in, 0, 255, effects_.back().priority);
        if (w == "like") return value(in, 0, int(effects_.size()) - 2, effects_.back().like);
        if (w != "voice" || !value(in, 1, kEffectVoices, v)) return false;
        auto &voices = effects_.back().voices;
        if (!voices.empty() && voices.back().first >= v - 1) return false;
        voices.emplace_back(v - 1, Bytes());
        in_voice_ = true, units_ = false;
        return true;
    }

    bool script(const std::string &w, std::istringstream &in) {
        Bytes &out = effects_.back().voices.back().second;
        const size_t colon = w.find(':');
        if (colon != std::string::npos) {
            const std::string name = w.substr(0, colon);
            const int length = std::atoi(w.c_str() + colon + 1);
            for (size_t n = 0; n < std::size(kNotes); n++) {
                if (name != kNotes[n]) continue;
                if (length < 1 || length > (units_ ? 16 : 255)) return false;
                out.push_back(uint8_t(n << 4 | size_t(units_ ? length - 1 : 0)));
                if (!units_) out.push_back(uint8_t(length));
                return true;
            }
            return false;
        }
        for (size_t c = 0; c < std::size(kWords); c++) {
            if (w != kWords[c].name) continue;
            const uint8_t code = uint8_t(kFirstCommand + c);
            out.push_back(code);
            int v = 0;
            if (kWords[c].argument) {
                if (!value(in, kWords[c].is_signed ? -128 : 0, kWords[c].is_signed ? 127 : 255, v)) return false;
                out.push_back(uint8_t(v));
            }
            if (code == kLengthUnit) units_ = v;
            if (code == kInstrument) most_instrument_ = std::max(most_instrument_, v);
            if (code == kStop) in_voice_ = false;
            return true;
        }
        return false;
    }

    Bytes assemble() const {
        Bytes list, body;
        std::vector<uint32_t> at;
        const uint32_t first = kFirstEffect + 2 * uint32_t(effects_.size());
        const auto here = [&] { return first + uint32_t(body.size()); };
        for (const Effect &e : effects_) {
            body.insert(body.end(), e.spare.begin(), e.spare.end());
            at.push_back(e.like >= 0 ? at[size_t(e.like)] : here());
            put_word(list, uint16_t(at.back()));
            if (e.like >= 0) continue;
            uint8_t mask = 0;
            for (const auto &v : e.voices) mask |= uint8_t(1 << v.first);
            body.push_back(mask);
            uint32_t from = here() + 2 * uint32_t(e.voices.size());
            for (const auto &v : e.voices) { put_word(body, uint16_t(from)); from += uint32_t(v.second.size()); }
            for (const auto &v : e.voices) body.insert(body.end(), v.second.begin(), v.second.end());
        }
        body.insert(body.end(), spare_.begin(), spare_.end());
        Bytes out;
        put_word(out, uint16_t(kFirstEffect));
        put_word(out, uint16_t(here()));
        put_word(out, uint16_t(here() + instruments_.size()));
        for (const Bytes *part : std::initializer_list<const Bytes *>{&list, &body, &instruments_}) out.insert(out.end(), part->begin(), part->end());
        for (const Effect &e : effects_) out.push_back(uint8_t(e.priority));
        return out;
    }

    Bytes instruments_, spare_;
    std::vector<Effect> effects_;
    int most_instrument_ = -1;
    bool in_voice_ = false, units_ = false;
};

}  // namespace

bool effects_to_text(const Bytes &block, bool named, std::string &out) { return Writer(block, named).run(out); }
bool effects_from_text(const Bytes &file, size_t count, Bytes &out, std::string &why) { return Reader().run(file, count, out, why); }
size_t effect_count(const Bytes &block) { return (word_at(block, 6) - kFirstEffect) / 2; }

void read_effects(const Bytes &memory, audio::Effects &out) {
    using audio::EffectDo;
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
