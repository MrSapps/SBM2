// Songs as the driver has them in memory.
#include <algorithm>
#include <map>
#include <set>

#include "song.hpp"

namespace assets {
namespace {

// A song starts with the voices it has and where they are, then tagged tables.
enum HeaderTag : uint8_t { HeaderEnd, LengthSet, InstrumentTable, DrumTable };
constexpr uint32_t kHeaderPointers = 6;      // a pack: the list of songs, the instruments and drums of songs without

class Memory {
public:
    Memory(const Bytes &bytes, uint32_t base, uint32_t end) : bytes_(bytes), base_(base), end_(end) {}
    bool has(uint32_t at, uint32_t size = 1) const { return at >= base_ && at + size <= end_; }
    uint8_t u8(uint32_t at) const { return has(at) ? bytes_[at - base_] : uint8_t(0xFF); }
    uint16_t u16(uint32_t at) const { return uint16_t(u8(at) | u8(at + 1) << 8); }

private:
    const Bytes &bytes_;
    uint32_t base_, end_;
};

int size_of(uint8_t code, bool explicit_length) {
    if (code < 0xD0) return explicit_length ? 2 : 1;
    const int args = argument_count(code);
    return args < 0 ? 0 : 1 + args;
}

bool is(const Op &op, Do d) { return op.code == uint8_t(d); }

}  // namespace

int argument_count(uint8_t command) {
    switch (Do(command)) {
    case Do::OctaveUp: case Do::OctaveDown: case Do::RepeatEnd: case Do::EchoOn: case Do::SlideOff: case Do::LoopPoint: case Do::LoopBack:
    case Do::End: return 0;
    case Do::Tempo: case Do::Octave: case Do::Gate: case Do::Instrument: case Do::Volume: case Do::Pan: case Do::Phase: case Do::VolumeAdd:
    case Do::Repeat: case Do::Detune: case Do::VibratoDelay: case Do::Transpose: case Do::TransposeAdd: case Do::More: return 1;
    case Do::Call: case Do::Vibrato: case Do::EchoVolume: return 2;
    case Do::Echo: case Do::Slide: return 3;
    }
    return -1;
}

bool Song::loops() const {
    return std::any_of(voices.begin(), voices.end(), [](const Code &c) { return !c.empty() && is(c.back(), Do::LoopBack); });
}

namespace {

// A list of commands up to its End, and where it is.
struct Piece { uint32_t at; Code code; };

// Where the voices are, by address, and the tables.
bool read_header(const Memory &m, uint32_t at, Song &out, std::map<uint32_t, int> &voice_at, uint32_t &pos) {
    pos = at + 1;
    for (int v = 0; v < kVoices; v++) {
        if (!(m.u8(at) >> v & 1)) continue;
        if (!voice_at.emplace(m.u16(pos), v).second) return false;
        pos += 2;
    }
    for (const uint8_t expected : {LengthSet, InstrumentTable, DrumTable}) {
        if (m.u8(pos++) != expected) return false;
        const uint8_t v = m.u8(pos++);
        if (expected == LengthSet) { if (v > 2) return false; out.length_set = v; continue; }
        if (v % 4 || !m.has(pos, v)) return false;
        Bytes &table = expected == InstrumentTable ? out.instruments : out.drums;
        for (int i = 0; i < v; i++) table.push_back(m.u8(pos++));
    }
    return m.u8(pos++) == HeaderEnd;
}

// The rest is one list of commands after another.
bool read_pieces(const Memory &m, uint32_t pos, uint32_t end, std::vector<Piece> &pieces) {
    for (Piece piece{pos, {}}; pos < end;) {
        Op op{m.u8(pos), {}, -1};
        const int bytes = size_of(op.code, !(op.code & 7));
        if (!bytes || !m.has(pos, uint32_t(bytes))) return false;
        for (int i = 1; i < bytes; i++) op.args[size_t(i - 1)] = m.u8(pos + uint32_t(i));
        pos += uint32_t(bytes);
        if (!is(op, Do::End)) { piece.code.push_back(op); if (pos == end) return false; continue; }
        pieces.push_back(std::move(piece));
        piece = {pos, {}};
    }
    return true;
}

// Calls name their part instead of an address. False if one is not to the start of a part.
bool resolve_calls(Code &code, const std::map<uint32_t, int> &part_at) {
    for (Op &op : code) {
        if (!is(op, Do::Call)) continue;
        const auto part = part_at.find(uint32_t(op.args[0] | op.args[1] << 8));
        if (part == part_at.end()) return false;
        op.part = part->second;
        op.args = {};
    }
    return true;
}

std::set<uint32_t> called_places(const std::vector<Piece> &pieces) {
    std::set<uint32_t> out;
    for (const Piece &p : pieces) for (const Op &op : p.code) if (is(op, Do::Call)) out.insert(uint32_t(op.args[0] | op.args[1] << 8));
    return out;
}

}  // namespace

bool read_song(const Bytes &memory, uint32_t base, uint32_t at, uint32_t size, Song &out) {
    const Memory m(memory, base, at + size);
    out = Song();
    std::map<uint32_t, int> voice_at, part_at;
    std::vector<Piece> pieces;
    uint32_t pos;
    if (!read_header(m, at, out, voice_at, pos) || !read_pieces(m, pos, at + size, pieces)) return false;
    const std::set<uint32_t> called = called_places(pieces);
    for (Piece &p : pieces) {
        const auto voice = voice_at.find(p.at);
        const bool is_part = called.count(p.at);
        if (voice != voice_at.end()) {
            if (is_part) return false;
            out.voices[size_t(voice->second)] = std::move(p.code);
            voice_at.erase(voice);
        } else if (is_part) {
            part_at[p.at] = int(out.parts.size());
            out.parts.push_back(std::move(p.code));
        }
    }
    if (!voice_at.empty()) return false;
    const auto resolve = [&](Code &code) { return resolve_calls(code, part_at); };
    return std::all_of(out.voices.begin(), out.voices.end(), resolve) && std::all_of(out.parts.begin(), out.parts.end(), resolve);
}

bool read_song_pack(const Bytes &block, std::vector<Song> &out) {
    const uint32_t end = kSongMemory + uint32_t(block.size());
    const Memory m(block, kSongMemory, end);
    out.clear();
    const uint32_t list = kSongMemory + kHeaderPointers;
    if (m.u16(kSongMemory) != list || m.u16(kSongMemory + 2) != end || m.u16(kSongMemory + 4) != end) return false;
    std::vector<uint32_t> at;
    for (uint32_t p = list; at.empty() || p < at[0]; p += 2) at.push_back(m.u16(p));
    at.push_back(end);
    for (size_t i = 0; i + 1 < at.size(); i++) {
        if (at[i] >= at[i + 1] || !m.has(at[i], at[i + 1] - at[i])) return false;
        out.emplace_back();
        if (!read_song(block, kSongMemory, at[i], at[i + 1] - at[i], out.back())) return false;
    }
    return true;
}

}  // namespace assets
