#include "sound.hpp"

#include "wram.hpp"

namespace sound {
namespace {

// The queue: 16 orders of 4 bytes, of which the first says what it is.
constexpr uint32_t kQueue = 0x0900, kHead = 0x24, kTail = 0x3E;
constexpr uint16_t kQueueMask = 0x3F, kOrderSize = 4;
constexpr uint8_t kFirstTune = 0x01, kFirstEffect = 0x41, kFadeOutMusic = 0xFE, kStopEffects = 0xFF;

constexpr uint32_t kLoadedPack = 0x0001;     // 24 bits
constexpr uint32_t kFirstPack = 0xC3A25B, kPackBytes = 12;
constexpr uint8_t kFadeSpeed = 0x7E;

audio::Player *g_player;

// It is lost when the queue is full.
void push(uint8_t order) {
    const uint16_t at = wram::u16(kTail), next = uint16_t(at + kOrderSize);
    // (not wrapped: the last place never counts as full, and an order there replaces the oldest)
    if (next == wram::u16(kHead)) return;
    wram::u8(kQueue + at) = order;
    wram::u16(kTail) = next & kQueueMask;
}

void empty_queue() {
    wram::u16(kTail) = 0;
    wram::u16(kHead) = 0;
}

void send(audio::Player &player, uint8_t order) {
    if (order == kFadeOutMusic) player.fade_out_music(kFadeSpeed);
    else if (order == kStopEffects) player.stop_effects();
    else if (order >= kFirstEffect) player.play_effect(order - kFirstEffect);
    else if (order >= kFirstTune) player.play_tune(order - kFirstTune);
}

}  // namespace

void use(audio::Player *player) { g_player = player; }

void play(Effect effect) { push(uint8_t(kFirstEffect + uint8_t(effect))); }
void play_tune(int tune) { push(uint8_t(kFirstTune + tune)); }
void fade_out_music() { push(kFadeOutMusic); }
void stop_effects() { push(kStopEffects); }
void play_code(uint8_t code) { push(code & 0x7F); }

void reset() {
    if (g_player) g_player->silence();
    empty_queue();
}

void load_music(uint32_t pack) {
    if (pack == (wram::u16(kLoadedPack) | uint32_t(wram::u8(kLoadedPack + 2)) << 16)) return;
    wram::u16(kLoadedPack) = uint16_t(pack);
    wram::u8(kLoadedPack + 2) = uint8_t(pack >> 16);
    if (g_player) g_player->use_set(int((pack - kFirstPack) / kPackBytes));
    empty_queue();
}

void send_next() {
    const uint16_t head = wram::u16(kHead);
    if (head == wram::u16(kTail)) return;
    if (g_player) send(*g_player, wram::u8(kQueue + head));
    wram::u16(kHead) = uint16_t(head + kOrderSize) & kQueueMask;
}

}  // namespace sound
