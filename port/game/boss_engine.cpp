#include "boss_engine.hpp"

#include "core.hpp"
#include "dead_scratch.h"
#include "frame_wait.hpp"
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
constexpr core::VramCopy kPicture = {0x5800, 0x7F1080, 0x03C0};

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
    if (Record(kController).state()) core::Vram::copy_for_boss(kPicture);
}

static void done() { SetM8(0); Ret_RTL(); }

// CC:EAC4  A record's state can wait for a frame (a boss's setup does), so this is entered again at the returns of
// its calls. X is the record that runs.
extern "C" void BossEngine_RunFrame(void) {
    constexpr uint32_t kControllerRan = 0xCCEB03, kRecordRan = 0xCCEB14;
    SetM8(0);
    SetX8(0);
    uint32_t returns = kRecordRan;
    switch (g_entry_pc) {
    default:
        if (!BossEngine::begin_frame()) return done();
        g_cpu->x = kController;
        returns = kControllerRan;
        break;
    case kControllerRan: g_cpu->x = BossEngine::after(kController); break;
    case kRecordRan: g_cpu->x = BossEngine::after(g_cpu->x); break;
    }
    while (g_cpu->x != BossEngine::kNone) {
        if (!CallLongC(wram::ptr24(g_cpu->x), returns)) return;
        SetM8(0);
        SetX8(0);
        g_cpu->x = BossEngine::after(returns == kControllerRan ? kController : g_cpu->x);
        returns = kRecordRan;
    }
    BossEngine::end_frame();
    done();
}

// CC:E3E1  A block of 32 tiles from the ROM ([$6D]) to video memory ($73), in the next frame's blanking.
extern "C" void BossEngine_UploadTiles(void) {
    constexpr uint32_t kWait = 0xCCE3EC, kAfterWait = 0xCCE3F4;
    constexpr uint32_t kTiles = 0x001840, kLineTables = 0x38, kLineTablesOn = 0x420C;
    constexpr uint16_t kRows = 0x20, kBytes = 0x0400;
    if (g_entry_pc != kAfterWait) {
        tile_runs::expand_rows(wram::ptr24(0x6D), kTiles, kRows);
        return core::begin_frame_wait(kWait);
    }
    core::end_frame_wait();
    WriteLong8(kLineTablesOn, 0);
    core::Vram::copy_for_boss({wram::u16(0x73), kTiles, kBytes});
    WriteLong8(kLineTablesOn, wram::u8(kLineTables));
    dead_scratch_poison(DEAD_BOSS_SETUP);
    SetM8(1);
    Ret_RTL();
}

extern "C" void BossEngine_UploadPicture(void) { BossEngine::upload_picture(); done(); }            // CC:E2AF
extern "C" void BossEngine_EndInvulnerability(void) { BossEngine::end_invulnerability(); done(); }  // CC:2722
