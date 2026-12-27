#include "midi.hpp"

namespace assets {
namespace {

constexpr int kBendCentre = 0x2000;

void put_big(Bytes &out, uint32_t v, int bytes) {
    while (bytes--) out.push_back(uint8_t(v >> 8 * bytes));
}

// Seven bits a byte, the highest first; all but the last with bit 7.
void put_length(Bytes &out, uint32_t v) {
    for (int shift = 28; shift; shift -= 7)
        if (v >> shift) out.push_back(uint8_t(0x80 | (v >> shift & 0x7F)));
    out.push_back(uint8_t(v & 0x7F));
}

void put_event(Bytes &out, const MidiEvent &e) {
    if (e.kind == MidiEvent::Meta) {
        out.push_back(0xFF);
        out.push_back(uint8_t(e.a));
        if (e.a == MidiEvent::Tempo) {
            put_length(out, 3);
            put_big(out, uint32_t(e.b), 3);
        } else {
            put_length(out, uint32_t(e.text.size()));
            out.insert(out.end(), e.text.begin(), e.text.end());
        }
        return;
    }
    out.push_back(uint8_t(e.kind | e.channel));
    if (e.kind == MidiEvent::Bend) {
        const int v = e.a + kBendCentre;
        out.push_back(uint8_t(v & 0x7F));
        out.push_back(uint8_t(v >> 7));
        return;
    }
    out.push_back(uint8_t(e.a));
    if (e.kind != MidiEvent::Program) out.push_back(uint8_t(e.b));
}

class Reader {
public:
    Reader(const Bytes &data, size_t at, size_t end) : data_(data), at_(at), end_(end) {}

    bool left() const { return at_ < end_; }
    size_t place() const { return at_; }
    uint8_t byte() { return at_ < end_ ? data_[at_++] : (cut_ = true, uint8_t(0)); }
    uint8_t peek() const { return at_ < end_ ? data_[at_] : uint8_t(0); }
    bool cut() const { return cut_; }
    uint32_t big(int bytes) {
        uint32_t v = 0;
        while (bytes--) v = v << 8 | byte();
        return v;
    }
    uint32_t length() {
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) {
            const uint8_t b = byte();
            v = v << 7 | (b & 0x7F);
            if (!(b & 0x80)) break;
        }
        return v;
    }
    std::string text(uint32_t size) {
        std::string s;
        while (size-- && !cut_) s.push_back(char(byte()));
        return s;
    }

private:
    const Bytes &data_;
    size_t at_, end_;
    bool cut_ = false;
};

bool read_track(Reader in, MidiTrack &out) {
    uint8_t status = 0;
    MidiEvent e;
    while (in.left()) {
        e.tick += in.length();
        out.end = e.tick;
        if (in.peek() & 0x80) status = in.byte();
        if (status < 0x80) return false;
        e.text.clear();
        if (status >= 0xF0) {
            const int meta = status == 0xFF ? in.byte() : -1;
            const uint32_t size = in.length();
            if (meta == 0x2F) return true;
            if (meta == MidiEvent::Tempo && size == 3) {
                e.kind = MidiEvent::Meta, e.a = meta, e.b = int(in.big(3));
                out.events.push_back(e);
            } else {
                e.text = in.text(size);
                e.kind = MidiEvent::Meta, e.a = meta, e.b = 0;
                if (meta == MidiEvent::Text || meta == MidiEvent::TrackName || meta == MidiEvent::Marker) out.events.push_back(e);
            }
            status = 0;
        } else {
            const int a = in.byte() & 0x7F, high = status & 0xF0;
            const int b = high == 0xC0 || high == 0xD0 ? 0 : in.byte() & 0x7F;
            e.channel = status & 15, e.a = a, e.b = b;
            switch (high) {
            case MidiEvent::NoteOn: e.kind = b ? MidiEvent::NoteOn : MidiEvent::NoteOff; break;
            case MidiEvent::NoteOff: case MidiEvent::Control: case MidiEvent::Program: e.kind = MidiEvent::Kind(high); break;
            case MidiEvent::Bend: e.kind = MidiEvent::Bend, e.a = (b << 7 | a) - kBendCentre, e.b = 0; break;
            default: continue;
            }
            out.events.push_back(e);
        }
        if (in.cut()) return false;
    }
    return true;
}

// A file of format 0 has all channels in one track: here they get one each, behind one with what belongs to all.
void split_channels(MidiFile &file) {
    constexpr int kChannels = 16;
    const MidiTrack all = std::move(file.tracks[0]);
    file.tracks.assign(1 + kChannels, MidiTrack{{}, all.end});
    for (const MidiEvent &e : all.events) {
        if (e.kind != MidiEvent::Meta) file.tracks[1u + e.channel].events.push_back(e);
        else if (e.a != MidiEvent::TrackName) file.tracks[0].events.push_back(e);
    }
}

}  // namespace

Bytes to_midi(const MidiFile &file) {
    Bytes out = {'M', 'T', 'h', 'd'};
    put_big(out, 6, 4);
    put_big(out, 1, 2);
    put_big(out, uint32_t(file.tracks.size()), 2);
    put_big(out, uint32_t(file.division), 2);
    for (const MidiTrack &t : file.tracks) {
        Bytes body;
        uint32_t tick = 0;
        for (const MidiEvent &e : t.events) {
            put_length(body, e.tick - tick);
            tick = e.tick;
            put_event(body, e);
        }
        put_length(body, t.end - tick);
        for (uint8_t b : {0xFF, 0x2F, 0x00}) body.push_back(b);
        for (char c : {'M', 'T', 'r', 'k'}) out.push_back(uint8_t(c));
        put_big(out, uint32_t(body.size()), 4);
        out.insert(out.end(), body.begin(), body.end());
    }
    return out;
}

bool from_midi(const Bytes &data, MidiFile &out, std::string &why) {
    Reader in(data, 0, data.size());
    out = MidiFile();
    if (in.text(4) != "MThd") { why = "not a MIDI file"; return false; }
    const uint32_t header = in.big(4);
    const uint32_t format = in.big(2);
    in.big(2);
    const uint32_t division = in.big(2);
    if (header < 6 || !division || division & 0x8000) { why = "has its times in a way that is not supported (it needs ticks in a quarter note)"; return false; }
    out.division = int(division);
    in.text(header - 6);
    while (in.left()) {
        const std::string name = in.text(4);
        const uint32_t size = in.big(4);
        const size_t from = in.place();
        if (in.cut() || size > data.size() - from) { why = "ends too early"; return false; }
        if (name == "MTrk") {
            out.tracks.emplace_back();
            if (!read_track(Reader(data, from, from + size), out.tracks.back())) { why = "has a broken track"; return false; }
        }
        in.text(size);
    }
    if (!format && out.tracks.size() == 1) split_channels(out);
    return true;
}

}  // namespace assets
