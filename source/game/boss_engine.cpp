#include "boss_engine.hpp"

#include <iterator>

#include "boss_bouncer.hpp"
#include "boss_dropper.hpp"
#include "boss_final.hpp"
#include "boss_robot.hpp"
#include "boss_shared.hpp"
#include "boss_sun.hpp"
#include "tile_memory.hpp"
#include "flow.hpp"
#include "palette_fades.hpp"
#include "player.hpp"
#include "tile_runs.hpp"
#include "state.hpp"

namespace {

// Two records that do nothing are the ends of the list. The boss itself is not in it: it runs first.
constexpr uint16_t kBoss = 0, kListHead = 1, kListTail = 2;
constexpr uint8_t kHeadPriority = 0x00, kTailPriority = 0xFF;

BossRecord &record(uint16_t place) { return g_state->boss.records[place]; }

void idle(uint16_t) {}

// A boss is set up over several frames: what can be done at once, then its tile blocks, one a frame.
template <class B>
void set_up(uint16_t place) {
    const B boss(place);
    if (boss->blocks_sent == 0) boss.prepare();
    if (boss->blocks_sent == B::kTileBlocks) return boss.begin();
    flow::then(flow::Step::BossSetup, place);
    BossEngine::upload_tiles(B::tile_block(boss->blocks_sent++));
}

uint8_t &hearts() { return g_state->objects.records[0].kit.hearts; }

}  // namespace

void BossEngine::reset() {
    for (BossRecord &r : g_state->boss.records) r = {};
    record(kListHead).state = record(kListTail).state = idle;
    record(kListHead).priority = kHeadPriority;
    record(kListTail).priority = kTailPriority;
    record(kListHead).after = kListTail;
    record(kListTail).before = kListHead;
}

void BossEngine::start(Kind boss) {
    constexpr BossRecord::State kSetups[] = {set_up<Bouncer>, set_up<RobotArena>, set_up<FinalBoss>, set_up<SunBoss>, set_up<BombDropper>};
    if (running()) return;
    reset();
    palette_fades::reset();
    record(kBoss).state = kSetups[uint8_t(boss)];
    g_state->boss.beaten = 0;
    g_state->boss.player_safe = 0;
}

uint16_t BossEngine::free_place() {
    uint16_t place = 0;
    while (place < kMostBossRecords && record(place).state) place++;
    return place;
}

void BossEngine::insert(uint16_t place) {
    BossRecord &r = record(place);
    uint16_t next = kListHead;
    while (record(next).priority <= r.priority) next = record(next).after;
    r.after = next;
    r.before = record(next).before;
    record(r.before).after = place;
    record(next).before = place;
}

// (It still says what comes after it: the engine goes on from there.)
void BossEngine::remove(uint16_t place) {
    BossRecord &gone = record(place);
    record(gone.before).after = gone.after;
    record(gone.after).before = gone.before;
    gone.state = nullptr;
}

bool BossEngine::begin_frame() {
    g_state->boss.touches_player = 0;
    if (!running()) return false;
    g_state->boss.frames += 1;
    g_state->graphics.next_sprite = 0;
    return true;
}

void BossEngine::end_frame() {
    palette_fades::step();
    if (g_state->boss.player_safe) hearts() = 0xFF;
}

void BossEngine::end_invulnerability() {
    if (!g_state->boss.player_safe) return;
    g_state->boss.player_safe = 0;
    hearts() = g_state->boss.saved_hearts;
}

void BossEngine::clear_picture() {
    for (uint16_t &cell : g_state->graphics.boss_map) cell = 0;
}

void BossEngine::upload_picture() {
    constexpr uint16_t kPlace = 0x5800;
    const auto &map = g_state->graphics.boss_map;
    if (running()) core::TileMemory::copy(kPlace, map, std::size(map));
}

void BossEngine::run_frame() {
    if (begin_frame()) run(kBoss);
}

void BossEngine::run_after(uint16_t place) {
    if (place == kListTail) return end_frame();
    run(place == kBoss ? kListHead : record(place).after);
}

void BossEngine::run(uint16_t place) {
    flow::then(flow::Step::BossRecordRan, place);
    record(place).state(place);
}

void BossEngine::go_on_setting_up(uint16_t place) { record(place).state(place); }

void BossEngine::upload_tiles(const boss_shared::TileBlock &block) {
    constexpr int kRows = 32;
    tile_runs::expand_rows(block.from, g_state->graphics.boss_tiles, kRows);
    flow::next_frame(flow::Step::BossTilesUpload, block.video);
}

void BossEngine::send_tiles(uint16_t video) {
    const auto &tiles = g_state->graphics.boss_tiles;
    core::TileMemory::copy(video, tiles, std::size(tiles));
}
