// The exit $80.
#include "enemy_exit.hpp"
#include "enemy_fields.hpp"
#include "sound.hpp"
#include "stage.hpp"

namespace enemy {
namespace {

constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kExitOpen = 0x8000;          // move flags: it has opened
constexpr uint8_t kItemCodeMask = 0x7F;         // a cell item's code (bit 7: a mark)
constexpr uint8_t kExitTile = 0x01;             // the player's / the exit's tile code that matters here
constexpr uint16_t kAbove = 0xFFF8;             // 8 px up
constexpr uint16_t kPadUp = 0x0800;
constexpr uint32_t kOpenCount = 0x7E5DD8;       // frames counted since the exit started to open
constexpr uint32_t kOpenSounded = 0x7E5DDA;     // bit 15: the opening's first sound was queued
constexpr uint16_t kSounded = 0x8000;
constexpr uint16_t kOpenFrames = 0x40;
constexpr uint16_t kWorldMaskHigh = 0x00F0, kWorld1 = 0x10, kWorld3 = 0x30;
constexpr uint16_t kStageInWorld = 0x000F, kBossStage = 6;    // stages x-7 and x-8
constexpr uint16_t kGateObject = 0x8400;        // the gate's picture
constexpr uint16_t kGateNextAnim = 2;
constexpr uint8_t kGateFlash = 0xC0;
constexpr uint16_t kHiddenEnemy = 0xA000;       // Flags: asleep (bit 15) and hidden (bit 13)
constexpr uint16_t kWakeKeep = 0x1FFF;
constexpr uint8_t kReleaseFlash = 0x80;
constexpr uint16_t kTypeFieldsFirst = 0xBA, kTypeFieldsWords = 0x13;   // +$BA..+$DF
constexpr uint16_t kHomeCell = 0x38;            // where a hidden enemy comes out
constexpr uint16_t kHomeSpeed = 0x56, kHomeSpeedFrac = 0x58, kHomeHitPoints = 0x55;
constexpr uint16_t kListEndMark = 0x8000;       // exit_keeps_kind: the end
// The kinds a burning exit never lets out ($8000-ended list, C5:D554; `position` in bytes).
uint16_t exit_keeps_kind(uint16_t position) { return wram::rom16(0xC5D554u + position); }

// $B2.
constexpr uint16_t kFirstEnemyPosition = 0x0A;  // the list position a shot's scan starts at
constexpr uint16_t kHiddenObject = 0x2000;      // Flags
constexpr uint16_t kSpendsShot = 0x0F00;        // Kind: bits 8-11
constexpr uint16_t kIsGadget = 0x0040;          // Kind: bit 6 set = a gadget that never hurts
constexpr uint16_t kMountHidden = 0x4000;       // +$BE bit 14: a Teleporter that is away
constexpr uint16_t kTypeIndexMask = 0x003F;
constexpr uint16_t kShotHitsBelow = 0x1A, kShotHitsFrom = 0x24, kShotHitsEnd = 0x29;

void queue(sound::Effect effect) {
    sound::Command cmd = sound::Command::effect(effect);
    sound::Queue::push(cmd);
}

}  // namespace

void Exit::update() const {
    drift();
    flash();
    update_tile();
    if (!(wram::u16(wram::addr::Exit_Blocked) & 0x8000)) {
        if (u16(off_move) & kExitOpen) finish_opening();
        else if (wram::u16(wram::addr::Exit_PanelState) & 0x8000) open();
        else hold_player();
        return;
    }
    hold_player();
    release_hidden();
}

void Exit::finish_opening() const {
    if (u16(Timer) != kAnimationOver) return;
    uint16_t cell = u16(Cell);
    uint16_t code = uint16_t(wram::cell_item(cell) & kItemCodeMask);
    wram::tile(cell) = code;
    wram::cell_item(cell) = code;
}

void Exit::hold_player() const {
    Object p = first_player();
    if (p.u8(Tile) != kExitTile) return;
    if (!(p.u16(player::off::Pad) & kPadUp)) return;
    if (stage::Map::cell_at(p.u16(X), uint16_t(p.u16(Y) + kAbove)) != u16(Cell)) return;
    p.u16(Y) = stage::Map::centre(p.u16(Cell)).y;
}

void Exit::open() const {
    if (!(wram::u16(kOpenSounded) & kSounded)) {
        wram::u16(kOpenSounded) = uint16_t(wram::u16(kOpenSounded) | kSounded);
        queue(sound::Effect::ExitUnlocked);
    }
    uint16_t world = wram::u16(wram::addr::CurrentStage) & kWorldMaskHigh;
    if (world != kWorld1 && world != kWorld3) {
        uint16_t count = uint16_t(wram::u16(kOpenCount) + 1);
        wram::u16(kOpenCount) = count;
        if (count < kOpenFrames) return;
        queue(sound::Effect::ExitOpened);
    }
    u16(off_move) = uint16_t(u16(off_move) | kExitOpen);
    Object gate(kGateObject);
    gate.u16(Timer) = 0;
    gate.u16(AnimFlags) = 0;
    gate.u16(AnimNumber) = uint16_t(gate.u16(AnimNumber) + kGateNextAnim);
}

void Exit::release_hidden() const {
    wram::u16(kOpenCount) = 0;
    wram::u16(kOpenSounded) = 0;
    if ((wram::u16(wram::addr::CurrentStage) & kStageInWorld) >= kBossStage) return;
    if (u8(Tile) != kExitTile) return;
    Object gate(kGateObject);
    gate.u16(Flags) = uint16_t(gate.u16(Flags) | kFlashing);
    gate.u8(field::FlashTime) = kGateFlash;
    for (uint16_t pos = 0;; pos += 2) {
        uint16_t entry = wram::u16(wram::addr::ObjectList + pos);
        if (entry == kListEnd) return;
        Enemy e(entry);
        uint16_t flags = e.u16(Flags);
        if ((flags & kHiddenEnemy) != kHiddenEnemy) continue;
        uint16_t i = 0, kept;
        while (!((kept = exit_keeps_kind(i)) & kListEndMark) && kept != e.u16(Kind)) i += 2;
        if (!(kept & kListEndMark)) continue;               // a kind the exit keeps
        e.u16(Flags) = uint16_t((flags & kWakeKeep) | kFlashing);
        e.u8(field::FlashTime) = kReleaseFlash;
        for (uint16_t k = 0; k < kTypeFieldsWords; k++) e.u16(uint16_t(kTypeFieldsFirst + 2 * k)) = 0;
        e.u16(off_speed) = e.u16(kHomeSpeed);
        e.u16(off_speed_frac) = e.u16(kHomeSpeedFrac);
        e.u8(field::HitPoints) = e.u8(kHomeHitPoints);
        uint16_t home = e.u16(kHomeCell);
        e.u16(Cell) = home;
        e.u16(off_target) = home;
        stage::CellCentre at = stage::Map::centre(home);
        e.u16(X) = at.x;
        e.u16(Y) = at.y;
        return;
    }
}

void Shot::update() const {
    common_tick();
    uint16_t tile_here = wram::tile(u16(Cell));
    if ((tile_here & 0x0080) || tile_here == 0x43) {      // a wall or a bomb tile stops it
        u16(State) = 0;
        return;
    }
    for (uint16_t pos = kFirstEnemyPosition;; pos += 2) {
        uint16_t entry = wram::u16(wram::addr::ObjectList + pos);
        if (entry == kListEnd) return;
        if (entry == ptr()) continue;
        Enemy e(entry);
        if (e.u16(Cell) != u16(Cell)) continue;
        if (e.u16(Flags) & kHiddenObject) continue;
        uint16_t kind = e.u16(Kind);
        if (kind & kSpendsShot) {
            u16(State) = 0;
            return;
        }
        if (kind & kIsGadget) continue;
        bool away = (kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter)) &&
                    (e.u16(field::Mount) & kMountHidden);
        if (!away) u16(State) = 0;
        if (e.has(Move::Hurt)) return;
        uint16_t type = kind & kTypeIndexMask;
        if (type < kShotHitsBelow || (type >= kShotHitsFrom && type < kShotHitsEnd)) {
            e.struck();
            return;
        }
    }
}

}  // namespace enemy
