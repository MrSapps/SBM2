#include "samples.hpp"

#include <algorithm>
#include <climits>
#include <cstring>

namespace assets {
namespace {

constexpr uint8_t kEnd = 0x01, kLoop = 0x02;
constexpr int kFilters = 4, kLargestShift = 12;

// What the last two samples add to the next, by filter (the chip's own arithmetic).
int predict(int filter, int last, int before) {
    switch (filter) {
    case 1: return last + (-last >> 4);
    case 2: return 2 * last + ((-3 * last) >> 5) - before + (before >> 4);
    case 3: return 2 * last + ((-13 * last) >> 6) - before + ((3 * before) >> 4);
    default: return 0;
    }
}

// The chip keeps 15 bits: too large values are held at the edge of 16 bits, then wrap.
int keep(int v) {
    v = std::max(-0x8000, std::min(0x7FFF, v));
    return int16_t(uint16_t(v * 2)) >> 1;
}

int step(int nibble, int shift) {
    if (shift > kLargestShift) return nibble < 0 ? -0x800 : 0;
    return (nibble * (1 << shift)) >> 1;
}

struct Memory { int last = 0, before = 0; };

void decode_block(const uint8_t *block, Memory &m, int16_t *out) {
    const int shift = block[0] >> 4, filter = block[0] >> 2 & 3;
    for (size_t i = 0; i < kBrrSamples; i++) {
        const uint8_t pair = block[1 + i / 2];
        const int nibble = int8_t(uint8_t(i % 2 ? pair << 4 : pair & 0xF0)) >> 4;
        const int v = keep(step(nibble, shift) + predict(filter, m.last, m.before));
        m.before = m.last;
        m.last = v;
        out[i] = int16_t(v * 2);
    }
}

// The filter and shift with the smallest error, each sample to its nearest step.
void encode_block(const int16_t *in, Memory &m, int filters, uint8_t flags, uint8_t *out) {
    long long best = LLONG_MAX;
    Memory after;
    for (int filter = 0; filter < filters; filter++)
        for (int shift = 0; shift <= kLargestShift; shift++) {
            uint8_t block[kBrrBlock] = {uint8_t(shift << 4 | filter << 2 | flags)};
            Memory now = m;
            long long error = 0;
            for (size_t i = 0; i < kBrrSamples && error < best; i++) {
                const int wanted = in[i] >> 1, base = predict(filter, now.last, now.before);
                int nearest = 0, got = 0, smallest = INT_MAX;
                const int guess = shift ? (wanted - base) >> (shift - 1) : (wanted - base) * 2;
                for (int n = std::max(-8, std::min(7, guess - 1)); n <= std::min(7, std::max(-8, guess + 1)); n++) {
                    const int v = keep(step(n, shift) + base), off = std::abs(v - wanted);
                    if (off < smallest) { smallest = off; nearest = n; got = v; }
                }
                error += (long long)smallest * smallest;
                block[1 + i / 2] |= uint8_t((nearest & 0x0F) << (i % 2 ? 0 : 4));
                now.before = now.last;
                now.last = got;
            }
            if (error < best) {
                best = error;
                after = now;
                std::memcpy(out, block, kBrrBlock);
            }
        }
    m = after;
}

uint32_t get_le(const uint8_t *p, int bytes) {
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++) v |= uint32_t(p[i]) << (8 * i);
    return v;
}
void put_le(Bytes &b, uint32_t v, int bytes) { for (int i = 0; i < bytes; i++) b.push_back(uint8_t(v >> (8 * i))); }
void put_name(Bytes &b, const char *name) { b.insert(b.end(), name, name + 4); }

}  // namespace

size_t brr_size(const Bytes &from, size_t at) {
    for (size_t end = at; end + kBrrBlock <= from.size(); end += kBrrBlock)
        if (from[end] & kEnd) return end + kBrrBlock - at;
    return 0;
}

bool brr_loops(const Bytes &brr) { return brr.size() >= kBrrBlock && brr[brr.size() - kBrrBlock] & kLoop; }

