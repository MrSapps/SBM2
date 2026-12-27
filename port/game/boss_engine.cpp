#include "boss_engine.hpp"

#include "boss_shared.hpp"
#include "boss_states.hpp"
#include "tile_memory.hpp"
#include "flow.hpp"
#include "palette_fades.hpp"
#include "player.hpp"
#include "tile_runs.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace addr = wram::addr;

namespace {

constexpr uint8_t kCodeBank = 0xCC;
constexpr uint16_t kController = 0x1000, kListHead = 0x1040, kListTail = 0x1080, kRecordsEnd = 0x1800;
constexpr uint16_t kIdleState = 0xEB8E;                // an empty routine: the list's ends run it
constexpr uint8_t kHeadPriority = 0x00, kTailPriority = 0xFF;
constexpr uint16_t kSpritesFrom = 0x2200;              // the first sprite of the buffer the bosses may take
constexpr uint32_t kSpriteCursor = 0x001C8A;
constexpr core::TileCopy kPicture = {0x5800, 0x7F1080, 0x03C0};

struct Record {
    uint32_t at;
    explicit Record(uint16_t record) : at(record) {}
    wram::Ref<uint16_t> state() const { return wram::u16(at); }
    wram::Ref<uint8_t> state_bank() const { return wram::u8(at + 2); }
    wram::Ref<uint8_t> priority() const { return wram::u8(at + 3); }
    wram::Ref<uint16_t> before() const { return wram::u16(at + 4); }
    wram::Ref<uint16_t> after() const { return wram::u16(at + 6); }
    wram::Ref<uint16_t> spawner() const { return wram::u16(at + 0x2A); }
    wram::Ref<uint8_t> spawner_bank() const { return wram::u8(at + 0x2C); }

    void set_state(uint16_t state_address) const {
        state() = state_address;
        state_bank() = kCodeBank;
    }
};

void make_list_end(uint16_t record, uint8_t priority, uint16_t before, uint16_t after) {
    const Record end(record);
    end.set_state(kIdleState);
    end.priority() = priority;
    end.before() = before;
    end.after() = after;
}

wram::Ref<uint8_t> hearts() { return wram::u8(addr::Player1 + player::off::Hearts); }

}  // namespace

void BossEngine::reset() {
    for (uint16_t at = kController; at < kRecordsEnd; at += 2) wram::u16(at) = 0;
    make_list_end(kListHead, kHeadPriority, 0, kListTail);
    make_list_end(kListTail, kTailPriority, kListHead, kNone);
}

void BossEngine::start(Kind boss, uint32_t spawner) {
    constexpr uint16_t kFirstStates[] = {0xB33F, 0xBE05, 0xC63D, 0x97F0, 0xA9EE};
    const Record controller(kController);
    if (controller.state()) return;
    reset();
    palette_fades::reset();
    controller.spawner() = uint16_t(spawner);
    controller.spawner_bank() = uint8_t(spawner >> 16);
    controller.set_state(kFirstStates[uint8_t(boss)]);
    wram::u16(addr::BossStageClear) = 0;
    wram::u16(addr::BossP1Invuln) = 0;
}

void BossEngine::remove(uint16_t record) {
    const Record gone(record);
    const uint16_t before = gone.before(), after = gone.after();
    Record(before).after() = after;
    Record(after).before() = before;
    gone.state() = 0;
    wram::u16(gone.at + 2) = 0;                        // (the state's bank and the priority)
}

bool BossEngine::begin_frame() {
    wram::u16(addr::BossTouchP1) = 0;
    if (!Record(kController).state()) return false;
    wram::u16(addr::BossFrameCount) += 1;
    wram::u16(kSpriteCursor) = kSpritesFrom;
    wram::u8(kSpriteCursor + 2) = 0x7E;
    return true;
}

uint16_t BossEngine::after(uint16_t record) { return record == kController ? kListHead : Record(record).after(); }

void BossEngine::end_frame() {
    palette_fades::step();
    if (wram::u16(addr::BossP1Invuln)) hearts() = 0xFF;
}

void BossEngine::end_invulnerability() {
    if (!wram::u16(addr::BossP1Invuln)) return;
    wram::u16(addr::BossP1Invuln) = 0;
    hearts() = wram::u8(addr::BossSavedHearts);
}

void BossEngine::clear_picture() {
    for (uint16_t at = 0; at < kPicture.bytes; at += 2) wram::u16(kPicture.source + at) = 0;
}

void BossEngine::upload_picture() {
    if (Record(kController).state()) core::TileMemory::copy(kPicture);
}

void BossEngine::run_frame() {
    if (begin_frame()) run(kController);
}

void BossEngine::run_after(uint16_t record) {
    const uint16_t next = after(record);
    if (next == kNone) return end_frame();
    run(next);
}

void BossEngine::run(uint16_t record) {
    flow::then(flow::Step::BossRecordRan, record);
    boss_states::run(state_of(record), record);
}

uint16_t BossEngine::state_of(uint16_t record) { return Record(record).state(); }

namespace {
constexpr uint32_t kTiles = 0x001840;                  // unpacked, on their way to the video memory
}

void BossEngine::upload_tiles(const boss_shared::TileBlock &block) {
    constexpr uint16_t kRows = 0x20;
    tile_runs::expand_rows(block.from, kTiles, kRows);
    flow::next_frame(flow::Step::BossTilesUpload, block.video);
}

void BossEngine::send_tiles(uint16_t video) {
    constexpr uint16_t kBytes = 0x0400;
    core::TileMemory::copy({video, kTiles, kBytes});
}
