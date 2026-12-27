#include "sound.hpp"

#include "wram.hpp"
#include "data.hpp"

namespace sound {
namespace {

constexpr uint8_t kFirstTune = 0x01, kFirstEffect = 0x41, kFadeOutMusic = 0xFE, kStopEffects = 0xFF;

constexpr data::Ref kFirstPack = data::Name::TitleMusic;
constexpr uint32_t kPackBytes = 12;
constexpr uint8_t kFadeSpeed = 0x7E;

audio::Player *g_player;

// It is lost when the queue is full.
void push(uint8_t order) {
    auto &queue = g_state->sounds;
    constexpr int kPlaces = sizeof queue.waiting;
    // (not wrapped: the last place never counts as full, and an order there replaces the oldest)
    if (queue.tail + 1 == queue.head) return;
    queue.waiting[queue.tail] = order;
    queue.tail = uint16_t((queue.tail + 1) % kPlaces);
}

void empty_queue() {
    g_state->sounds.tail = 0;
    g_state->sounds.head = 0;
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
    if (pack == g_state->sounds.music) return;
    g_state->sounds.music = pack;
    if (g_player) g_player->use_set(int((pack - kFirstPack) / kPackBytes));
    empty_queue();
}

void send_next() {
    auto &queue = g_state->sounds;
    if (queue.head == queue.tail) return;
    if (g_player) send(*g_player, queue.waiting[queue.head]);
    queue.head = uint16_t((queue.head + 1) % sizeof queue.waiting);
}

}  // namespace sound
