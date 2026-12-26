// The sound chip's samples (BRR: blocks of 9 bytes for 16 samples) and WAV files.
#pragma once
#include <cstdint>
#include <vector>

#include "files.hpp"

namespace assets {

constexpr size_t kBrrBlock = 9, kBrrSamples = 16;

struct Wave {
    int rate = 32000;
    std::vector<int16_t> samples;
    int loop_from = -1;                    // the sample a looped one goes back to
};

// The bytes of the sample at `at`, up to and with its last block (0 if it has no end).
size_t brr_size(const Bytes &from, size_t at);
bool brr_loops(const Bytes &brr);
std::vector<int16_t> decode_brr(const Bytes &brr);
// As many blocks as `like` has, with its loop: shorter waves end in silence, longer ones are cut.
Bytes encode_brr(const std::vector<int16_t> &samples, const Bytes &like, size_t loop_block);

Bytes to_wav(const Wave &wave);
// Any 8 or 16 bit PCM; the channels are mixed to one. The rate is not converted.
bool from_wav(const Bytes &file, Wave &out, std::string &why);

}  // namespace assets