std::vector<int16_t> decode_brr(const Bytes &brr) {
    std::vector<int16_t> out(brr.size() / kBrrBlock * kBrrSamples);
    Memory m;
    for (size_t b = 0; b < brr.size() / kBrrBlock; b++) decode_block(&brr[b * kBrrBlock], m, &out[b * kBrrSamples]);
    return out;
}

Bytes encode_brr(const std::vector<int16_t> &samples, const Bytes &like, size_t loop_block) {
    const size_t blocks = like.size() / kBrrBlock;
    std::vector<int16_t> in(samples);
    in.resize(blocks * kBrrSamples, 0);
    Bytes out(blocks * kBrrBlock);
    Memory m;
    for (size_t b = 0; b < blocks; b++) {
        // The first block, and the one a loop comes back to, must not lean on the samples before them.
        const int filters = b == 0 || (brr_loops(like) && b == loop_block) ? 1 : kFilters;
        encode_block(&in[b * kBrrSamples], m, filters, like[b * kBrrBlock] & (kEnd | kLoop), &out[b * kBrrBlock]);
    }
    return out;
}

Bytes to_wav(const Wave &w) {
    const uint32_t data = uint32_t(w.samples.size() * 2), loop = w.loop_from >= 0 ? 68 : 0;
    Bytes b;
    put_name(b, "RIFF"); put_le(b, 36 + data + loop, 4); put_name(b, "WAVE");
    put_name(b, "fmt "); put_le(b, 16, 4); put_le(b, 1, 2); put_le(b, 1, 2);
    put_le(b, uint32_t(w.rate), 4); put_le(b, uint32_t(w.rate) * 2, 4); put_le(b, 2, 2); put_le(b, 16, 2);
    if (loop) {
        put_name(b, "smpl"); put_le(b, 60, 4);
        for (uint32_t v : {0u, 0u, uint32_t(1000000000 / w.rate), 60u, 0u, 0u, 0u, 1u, 0u, 0u, 0u}) put_le(b, v, 4);
        // (the last two begin the loop's record: its id and kind; then first and last sample, fraction, count)
        put_le(b, uint32_t(w.loop_from), 4); put_le(b, uint32_t(w.samples.size() - 1), 4); put_le(b, 0, 4); put_le(b, 0, 4);
    }
    put_name(b, "data"); put_le(b, data, 4);
    for (int16_t s : w.samples) put_le(b, uint16_t(s), 2);
    return b;
}

bool from_wav(const Bytes &f, Wave &out, std::string &why) {
    if (f.size() < 12 || std::memcmp(&f[0], "RIFF", 4) || std::memcmp(&f[8], "WAVE", 4)) { why = "not a WAV file"; return false; }
    uint32_t kind = 0, channels = 0, bits = 0;
    out = Wave();
    for (size_t at = 12; at + 8 <= f.size();) {
        const uint32_t size = get_le(&f[at + 4], 4);
        const uint8_t *data = &f[at] + 8;
        const size_t here = std::min<size_t>(size, f.size() - at - 8);
        if (!std::memcmp(&f[at], "fmt ", 4) && here >= 16) {
            kind = get_le(data, 2); channels = get_le(data + 2, 2); out.rate = int(get_le(data + 4, 4)); bits = get_le(data + 14, 2);
        } else if (!std::memcmp(&f[at], "data", 4)) {
            if ((kind != 1 && kind != 0xFFFE) || !channels || (bits != 8 && bits != 16)) { why = "not plain 8 or 16 bit PCM"; return false; }
            const size_t frame = channels * bits / 8;
            for (size_t i = 0; i + frame <= here; i += frame) {
                int sum = 0;
                for (uint32_t c = 0; c < channels; c++)
                    sum += bits == 8 ? (data[i + c] - 128) * 256 : int16_t(get_le(data + i + 2 * c, 2));
                out.samples.push_back(int16_t(sum / int(channels)));
            }
            return true;
        }
        at += 8 + size_t(size) + (size & 1);
    }
    why = "no sound in it";
    return false;
}

}  // namespace assets
